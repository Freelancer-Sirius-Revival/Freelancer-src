// The base classes of the game objects in the client: every ship, solar, shot, crate and piece of
// debris in space has one.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "Space/Effects/EffectCompanion.h"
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

// How far an object is from the camera, by the distances of its archetype.
enum LodDistanceGroup : short
{
    LOD_GROUP_NONE = -1,   // not classified, or an answer of the renderer
    LOD_GROUP_NEAR = 0,    // within distance_render
    LOD_GROUP_FAR = 1,     // beyond distance_render
    LOD_GROUP_CULLED = 2,  // beyond the LOD distance, not drawn
};

// The place of an object in the view of a camera.
struct LodResult
{
    unsigned short Sphere = 0;                // SphereClass, 0 when not classified
    LodDistanceGroup Group = LOD_GROUP_NONE;

    bool IsDrawn() const { return Sphere >= SPHERE_STRADDLING && Group < LOD_GROUP_CULLED; }
};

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
    // Stops all effects.
    void Clear();
    // For a part that comes off: its live effects move to newOwner, the others stop. With null
    // all stop.
    void DetachPart(long partIndex, CClientGameobj* newOwner);
    // Removes the effects that have ended.
    void Sweep();

private:
    struct Entry
    {
        OwnedEffectCompanion Companion;

        explicit Entry(EffectCompanion const& source);
    };

    std::list<Entry> m_Entries;
};

// A voice for hit sounds.
struct GameobjSound
{
    WorldObjectID SourceID;  // The object that caused the sound.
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

    WorldObjectID const GetID() const override;

    virtual bool IsExploding() const;
    // A dead object is removed and deleted by ClientObjDB_Reap.
    virtual bool IsDead() const;
    // Also switches off the collisions, whatever value is.
    virtual void MarkForRemoval(bool value);
    virtual void Create(Archetype::CRootArchetype* arch);
    // Attaches to an object that exists. False when there is none.
    virtual bool Find(WorldObjectID const& id) = 0;
    virtual void PostCreateInit();
    virtual void Update(float dt);
    virtual float GetPhysicalRadiusAndCenter(Vector& center);
    // A cached result with a sphere class is returned unchanged.
    virtual LodResult PickLOD(CSpaceCamera* camera, LodResult cached);
    virtual void PreSubmitDraw();
    // Sets the lights for this object. Defined in SceneObjDraw.cpp.
    virtual void UpdateDrawLighting(CSpaceCamera* camera);
    // Picks the LOD, updates light and effects, and draws the object. With xform the object is
    // drawn at that place. extra is the material of the appearance, null for the normal one.
    // Returns the picked LOD when the object is not drawn, else the sphere class of the renderer.
    virtual LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, Transform const* xform, void* extra);
    virtual CNebulaEffect* GetNebula(float* outFogFactor);
    // The next update looks the nebula up again.
    virtual void ResetNebula();
    // subObjID is the part of this object, otherSubObjID the part of other.
    virtual void OnCollision(ClientCollisionRecord const* contact, unsigned short subObjID,
                             CClientGameobj* other, unsigned short otherSubObjID);
    virtual void ApplyDamageList(DamageList const& damage);
    // DESTROY_VANISH removes the object, DESTROY_FUSE lets it explode.
    virtual void Destroy(DestroyType destroyType);
    // Plays the effect and the sound of a collision.
    virtual void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, unsigned short subObjID,
                                       CClientGameobj const* other, unsigned short otherSubObjID);
    // Plays the effects of a shot that hits this object.
    virtual void OnMunitionHit(ClientCollisionRecord const* contact, unsigned short subObjID,
                               CClientGameobj const* munition);
    virtual void SetSubTarget(unsigned short subObj, WorldObjectID targetID, unsigned short targetSubObj);
    // In multiplayer only the client that owns other reports the collision.
    virtual void ReportCollisionToServer(ClientCollisionRecord const* contact, unsigned short subObjID,
                                         CClientGameobj const* other, unsigned short otherSubObjID);
    // Null for the position of the object. Without an explosion the object is removed at once.
    virtual void Explode(Vector const* pos);
    // pos is in world space. One source and sound share a voice.
    virtual void PlayHitSound(WorldObjectID sourceID, Archetype::ISound* soundArch, Vector const* pos);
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
    // GAME_OPT_SURFACE_HIT_EFFECTS is off.
    void SpawnSurfaceHitEffect(WorldObjectID sourceID, EffectArch const* effectArch, Vector const* pos,
                               Vector const* normal);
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
    bool GetWatchListed() const { return m_WatchListed; }
    void AddAction(IAction* action) { m_Actions.Add(action); }
    // RemoveEffect leaves an empty entry until the next sweep.
    void InsertEffect(EffectCompanion const* companion) { m_EffectList.Insert(*companion); }
    bool RemoveEffect(EffectCompanion* companion) { return m_EffectList.Remove(companion); }
    void SweepEffects() { m_EffectList.Sweep(); }

    void SetOwnerPlayer(GameClientID playerID);
    // NO_CLIENT_ID for an object of the server. An object that is no CSimple belongs to the
    // player of this client.
    GameClientID GetOwnerPlayer() const;
    bool BelongsToThisClient() const;
    // Whether the player of this client flies this ship.
    bool IsPlayerShip() const;
    // Tells the server the target of this object, or of its gun subObjID.
    void SendTargetToServer(unsigned short subObjID, IObjRW const* target, unsigned short targetSubObjID) const;

    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    FormationRtype SetFormationLeader(IObjRW const* leader) override;
    FormationRtype SetFormationOffset(Vector const& offset) override;
    FormationRtype AddFormationFollower(IObjRW* follower) override;
    FormationRtype RemoveFormationFollower(IObjRW const* follower) override;
    int GetFormationFollowerCount() const override;
    FormationRtype SetFollowLeader(IObjRW* leader) override;
    FormationRtype SetFollowOffset(Vector const& offset) override;
    FormationRtype AddFollowFollower(IObjRW* follower) override;
    FormationRtype RemoveFollowFollower(IObjRW const* follower) override;
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                GameClientID sourceClient) override;
    int JettisonCargo(unsigned short equipID, int count, GameClientID sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                GameClientID sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW const* target, GameClientID sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                GameClientID sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, GameClientID sourceClient) override;
    int ToggleCruise(bool engage, bool instant, GameClientID sourceClient) override;
    int ToggleThrusters(bool activate, GameClientID sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, GameClientID sourceClient) override;
    int RequestEvent(RequestEventType requestType, WorldObjectID const* targetID, WorldObjectID const* secondID,
                bool noTimeout, CRequestCB* callback) override;
    int RequestCancel(RequestEventType requestType, WorldObjectID const* targetID, int unusedValue) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                     bool midLane, float spawnOffset) override;
    int StopTradelane() override;
    int PlayShipVoice(int notice) override;
    int LaunchComplete(WorldObjectID baseObjID) override;
    int JumpInComplete(StarSystemID systemID) override;

protected:
    CClientGameobj* m_ListNext = nullptr;
    CClientGameobj* m_ListPrev = nullptr;
    ClientGameobjKind m_ManagerKind;
    ActionDB m_Actions;
    GameobjEffectList m_EffectList;
    float m_NebulaUpdateTimer = 0.0f;
    CNebulaEffect* m_CurrentNebula = nullptr;
    float m_NebulaFogFactor = 0.0f;      // Fog of that nebula, for the light on the object.
    // Holds references, see ExplosionArchAddRef.
    Archetype::Explosion* m_ExplosionArch = nullptr;
    unsigned char m_Flags = 0;
    FontString m_HUDLabel;
    int m_HUDLabelSurfaceWidth = 0;      // Render width when the label was made.
    std::vector<GameobjSound> m_Sounds;
    CParticleEffect* m_HitEffects[3] = {};
    AttitudeClass m_CachedAttitude;
    int m_AttitudeCountdown;             // Calls until the next refresh. Below 0 before the first one.
    bool m_FactionChecked = false;
    bool m_WatchListed = false;          // On the watch list of the HUD.

public:
    // Makes the object and its engine instance. The caller opens the object.
    void CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype const* arch);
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
    void SetWatchListed(GameClientID connectionID, bool watch);
};

// The docking camera needs the front view.
void CloseRearAndTurretViews();

// Holds the effects and loads the debris of an explosion. Each call needs an
// ExplosionArchRelease.
void ExplosionArchAddRef(Archetype::Explosion const* expl);
void ExplosionArchRelease(Archetype::Explosion const* expl);

// Game objects that the HUD can show as contacts. A second add of the same object does nothing.
// Append a watcher on obj unless one already watches it.
void GameobjWatchListAdd(IObjRW const* obj);
// With null the first entry goes whose object no longer exists.
void GameobjWatchListRemove(IObjRW const* obj);
std::list<BaseWatcher> const& GameobjWatchList();
