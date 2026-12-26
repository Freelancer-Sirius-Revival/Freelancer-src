// CGameLight, a light in space: a CEngineLight with a reference count that can follow an engine
// instance and play an animation of fx\lightanim.ini.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#pragma once

#include "EngineLight.h"

#include "EngBase/IEngineInstance.h"

#include <list>
#include <stddef.h>
#include <vector>

struct CGameLight;

// The lights that are on.
const std::list<CGameLight*>& GetGameLights();

// The animations of fx\lightanim.ini ([LightAnim]).
namespace Light
{
    // "frame = time, r, g, b, intensity"
    struct AnimFrame
    {
        float Time;              // seconds
        unsigned char Color[3];
        float Intensity;         // factor on the light's range; always positive
    };

    // One [LightAnim]. After the last frame a light drops the animation.
    struct CAnimationArch  // retail: AnimationArch
    {
        char Name[0x20] = {};
        std::vector<AnimFrame> Frames; // not empty
    };
}

// Adds the animations of the file.
void LightAnimationLoad(const char* path);
void LightAnimationFreeAll();

struct CGameLight;

struct GameLightAnimSlot
{
    static const int ANIM_PAST_END = -1;

    std::vector<Light::AnimFrame> Keys; // the light's own copy of the frames; empty without an animation
    int CurrentIndex = ANIM_PAST_END;   // ANIM_PAST_END after the last frame
    float Elapsed = 0.0f;
    float RangeScale = 0.0f;            // the light's range at the start of the animation

    // Start an animation. The times and the intensities of the light's copy are scaled by the
    // factors. startTime is in seconds.
    void BindAnimKeys(const Light::CAnimationArch& anim, float rangeScale, float intensityScale,
                      float timeScale, float startTime);

    // Can delete light.
    void TickAnim(float dt, CGameLight* light);
};

class INIReader;

struct CGameLight : CEngineLight
{
    CGameLight();
    bool Enable() override;
    void Disable() override;
    virtual void Tick(float dt);
    // Null without memory.
    static void* operator new(size_t size) noexcept;
    static void operator delete(void* memory);

    static CGameLight* CreatePoint(const Vector* pos3, const unsigned char rgb[3], float range);

    // End all animations. Lights that only their animation or the list kept are deleted; the others
    // stay on.
    static void LeaveSystem();

    // Switch all lights off. Those without another owner are deleted.
    static void ReleaseAll();

    // Call this before an object's engine instances are released: lights that follow one of them
    // stop following it, and are switched off.
    static void DetachInstance(long instance);

    bool HasAnim() const { return !m_Anim.Keys.empty(); }
    InstanceIndex GetEngineIndex() const { return m_EngineIndex; }
    void SetLocalXform(const Transform& value) { m_LocalXform = value; }

private:
    std::list<CGameLight*>::iterator m_ListPlace; // in the list of the lights that are on
    int m_RefCount;
    GameLightAnimSlot m_Anim;
    InstanceIndex m_EngineIndex;  // the instance that the light follows, or INVALID_INSTANCE_INDEX
    Transform m_LocalXform;
    // In units per second; used while the light follows no instance.
    Vector m_Velocity;

public:
    // Start an animation, which holds a reference on the light.
    bool AttachAnim(const Light::CAnimationArch* anim, float intensityScale, float timeScale,
                    float startTime);

    void AddRef();

    // Deletes the light at 0. Returns the remaining count.
    int Release();

    // Read the present [LightSource] section and switch the light on.
    void Load(INIReader* reader);

    // End the animation, switch the light off and release a reference. Can delete the light.
    void AnimDetach();

    // The velocity in units per second.
    void SetVelocity(const Vector& velocity);

    // Let the light follow an instance, at this place relative to it.
    void AttachLocalXform(InstanceIndex engineIndex, const Transform* localXform);
};

// Null when there is no such animation.
const Light::CAnimationArch* GameLightFindAnimByName(const char* name);

// Move and animate all lights that are on.
void GameLightTickAll(float dt);

// Gives the unused memory of the lights back.
void GameLightHeapShrink();
