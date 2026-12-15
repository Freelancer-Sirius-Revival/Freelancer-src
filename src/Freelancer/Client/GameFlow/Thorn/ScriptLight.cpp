// CThornLight and CThornLightReference: the objects LIGHT entities are bound to. The classes
// are declared in ScriptLight.h.
//
// The script light registry, the engine light wrapper and the nearest-light selection are defined
// here too.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#include "ScriptLight.h"
#include "ThornScene.h"
#include "Render/IRenderPipeline.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Script.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <cstdint>
#include <cstring>

// Helpers local to this file.
namespace
{
    const int GF_LIGHT_REGISTRY_SIZE = 0x40;
    GFLightWrapper* s_GFLightRegistry[GF_LIGHT_REGISTRY_SIZE] = {};
    unsigned char s_GFLightEnabled[GF_LIGHT_REGISTRY_SIZE] = {};
} // namespace

// Retail: 0x00452f70
int GFLightRegistryCount()
{
    return GF_LIGHT_REGISTRY_SIZE;
}

// Retail: 0x00452f80
GFLightWrapper* GFLightRegistryGet(int index)
{
    // Only an enable byte of exactly 1 returns the slot.
    if (s_GFLightEnabled[index] != 1)
        return nullptr;
    return s_GFLightRegistry[index];
}

int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on)
{
    // Part of the CThornLight constructor in the original: the first null slot.
    for (int index = 0; index < GF_LIGHT_REGISTRY_SIZE; ++index)
    {
        if (s_GFLightRegistry[index] == nullptr)
        {
            s_GFLightRegistry[index] = wrapper;
            s_GFLightEnabled[index] = on ? 1 : 0;
            return index;
        }
    }
    return -1;
}

void GFLightRegistrySetEnabled(int index, bool on)
{
    // The caller (CThornLight::SetOn) tests the index for -1 first.
    s_GFLightEnabled[index] = on ? 1 : 0;
}

bool GFLightRegistryIsEnabled(int index)
{
    // The byte only ever holds 0 or 1.
    return s_GFLightEnabled[index] != 0;
}

void GFLightRegistryRemove(int index)
{
    // No range check, as in the original.
    s_GFLightRegistry[index] = nullptr;
    s_GFLightEnabled[index] = 0;
}

// Retail: 0x00556fd0
GFLightWrapper* GFLightWrapperCreate(Csys const* frame12, D3DLight8 const* source,
                                      Vector const* direction, unsigned char group)
{
    // Both fields zeroed first.
    GFLightWrapper* wrapper = new GFLightWrapper;
    wrapper->Light = nullptr;
    wrapper->Group = 0;
    // The light, its source, position and look-at orientation, then the enable -- all of it is
    // EngineLightCreate.
    wrapper->Light = EngineLightCreate(frame12, source, direction);
    wrapper->Group = group;
    return wrapper;
}

// Retail: 0x00557130
void GFLightWrapperDestroy(GFLightWrapper** field)
{
    GFLightWrapper* wrapper = *field;
    if (wrapper == nullptr)
        return;
    if (wrapper->Light != nullptr)
        EngineLightDestroy(wrapper->Light);
    wrapper->Light = nullptr;
    wrapper->Group = 0;
    delete wrapper;
    *field = nullptr;
}

// Rank directional lights first. Other lights lose score with squared distance relative to range.
// Retail: 0x005586f0
bool GFLightScore(D3DLight8 const* light, Vector const* lightPos3, Vector const* dir3,
                  float const* pos3, float /*Radius*/, float* outScore)
{
    // The fifth argument is never read. The math follows the original's x87 order at 53-bit
    // precision: every float variable below is a float rounding, every other intermediate
    // stays a double.
    if (light->Type == LIGHT_DIRECTIONAL)
    {
        // Directional: always taken.
        *outScore = 3.0f;
        return true;
    }

    // Only an exact zero (not a NaN) is "not taken".
    double const rangeSq = (double)light->Range * (double)light->Range;
    if (rangeSq == 0.0)
    {
        *outScore = 0.0f;
        return false;
    }

    // dx / dy are rounded to float, dz is kept in double and multiplied by its float rounding;
    // sum order (dz*dz + dx*dx) + dy*dy.
    float const dx = static_cast<float>((double)pos3[0] - lightPos3->x);
    float const dy = static_cast<float>((double)pos3[1] - lightPos3->y);
    double const dzWide = (double)pos3[2] - lightPos3->z;
    float const dz = (float)dzWide;
    double const distSq = (dzWide * dz + (double)dx * dx) + (double)dy * dy;

    // A point light keeps the base 2.
    double base = 2.0;
    if (light->Type != LIGHT_POINT)
    {
        // The cone test runs unless distSq < 1e-5.
        if (!(distSq < 1e-5))
        {
            double const dot = ((double)dir3->z * dz + (double)dir3->y * dy) + (double)dx * dir3->x;
            double const cosAngle = dot / sqrt(distSq);
            float const cosAngleStored = (float)cosAngle;
            // 2.0 is kept only when the angle is strictly inside the half cone.
            double const cosHalfPhi = cos((double)light->Phi * 0.5);
            if (!(cosAngle > cosHalfPhi))
                base = cosAngleStored;
        }
    }

    *outScore = static_cast<float>(base - distSq / rangeSq);
    return true;
}

// Insert ties ahead of earlier lights. The limit applies only after sorting every candidate.
// Retail: 0x00557170
void GFLightsSelectNearest(GFLightWrapper* const* list, int count, float const* pos3,
                           float radius, unsigned char group, int maxCount,
                           CEngineLight** outLights, float* outScores, int* inOutCount)
{
    for (int index = 0; index < *inOutCount; ++index)
    {
        outLights[index] = nullptr;
        outScores[index] = 0.0f;
    }
    *inOutCount = 0;

    for (int index = 0; index < count; ++index)
    {
        GFLightWrapper* wrapper = list[index];
        if (wrapper == nullptr)
            continue;
        CEngineLight* light = wrapper->Light;
        if (light == nullptr)
            continue;
        if (wrapper->Group != group)
            continue;

        Vector dir;
        Vector* dirOut = light->ComputeDirection(&dir, nullptr, nullptr);
        float score = 0.0f;
        if (!GFLightScore(&light->GetD3d(), &light->GetPosition(), dirOut, pos3, radius, &score))
            continue;

        // The arrays run from the highest score down.
        int const used = *inOutCount;
        int slot = 0;
        while (slot < used && score < outScores[slot])
            ++slot;
        for (int move = used; move > slot; --move)
        {
            outLights[move] = outLights[move - 1];
            outScores[move] = outScores[move - 1];
        }
        outLights[slot] = light;
        outScores[slot] = score;
        ++*inOutCount;
    }

    // The count is cut to maxCount only at the end.
    if (*inOutCount > maxCount)
        *inOutCount = maxCount;
}

namespace
{
    // On battleship decks some faces point away from both spotlights. With no
    // ambient light those vertices form a black band across a character's face.
    void ApplyCharacterFill(CEngineLight* const* lights, float const* scores, int count,
                            Vector const& position, float strength)
    {
        int ambient = 0;
        DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &ambient);
        if ((ambient & 0x00ffffff) != 0)
            return;

        float fill[3] = {};
        auto coversCharacter = [&](int index)
        {
            // A spotlight scores above one only inside its cone and range.
            return lights[index]->GetType() == LIGHT_SPOT && scores[index] > 1.0f &&
                   (lights[index]->GetFlags() & LIGHT_FLAG_ENABLED) != 0;
        };
        for (int i = 0; i < count; ++i)
        {
            CEngineLight const* const light = lights[i];
            if (!coversCharacter(i))
                continue;
            Vector a = light->GetPosition();
            a -= position;
            float const lengthSq = a.x * a.x + a.y * a.y + a.z * a.z;
            for (int j = 0; j < i; ++j)
            {
                CEngineLight const* const other = lights[j];
                if (!coversCharacter(j))
                    continue;

                Vector b = other->GetPosition();
                b -= position;
                float const dot = a.x * b.x + a.y * b.y + a.z * b.z;
                float const lengths = sqrtf(lengthSq * (b.x * b.x + b.y * b.y + b.z * b.z));
                if (lengths == 0.0f || dot >= -0.5f * lengths)
                    continue;

                // Fade in between 120 and 150 degrees. Take the strongest pair
                // per channel so a change in selection order doesn't change the fill.
                float const blend = fminf(1.0f, (-dot / lengths - 0.5f) / 0.3660254f);
                for (int channel = 0; channel < 3; ++channel)
                {
                    float const weaker = fminf(light->GetD3d().Diffuse[channel],
                                               other->GetD3d().Diffuse[channel]);
                    fill[channel] = fmaxf(fill[channel], fminf(1.0f, weaker * strength * blend));
                }
            }
        }
        if (fill[0] > 0.0f || fill[1] > 0.0f || fill[2] > 0.0f)
            GFSetSceneAmbient(fill[0], fill[1], fill[2]);
    }
} // namespace

// The initial count tells the selector how many scratch entries to clear.
// Retail: 0x005572b0
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera, float characterFill)
{
    const Vector* pos = DALib::g_Engine->GetInstancePosition(instance);
    int const CANDIDATE_SLOTS = 64;
    int const MAX_APPLIED_LIGHTS = 4;
    CEngineLight* lights[CANDIDATE_SLOTS];
    float scores[CANDIDATE_SLOTS];
    int selected = CANDIDATE_SLOTS;
    float const posCopy[3] = {pos->x, pos->y, pos->z};
    GFLightsSelectNearest(list, count, posCopy, 10000.0f, group, MAX_APPLIED_LIGHTS,
                          lights, scores, &selected);
    if (characterFill > 0.0f && selected >= 2)
        ApplyCharacterFill(lights, scores, selected, *pos, characterFill);
    EngineLightApplyList(lights, (unsigned)selected, camera, nullptr);
}

// Helpers local to this file.
namespace
{
    char const* const SCRIPT_LIGHT_FILE = "E:\\FL\\Scratch\\Source\\Client\\GF\\ScriptLight.cpp";

    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* s_ThornLightMath = nullptr;

    CI3DMathEngine* ThornLightMath()
    {
        return MathEngineCached(s_ThornLightMath);
    }

    CEngineLight* EngineLightOf(GFLightWrapper* wrapper)
    {
        return wrapper->Light;
    }

} // namespace

// The tail of SetOrientation, SetTransform and SetDirection: the direction carried into the
// current orientation (TransformMatrix(out, m_Orient, m_Direction)), LookMatrixYup of it, and
// CEngineLight::SetOrientation when the wrapper holds a light. The wrapper itself is
// dereferenced without a test.
void CThornLight::PushLightOrientation()
{
    Vector rotated;
    ThornLightMath()->TransformMatrix(rotated, m_Orient,
                                      m_Direction);
    Vector look = rotated;
    Matrix const lookOrient = LookMatrixYup(look);
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetOrientation(&lookOrient);
}

// ---------------------------------------------------------------------------------------
// CThornLight
// ---------------------------------------------------------------------------------------

// GFLightWrapperCreate gets the snap's frame, the light's D3DLIGHT8, its direction and the
// light group; the registry slot takes the enable byte Light.On != 0.
// Retail: 0x00452fa0
CThornLight::CThornLight(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Wrapper(nullptr),
      m_RegistryIndex(-1)
{
    ThornLightProps const* const props = &desc->Light;
    Csys const frame = CsysInit(desc->Pos, desc->Orient);
    m_Wrapper = GFLightWrapperCreate(&frame,
                                   ThornLightPropsD3d(props), ThornLightPropsTarget(props),
                                   desc->LtGrp);
    m_Orient = desc->Orient;
    m_Direction = desc->Light.Direction;
    m_RegistryIndex = GFLightRegistryAdd(m_Wrapper, desc->Light.On != 0);
}

// No script-frame transform.
// Retail: 0x004531e0
Genresult DACOM_API CThornLight::SetTransform(const Transform* transform12)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetPosition(&transform12->translation);
    m_Orient = transform12->rotation;
    PushLightOrientation();
    return GR_OK;
}

// Without a light the position part of Out is not written.
// Retail: 0x004532d0
Genresult DACOM_API CThornLight::GetTransform(Transform* outTransform12)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        outTransform12->translation = light->GetPosition();
    }
    outTransform12->rotation = m_Orient;
    return GR_OK;
}

// Retail: 0x00453130
Genresult DACOM_API CThornLight::SetPosition(const Vector* position)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetPosition(position);
    return GR_OK;
}

// Retail: 0x00453150
Genresult DACOM_API CThornLight::SetOrientation(const Matrix* orient9)
{
    m_Orient = *orient9;
    PushLightOrientation();
    return GR_OK;
}

// Without a light nothing is written.
// Retail: 0x00453280
Genresult DACOM_API CThornLight::GetPosition(Vector* outPosition)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        *outPosition = light->GetPosition();
    }
    return GR_OK;
}

// Retail: 0x004532b0
Genresult DACOM_API CThornLight::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Orient;
    return GR_OK;
}

// Retail: 0x00453310
Genresult DACOM_API CThornLight::SetOn(int on)
{
    if (m_RegistryIndex != -1)
        GFLightRegistrySetEnabled(m_RegistryIndex, on != 0);
    return GR_OK;
}

// Retail: 0x004533d0
Genresult DACOM_API CThornLight::SetLight(void const* d3DLight8)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetLight(static_cast<D3DLight8 const*>(d3DLight8));
    return GR_OK;
}

// Retail: 0x00453330
Genresult DACOM_API CThornLight::SetDirection(Vector* dir)
{
    m_Direction = *dir;
    PushLightOrientation();
    return GR_OK;
}

// Retail: 0x004533f0
Genresult DACOM_API CThornLight::GetOn(int* outOn)
{
    *outOn = 0;
    if (m_RegistryIndex != -1)
        *outOn = GFLightRegistryIsEnabled(m_RegistryIndex) ? 1 : 0;
    return GR_OK;
}

// A copy of the light's D3DLIGHT8.
// Retail: 0x00453450
Genresult DACOM_API CThornLight::GetLight(void* outD3DLight8)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        *static_cast<D3DLight8*>(outD3DLight8) = light->GetD3d();
    return GR_OK;
}

// Retail: 0x00453420
Genresult DACOM_API CThornLight::GetDirection(Vector* outDir)
{
    *outDir = m_Direction;
    return GR_OK;
}

// No -1 test on the registry index.
// Retail: 0x00453100
void CThornLight::Stop()
{
    GFLightRegistryRemove(m_RegistryIndex);
    m_RegistryIndex = -1;
    GFLightWrapperDestroy(&m_Wrapper);
}

// Retail: 0x00450870
InstanceIndex CThornLight::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// CThornLightReference
// ---------------------------------------------------------------------------------------

// The lookup uses the snap's name, not the malloc'd copy.
// Retail: 0x00453480
CThornLightReference::CThornLightReference(Csys const& scriptFrame, GFScript* inOwner,
                                           ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
    SetTarget(g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_LIGHT, desc->Name));
    if (GetTarget() == nullptr)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid light reference to name %s",
              SCRIPT_LIGHT_FILE, 0x177, desc->Name);
}

// Each forwards to the target's function of the same name; THORN_REFERENCE_MISSING without
// one.
// Retail: 0x004535a0
Genresult DACOM_API CThornLightReference::SetOn(int on)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ID3DLightControl*>(GetTarget())->SetOn(on);
}

// Retail: 0x004535e0
Genresult DACOM_API CThornLightReference::SetLight(void const* d3DLight8)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->SetLight(d3DLight8);
}

// Retail: 0x004535c0
Genresult DACOM_API CThornLightReference::SetDirection(Vector* dir)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->SetDirection(dir);
}

// Retail: 0x00453600
Genresult DACOM_API CThornLightReference::GetOn(int* outOn)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetOn(outOn);
}

// Retail: 0x00453640
Genresult DACOM_API CThornLightReference::GetLight(void* outD3DLight8)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetLight(outD3DLight8);
}

// Retail: 0x00453620
Genresult DACOM_API CThornLightReference::GetDirection(Vector* outDir)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetDirection(outDir);
}
