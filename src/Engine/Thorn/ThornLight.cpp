// The light conversions of Thorn: the light entity defaults, the script fields of a light to
// its D3DLIGHT8, and a light colour channel to an integer.
//
// Declared in ThornScene.h and ThornSceneInternal.h.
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
    // The light entity defaults; every other word is zero.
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
    props->Infinite = 0;
    props->D3d.Type = THORN_LIGHT_SPOT;
    props->D3d.Diffuse[0] = 1.0f;
    props->D3d.Diffuse[1] = 1.0f;
    props->D3d.Diffuse[2] = 1.0f;
    props->D3d.Diffuse[3] = 1.0f;
    props->D3d.Range = 1000.0f;
    props->D3d.Falloff = 1.0f;
    props->D3d.Attenuation[0] = 0.0f;
    props->D3d.Attenuation[1] = 0.0f;
    props->D3d.Attenuation[2] = 0.0001f;
    props->D3d.Theta = 2.5132742f; // 0.8 pi
    props->D3d.Phi = PI_FLOAT;
}

// The script fields of a light (Color .. Infinite) to its D3DLIGHT8. Position,
// Direction and, for a directional light, Theta and Phi are not written.
// Retail: 0x06f2eb20
void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target)
{
    const double LIGHT_PI_DOUBLE = PI_FLOAT;
    const float CUTOFF_WIDEN = 1.1f;
    const float COLOR_SCALE = 1.0f / 255.0f;
    const double MINIMUM_RANGE = 0.0001;
    const double FLOAT_MAXIMUM = FLT_MAX;
    const float MINIMUM_ATTENUATION = 0.0001f;
    // Directional lights keep both angles. A negative cutoff selects a point light.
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
            // A float times a float fits a double exactly (at PC 24 it is rounded to 24 bits
            // first), so the local holds the x87 value. NaN takes the clamp.
            double theta = cutoff * (double)DEGREES_TO_RADIANS_FLOAT;
            if (!(theta < LIGHT_PI_DOUBLE))
                theta = LIGHT_PI_DOUBLE;
            target->Theta = (float)theta;
            const float phi = theta * CUTOFF_WIDEN < PI_FLOAT
                ? static_cast<float>(theta * CUTOFF_WIDEN) : PI_FLOAT;
            target->Phi = phi;
        }
    }
    // Each integer is widened to double, so it enters the product unrounded.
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
    // Below 0.0001 (strictly less; NaN takes the second branch).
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

// Update only the converted fields. Keep the existing falloff, position and direction.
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
    // A directional light leaves Theta and Phi untouched.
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
    // Float times 255.0, truncated to a 64-bit integer, low 32 bits kept.
    const __int64 converted = (__int64)((double)(*value) * 255.0);
    const unsigned int word = (unsigned int)converted;
    int result;
    result = (int)word;
    return result;
}
