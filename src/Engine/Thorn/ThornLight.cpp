// The light functions of Thorn: the defaults of a light entity and the conversion of its script
// fields to a Direct3D light.
//
// Retail: Thorn.dll, the light helpers of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"

#include <cfloat>
#include <cmath>
#include <cstring>

// Retail: 0x06f41840
void ThornInitLightEntityDefaults(ThornLightProps* props)
{
    if (props == nullptr)
        return;

    std::memset(props, 0, sizeof(*props));
    props->Color[0] = 0xff;
    props->Color[1] = 0xff;
    props->Color[2] = 0xff;
    props->Direction = {0.0f, 0.0f, 1.0f};
    props->ScriptRange = 1000.0f;
    props->ScriptCutoff = 180.0f;
    props->On = 1;
    props->D3d.Type = THORN_LIGHT_SPOT;
    props->D3d.Diffuse[0] = 1.0f;
    props->D3d.Diffuse[1] = 1.0f;
    props->D3d.Diffuse[2] = 1.0f;
    props->D3d.Diffuse[3] = 1.0f;
    props->D3d.Range = 1000.0f;
    props->D3d.Falloff = 1.0f;
    props->D3d.Attenuation[2] = 0.0001f;
    props->D3d.Theta = 2.5132742f; // 0.8 pi
    props->D3d.Phi = PI_FLOAT;
}

// Position and Direction are not written, and for a directional light neither are Theta and Phi.
// Retail: 0x06f2eb20
void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target)
{
    const double LIGHT_PI_DOUBLE = PI_FLOAT;
    const float CUTOFF_WIDEN = 1.1f;
    const float COLOR_SCALE = 1.0f / 255.0f;
    const double MINIMUM_RANGE = 0.0001;
    const double FLOAT_MAXIMUM = FLT_MAX;
    const float MINIMUM_ATTENUATION = 0.0001f;
    // A negative cutoff gives a point light.
    if (source->Infinite != 0)
        target->Type = THORN_LIGHT_DIRECT;
    else
    {
        const float cutoff = source->ScriptCutoff;
        if (cutoff < 0.0f)
        {
            target->Type = THORN_LIGHT_POINT;
            target->Theta = PI_FLOAT;
            target->Phi = PI_FLOAT;
        }
        else
        {
            target->Type = THORN_LIGHT_SPOT;
            double theta = cutoff * (double)DEGREES_TO_RADIANS_FLOAT;
            if (!(theta < LIGHT_PI_DOUBLE))
                theta = LIGHT_PI_DOUBLE;
            target->Theta = (float)theta;
            const float phi = theta * CUTOFF_WIDEN < PI_FLOAT
                ? static_cast<float>(theta * CUTOFF_WIDEN) : PI_FLOAT;
            target->Phi = phi;
        }
    }
    const float red = static_cast<float>(source->Color[0] * (double)COLOR_SCALE);
    const float green = static_cast<float>(source->Color[1] * (double)COLOR_SCALE);
    const float blue = static_cast<float>(source->Color[2] * (double)COLOR_SCALE);
    target->Diffuse[0] = red;
    target->Diffuse[1] = green;
    target->Diffuse[2] = blue;
    target->Diffuse[3] = 1.0f;
    std::memset(target->Specular, 0, sizeof(target->Specular));
    std::memset(target->Ambient, 0, sizeof(target->Ambient));
    target->Falloff = 1.0f;
    const float range = source->ScriptRange;
    if (range < MINIMUM_RANGE)
    {
        target->Attenuation[1] = MINIMUM_ATTENUATION;
        target->Attenuation[0] = 0.0f;
        target->Attenuation[2] = 0.0f;
        target->Range = (float)std::sqrt(FLOAT_MAXIMUM);
    }
    else
    {
        target->Attenuation[0] = 1.0f;
        target->Attenuation[1] = 0.0f;
        target->Attenuation[2] = static_cast<float>(1.0 / ((double)range * range * 0.25));
        target->Range = static_cast<float>((double)range + range);
    }
}

// Falloff, position and direction keep their values.
void ConvertCompactLight(ThornLightProps* blob)
{
    D3DLight8 converted;
    ConvertCompactLightToD3d(blob, &converted);
    blob->D3d.Type = converted.Type;
    for (int index = 0; index < 4; ++index)
        blob->D3d.Diffuse[index] = converted.Diffuse[index];
    blob->D3d.Range = converted.Range;
    for (int index = 0; index < 3; ++index)
        blob->D3d.Attenuation[index] = converted.Attenuation[index];
    if (blob->Infinite == 0)
    {
        blob->D3d.Theta = converted.Theta;
        blob->D3d.Phi = converted.Phi;
    }
    blob->D3d.Specular[0] = 0.0f;
    blob->D3d.Specular[1] = 0.0f;
    blob->D3d.Specular[2] = 0.0f;
    blob->D3d.Specular[3] = 0.0f;
    blob->D3d.Ambient[0] = 0.0f;
    blob->D3d.Ambient[1] = 0.0f;
    blob->D3d.Ambient[2] = 0.0f;
    blob->D3d.Ambient[3] = 0.0f;
}

int LightColorToInteger(const float* value)
{
    const __int64 converted = (__int64)((double)(*value) * 255.0);
    const unsigned int word = (unsigned int)converted;
    int result;
    result = (int)word;
    return result;
}
