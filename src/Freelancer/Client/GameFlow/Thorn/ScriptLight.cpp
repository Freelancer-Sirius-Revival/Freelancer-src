// The objects for LIGHT entities, the registry of script lights and the choice of the nearest
// lights.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#include "ScriptLight.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Script.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <cstdint>
#include <cstring>

namespace
{
    const int GF_LIGHT_REGISTRY_SIZE = 0x40;

    constexpr int NO_LIGHT_REGISTRY_SLOT = -1;

    GFLightWrapper* s_GFLightRegistry[GF_LIGHT_REGISTRY_SIZE] = {};
    bool s_GFLightEnabled[GF_LIGHT_REGISTRY_SIZE] = {};
} // namespace

// Retail: 0x00452f70
int GFLightRegistryCount()
{
    return GF_LIGHT_REGISTRY_SIZE;
}

// Retail: 0x00452f80
GFLightWrapper* GFLightRegistryGet(int index)
{
    if (!s_GFLightEnabled[index])
        return nullptr;
    return s_GFLightRegistry[index];
}

int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on)
{
    for (int index = 0; index < GF_LIGHT_REGISTRY_SIZE; ++index)
    {
        if (s_GFLightRegistry[index] == nullptr)
        {
            s_GFLightRegistry[index] = wrapper;
            s_GFLightEnabled[index] = on;
            return index;
        }
    }
    return NO_LIGHT_REGISTRY_SLOT;
}

void GFLightRegistrySetEnabled(int index, bool on)
{
    s_GFLightEnabled[index] = on;
}

bool GFLightRegistryIsEnabled(int index)
{
    return s_GFLightEnabled[index];
}

void GFLightRegistryRemove(int index)
{
    s_GFLightRegistry[index] = nullptr;
    s_GFLightEnabled[index] = false;
}

// Retail: 0x00556fd0
GFLightWrapper* GFLightWrapperCreate(const Csys* frame, const D3DLight8* source,
                                      const Vector* direction, unsigned char group)
{
    GFLightWrapper* wrapper = new GFLightWrapper;
    wrapper->Light = EngineLightCreate(frame, source, direction);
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
    delete wrapper;
    *field = nullptr;
}

namespace
{
    // A spot light closer than the root of CONE_TEST_MIN_DIST_SQ skips the test of its cone.
    constexpr float DIRECTIONAL_LIGHT_SCORE = 3.0f;
    constexpr float POSITIONAL_LIGHT_BASE_SCORE = 2.0f;
    constexpr float CONE_TEST_MIN_DIST_SQ = 1e-5f;

    constexpr int MAX_APPLIED_LIGHTS = 4;

    // The score of a light at pos. Returns false for a light with range 0. A directional light scores
    // 3, a point light 2 - distance^2 / range^2. A spot light that does not reach pos uses the cosine
    // of the angle in place of the 2.
    // Retail: 0x005586f0
    bool LightScore(const D3DLight8& light, const Vector& lightPos, const Vector& dir,
                    const Vector& pos, float* outScore)
    {
        if (light.Type == LIGHT_DIRECTIONAL)
        {
            *outScore = DIRECTIONAL_LIGHT_SCORE;
            return true;
        }

        const float rangeSq = light.Range * light.Range;
        if (rangeSq == 0.0f)
        {
            *outScore = 0.0f;
            return false;
        }

        const Vector toObject = pos - lightPos;
        const float distSq = Dot(toObject, toObject);

        // Outside the cone.
        float base = POSITIONAL_LIGHT_BASE_SCORE;
        if (light.Type != LIGHT_POINT && distSq >= CONE_TEST_MIN_DIST_SQ)
        {
            const float cosAngle = Dot(dir, toObject) / sqrtf(distSq);
            if (cosAngle <= cosf(light.Phi * 0.5f))
                base = cosAngle;
        }

        *outScore = base - distSq / rangeSq;
        return true;
    }

    // Fills lights with the best lights of group at pos, the best first, and returns their number.
    // A light with the same score goes before the earlier ones.
    // Retail: 0x00557170
    int SelectNearestLights(GFLightWrapper* const* list, int count, const Vector& pos,
                            unsigned char group, CEngineLight* (&lights)[MAX_APPLIED_LIGHTS])
    {
        float scores[MAX_APPLIED_LIGHTS];
        int used = 0;
        for (int index = 0; index < count; ++index)
        {
            const GFLightWrapper* const wrapper = list[index];
            if (wrapper == nullptr || wrapper->Light == nullptr || wrapper->Group != group)
                continue;
            CEngineLight* const light = wrapper->Light;

            Vector dir;
            const Vector* const dirOut = light->ComputeDirection(&dir, nullptr, nullptr);
            float score = 0.0f;
            if (!LightScore(light->GetD3d(), light->GetPosition(), *dirOut, pos, &score))
                continue;

            int slot = 0;
            while (slot < used && score < scores[slot])
                ++slot;
            if (slot == MAX_APPLIED_LIGHTS)
                continue;
            // The light with the lowest score drops out when all slots are used.
            if (used < MAX_APPLIED_LIGHTS)
                ++used;
            for (int move = used - 1; move > slot; --move)
            {
                lights[move] = lights[move - 1];
                scores[move] = scores[move - 1];
            }
            lights[slot] = light;
            scores[slot] = score;
        }
        return used;
    }
} // namespace

// Retail: 0x005572b0
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera)
{
    CEngineLight* lights[MAX_APPLIED_LIGHTS];
    const int selected = SelectNearestLights(
        list, count, *DALib::g_Engine->GetInstancePosition(instance), group, lights);
    EngineLightApplyList(lights, (unsigned)selected, camera, nullptr);
}

namespace
{
    CEngineLight* EngineLightOf(const GFLightWrapper* wrapper)
    {
        return wrapper->Light;
    }

} // namespace

void CThornLight::PushLightOrientation()
{
    Vector look = RotateVector(m_Orient, m_Direction);
    const Matrix lookOrient = LookMatrixYup(look);
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetOrientation(&lookOrient);
}

// Retail: 0x00452fa0
CThornLight::CThornLight(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc)
    : CThornComponent(scriptFrame, owner, desc)
{
    const ThornLightProps* const props = &desc->Light;
    const Csys frame = CsysInit(desc->Pos, desc->Orient);
    m_Wrapper = GFLightWrapperCreate(&frame,
                                   ThornLightPropsD3d(props), ThornLightPropsTarget(props),
                                   desc->LtGrp);
    m_Orient = desc->Orient;
    m_Direction = desc->Light.Direction;
    m_RegistryIndex = GFLightRegistryAdd(m_Wrapper, desc->Light.On != 0);
    if (m_RegistryIndex == NO_LIGHT_REGISTRY_SLOT)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the running scripts have more than %d lights; light %s of script "
                "%s stays dark\n",
                __FILE__, __LINE__, GF_LIGHT_REGISTRY_SIZE, desc->Name, owner->GetScriptFile());
    }
}

// The script frame is not used for lights.
// Retail: 0x004531e0
Genresult DACOM_API CThornLight::SetTransform(const Transform* transform)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetPosition(&transform->translation);
    m_Orient = transform->rotation;
    PushLightOrientation();
    return GR_OK;
}

// Retail: 0x004532d0
Genresult DACOM_API CThornLight::GetTransform(Transform* outTransform)
{
    const CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        outTransform->translation = light->GetPosition();
    }
    outTransform->rotation = m_Orient;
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
Genresult DACOM_API CThornLight::SetOrientation(const Matrix* orient)
{
    m_Orient = *orient;
    PushLightOrientation();
    return GR_OK;
}

// Retail: 0x00453280
Genresult DACOM_API CThornLight::GetPosition(Vector* outPosition)
{
    const CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        *outPosition = light->GetPosition();
    }
    return GR_OK;
}

// Retail: 0x004532b0
Genresult DACOM_API CThornLight::GetOrientation(Matrix* outOrient)
{
    *outOrient = m_Orient;
    return GR_OK;
}

// Retail: 0x00453310
Genresult DACOM_API CThornLight::SetOn(int on)
{
    if (m_RegistryIndex != NO_LIGHT_REGISTRY_SLOT)
        GFLightRegistrySetEnabled(m_RegistryIndex, on != 0);
    return GR_OK;
}

// Retail: 0x004533d0
Genresult DACOM_API CThornLight::SetLight(const D3DLight8* d3dLight)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetLight(d3dLight);
    return GR_OK;
}

// Retail: 0x00453330
Genresult DACOM_API CThornLight::SetDirection(const Vector* dir)
{
    m_Direction = *dir;
    PushLightOrientation();
    return GR_OK;
}

// Retail: 0x004533f0
Genresult DACOM_API CThornLight::GetOn(int* outOn)
{
    *outOn = 0;
    if (m_RegistryIndex != NO_LIGHT_REGISTRY_SLOT)
        *outOn = GFLightRegistryIsEnabled(m_RegistryIndex) ? 1 : 0;
    return GR_OK;
}

// Retail: 0x00453450
Genresult DACOM_API CThornLight::GetLight(D3DLight8* outD3dLight)
{
    const CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        *outD3dLight = light->GetD3d();
    return GR_OK;
}

// Retail: 0x00453420
Genresult DACOM_API CThornLight::GetDirection(Vector* outDir)
{
    *outDir = m_Direction;
    return GR_OK;
}

// Retail: 0x00453100
void CThornLight::Stop()
{
    if (m_RegistryIndex != NO_LIGHT_REGISTRY_SLOT)
        GFLightRegistryRemove(m_RegistryIndex);
    m_RegistryIndex = NO_LIGHT_REGISTRY_SLOT;
    GFLightWrapperDestroy(&m_Wrapper);
}

// Retail: 0x00450870
InstanceIndex CThornLight::GetEngineInstance() const
{
    return INVALID_INSTANCE_INDEX;
}

// Retail: 0x00453480
CThornLightReference::CThornLightReference(const Csys& scriptFrame, GFScript* owner,
                                           const ThornEntitySnap* desc)
    : CThornReference(scriptFrame, owner, desc)
{
    SetTarget(g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_LIGHT, desc->Name));
    if (GetTarget() == nullptr)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid light reference to name %s",
              __FILE__, __LINE__, desc->Name);
}

// Retail: 0x004535a0
Genresult DACOM_API CThornLightReference::SetOn(int on)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ID3DLightControl*>(GetTarget())->SetOn(on);
}

// Retail: 0x004535e0
Genresult DACOM_API CThornLightReference::SetLight(const D3DLight8* d3dLight)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->SetLight(d3dLight);
}

// Retail: 0x004535c0
Genresult DACOM_API CThornLightReference::SetDirection(const Vector* dir)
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
Genresult DACOM_API CThornLightReference::GetLight(D3DLight8* outD3dLight)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetLight(outD3dLight);
}

// Retail: 0x00453620
Genresult DACOM_API CThornLightReference::GetDirection(Vector* outDir)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetDirection(outDir);
}
