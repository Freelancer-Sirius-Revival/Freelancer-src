// CEngineLight: the lights of the client and [LightSource].
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#include "EngineLight.h"
#include "Common/ClientMath.h"

#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Render/Slots.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "GameFlow/RoomCamera.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <map>
#include <new>
#include <windows.h>
#include "Common/ColorRGB.h"

namespace
{
    // Whether the pipeline wants lights in view space (1). Set to 1 before the query, so that this
    // is the answer when the query fails.
    const int LIGHT_STATE_NOT_QUERIED = -1;
    int s_PipelineLightState = LIGHT_STATE_NOT_QUERIED;

    void QueryPipelineLightState()
    {
        if (s_PipelineLightState != LIGHT_STATE_NOT_QUERIED)
            return;
        s_PipelineLightState = 1;
        DALib::g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &s_PipelineLightState);
    }

} // namespace

// Not needed in view space: ApplyNearby sets the light there for every object.
void CEngineLight::PushLightUpdate()
{
    if (s_PipelineLightState != 0 || (m_Flags & LIGHT_FLAG_REGISTERED) == 0)
        return;
    DALib::g_Pipeline->UpdateLight(&m_D3d);
}

void CEngineLight::StoreType(int lightType, bool alsoD3DType)
{
    switch (lightType)
    {
    case LIGHT_POINT:
    case LIGHT_SPOT:
    case LIGHT_DIRECTIONAL:
        if (alsoD3DType)
            m_D3d.Type = lightType;
        m_Type = lightType;
        break;
    case LIGHT_AMBIENT:
        m_Type = lightType;
        break;
    default:
        m_Type = LIGHT_NONE;
        break;
    }
}

namespace
{
    // The lights that are applied now.
    CEngineLight* s_LightListHead = nullptr;
    CEngineLight* s_LightListTail = nullptr;

    // For a light whose attenuation terms are all zero or negative.
    const float FALLBACK_CONSTANT_ATTENUATION = 0.1f;

    // Divided by the radius squared, this leaves 1/17 of the brightness at the radius.
    const float RADIUS_QUADRATIC_ATTENUATION = 16.0f;

    const float DISTANCE_UNKNOWN = -1.0f;

    // One step of 1/255: a darker light is off.
    const float MIN_LIT_COLOR_SUM = 1.0f / 255.0f;

    const float COLOUR_BYTE_TO_UNIT_FLOAT = 1.0f / 255.0f;
} // namespace

void CEngineLight::SoftCameraRewriteLight(ICamera* camera, Vector const* dirWorld)
{
    // The pipeline's Z axis has the opposite sign.
    if (m_Type != LIGHT_DIRECTIONAL)
    {
        Transform const* const view =
            camera->GetViewTransform();
        Vector const camSpace = TransformPoint(*view, m_Position);
        m_D3d.Position.x = camSpace.x;
        m_D3d.Position.y = camSpace.y;
        m_D3d.Position.z = -camSpace.z;
    }

    if (m_Type != LIGHT_POINT)
    {
        Transform const* const view =
            camera->GetViewTransform();
        Vector const camDir = RotateVector(view->rotation, *dirWorld);
        m_D3d.Direction.x = camDir.x;
        m_D3d.Direction.y = camDir.y;
        m_D3d.Direction.z = -camDir.z;
    }

    DALib::g_Pipeline->SetLight(&m_D3d, reinterpret_cast<D3DLIGHT8 const*>(&m_D3d));
}

void CEngineLight::UnlinkFromList()
{
    CEngineLight* const next = m_RegListNext;
    CEngineLight* const prev = m_RegListPrev;
    if (prev == nullptr) s_LightListHead = next; else prev->m_RegListNext = next;
    if (next == nullptr) s_LightListTail = prev; else next->m_RegListPrev = prev;

    DALib::g_Pipeline->SetLightEnable(&m_D3d, 0);
}

void CEngineLight::DestructLightBody()
{
    if ((m_Flags & LIGHT_FLAG_REGISTERED) != 0)
    {
        if ((m_Flags & LIGHT_FLAG_LINKED) != 0)
            UnlinkFromList();

        if (s_PipelineLightState == 0)
            DALib::g_Pipeline->RemoveLight(&m_D3d);
        else
            DALib::g_Pipeline->DestroyLight(&m_D3d);
    }
}

// Retail: 0x00410ca0
CEngineLight::CEngineLight(int lightType)
{
    // m_RegListNext and m_RegListPrev are set when the light is applied.
    MatrixSetIdentity(m_Orient);
    m_Position.z = 0.f;
    m_Position.y = 0.f;
    m_Position.x = 0.f;
    m_Flags = 0;
    StoreType(lightType, false);

    QueryPipelineLightState();

    memset(&m_D3d, 0, sizeof(m_D3d));
    m_Color.r = 1.f;
    m_Color.g = 1.f;
    m_Color.b = 1.f;
    m_D3d.Attenuation[1] = 1.f;
    m_AmbientCurve = nullptr;
    m_ZoneCurve = nullptr;
    m_ColorCurve = nullptr;
    m_ColorCurvePeriod = 0.f;
}

// The position and the direction stay. A light that is registered keeps its type.
// Retail: 0x00411120
void CEngineLight::SetLight(D3DLight8 const* source)
{
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was | LIGHT_FLAG_HAS_D3D);
    if ((was & LIGHT_FLAG_REGISTERED) == 0)
    {
        m_Flags = (unsigned char)((was & ~LIGHT_FLAG_DYNAMIC) | LIGHT_FLAG_HAS_D3D);
        StoreType(source->Type, true);
    }

    memcpy(m_D3d.Diffuse, source->Diffuse, sizeof(m_D3d.Diffuse));
    memcpy(m_D3d.Specular, source->Specular, sizeof(m_D3d.Specular));
    memcpy(m_D3d.Ambient, source->Ambient, sizeof(m_D3d.Ambient));
    m_D3d.Range = source->Range;
    m_D3d.Falloff = source->Falloff;
    m_D3d.Attenuation[0] = source->Attenuation[0];
    m_D3d.Attenuation[1] = source->Attenuation[1];
    m_D3d.Attenuation[2] = source->Attenuation[2];
    m_D3d.Theta = source->Theta;
    m_D3d.Phi = source->Phi;

    // Decomp-only: some lights of the Thorn scenes have no space between the inner and the outer
    // cone, which gives hard edges. The inner angle is divided by the factor of Freelancer: HD
    // Edition.
    constexpr float SPOT_INNER_ANGLE_DIVISOR = 1.75f;
    if (source->Type == LIGHT_SPOT && source->Theta <= source->Phi)
    {
        m_D3d.Theta = source->Theta / SPOT_INNER_ANGLE_DIVISOR;
    }

    m_Color.b = m_D3d.Diffuse[2];
    m_Color.r = m_D3d.Diffuse[0];
    m_Color.g = m_D3d.Diffuse[1];

    if (m_D3d.Type != LIGHT_DIRECTIONAL)
    {
        if (m_D3d.Phi > PI_FLOAT)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "invalid light detected: phi > pi");
            m_D3d.Phi = PI_FLOAT;
        }
        if (m_D3d.Attenuation[0] <= 0.f && m_D3d.Attenuation[1] <= 0.f &&
            m_D3d.Attenuation[2] <= 0.f)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "invalid light detected: atten all zero");
            m_D3d.Attenuation[0] = FALLBACK_CONSTANT_ATTENUATION;
        }
    }

    PushLightUpdate();
}

// Retail: 0x00410ef0
void CEngineLight::SetPosition(Vector const* pos3)
{
    m_Position = *pos3;

    // The pipeline's Z axis has the opposite sign.
    if (m_Type != LIGHT_DIRECTIONAL)
    {
        m_D3d.Position.x = m_Position.x;
        m_D3d.Position.y = m_Position.y;
        m_D3d.Position.z = -m_Position.z;
    }

    PushLightUpdate();
}

// Retail: 0x00410f60
void CEngineLight::SetOrientation(Matrix const* orient)
{
    m_Orient = *orient;

    if (m_Type != LIGHT_POINT)
    {
        Vector dir;
        ComputeDirection(&dir, nullptr, nullptr);
        m_D3d.Direction.x = dir.x;
        m_D3d.Direction.y = dir.y;
        m_D3d.Direction.z = -dir.z;
    }

    PushLightUpdate();
}

// Retail: 0x00410dd0
bool CEngineLight::Enable()
{
    unsigned char const was = m_Flags;
    if ((was & LIGHT_FLAG_REGISTERED) == 0)
    {
        m_Flags = (unsigned char)(was | LIGHT_FLAG_REGISTERED);
        if (s_PipelineLightState == 0)
            DALib::g_Pipeline->AddLight(&m_D3d);
    }
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_ENABLED);
    return (m_Flags & LIGHT_FLAG_ENABLED) != 0;
}

CEngineLight* EngineLightCreate(Csys const* frame12, D3DLight8 const* source,
                                Vector const* direction)
{
    CEngineLight* const light = new CEngineLight(LIGHT_NONE);

    // Direct3D limits a cone, which a point light does not have.
    D3DLight8 local = *source;
    if (local.Type == LIGHT_POINT)
    {
        local.Theta = PI_FLOAT;
        local.Phi = PI_FLOAT;
    }

    light->SetLight(&local);
    light->SetPosition(&frame12->Pos);

    Vector dir = RotateVector(frame12->Orient, *direction);
    const Matrix look = LookMatrixYup(dir);
    light->SetOrientation(&look);

    light->Enable();
    return light;
}

D3DLight8 const* ThornLightPropsD3d(ThornLightProps const* props)
{
    return &props->D3d;
}

Vector const* ThornLightPropsTarget(ThornLightProps const* props)
{
    return &props->Direction;
}

// Retail: 0x00557130
void EngineLightDestroy(CEngineLight* light)
{
    delete light;
}

// The light stays known to the pipeline.
// Retail: 0x00410e20
void CEngineLight::Disable()
{
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was & ~LIGHT_FLAG_ENABLED);
    if ((was & LIGHT_FLAG_LINKED) != 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~LIGHT_FLAG_LINKED);
        UnlinkFromList();
    }
}

// Retail: 0x00410ec0
void CEngineLight::PushUpdate()
{
    PushLightUpdate();
}

// Retail: 0x00410fe0
void CEngineLight::SetTransform(Matrix const* orient, Vector const* pos3)
{
    SetPosition(pos3);
    SetOrientation(orient);
}

// Retail: 0x004110c0
void CEngineLight::SetType(int lightType, bool dynamic)
{
    m_Flags = (unsigned char)((m_Flags & ~LIGHT_FLAG_DYNAMIC) |
                                              (dynamic ? LIGHT_FLAG_DYNAMIC : 0u));
    StoreType(lightType, true);
}

// Retail: 0x004112f0
void CEngineLight::SetRangeRaw(float range)
{
    m_D3d.Range = range;
}

// Retail: 0x00411300
void CEngineLight::SetRadius(float radius)
{
    m_D3d.Range = radius;
    m_D3d.Attenuation[0] = 1.f;
    m_D3d.Attenuation[1] = 0.f;
    m_D3d.Attenuation[2] = RADIUS_QUADRATIC_ATTENUATION / (radius * radius);
    PushLightUpdate();
}

// Retail: 0x00411470
void CEngineLight::SetDirection(Vector const* dir3)
{
    if (m_Type != LIGHT_POINT)
    {
        m_D3d.Direction.x = dir3->x;
        m_D3d.Direction.y = dir3->y;
        m_D3d.Direction.z = -dir3->z;
    }
    m_Orient.e[0][2] = -dir3->x;
    m_Orient.e[1][2] = -dir3->y;
    m_Orient.e[2][2] = -dir3->z;

    PushLightUpdate();
}

// Retail: 0x004114f0
void CEngineLight::SetColorBytes(unsigned char const rgb[3])
{
    m_D3d.Diffuse[3] = 1.f;
    m_Color.r = (float)rgb[0] * COLOUR_BYTE_TO_UNIT_FLOAT;
    m_Color.g = (float)rgb[1] * COLOUR_BYTE_TO_UNIT_FLOAT;
    m_Color.b = (float)rgb[2] * COLOUR_BYTE_TO_UNIT_FLOAT;
    m_D3d.Diffuse[0] = m_Color.r;
    m_D3d.Diffuse[1] = m_Color.g;
    m_D3d.Diffuse[2] = m_Color.b;
    PushLightUpdate();
}

// Retail: 0x00411670
void CEngineLight::SetConeAngle(float degreesFullAngle)
{
    m_D3d.Falloff = 1.f;
    m_D3d.Phi = degreesFullAngle * DEGREES_TO_RADIANS_FLOAT;
    m_D3d.Theta = m_D3d.Phi * 0.5f;
}

// Retail: 0x00411d60
void ScaleVec3(float* out, float const* v, float scalar)
{
    // out can be v.
    out[0] = scalar * v[0];
    out[1] = scalar * v[1];
    out[2] = scalar * v[2];
}

// Retail: 0x00411c50
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo)
{
    unsigned int const shifted = (unsigned int)hi << 4;
    *out = ((shifted ^ lo) & 0xf) ^ shifted;
}

// Retail: 0x00411bc0
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3)
{
    int blue = (int)rgb3->b;
    if (blue < 0)
        blue = 0;
    else if (blue > 0xff)
        blue = 0xff;
    int green = (int)rgb3->g;
    if (green < 0)
        green = 0;
    else if (green > 0xff)
        green = 0xff;
    int red = (int)rgb3->r;
    if (red < 0)
        red = 0;
    else if (red > 0xff)
        red = 0xff;
    out4[0] = (unsigned char)red;
    out4[2] = (unsigned char)blue;
    out4[1] = (unsigned char)green;
    out4[3] = 0xff;
    return out4;
}

// Retail: 0x00411c80
float* EngineLightUnpackColorBytes(unsigned char const* rgbBytes, float* outRGB3)
{
    outRGB3[0] = (float)rgbBytes[0] * COLOUR_BYTE_TO_UNIT_FLOAT;
    outRGB3[1] = (float)rgbBytes[1] * COLOUR_BYTE_TO_UNIT_FLOAT;
    outRGB3[2] = (float)rgbBytes[2] * COLOUR_BYTE_TO_UNIT_FLOAT;
    return outRGB3;
}

// Retail: 0x00411cd0
EngineLightType EngineLightParseType(char const* text)
{
    if (_stricmp(text, "AMBIENT") == 0)
        return LIGHT_AMBIENT;
    if (_stricmp(text, "POINT") == 0)
        return LIGHT_POINT;
    if (_stricmp(text, "CONE") == 0)
        return LIGHT_SPOT;
    if (_stricmp(text, "DIRECTIONAL") == 0)
        return LIGHT_DIRECTIONAL;

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid [LightSource] type = '%s'", __FILE__, __LINE__,
          text);
    return LIGHT_NONE;
}

// Retail: 0x00411f00
LightCurveName* LightCurveName::Init(char const* source)
{
    Text[0] = '\0';
    if (source == nullptr)
        return this;
    unsigned length = (unsigned)strlen(source);
    if (length >= sizeof(Text))
        length = sizeof(Text) - 1;
    memcpy(Text, source, length);
    Text[length] = '\0';
    return this;
}

// Retail: 0x00411d90
void CEngineLight::SetAttenCurve(char const* graphName)
{
    if (m_Type == LIGHT_AMBIENT)
    {
        if (m_AmbientCurve != nullptr)
        {
            m_AmbientCurve->Release();
            m_AmbientCurve = nullptr;
        }
        IGraph* const graph = GraphLibraryFind(graphName);
        if (graph != nullptr)
        {
            m_AmbientCurve = graph;
            m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
            return;
        }
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", MB_OK);
        return;
    }

    if (m_ZoneCurve != nullptr)
    {
        m_ZoneCurve->Release();
        m_ZoneCurve = nullptr;
    }
    IGraph* const graph = GraphLibraryFind(graphName);
    if (graph == nullptr)
    {
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", MB_OK);
        return;
    }
    if (m_Type != LIGHT_POINT && m_Type != LIGHT_SPOT && m_Type != LIGHT_DIRECTIONAL)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid dynamic light type (%s)", __FILE__, __LINE__, graphName);
    }
    m_ZoneCurve = graph;
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
}

// Retail: 0x00411e90
void CEngineLight::SetColorCurve(char const* graphName, float period)
{
    if (m_ColorCurve != nullptr)
    {
        m_ColorCurve->Release();
        m_ColorCurve = nullptr;
    }
    IGraph* const graph = GraphLibraryFind(graphName);
    if (graph == nullptr)
    {
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", MB_OK);
        return;
    }
    m_ColorCurve = graph;
    m_ColorCurvePeriod = period;
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
}

// A key is handled even when its graph is missing.
// Retail: 0x00411690
bool CEngineLight::ReadValue(char const* name, char const* value)
{
    if (_stricmp(name, "pos") == 0)
    {
        Vector pos;
        pos.z = (float)ValueNum(value, 2);
        pos.y = (float)ValueNum(value, 1);
        pos.x = (float)ValueNum(value, 0);
        m_Position = pos;
        if (m_Type != LIGHT_DIRECTIONAL)
        {
            m_D3d.Position.x = m_Position.x;
            m_D3d.Position.y = m_Position.y;
            m_D3d.Position.z = -m_Position.z;
        }
        PushLightUpdate();
        return true;
    }

    if (_stricmp(name, "range") == 0)
    {
        m_D3d.Range = (float)ValueNum(value, 0);
        return true;
    }

    if (_stricmp(name, "color") == 0)
    {
        ColorRGB rgb;
        rgb.b = (float)ValueNum(value, 2);
        rgb.g = (float)ValueNum(value, 1);
        rgb.r = (float)ValueNum(value, 0);
        // Rounds the colour down to steps of 1/255.
        unsigned char packed[4];
        EngineLightPackColorBytes(packed, &rgb);
        float color[3];
        float const* const unpacked = EngineLightUnpackColorBytes(packed, color);
        this->m_Color.r = unpacked[0];
        this->m_Color.g = unpacked[1];
        this->m_Color.b = unpacked[2];
        m_D3d.Diffuse[0] = this->m_Color.r;
        m_D3d.Diffuse[1] = this->m_Color.g;
        m_D3d.Diffuse[2] = this->m_Color.b;
        m_D3d.Diffuse[3] = 1.0f;
        PushLightUpdate();
        return true;
    }

    if (_stricmp(name, "type") == 0)
    {
        SetType(EngineLightParseType(value), false);
        return true;
    }

    if (_stricmp(name, "attenuation") == 0)
    {
        float const atten2 = (float)ValueNum(value, 2);
        float const atten1 = (float)ValueNum(value, 1);
        m_D3d.Attenuation[0] = (float)ValueNum(value, 0);
        m_D3d.Attenuation[1] = atten1;
        m_D3d.Attenuation[2] = atten2;
        return true;
    }

    if (_stricmp(name, "direction") == 0)
    {
        Vector dir;
        dir.z = (float)ValueNum(value, 2);
        dir.y = (float)ValueNum(value, 1);
        dir.x = (float)ValueNum(value, 0);
        if (!(Length(dir) > 0.0f))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [LightSource] direction = %s has no length; the line is "
                    "left out\n",
                    __FILE__, __LINE__, value);
            return true;
        }
        dir = Normalize(dir);
        if (m_Type != LIGHT_POINT)
        {
            m_D3d.Direction.x = dir.x;
            m_D3d.Direction.y = dir.y;
            m_D3d.Direction.z = -dir.z;
        }
        m_Orient.e[0][2] = -dir.x;
        m_Orient.e[1][2] = -dir.y;
        m_Orient.e[2][2] = -dir.z;
        PushLightUpdate();
        return true;
    }

    if (_stricmp(name, "ambient_curve") == 0)
    {
        if (m_AmbientCurve != nullptr)
        {
            m_AmbientCurve->Release();
            m_AmbientCurve = nullptr;
        }
        IGraph* const graph = GraphLibraryFind(value);
        if (graph != nullptr)
        {
            m_AmbientCurve = graph;
            m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
            return true;
        }
        MessageBoxA(nullptr, value, "Error: unknown graph name", MB_OK);
        return true;
    }

    if (_stricmp(name, "atten_curve") == 0)
    {
        // "atten_curve = graph[, type]"
        char const* const typeName = StringIndex(value, 1);
        if (typeName != nullptr && typeName[0] != '\0')
            SetType(EngineLightParseType(typeName), false);
        SetAttenCurve(StringIndex(value, 0));
        return true;
    }

    if (_stricmp(name, "color_curve") != 0)
        return false;

    LightCurveName curveName;
    curveName.Init(StringIndex(value, 0));
    float const period = (float)ValueNum(value, 1);
    SetColorCurve(curveName.Text, period);
    return true;
}

// Retail: 0x00410a40
bool CEngineLight::AffectsPoint(float const* point3, float extraRadius) const
{
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return false;

    if (m_Type == LIGHT_DIRECTIONAL && (m_Flags & LIGHT_FLAG_HAS_CURVE) == 0)
        return true;

    Vector const toPoint = {point3[0] - m_Position.x, point3[1] - m_Position.y,
                            point3[2] - m_Position.z};
    float const reach = m_D3d.Range + extraRadius;
    return Dot(toPoint, toPoint) < reach * reach;
}

// The colour over time, then the brightness over the distance.
// Retail: 0x00410850
bool CEngineLight::GetEffectiveColor(float dist, float* outColor3)
{
    outColor3[0] = m_Color.r;
    outColor3[1] = m_Color.g;
    outColor3[2] = m_Color.b;

    bool modified = false;
    if (m_ColorCurve != nullptr)
    {
        GraphRange period;
        period.Clamp = GRAPH_RANGE_WRAP;
        period.Min = 0.0f;
        period.Max = m_ColorCurvePeriod;
        float const now = (float)GetClientElapsedTime();
        unsigned const packed = m_ColorCurve->EvaluateColor(now, &period);
        outColor3[0] *= ((packed >> 0x10) & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;
        outColor3[1] *= ((packed >> 8) & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;
        outColor3[2] *= (packed & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;
        modified = true;
    }

    if (m_ZoneCurve == nullptr)
        return modified;

    GraphRange reach;
    reach.Clamp = GRAPH_RANGE_CLAMP;
    reach.Min = 0.0f;
    reach.Max = m_D3d.Range;
    float const scale = (float)m_ZoneCurve->Evaluate(dist, &reach);
    outColor3[0] *= scale;
    outColor3[1] *= scale;
    outColor3[2] *= scale;
    return true;
}

// Retail: 0x00411370
Vector* CEngineLight::ComputeDirection(Vector* outDir3, float const* point, float* outDist)
{
    int const type = m_Type;
    bool const towardPoint =
        (type == LIGHT_POINT) ||
        (((m_Flags & LIGHT_FLAG_HAS_CURVE) != 0) && (type == LIGHT_DIRECTIONAL || type == LIGHT_SPOT));

    if (point != nullptr && (towardPoint || outDist != nullptr))
    {
        Vector const toPoint = {point[0] - m_Position.x, point[1] - m_Position.y,
                                point[2] - m_Position.z};
        if (outDist != nullptr)
            *outDist = Length(toPoint);
        if (towardPoint)
        {
            *outDir3 = Normalize(toPoint);
            return outDir3;
        }
    }

    outDir3->x = -m_Orient.e[0][2];
    outDir3->y = -m_Orient.e[1][2];
    outDir3->z = -m_Orient.e[2][2];
    return outDir3;
}

// Retail: 0x00410960
bool CEngineLight::Sample(float const* point, float* outDir3, float* outAmbient3,
                          float* outColor3)
{
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return false;

    Vector dir;
    float dist;
    Vector const* const result = ComputeDirection(&dir, point, &dist);
    outDir3[0] = result->x;
    outDir3[1] = result->y;
    outDir3[2] = result->z;

    GetEffectiveColor(dist, outColor3);

    if (m_Type != LIGHT_AMBIENT)
        return true;

    float scale = 1.0f;
    if (m_AmbientCurve != nullptr)
    {
        GraphRange reach;
        reach.Clamp = GRAPH_RANGE_CLAMP;
        reach.Min = 0.0f;
        reach.Max = m_D3d.Range;
        scale = (float)m_AmbientCurve->Evaluate(dist, &reach);
    }
    outAmbient3[0] += outColor3[0] * scale;
    outAmbient3[1] += outColor3[1] * scale;
    outAmbient3[2] += outColor3[2] * scale;
    return true;
}

// Retail: 0x00410280
void EngineLightGetAmbientRGBBytes(unsigned char* outRGB)
{
    if (outRGB == nullptr)
        return;
    int packed;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &packed);
    unsigned const bits = (unsigned)packed;
    outRGB[0] = (unsigned char)(bits >> 0x10);
    outRGB[1] = (unsigned char)(bits >> 8);
    outRGB[2] = (unsigned char)bits;
}

void CEngineLight::LinkIntoRegisteredList()
{
    CEngineLight* const oldTail = s_LightListTail;
    if (oldTail != nullptr)
        oldTail->m_RegListNext = this;
    else
        s_LightListHead = this;
    s_LightListTail = this;
    m_RegListPrev = oldTail;
    m_RegListNext = nullptr;

    DALib::g_Pipeline->SetLightEnable(&m_D3d, 1);
}

// Retail: 0x004104e0
bool CEngineLight::ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* outAmbient)
{
    bool lit = false;
    Vector dir = {};
    if ((m_Flags & LIGHT_FLAG_ENABLED) != 0)
    {
        if ((m_Flags & LIGHT_FLAG_HAS_D3D) != 0)
        {
            ComputeDirection(&dir, nullptr, nullptr);
            lit = true;
        }
        else
        {
            float dist = DISTANCE_UNKNOWN;
            ComputeDirection(&dir, pos3, &dist);

            if ((m_Flags & LIGHT_FLAG_HAS_CURVE) != 0 &&
                (m_Type == LIGHT_DIRECTIONAL || m_Type == LIGHT_SPOT))
            {
                m_D3d.Direction.x = dir.x;
                m_D3d.Direction.y = dir.y;
                m_D3d.Direction.z = -dir.z;
                m_Orient.e[0][2] = -dir.x;
                m_Orient.e[1][2] = -dir.y;
                m_Orient.e[2][2] = -dir.z;
                PushUpdate();
            }

            float color[3];
            bool const colorMod = GetEffectiveColor(dist, color);
            if (colorMod)
            {
                m_D3d.Diffuse[0] = color[0];
                m_D3d.Diffuse[1] = color[1];
                m_D3d.Diffuse[2] = color[2];
                m_D3d.Diffuse[3] = 1.0f;
                PushLightUpdate();
            }

            if (m_Type == LIGHT_AMBIENT)
            {
                float scale = 1.0f;
                if (m_AmbientCurve != nullptr)
                {
                    GraphRange reach;
                    reach.Clamp = GRAPH_RANGE_CLAMP;
                    reach.Min = 0.0f;
                    reach.Max = m_D3d.Range;
                    scale = (float)m_AmbientCurve->Evaluate(dist, &reach);
                }
                outAmbient->r += color[0] * scale;
                outAmbient->g += color[1] * scale;
                outAmbient->b += color[2] * scale;
            }

            lit = color[0] + color[1] + color[2] >= MIN_LIT_COLOR_SUM;
        }

        if (s_PipelineLightState != 0)
            SoftCameraRewriteLight(camera, &dir);
    }

    unsigned char const oldFlags = m_Flags;
    bool const wasLinked = (oldFlags & LIGHT_FLAG_LINKED) != 0;
    if (wasLinked == lit)
        return lit;

    unsigned char const newFlags = (unsigned char)(
        ((((unsigned)lit << 4) ^ oldFlags) & LIGHT_FLAG_LINKED) ^ oldFlags);
    m_Flags = newFlags;
    if ((newFlags & LIGHT_FLAG_LINKED) != 0)
    {
        LinkIntoRegisteredList();
        return lit;
    }
    UnlinkFromList();
    return lit;
}

// Retail: 0x004101e0
void CEngineLight::ClearRegisteredList()
{
    CEngineLight* light = s_LightListHead;
    while (light != nullptr)
    {
        DALib::g_Pipeline->SetLightEnable(&light->m_D3d, 0);
        light->m_Flags = (unsigned char)(light->m_Flags & ~LIGHT_FLAG_LINKED);
        light = light->m_RegListNext;
    }
    s_LightListHead = nullptr;
    s_LightListTail = nullptr;
}

namespace
{
    const unsigned OPAQUE_ALPHA = 0xff000000u;

    // Retail: 0x004104c0
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }

    // [Lighting] room_ambient_scale of decomp_extended.ini; s_AmbientByteScale is 255 times the
    // factor.
    double s_RoomAmbientScale = 1.0;
    double s_AmbientByteScale = 255.0;

    void UpdateAmbientByteScale()
    {
        s_AmbientByteScale = 255.0 * s_RoomAmbientScale;
    }

    // [Lighting] ambient_tint: R, G, B, A. 255 leaves a channel as it is.
    unsigned char s_AmbientTint[4] = {0xff, 0xff, 0xff, 0xff};

    unsigned TintChannel(unsigned char value, unsigned char tint)
    {
        return (unsigned)value * (unsigned)tint / 0xff;
    }

    const DecompExtended::Key LIGHTING_KEYS[] = {
        DecompExtended::Colour("Lighting", "ambient_tint", &s_AmbientTint,
                             DecompExtended::Rgb(255, 255, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Tint of the ambient light the game sets for cutscenes, the ship "
                             "views of the dealers, the jump tunnel, asteroid fields and the "
                             "comm window: each channel is scaled by the tint's value / 255."),
        DecompExtended::Double("Lighting", "room_ambient_scale", &s_RoomAmbientScale, 1.0,
                             DecompExtended::SIDE_CLIENT, "factor",
                             "Brightness factor of the ambient light of lit objects in base "
                             "rooms: the room's ambient plus the ambient parts of the nearest "
                             "lights; each colour channel stays at most 255.")
            .Range(0.0, 100.0),
    };

    DecompExtended::Registration s_LightingKeysRegistration(LIGHTING_KEYS, UpdateAmbientByteScale);
} // namespace

// Retail: 0x004102c0
void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3)
{
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        CEngineLight::ClearRegisteredList();
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        return;
    }

    int packed = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &packed);
    ColorRGB ambient;
    ambient.r = (float)(((unsigned)packed >> 16) & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;
    ambient.g = (float)(((unsigned)packed >> 8) & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;
    ambient.b = (float)((unsigned)packed & 0xff) * COLOUR_BYTE_TO_UNIT_FLOAT;

    CEngineLight::ClearRegisteredList();

    for (unsigned index = 0; index < count; ++index)
        lights[index]->ApplyNearby(camera, pos3, &ambient);

    int const r = ClampColorByte((int)(ambient.r * s_AmbientByteScale));
    int const g = ClampColorByte((int)(ambient.g * s_AmbientByteScale));
    int const b = ClampColorByte((int)(ambient.b * s_AmbientByteScale));
    unsigned const out = OPAQUE_ALPHA | ((unsigned)r << 16) | ((unsigned)g << 8) | (unsigned)b;
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, (int)out);
}

// Retail: 0x00410240
void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3])
{
    unsigned const packed = OPAQUE_ALPHA | (TintChannel(rgb[0], s_AmbientTint[0]) << 16) |
                            (TintChannel(rgb[1], s_AmbientTint[1]) << 8) |
                            TintChannel(rgb[2], s_AmbientTint[2]);
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, (int)packed);
}

// Retail: 0x00410ab0
CEngineLight::~CEngineLight()
{
    DestructLightBody();
}

