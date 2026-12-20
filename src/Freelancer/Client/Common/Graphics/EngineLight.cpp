// The client light object (CEngineLight): the D3D light setup and the [LightSource] reader,
// curve-driven attenuation and colour, per-point sampling and the registered light list. The
// game lights and the light animations are in GameLight.cpp.
//
// The class is described in EngineLight.h.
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

// Helpers local to this file.
namespace
{
    // The pipeline's PIPELINE_STATE_VIEWSPACE_LIGHTS state, latched once on the first light.
    // LIGHT_STATE_NOT_QUERIED means "not asked yet"; it is pre-set to 1 so a failed query
    // leaves the "no hardware lights" answer.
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

// The tail every setter shares: when the pipeline owns hardware lights and this one is
// already registered (LIGHT_FLAG_REGISTERED), push the D3DLIGHT8 through UpdateLight.
// Nothing else is tested.
void CEngineLight::PushLightUpdate()
{
    if (s_PipelineLightState != 0 || (m_Flags & LIGHT_FLAG_REGISTERED) == 0)
        return;
    DALib::g_Pipeline->UpdateLight(&m_D3d);
}

void CEngineLight::StoreType(int lightType, bool alsoD3DType)
{
    // Point, spot and directional also write the D3DLIGHT8 type; LIGHT_AMBIENT keeps itself;
    // the rest collapse to LIGHT_NONE.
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
    // Global intrusive list of registered lights (head/tail/count), linked through
    // CEngineLight::m_RegListNext (next) / m_RegListPrev (prev). Insert via
    // CEngineLight::LinkIntoRegisteredList.
    CEngineLight* s_LightListHead = nullptr;
    CEngineLight* s_LightListTail = nullptr;
    int s_LightListCount = 0;

    // The 3D math engine of the soft-light path, acquired once.
    CI3DMathEngine* s_SoftLightMath = nullptr;

    // The constant attenuation SetLight gives a non-directional light whose three attenuation
    // terms are all zero or negative.
    const float FALLBACK_CONSTANT_ATTENUATION = 0.1f;

    // SetRadius's quadratic attenuation is this over the radius squared, so the light keeps
    // 1 / 17 of its strength at the radius.
    const double RADIUS_QUADRATIC_ATTENUATION = 16.0;

    // ApplyNearby's distance before ComputeDirection writes it.
    const float DISTANCE_UNKNOWN = -1.0f;

    // The smallest sum of the three colour channels that leaves a light lit: one 8-bit step.
    const float MIN_LIT_COLOR_SUM = 1.0f / 255.0f;

    // The scale from a colour byte to [0, 1], as a double and as a float.
    const double COLOUR_BYTE_TO_UNIT = 1.0 / 255.0;
    const float COLOUR_BYTE_TO_UNIT_FLOAT = 1.0f / 255.0f;

    CI3DMathEngine* AcquireSoftLightMath()
    {
        return MathEngineCached(s_SoftLightMath);
    }
} // namespace

void CEngineLight::SoftCameraRewriteLight(ICamera* camera, Vector const* dirWorld)
{
    // ApplyNearby's soft arm (s_PipelineLightState != 0). Nothing is tested but the type; each
    // arm fetches the view transform and then the math engine.
    // Not directional -> the D3D position is the light position in camera space, z negated.
    if (m_Type != LIGHT_DIRECTIONAL)
    {
        Transform const* const view =
            camera->GetViewTransform();
        CI3DMathEngine* const math = AcquireSoftLightMath();
        Vector camSpace;
        math->TransformXform(camSpace, *view,
                             m_Position);
        m_D3d.Position.x = camSpace.x;
        m_D3d.Position.y = camSpace.y;
        m_D3d.Position.z = -camSpace.z;
    }

    // Not a point light -> the D3D direction is the world direction rotated into camera
    // space, z negated.
    if (m_Type != LIGHT_POINT)
    {
        Transform const* const view =
            camera->GetViewTransform();
        CI3DMathEngine* const math = AcquireSoftLightMath();
        Vector camDir;
        math->Rotate(camDir, *view, *dirWorld);
        m_D3d.Direction.x = camDir.x;
        m_D3d.Direction.y = camDir.y;
        m_D3d.Direction.z = -camDir.z;
    }

    DALib::g_Pipeline->SetLight(&m_D3d, reinterpret_cast<D3DLIGHT8 const*>(&m_D3d));
}

// Shared by the destructor and CEngineLight::Disable: unlink from the global light list and
// disable the D3DLIGHT8 in the pipeline.
void CEngineLight::UnlinkFromList()
{
    CEngineLight* const next = m_RegListNext;
    CEngineLight* const prev = m_RegListPrev;
    if (prev == nullptr) s_LightListHead = next; else prev->m_RegListNext = next;
    if (next == nullptr) s_LightListTail = prev; else next->m_RegListPrev = prev;
    --s_LightListCount;

    DALib::g_Pipeline->SetLightEnable(&m_D3d, 0);
}

// Remove the pipeline light after unlinking it from the current selection.
void CEngineLight::DestructLightBody()
{
    unsigned char const was = m_Flags;
    if ((was & LIGHT_FLAG_REGISTERED) != 0) // registered
    {
        if ((was & LIGHT_FLAG_LINKED) != 0) // linked into the global list
        {
            m_Flags = (unsigned char)(m_Flags & ~LIGHT_FLAG_LINKED);
            UnlinkFromList();
        }

        // RemoveLight with hardware lights, else DestroyLight, both with the D3DLIGHT8.
        if (s_PipelineLightState == 0)
            DALib::g_Pipeline->RemoveLight(&m_D3d);
        else
            DALib::g_Pipeline->DestroyLight(&m_D3d);
        // Clear "registered".
        m_Flags = (unsigned char)(m_Flags & ~LIGHT_FLAG_REGISTERED);
    }
}

// Retail: 0x00410ca0
void EngineLightInit(CEngineLight* light, int lightType)
{
    ::new (light) CEngineLight(lightType);
}

CEngineLight::CEngineLight(int lightType)
{
    // Only the fields below are written: the list links are left as they are.
    MatrixSetIdentity(m_Orient);
    m_Position.z = 0.f;
    m_Position.y = 0.f;
    m_Position.x = 0.f;
    m_Flags = 0;
    // The type switch (types 1..3 also write m_D3d.Type) runs before the D3DLIGHT8 is zeroed,
    // so only m_Type survives.
    StoreType(lightType, true);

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

// Keep the current transform. Only an unregistered light takes the source type.
// Retail: 0x00411120
void CEngineLight::SetLight(D3DLight8 const* source)
{
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was | LIGHT_FLAG_HAS_D3D);
    if ((was & LIGHT_FLAG_REGISTERED) == 0)
    {
        // Not registered yet: the incoming type still gets to set both fields.
        m_Flags = (unsigned char)((was & ~LIGHT_FLAG_DYNAMIC) | LIGHT_FLAG_HAS_D3D);
        StoreType(source->Type, true);
    }

    memcpy(m_D3d.Diffuse, source->Diffuse, sizeof(m_D3d.Diffuse));
    memcpy(m_D3d.Specular, source->Specular, sizeof(m_D3d.Specular));
    memcpy(m_D3d.Ambient, source->Ambient, sizeof(m_D3d.Ambient));
    // Position / Direction are skipped — SetPosition and SetOrientation own them.
    m_D3d.Range = source->Range;
    m_D3d.Falloff = source->Falloff;
    m_D3d.Attenuation[0] = source->Attenuation[0];
    m_D3d.Attenuation[1] = source->Attenuation[1];
    m_D3d.Attenuation[2] = source->Attenuation[2];
    m_D3d.Theta = source->Theta;
    m_D3d.Phi = source->Phi;

    // Some Thorn spotlights have no falloff interval. On modern Direct3D the
    // full-strength beam washes out the hangar and leaves sharp bands on faces.
    // The inner angle of every spotlight is divided by the ratio of the lighting fix of
    // Freelancer: HD Edition, so light fades towards the outer edge.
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
        // Unordered does not warn.
        if (m_D3d.Phi > PI_FLOAT)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "invalid light detected: phi > pi");
            m_D3d.Phi = PI_FLOAT;
        }
        // The warning fires when all three are <= 0 (ordered), not only when all three are
        // exactly zero.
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

    // A directional light has no position; everything else gets it with Z negated.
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
    // Anything but a point light also gets the D3D direction from ComputeDirection, z negated.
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

// Register once. ApplyNearby decides when to link the enabled light into the list.
// Retail: 0x00410dd0
bool CEngineLight::Enable()
{
    // LIGHT_FLAG_ENABLED is set and returned (always true).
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
    // The ctor always gets LIGHT_NONE, never the source type.
    CEngineLight* light = static_cast<CEngineLight*>(::operator new(sizeof(CEngineLight)));
    EngineLightInit(light, LIGHT_NONE);

    // A local copy; a point light has theta and phi forced to pi before SetLight sees them.
    D3DLight8 local = *source;
    if (local.Type == LIGHT_POINT)
    {
        local.Theta = PI_FLOAT;
        local.Phi = PI_FLOAT;
    }

    light->SetLight(&local);
    light->SetPosition(&frame12->Pos);

    // Direction turned by the frame's orientation (the 3x3 after the position), then
    // LookMatrixYup on that vector.
    CI3DMathEngine* const math = LightsCameraMath();
    Vector rotated;
    math->TransformMatrix(rotated, frame12->Orient, *direction);
    Vector dir = rotated;
    const Matrix look = LookMatrixYup(dir);
    light->SetOrientation(&look);

    // The plain CEngineLight::Enable. This is not a CGameLight: it is never on the game light
    // list and has none of its extra fields.
    light->Enable();
    return light;
}

// The two address computations of the Thorn light creation.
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
    // The deleting destructor.
    EngineLightDelete(light);
}

// Retail: 0x00410ba0
void EngineLightDelete(CEngineLight* light)
{
    delete light;
}

// Unlink the light but keep its pipeline registration for the next Enable.
// Retail: 0x00410e20
void CEngineLight::Disable()
{
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was & ~LIGHT_FLAG_ENABLED); // clear "enabled"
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
    // SetPosition's body, then SetOrientation's. Same order, same two pushes.
    SetPosition(pos3);
    SetOrientation(orient);
}

// Retail: 0x004110c0
void CEngineLight::SetType(int lightType, bool dynamic)
{
    // dynamic into LIGHT_FLAG_DYNAMIC, then the type switch.
    m_Flags = (unsigned char)((m_Flags & ~LIGHT_FLAG_DYNAMIC) |
                                              (dynamic ? LIGHT_FLAG_DYNAMIC : 0u));
    StoreType(lightType, true);
}

// Retail: 0x004112f0
void CEngineLight::SetRangeRaw(float range)
{
    m_D3d.Range = range; // No push.
}

// Retail: 0x00411300
void CEngineLight::SetRadius(float radius)
{
    // r*r stays on the x87 stack (double here), one float store at the end.
    m_D3d.Range = radius;
    m_D3d.Attenuation[0] = 1.f;
    m_D3d.Attenuation[1] = 0.f;
    double const radiusSq = (double)radius * (double)radius;
    m_D3d.Attenuation[2] = (float)(RADIUS_QUADRATIC_ATTENUATION / radiusSq);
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
    // No PushLightUpdate call. Theta = Phi * 0.5 is exact either way.
    m_D3d.Falloff = 1.f;
    m_D3d.Phi = degreesFullAngle * DEGREES_TO_RADIANS_FLOAT;
    m_D3d.Theta = m_D3d.Phi * 0.5f;
}

// Retail: 0x00410190
double Vec3Length(Vector const* v)
{
    // The result stays on the x87 stack (returned as double).
    return sqrt(((double)v->x * v->x + (double)v->y * v->y) +
                (double)v->z * v->z);
}

// Retail: 0x00411350
void Vec3Negate(Vector* out, Vector const* in)
{
    // All loads happen before the stores.
    out->x = -in->x;
    out->y = -in->y;
    out->z = -in->z;
}

// Retail: 0x00411d60
void ScaleVec3(float* out, float const* v, float scalar)
{
    // out may alias v.
    out[0] = scalar * v[0];
    out[1] = scalar * v[1];
    out[2] = scalar * v[2];
}

// Retail: 0x00411c50
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo)
{
    // (lo & 0xf) | (hi << 4).
    unsigned int const shifted = (unsigned int)hi << 4;
    *out = ((shifted ^ lo) & 0xf) ^ shifted;
}

// Retail: 0x00411bc0
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3)
{
    // Each channel is truncated and clamped to [0, 0xFF], blue first, then green, then red;
    // out4[i] comes from rgb3[i]. Alpha is 0xFF.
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
int EngineLightParseType(char const* text)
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

// Retail: 0x00411f70
void MatrixSetColumn2(Matrix* matrix9, Vector const* vec3)
{
    matrix9->e[0][2] = vec3->x;
    matrix9->e[1][2] = vec3->y;
    matrix9->e[2][2] = vec3->z;
}

// Retail: 0x00411f00
FLightCurveName* FLightCurveName::Init(char const* source)
{
    this->Len = 0;
    Text[0] = '\0';
    if (source == nullptr)
    {
        this->Len = 0;
        Text[0] = '\0';
        return this;
    }
    unsigned length = (unsigned)strlen(source);
    if (length >= sizeof(Text))
        length = sizeof(Text) - 1;
    memcpy(Text, source, length);
    Text[length] = '\0';
    this->Len = length;
    return this;
}

// Ambient lights use the attenuation graph for their ambient contribution.
// Retail: 0x00411d90
void CEngineLight::SetAttenCurve(char const* graphName)
{
    if (m_Type == LIGHT_AMBIENT)
    {
        // An ambient light takes the graph as its ambient curve instead.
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

// A recognised [LightSource] key counts as handled even if its graph is missing.
// Retail: 0x00411690
bool CEngineLight::ReadValue(char const* name, char const* value)
{
    // Every recognised key returns true; ValueNum fields are read highest index first.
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
        // Through a clamped byte quad and back, so the colour is quantised to 1/255 steps.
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
        // Vec3Length's length, unrounded; no zero test.
        double const length = sqrt((double)dir.x * dir.x +
                                   (double)dir.y * dir.y +
                                   (double)dir.z * dir.z);
        double const invLength = 1.0 / length;
        dir.x = (float)(dir.x * invLength);
        dir.y = (float)(dir.y * invLength);
        dir.z = (float)(dir.z * invLength);
        if (m_Type != LIGHT_POINT)
        {
            m_D3d.Direction.x = dir.x;
            m_D3d.Direction.y = dir.y;
            m_D3d.Direction.z = -dir.z;
        }
        Vector negated;
        Vec3Negate(&negated, &dir);
        MatrixSetColumn2(&m_Orient, &negated);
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
        // "atten_curve = graph[, type]": an optional light type first, then the graph.
        char const* const typeName = StringIndex(value, 1);
        if (typeName != nullptr && typeName[0] != '\0')
            SetType(EngineLightParseType(typeName), false);
        SetAttenCurve(StringIndex(value, 0));
        return true;
    }

    if (_stricmp(name, "color_curve") != 0)
        return false;

    FLightCurveName curveName;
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

    // Kept on the x87 stack (double here); true only when strictly greater (ordered).
    double const dx = (double)point3[0] - m_Position.x;
    double const dy = (double)point3[1] - m_Position.y;
    double const dz = (double)point3[2] - m_Position.z;
    double const reach = (double)m_D3d.Range + extraRadius;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    return reach * reach > distSq;
}

// Apply the repeating colour curve before the distance attenuation.
// Retail: 0x00410850
bool CEngineLight::GetEffectiveColor(float dist, float* outColor3)
{
    outColor3[0] = m_Color.r;
    outColor3[1] = m_Color.g;
    outColor3[2] = m_Color.b;

    bool modified = false;
    if (m_ColorCurve != nullptr)
    {
        // Range {wrap, 0, m_ColorCurvePeriod}.
        GraphRange period;
        period.Clamp = GRAPH_RANGE_WRAP;
        period.Min = 0.0f;
        period.Max = m_ColorCurvePeriod;
        float const now = (float)GetClientElapsedTime();
        unsigned const packed = m_ColorCurve->EvaluateColor(now, &period);
        // Double-precision products, one float store each.
        outColor3[0] = (float)(((packed >> 0x10) & 0xff) * COLOUR_BYTE_TO_UNIT * outColor3[0]);
        outColor3[1] = (float)(((packed >> 8) & 0xff) * COLOUR_BYTE_TO_UNIT * outColor3[1]);
        outColor3[2] = (float)((packed & 0xff) * COLOUR_BYTE_TO_UNIT * outColor3[2]);
        modified = true;
    }

    if (m_ZoneCurve == nullptr)
        return modified;

    GraphRange reach;
    reach.Clamp = GRAPH_RANGE_CLAMP;
    reach.Min = 0.0f;
    reach.Max = m_D3d.Range;
    // The unrounded result multiplies each channel.
    double const scale = m_ZoneCurve->Evaluate(dist, &reach);
    outColor3[0] = (float)(scale * outColor3[0]);
    outColor3[1] = (float)(scale * outColor3[1]);
    outColor3[2] = (float)(scale * outColor3[2]);
    modified = true;

    return modified;
}

// Point lights and curved spot or directional lights aim at the sample point when supplied.
// Retail: 0x00411370
Vector* CEngineLight::ComputeDirection(Vector* outDir3, float const* point, float* outDist)
{
    int const type = m_Type;
    bool const towardPoint =
        (type == LIGHT_POINT) ||
        (((m_Flags & LIGHT_FLAG_HAS_CURVE) != 0) && (type == LIGHT_DIRECTIONAL || type == LIGHT_SPOT));

    if (point != nullptr && (towardPoint || outDist != nullptr))
    {
        // x87 precision: dx and dz stay on the stack, dy is rounded to a float.
        double const dx = (double)point[0] - m_Position.x;
        float const dy = point[1] - m_Position.y;
        double const dz = (double)point[2] - m_Position.z;
        double const len = sqrt((dz * dz + dx * dx) + (double)dy * dy);
        if (outDist != nullptr)
            *outDist = (float)len;
        if (towardPoint)
        {
            // No zero test.
            double const inv = 1.0 / len;
            outDir3->x = (float)(dx * inv);
            outDir3->y = (float)((double)dy * inv);
            outDir3->z = (float)(dz * inv);
            return outDir3;
        }
    }

    // Default: negate Orient column 2.
    outDir3->x = -m_Orient.e[0][2];
    outDir3->y = -m_Orient.e[1][2];
    outDir3->z = -m_Orient.e[2][2];
    return outDir3;
}

// Sample without changing the pipeline. Ambient lights add to the caller's running total.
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

    // The return value is not read.
    GetEffectiveColor(dist, outColor3);

    if (m_Type != LIGHT_AMBIENT)
        return true;

    // The unrounded curve result is kept on the x87 stack.
    double scale = 1.0;
    if (m_AmbientCurve != nullptr)
    {
        GraphRange reach;
        reach.Clamp = GRAPH_RANGE_CLAMP;
        reach.Min = 0.0f;
        reach.Max = m_D3d.Range;
        scale = m_AmbientCurve->Evaluate(dist, &reach);
    }
    // Each product rounded to a float before the add.
    float const addR = static_cast<float>(scale * outColor3[0]);
    float const addG = static_cast<float>(scale * outColor3[1]);
    float const addB = static_cast<float>(scale * outColor3[2]);
    outAmbient3[0] = addR + outAmbient3[0];
    outAmbient3[1] = addG + outAmbient3[1];
    outAmbient3[2] = addB + outAmbient3[2];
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
    // ApplyNearby's list-insert arm: append at tail.
    CEngineLight* const oldTail = s_LightListTail;
    if (oldTail != nullptr)
        oldTail->m_RegListNext = this;
    else
        s_LightListHead = this;
    s_LightListTail = this;
    m_RegListPrev = oldTail;
    m_RegListNext = nullptr;
    ++s_LightListCount;

    DALib::g_Pipeline->SetLightEnable(&m_D3d, 1);
}

// Update the light for one object and keep it linked only while lit.
// Retail: 0x004104e0
bool CEngineLight::ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* outAmbient)
{
    // No argument is tested.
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
                if (m_Type != LIGHT_POINT)
                {
                    m_D3d.Direction.x = dir.x;
                    m_D3d.Direction.y = dir.y;
                    m_D3d.Direction.z = -dir.z;
                }
                Vector neg;
                Vec3Negate(&neg, &dir);
                m_Orient.e[0][2] = neg.x;
                m_Orient.e[1][2] = neg.y;
                m_Orient.e[2][2] = neg.z;
                PushUpdate();
            }

            // GetEffectiveColor always writes the colour; a modified one becomes the diffuse.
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

            // An ambient light adds its colour, scaled by its ambient curve at dist when it has
            // one, to the accumulator.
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
                ColorRGB scaled;
                ScaleVec3(&scaled.r, color, scale);
                outAmbient->r += scaled.r;
                outAmbient->g += scaled.g;
                outAmbient->b += scaled.b;
            }

            // Only an ordered "less" is unlit; unordered is lit.
            double const sum = ((double)color[2] + color[1]) + color[0];
            lit = !(sum < (double)MIN_LIT_COLOR_SUM);
        }

        // s_PipelineLightState as it is (no query here) -- non-zero goes soft.
        if (s_PipelineLightState != 0)
            SoftCameraRewriteLight(camera, &dir);
    }

    // LIGHT_FLAG_LINKED follows lit.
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
    s_LightListCount = 0;
}

// Helpers local to this file.
namespace
{
    // Alpha 0xff in a packed A8R8G8B8 colour.
    const unsigned OPAQUE_ALPHA = 0xff000000u;

    // Clamp an int to [0, 0xff].
    // Retail: 0x004104c0
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }

    // [Lighting] room_ambient_scale of decomp_extended.ini, and the byte scale
    // EngineLightApplyList converts the ambient with: 255 times the factor.
    double s_RoomAmbientScale = 1.0;
    double s_AmbientByteScale = 255.0;

    void UpdateAmbientByteScale()
    {
        s_AmbientByteScale = 255.0 * s_RoomAmbientScale;
    }

    // [Lighting] ambient_tint: EngineLightSetAmbientRGBBytes scales each channel of the
    // ambient it sets by the tint's channel / 255. Bytes R, G, B, A.
    unsigned char s_AmbientTint[4] = {0xff, 0xff, 0xff, 0xff};

    // value * tint / 255, truncated; a tint of 255 keeps the value.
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

// Replace the previous selection and add ambient contributions to the current room light.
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

    // Each float * 255.0 (times [Lighting] room_ambient_scale) in double, truncated and clamped.
    int const r = ClampColorByte((int)((double)ambient.r * s_AmbientByteScale));
    int const g = ClampColorByte((int)((double)ambient.g * s_AmbientByteScale));
    int const b = ClampColorByte((int)((double)ambient.b * s_AmbientByteScale));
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

