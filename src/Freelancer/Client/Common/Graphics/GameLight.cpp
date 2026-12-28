// CGameLight and the animations of fx\lightanim.ini.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#include "GameLight.h"

#include "Common/Csys.h"
#include "Common/Heap.h"
#include "Common/Hierarchy.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "X86Math/X86Math.h"

#include <stdlib.h>
#include <string.h>
#include <list>
#include <vector>

namespace
{
    // The lights that are on. The list holds a reference to each.
    std::list<CGameLight*> s_GameLights;

    // Calls visit for each light that is on. visit can delete the light or switch it off.
    template <class Visitor>
    void ForEachGameLight(Visitor visit)
    {
        std::list<CGameLight*>::iterator it = s_GameLights.begin();
        while (it != s_GameLights.end())
            visit(*it++);
    }
} // namespace

std::list<CGameLight*> const& GetGameLights()
{
    return s_GameLights;
}

// Retail: 0x00537690
bool CGameLight::Enable()
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) != 0)
        return true;
    if (!CEngineLight::Enable())
        return false;
    m_ListPlace = s_GameLights.insert(s_GameLights.end(), this);
    ++m_RefCount;
    return true;
}

// Can delete the light.
// Retail: 0x005376f0
void CGameLight::Disable()
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        return;
    CEngineLight::Disable();
    s_GameLights.erase(m_ListPlace);
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        delete this;
}

// Retail: 0x005377a0
void CGameLight::SetVelocity(Vector const& velocity)
{
    m_Velocity = velocity;
}

// Retail: 0x005377c0
void CGameLight::AttachLocalXform(InstanceIndex engineIndex, Transform const* localXform)
{
    m_EngineIndex = engineIndex;
    m_LocalXform = *localXform;

    Transform const* const instance =
        DALib::g_Engine->GetInstanceTransform(engineIndex);
    Transform world = MultiplyTransforms(*instance, m_LocalXform);
    SetTransform(&world.rotation, &world.translation);

    m_Velocity = {0.0f, 0.0f, 0.0f};
}

namespace
{
    std::list<Light::CAnimationArch> s_LightAnimations;

    const int HEAP_NO_FREE_LIMIT = -1;

    // For a frame whose intensity is zero or negative.
    const float MIN_ANIM_INTENSITY = 0.01f;

    // The memory of all game lights.
    Heap s_GameLightHeap(sizeof(CGameLight), HEAP_NO_FREE_LIMIT);

} // namespace

// Retail: 0x005374e0
CGameLight::CGameLight() : CEngineLight(LIGHT_NONE)
{
    m_RefCount = 1;
    m_EngineIndex = INVALID_INSTANCE_INDEX;
    TransformSetIdentity(m_LocalXform);
    m_Velocity = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x00537af0
CGameLight* CGameLight::CreatePoint(Vector const* pos3, unsigned char const rgb[3], float range)
{
    CGameLight* const light = new CGameLight;
    if (light == nullptr)
        return nullptr;
    light->SetType(LIGHT_POINT, true);
    light->SetPosition(pos3);
    light->SetColorBytes(rgb);
    light->SetRadius(range);
    light->Enable();
    return light;
}

// Retail: 0x00538b20
void LightAnimationLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.WarnUnknownNames();

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("LightAnim"))
            continue;

        Light::CAnimationArch anim;
        while (reader.ReadValue())
        {
            if (reader.IsValue("name"))
            {
                char const* const value = reader.GetValueString();
                CopyBoundedString(anim.Name, sizeof(anim.Name), value != nullptr ? value : "");
            }
            else if (reader.IsValue("frame"))
            {
                Light::AnimFrame frame;
                frame.Time = reader.GetValueFloat(0);
                for (unsigned channel = 0; channel < 3; ++channel)
                    frame.Color[channel] = (unsigned char)(int)reader.GetValueFloat(1 + channel);
                frame.Intensity = reader.GetValueFloat(4);
                if (frame.Intensity <= 0.0f)
                    frame.Intensity = MIN_ANIM_INTENSITY;
                anim.Frames.push_back(frame);
            }
        }

        // The light changes from one frame to the next. A single frame at time 0 ends the animation
        // at once.
        if (anim.Frames.empty() || (anim.Frames.size() == 1 && anim.Frames[0].Time > 0.0f))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [LightAnim] %s has fewer than two lines \"frame\"; "
                    "the animation is left out\n",
                    __FILE__, __LINE__, path, anim.Name);
            continue;
        }

        s_LightAnimations.push_back(anim);
    }
}

// Retail: 0x00538ab0
void LightAnimationFreeAll()
{
    s_LightAnimations.clear();
}

// Retail: 0x00538e80
Light::CAnimationArch const* GameLightFindAnimByName(char const* name)
{
    for (Light::CAnimationArch const& anim : s_LightAnimations)
    {
        if (_stricmp(anim.Name, name) == 0)
            return &anim;
    }
    return nullptr;
}

// Retail: 0x005388e0
void GameLightAnimSlot::BindAnimKeys(Light::CAnimationArch const& anim, float newRangeScale,
                                      float intensityScale, float timeScale, float startTime)
{
    Keys = anim.Frames;
    for (Light::AnimFrame& key : Keys)
    {
        key.Time *= timeScale;
        key.Intensity *= intensityScale;
    }

    Elapsed = startTime;
    RangeScale = newRangeScale;
    CurrentIndex = 0;

    if (Keys.back().Time <= startTime)
    {
        CurrentIndex = ANIM_PAST_END;
        return;
    }
    for (int index = 0; index < (int)Keys.size(); ++index)
    {
        if (Keys[index].Time < startTime)
            CurrentIndex = index;
    }
}

// False without an animation, for example when fx\lightanim.ini does not have the name.
// Retail: 0x00537960
bool CGameLight::AttachAnim(Light::CAnimationArch const* anim, float intensityScale, float timeScale,
                            float startTime)
{
    if (anim == nullptr)
        return false;
    m_Anim.BindAnimKeys(*anim, GetD3d().Range, intensityScale, timeScale, startTime);
    ++m_RefCount;
    return true;
}

// Can delete light.
// Retail: 0x005386d0
void GameLightAnimSlot::TickAnim(float dt, CGameLight* light)
{
    if (Keys.empty() || CurrentIndex == ANIM_PAST_END)
        return;

    Elapsed += dt;
    if (Elapsed >= Keys.back().Time)
    {
        CurrentIndex = ANIM_PAST_END;
        light->AnimDetach();
        return;
    }

    for (int index = CurrentIndex; index < (int)Keys.size(); ++index)
    {
        if (Elapsed > Keys[index].Time)
            CurrentIndex = index;
    }

    Light::AnimFrame const& from = Keys[CurrentIndex];
    Light::AnimFrame const& to = Keys[CurrentIndex + 1];
    float const blend = (Elapsed - from.Time) / (to.Time - from.Time);

    unsigned char rgb[3];
    for (int channel = 0; channel < 3; ++channel)
    {
        int const delta = to.Color[channel] - from.Color[channel];
        rgb[channel] = (unsigned char)(int)(from.Color[channel] + delta * blend);
    }
    light->SetColorBytes(rgb);

    float const intensity = from.Intensity + (to.Intensity - from.Intensity) * blend;
    light->SetRadius(intensity * RangeScale);
}

// The animation comes last, because it can delete the light.
// Retail: 0x00537860
void CGameLight::Tick(float dt)
{
    if ((GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        return;
    if (m_EngineIndex == INVALID_INSTANCE_INDEX)
    {
        Vector const pos = GetPosition() + m_Velocity * dt;
        SetPosition(&pos);
    }
    else
    {
        Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        Transform world = MultiplyTransforms(*instance, m_LocalXform);
        SetTransform(&world.rotation, &world.translation);
    }
    m_Anim.TickAnim(dt, this);
}

// Retail: 0x00538390
void GameLightTickAll(float dt)
{
    ForEachGameLight([dt](CGameLight* light) { light->Tick(dt); });
}

// Retail: 0x005383c0
void CGameLight::LeaveSystem()
{
    std::vector<CGameLight*> kept;
    ForEachGameLight([&kept](CGameLight* light)
    {
        // The reference keeps the light alive while it is switched off.
        light->AddRef();
        light->AnimDetach();
        light->Disable();
        if (light->Release() > 0)
            kept.push_back(light);
    });
    for (CGameLight* const light : kept)
        light->Enable();
}

// Retail: 0x00538520
void CGameLight::ReleaseAll()
{
    ForEachGameLight([](CGameLight* light) { light->Disable(); });
}

void CGameLight::DetachInstance(long instance)
{
    ForEachGameLight([instance](CGameLight* light)
    {
        InstanceIndex const attached = light->m_EngineIndex;
        if (attached == INVALID_INSTANCE_INDEX || (attached != instance && !IsDescendant(instance, attached)))
            return;
        light->m_EngineIndex = INVALID_INSTANCE_INDEX;
        // AnimDetach also switches the light off.
        if (light->HasAnim())
            light->AnimDetach();
        else
            light->Disable();
    });
}

// Retail: 0x00537ab0
void GameLightHeapShrink()
{
    s_GameLightHeap.Shrink();
}

// Retail: 0x00537ac0
void CGameLight::AddRef()
{
    ++m_RefCount;
}

// Retail: 0x00537ad0
int CGameLight::Release()
{
    int const next = m_RefCount - 1;
    m_RefCount = next;
    if (next <= 0)
    {
        delete this;
    }
    return next;
}

// Retail: 0x005379b0
void CGameLight::AnimDetach()
{
    if (m_Anim.Keys.empty())
        return;

    m_Anim.Keys.clear();
    Disable();
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        delete this;
}

// Retail: 0x00537a40
void CGameLight::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        char const* const value = reader->GetValueString();
        char const* const name = reader->GetNamePtr();
        this->ReadValue(name, value);
    }
    Enable();
}

// A derived class can be larger than the blocks of the heap.
// Retail: 0x00537a90
void* CGameLight::operator new(size_t size) noexcept
{
    if (size != sizeof(CGameLight))
        return malloc(size);
    return s_GameLightHeap.Malloc();
}

// Retail: 0x005375a0
void CGameLight::operator delete(void* memory)
{
    s_GameLightHeap.Free(memory);
}
