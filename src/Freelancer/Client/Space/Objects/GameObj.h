// The base classes of the game objects in the client: every ship, solar, shot, crate and piece of
// debris in space has one.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/Explosion.h"
#include "Common/Archetype.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Csys.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"
#include "Common/Fonts/FontString.h"
#include "Common/ColorRGB.h"
#include "Server/SpaceObjInfo.h"

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <vector>

enum AttitudeClass : int;
enum EffectType : int;
struct SpaceCommand;
struct EffectArch;
struct CParticleEffect;
struct JumpGateEffect;
struct JumpShipEffect;
struct TradeLaneRingRuntime;
struct CStarSphere;
struct CNebulaEffect;
struct CSpaceCamera;
struct ISoundSource;
struct CliDynamicAsteroid;
namespace Archetype { struct ISound; }

enum class ClientGameobjKind : int
{
    NONE = 0,
    SHIP = 1,
    SOLAR = 2,
    BEAM = 3,
    GUIDED = 4,
    MINE = 5,
    COUNTER_MEASURE = 6,
    LOOT = 7,
    MED_ASTEROID = 8,
    DYNAMIC_ASTEROID = 9,
    DEBRIS = 10,
};

// The steps of a jump. CClientShipGameobj::Update goes from one to the next as the times of the
// jump effect pass; the arrival also waits for the server.
enum JumpState : int
{
    JUMP_STATE_NONE = 0,
    JUMP_STATE_JUMP_OUT = 1,
    JUMP_STATE_JUMP_OUT_TUNNEL = 2,  // Other ships are removed.
    JUMP_STATE_JUMP_IN_TUNNEL = 3,   // The space client changes the system.
    JUMP_STATE_JUMP_IN = 4,         // The ship is placed at the exit.
    JUMP_STATE_ARRIVED = 5,        // Shows the name of the system.
};

enum GameobjFlag : unsigned char
{
    GAMEOBJ_FLAG_DEAD = 0x1,             // Removed and deleted at the end of the frame.
    GAMEOBJ_FLAG_EXPLODING = 0x4,        // Set by DESTROY_FUSE.
    GAMEOBJ_FLAG_HUD_LABEL_VALID = 0x8,
};

// High word of the LOD value of PickLOD and SubmitDraw. The low word is the SphereClass of the
// camera. Read it as signed: LOD_GROUP_NONE lies below LOD_GROUP_NEAR.
enum LodDistanceGroup : unsigned short
{
    LOD_GROUP_NEAR = 0,       // within distance_render of the archetype
    LOD_GROUP_FAR = 1,        // beyond distance_render
    LOD_GROUP_CULLED = 2,     // beyond the LOD distance of the archetype, not drawn
    LOD_GROUP_NONE = 0xffff,  // not classified, or an answer of the renderer
};

constexpr unsigned MakeLodWord(unsigned sphereClass, LodDistanceGroup group)
{
    return sphereClass | ((unsigned)group << 16);
}

// The effects of a game object. Each entry holds references of its own.
class GameobjEffectList
{
public:
    GameobjEffectList() = default;
    ~GameobjEffectList();
    GameobjEffectList(GameobjEffectList const&) = delete;
    GameobjEffectList& operator=(GameobjEffectList const&) = delete;

    // Copies companion and takes references.
    void Insert(EffectCompanion const& companion);
    // Stops the effect and clears companion. False when it is not in the list. The empty entry
    // stays until the next Sweep.
    bool Remove(EffectCompanion* companion);
    // Stops all effects, or only those of one type.
    void Clear(EffectType effectType);
    // For a part that comes off: its live effects move to newOwner, the others stop. With null
    // all stop.
    void DetachPart(long partIndex, CClientGameobj* newOwner);
    // Removes the effects that have ended.
    void Sweep();

private:
    struct Entry
    {
        EffectCompanion Companion;

        explicit Entry(EffectCompanion const& source);
        ~Entry() { Companion.Clear(); }
        Entry(Entry const&) = delete;
        Entry& operator=(Entry const&) = delete;
    };

    std::list<Entry> m_Entries;
};

// A voice for hit sounds.
struct GameobjSound
{
    unsigned SourceID;    // The object that caused the sound.
    ISoundSource* Source;
};

struct CClientEquip;

// For the second object of a collision the vectors point the other way.
struct ClientCollisionRecord
{
    Vector Point;
    Vector SurfaceNormal;
    Vector RelativeVelocity;
};

class CClientGameobj : public IObjInspectImpl
{
public:
    explicit CClientGameobj(ClientGameobjKind kind);
    ~CClientGameobj() override;

    unsigned int const GetID() const override;

    virtual bool IsExploding() const;
    // A dead object is removed and deleted by ClientObjDB_Reap.
    virtual bool IsDead() const;
    // Also switches off the collisions, whatever value is.
    virtual void MarkForRemoval(bool value);
    virtual void Create(Archetype::CRootArchetype* arch);
    // Attaches to an object that exists. False when there is none.
    virtual bool Find(unsigned const& id) = 0;
    virtual void PostCreateInit();
    virtual void Update(float dt);
    virtual float GetPhysicalRadiusAndCenter(Vector& center);
    // A cached LOD with a sphere class is returned unchanged.
    virtual unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD);
    virtual void PreSubmitDraw();
    // Sets the lights for this object. Defined in SceneObjDraw.cpp.
    virtual void UpdateDrawLighting(CSpaceCamera* camera);
    // Picks the LOD, updates light and effects, and draws the object. With xform the object is
    // drawn at that place. extra is the material of the appearance, null for the normal one.
    // *outLOD gets the result.
    virtual unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                              void* extra);
    virtual CNebulaEffect* GetNebula(float* outFogFactor);
    // The next update looks the nebula up again.
    virtual void ResetNebula();
    // subObjID is the part of this object, otherSubObjID the part of other.
    virtual void OnCollision(ClientCollisionRecord const* contact, void const* subObjID,
                             CClientGameobj* other, void const* otherSubObjID);
    virtual void ApplyDamageList(DamageList const& damage);
    // DESTROY_VANISH removes the object, DESTROY_FUSE lets it explode.
    virtual void Destroy(DestroyType destroyType);
    // Plays the effect and the sound of a collision.
    virtual void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                       CClientGameobj* other, void const* otherSubObjID);
    // Plays the effects of a shot that hits this object.
    virtual void OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                               CClientGameobj* munition);
    virtual void SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj);
    // In multiplayer only the client that owns other reports the collision.
    virtual void ReportCollisionToServer(ClientCollisionRecord const* contact, void const* subObjID,
                                         CClientGameobj* other, void const* otherSubObjID);
    // Null for the position of the object. Without an explosion the object is removed at once.
    virtual void Explode(Vector const* pos);
    // pos is in world space. One source and sound share a voice.
    virtual void PlayHitSound(unsigned sourceID, Archetype::ISound* soundArch, Vector const* pos);
    virtual void UpdateNebula(float dt);

    // The attitude to the player. It is refreshed only every few calls.
    AttitudeClass GetCachedAttitude();
    // The radar tries once per ship, also when no faction is found.
    bool HasCheckedFaction() const { return m_FactionChecked; }
    void SetFactionChecked(bool value) { m_FactionChecked = value; }
    FontString* GetHUDLabel() { return &m_HUDLabel; }
    // A label is only valid for the render width it was made for.
    bool HasValidHUDLabel() const;
    void SetHUDLabelValid(bool value);

    // pos and normal are in world space. Nothing for the player's ship when the option
    // GAME_OPT_SURFACE_HIT_EFFECTS is off. companionOut is not used.
    void SpawnSurfaceHitEffect(unsigned sourceID, EffectArch* effectArch, Vector const* pos,
                               Vector const* normal, EffectCompanion* companionOut);
    // The effect flies off as if reflected at normal. Nothing for the player's ship when the
    // option GAME_OPT_SPLASH_HIT_EFFECTS is off, or when the effect type is above the performance
    // option.
    void SpawnSplashHitEffect(EffectArch* effectArch, Vector const* pos, Vector const* normal,
                              Vector const* velocity, EffectCompanion* companionOut);

    CObject* GetObject() const { return m_Object; }
    CEqObj* GetEqObject() const;

    CClientGameobj* GetListNext() const { return m_ListNext; }
    void SetListNext(CClientGameobj* value) { m_ListNext = value; }
    CClientGameobj* GetListPrev() const { return m_ListPrev; }
    void SetListPrev(CClientGameobj* value) { m_ListPrev = value; }
    ClientGameobjKind GetManagerKind() const { return m_ManagerKind; }
    void SetExplosionArch(Archetype::Explosion* value) { m_ExplosionArch = value; }
    unsigned char GetFlags() const { return m_Flags; }
    bool GetWatchListed() const { return m_WatchListed != 0; }
    void SetWatchListed(bool value) { m_WatchListed = value ? 1 : 0; }
    void AddAction(IAction* action) { m_Actions.Add(action); }
    // RemoveEffect leaves an empty entry until the next sweep. EFT_NONE clears all effects.
    void InsertEffect(EffectCompanion const* companion) { m_EffectList.Insert(*companion); }
    bool RemoveEffect(EffectCompanion* companion) { return m_EffectList.Remove(companion); }
    void ClearEffects(EffectType effectType) { m_EffectList.Clear(effectType); }
    void SweepEffects() { m_EffectList.Sweep(); }

    void SetOwnerPlayer(unsigned playerID);

    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    FormationRtype SetFormationLeader(IObjRW* leader) override;
    FormationRtype SetFormationOffset(Vector const& offset) override;
    FormationRtype AddFormationFollower(IObjRW* follower) override;
    FormationRtype RemoveFormationFollower(IObjRW* follower) override;
    int GetFormationFollowerCount() override;
    FormationRtype SetFollowLeader(IObjRW* leader) override;
    FormationRtype SetFollowOffset(Vector const& offset) override;
    FormationRtype AddFollowFollower(IObjRW* follower) override;
    FormationRtype RemoveFollowFollower(IObjRW* follower) override;
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    int RequestEvent(RequestEventType requestType, unsigned const* targetID, unsigned const* secondID,
                bool noTimeout, CRequestCB* callback) override;
    int RequestCancel(RequestEventType requestType, unsigned const* targetID, int unusedValue) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                     bool midLane, float spawnOffset) override;
    int StopTradelane() override;
    int PlayShipVoice(int notice, int param2) override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

protected:
    CClientGameobj* m_ListNext;
    CClientGameobj* m_ListPrev;
    ClientGameobjKind m_ManagerKind;
    ActionDB m_Actions;
    GameobjEffectList m_EffectList;
    float m_NebulaUpdateTimer;
    CNebulaEffect* m_CurrentNebula;
    float m_NebulaFogFactor;             // Fog of that nebula, for the light on the object.
    // Holds references, see ExplosionArchAddRef.
    Archetype::Explosion* m_ExplosionArch;
    unsigned char m_Flags;
    FontString m_HUDLabel;
    int m_HUDLabelSurfaceWidth;          // Render width when the label was made.
    std::vector<GameobjSound> m_Sounds;
    CParticleEffect* m_HitEffects[3];
    AttitudeClass m_CachedAttitude;
    int m_AttitudeCountdown;             // Calls until the next refresh. Below 0 before the first one.
    bool m_FactionChecked;

    union
    {
        // On the watch list of the HUD. Asteroids and debris use this byte for other values, so
        // test the type of the object first.
        unsigned char m_WatchListed;
        CliDynamicAsteroid* m_DynamicAsteroidOwner;
    };

public:
    // Only for a CClientEquippedObj. Null when the equipment has no effect.
    CClientEquip* FindEquipFX(unsigned short equipID);

    // Only for a CClientEquippedObj.
    void ClearEquipFX();

    // Only for a CClientEquippedObj.
    void CreateEquipFX(unsigned short equipID);

    // Only for a CClientEquippedObj. Makes the effects of all equipment again and lights the
    // fuses that the damage calls for.
    void RebuildEquipFX();

    // Only for a solar. A trade lane ring also shows its activation.
    void TradeLaneSolarActivate(bool activate, unsigned shipID);

    // Makes the object and its engine instance. The caller opens the object.
    void CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch);
};

inline CObject* GetEffectObject(CClientGameobj const* gameobj)
{
    return gameobj != nullptr ? ObjectCast<CObject>(gameobj->GetObject(), CObject::CLASS_OBJECT) : nullptr;
}

class CClientSimpleGameobj : public CClientGameobj
{
public:
    explicit CClientSimpleGameobj(ClientGameobjKind kind);
    ~CClientSimpleGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override = 0;
    // Only in multiplayer. Only the hit points of the object itself.
    void ApplyDamageList(DamageList const& damage) override;
    void Destroy(DestroyType destroyType) override;

    virtual unsigned GetTypeBits() const;

    // Joins or leaves the watch list of the HUD.
    void SetWatchListed(int connectionID, bool watch);
};

// The docking camera needs the front view.
void CloseRearAndTurretViewsForDocking();

// Holds the effects and loads the debris of an explosion. Each call needs an
// ExplosionArchRelease.
void ExplosionArchAddRef(Archetype::Explosion const* expl);
void ExplosionArchRelease(Archetype::Explosion const* expl);

// Game objects that the HUD can show as contacts. A second add of the same object does nothing.
// Append a watcher on obj unless one already watches it.
void GameobjWatchListAdd(IObjRW* obj);
// With null the first entry goes whose object no longer exists.
void GameobjWatchListRemove(IObjRW* obj);
std::list<BaseWatcher> const& GameobjWatchList();
