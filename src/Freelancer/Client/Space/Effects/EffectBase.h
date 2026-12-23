// The base class of all effects: particle effects, beams and lights.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include "Common/Watchable.h"
#include "X86Math/X86Math.h"
#include "EffectTypeBucket.h"

#include <cstddef>

struct EffectArch;
struct VisEffectArch;
struct CSpaceCamera;
struct ICamera;
struct CGameLight;
struct ISoundSource;
class CClientGameobj;

// CEffectBase::EffectFlags
enum EffectFlag
{
    // Lights only: set by GameobjEffectList::Sweep, cleared by UpdateVisibility.
    EFFECT_FLAG_LIVE = 0x1,
    EFFECT_FLAG_DEACTIVATED = 0x2  // has ended
};

struct CEffectBase
{
    explicit CEffectBase(unsigned typeID);
    void AddRef();
    int Release();
    void Attach(IObjRW* owner, int engineIndex, Transform const* localXform);
    virtual bool Start(EffectArch* arch);
    virtual void Kill();
    virtual float GetWorldPos(Vector* out) = 0;
    virtual void SetIntensity(float intensity);
    virtual bool IsAlive() = 0;
    virtual bool UpdateVisibility(float dt, CSpaceCamera* cam) = 0;
    virtual bool TickDraw(float dt, CSpaceCamera* cam) = 0;
    virtual bool BuildGeometry(CSpaceCamera* cam) = 0;
    virtual ~CEffectBase();
    // Null without memory.
    static void* operator new(size_t size) noexcept;
    static void operator delete(void* memory, size_t size);

    // For an effect that has left its owner.
    void ApplyFrozenVelocity(float dt);

    // Can delete the effect.
    void UnlinkFromTypeListAndRelease();

    VisEffectArch* Vis;

    unsigned char EffectFlags;     // EffectFlag

    float Priority;                // effects with a low priority are hidden first
    Transform LocalXform;

    int EngineIndex;               // the engine instance, INVALID_INSTANCE_INDEX in the world
    BaseWatcher Watcher;
    // Metres per second, for an effect that has left its owner.
    Vector FrozenVelocity;
    unsigned RefCount;

    unsigned EffectTypeID;

    EffectTypeLink TypeLink;       // in the list of its type

    // Leaves the owner and stays in the world, with the speed of the owner. An effect whose owner
    // is gone ends.
    void FreezeToWorld();
    // True when a part of the effect is in view.
    bool InCameraView(CSpaceCamera* cam);

    // The parts of UpdateVisibility. viewPos: the centre of the effect in the space of the camera.
    static bool IsBehindCamera(ICamera* camera, Vector const& viewPos, float radius);
    // perf (GetPerfGenericEffectPerf): 0 gives the limit pbubble far, 1 gives pbubble near.
    bool IsTooFar(Vector const& viewPos, float radius, float perf) const;
    static bool IsBesideView(CSpaceCamera* cam, Vector const& viewPos, float radius);

    // At the owner while attached.
    void GetWorldTransform(Transform* out) const;

    // Null without an owner.
    IObjRW* WatchedObject() const;

    // The list holds a reference. An effect that has ended is not linked.
    void LinkToTypeList();

    // Null is allowed.
    void SetOwner(CClientGameobj* owner);

private:
    // Must have an instance and an owner.
    void BakeInstance();
};

// An effect with its sound and its light.
struct EffectCompanion
{
    EffectArch* EffectArchetype = nullptr;
    ISoundSource* Sound = nullptr;
    CEffectBase* Effect = nullptr;
    CGameLight* Light = nullptr;

    // Holds a reference to all but the archetype. Null is allowed.
    void Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound, CGameLight* newLight);
    // Releases all of them.
    void Clear();
    // The effect and the sound end first.
    void StopAndClear();
};

// When the client ends. All effects are gone afterwards.
void EffectSystemShutdown();

struct CSpaceCamera;
