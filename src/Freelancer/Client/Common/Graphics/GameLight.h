// CGameLight, a light in space: a CEngineLight with a reference count that can follow an engine
// instance and play an animation of fx\lightanim.ini.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#pragma once

#include "EngineLight.h"
#include "Common/MetaList.h"

#include <stddef.h>

// The list of the lights that are on. All of them are CGameLight objects.
CEngineLight* EngineLightGameListHead();
CEngineLight* EngineLightGameListNext(CEngineLight* light);

// The animations of fx\lightanim.ini ([LightAnim]).
namespace Light
{
    // "frame = time, r, g, b, intensity"
    struct AnimFrame
    {
        float Time;              // seconds
        unsigned char Color[3];
        float Intensity;         // factor on the light's range; always positive
        int EndMarker;           // END_MARKER_ONE_SHOT on the last frame

        // After the last frame the light drops the animation.
        static const int END_MARKER_NONE = 0;
        static const int END_MARKER_ONE_SHOT = -1;
    };

    // One [LightAnim].
    struct CAnimationArch : public COwnerList<AnimFrame>  // retail: AnimationArch
    {
        CAnimationArch();
        virtual ~CAnimationArch();

        char Name[0x20];
        // Copies of the frames that lights have given back, for reuse. Allocated with malloc.
        CMetaList<void> KeyBuffers;
    };
}

// The elements have a virtual destructor.
template <>
inline void OwnerListDeleteData<Light::CAnimationArch>(Light::CAnimationArch* data)
{
    delete data;
}

// Adds the animations of the file.
void LightAnimationLoad(char const* path);
void LightAnimationFreeAll();

struct CGameLight;

struct GameLightAnimSlot
{
    Light::AnimFrame* Keys;      // the light's own copy of the frames
    int KeyCount;
    Light::CAnimationArch* Def;
    int CurrentIndex;            // ANIM_PAST_END after the last frame
    float Elapsed;
    float RangeScale;            // the light's range at the start of the animation

    static const int ANIM_PAST_END = -1;

    // Start an animation. The times and the intensities of the light's copy are scaled by the
    // factors. startTime is in seconds.
    void BindAnimKeys(Light::CAnimationArch* anim, float rangeScale, float intensityScale,
                      float timeScale, float startTime);

    // Can delete light.
    void TickAnim(float dt, CGameLight* light);
};

class INIReader;

struct CGameLight : CEngineLight
{
    CGameLight();
    ~CGameLight() override;
    bool Enable() override;
    void Disable() override;
    virtual void Tick(float dt);
    static void operator delete(void* memory);

    static CGameLight* CreatePoint(Vector const* pos3, unsigned char const rgb[3], float range);

    // End all animations. Lights that only their animation or the list kept are deleted; the others
    // stay on.
    static void LeaveSystem();

    // Release the list's reference of every light. The list itself is not changed, so call it only
    // at the end.
    static void ReleaseAll();

    // Call this before an object's engine instances are released: lights that follow one of them
    // stop following it, and are switched off.
    static void DetachInstance(long instance);

    CGameLight* GetListNext() const { return m_ListNext; }
    GameLightAnimSlot const& GetAnim() const { return m_Anim; }
    static const unsigned NO_ENGINE_INSTANCE = 0xffffffff;

    unsigned GetEngineIndex() const { return m_EngineIndex; }
    void SetLocalXform(Transform const& value) { m_LocalXform = value; }

private:
    CGameLight* m_ListNext;       // the list of the lights that are on
    CGameLight* m_ListPrev;
    int m_RefCount;
    GameLightAnimSlot m_Anim;
    unsigned m_EngineIndex;       // the instance that the light follows
    Transform m_LocalXform;
    // In units per second; used while the light follows no instance.
    float m_VelocityX;
    float m_VelocityY;
    float m_VelocityZ;

public:
    // Start an animation, which holds a reference on the light.
    bool AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                    float startTime);

    void AddRef();

    // Deletes the light at 0. Returns the remaining count.
    int Release();

    // Read the present [LightSource] section and switch the light on.
    void Load(INIReader* reader);

    // End the animation, switch the light off and release a reference. Can delete the light.
    void AnimDetach();

    // The velocity in units per second.
    void SetFreeMotionOffset(float const* offset);

    // Let the light follow an instance, at this place relative to it.
    void AttachLocalXform(int engineIndex, Transform const* localXform);
};

inline void GameLightVirtualDisable(CGameLight* light)
{
    light->Disable();
}

CGameLight* GameLightConstruct(CGameLight* light);


// Null when there is no such animation.
Light::CAnimationArch* GameLightFindAnimByName(char const* name);


// Move and animate all lights that are on.
void GameLightTickAll(float dt);

// Memory for a CGameLight.
void* GameLightHeapAlloc(size_t size);

void GameLightHeapShrink();

// The light grid, a quadtree over X and Z with the lights that are on. A light is in every cell
// that it reaches.
struct LightGridPayload
{
    LightGridPayload* Next;
    CEngineLight* Light;
    int Ix;
    int Iz;
    int Range;
};

enum LightGridQuadrant
{
    LIGHT_GRID_PLUS_X_MINUS_Z = 0,
    LIGHT_GRID_MINUS_X_MINUS_Z = 1,
    LIGHT_GRID_PLUS_X_PLUS_Z = 2,
    LIGHT_GRID_MINUS_X_PLUS_Z = 3,
    LIGHT_GRID_QUADRANT_COUNT = 4
};

struct LightGridNode
{
    LightGridNode* Child[LIGHT_GRID_QUADRANT_COUNT];
    LightGridPayload* Payload;
    int CellX;
    int CellZ;
    int HalfSize;
};

extern LightGridNode g_LightGridRoot;

bool LightGridStaticInit();

// Call this after the lights have moved.
void LightGridRebuild();
// Remove all lights.
void LightGridReset();
