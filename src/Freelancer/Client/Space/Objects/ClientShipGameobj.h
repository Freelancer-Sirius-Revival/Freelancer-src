// The game object of a ship.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#pragma once

#include "Space/Effects/EffectCompanion.h"
#include "EquippedObj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"

#include <memory>

// The state of a ship in a trade lane.
enum TradeLaneShipFlag
{
    TRADE_LANE_FLAG_FORWARD = 0x1,  // The ship flies in the direction of next_ring, through HpRightLane.
    TRADE_LANE_FLAG_APPROACH_POSITIVE_Z = 0x2,  // The ship came from the positive side of the second ring.
    TRADE_LANE_FLAG_TRAVEL_FX = 0x20, // The travel effect has been started. It starts once only.
    TRADE_LANE_FLAG_TUNNEL_FX = 0x40, // TradeLaneTunnelCompanion runs.
    TRADE_LANE_FLAG_RIDING = 0x80    // The ship is in the lane.
};

enum ShipFlag
{
    // The hull was hit. The camera shakes and clears it.
    SHIP_FLAG_HULL_HIT = 0x1,
    SHIP_FLAG_SHIELD_HIT = 0x2,    // A shield was hit. The camera shakes and clears it.
    // Another player asks for a trade. The HUD shows the ship in purple.
    SHIP_FLAG_TRADE_REQUEST = 0x4,
    SHIP_FLAG_LANDING = 0x8,      // No burn effect of the atmosphere while the ship lands.
};

class CClientShipGameobj : public CClientEquippedObj
{
public:
    CClientShipGameobj();
    ~CClientShipGameobj() override;

    void Notify(Event code, void* param) override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    void UpdateDrawLighting(CSpaceCamera* camera) override;
    LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, const Transform* xform, void* extra) override;
    void ApplyDamageList(const DamageList& damage) override;
    void OnSurfaceCollisionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                               const CClientGameobj* other, unsigned short otherSubObjID) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    void Explode(const Vector* pos) override;
    void UpdateNebula(float dt) override;
    // When the ship starts to die, a wingman or a player who follows it gets EVENT_OBJECT_DYING,
    // and it is no longer the player's target.
    bool LightFuse(WorldObjectID sourceID, const IDString* fuseID, unsigned short subObjID, float atT,
                 float lifetime) override;
    // Handles the equipment commands, USER_SET_TARGET and USER_FIRE_FORWARD.
    bool HandleEquipMsg(const SpaceCommand* command) override;
    // At most once per m_FireFailedCooldown.
    virtual void PlayFireFailedSound();

    int SetThrottle(float throttle) override;
    int SetAxisThrottle(const Vector& axisThrottle) override;
    int SetNudgeVec(const Vector& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    FormationRtype SetFormationLeader(const IObjRW* leader) override;
    FormationRtype SetFormationOffset(const Vector& offset) override;
    FormationRtype AddFormationFollower(IObjRW* follower) override;
    FormationRtype RemoveFormationFollower(const IObjRW* follower) override;
    int JettisonCargo(unsigned short equipID, int count, GameClientID sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient) override;
    int ToggleCruise(bool engage, bool instant, GameClientID sourceClient) override;
    int ToggleThrusters(bool activate, GameClientID sourceClient) override;
    int RequestEvent(RequestEventType requestType, const WorldObjectID* targetID, const WorldObjectID* secondID,
                bool noTimeout, CRequestCB* callback) override;
    int RequestCancel(RequestEventType requestType, const WorldObjectID* targetID, int unusedValue) override;
    int GoTradelane(const IObjInspect* entranceRing, const IObjInspect* secondRing,
                     bool midLane, float spawnOffset) override;
    int StopTradelane() override;
    int PlayShipVoice(ShipVoiceNotice notice) override;
    int LaunchComplete(WorldObjectID baseObjID) override;
    int JumpInComplete(StarSystemID systemID) override;

    // The server let the ship leave a dock. Only for the player's ship. For a while it does not
    // collide, and the docking camera looks from the hardpoint HPLaunchCam or HPDockCam of the
    // dock.
    void LaunchFromDock(const CClientGameobj* dockGo, int launchIndex);

    // The server let the ship land. With a dock the ship flies in, and the docking camera follows
    // the player's ship. Without one the player's ship asks for the base at once, and any other
    // ship is removed.
    void RequestLand(const CClientGameobj* dockGo, const UniverseBaseID* baseID);

    // Starts the work of the new state and the clock of the jump effect again. JUMP_STATE_NONE
    // ends the jump.
    void SetJumpState(JumpState state);
    // gate is the jump gate or jump hole.
    void BeginJumpOut(CClientGameobj* gate);
    // The player's ship is placed there at the end of the tunnel. Another ship appears at once.
    void BeginJumpIn(const Vector* pos, const Matrix* orient);
    // The system behind gate becomes the pending system.
    void RequestSystemSwitch(const CClientGameobj* gate);
    void AirlockIn(const Vector& pos, const Matrix& orient);
    // Puts the pilot into the cockpit: HpConnect of pilotMesh on the hardpoint HpPilot of the
    // ship. Without the hardpoint there is no pilot.
    void AttachPilotMesh(const IDString* pilotMesh);
    // The nearest enemy on the scanner that is a ship or a marked object. A marked one comes
    // first. Null without a scanner. The connection id is not used.
    IObjRW* PickNextTarget(GameClientID connectionID);
    // Also aims all guns at the target.
    void SetTargetWithGuns(IObjRW* target, unsigned short subTarget);
    // False without a tractor. Only loot can be a target; without a target the tractor is
    // switched off.
    bool RequestTractor(const IObjRW* target);
    // Fires all weapons straight ahead, as far as the lead point of the target.
    void FireForward();
    // The answer to a request of this ship. The callback stays while its OnResult returns true.
    // An answer without a request is ignored.
    void RequestReturned(RequestEventType requestType, int response, int extra);
    // At the hardpoint HPBaySurface.
    void PlayCargoJettisonSound();

    JumpState GetJumpState() const { return m_JumpState; }
    void ResetTradeLaneFlags() { m_TradeLaneFlags = {}; }
    unsigned char GetTradeLaneShipFlags() const { return m_TradeLaneFlags.Ship; }
    void SetTradeLaneShipFlags(unsigned char flags) { m_TradeLaneFlags.Ship = flags; }
    void AddTradeLaneShipFlags(unsigned char flags) { m_TradeLaneFlags.Ship |= flags; }
    void ClearTradeLaneShipFlags(unsigned char flags) { m_TradeLaneFlags.Ship &= ~flags; }
    unsigned char GetTradeLaneOneshotFlags() const { return m_TradeLaneFlags.Oneshot; }
    void AddTradeLaneOneshotFlags(unsigned char flags) { m_TradeLaneFlags.Oneshot |= flags; }
    void ClearTradeLaneOneshotFlags(unsigned char flags) { m_TradeLaneFlags.Oneshot &= ~flags; }
    JumpShipEffect* GetJumpEffect() const { return m_JumpEffect.get(); }
    unsigned char GetShipFlags() const { return m_ShipFlags; }
    void AddShipFlags(unsigned char flags) { m_ShipFlags = (unsigned char)(m_ShipFlags | flags); }
    void ClearShipFlags(unsigned char flags) { m_ShipFlags = (unsigned char)(m_ShipFlags & ~flags); }

private:
    void ApplyCollisionOption(CShip* ship);
    void UpdateBayClose(float dt);
    void UpdateJump(float dt);
    void UpdateAtmosphereBurn(const CShip* ship);

    // Seconds until the bay doors close m_BayCloseCount times, once for each jettison.
    float m_BayCloseTimer;
    int m_BayCloseCount;
    CRequestCB* m_PendingRequestCB;
    ISoundSource* m_ThrusterSound;
    OwnedEffectCompanion m_AtmosphereBurnCompanion;
    Archetype::CRootArchetype* m_PilotMeshArch;
    CMeshHolder m_PilotMeshHolder;
    Transform m_PilotTransform;
    Archetype::ISound* m_FireFailedSoundArch;
    ISoundSource* m_FireFailedSound;
    float m_FireFailedCooldown;                 // Seconds.
    bool m_HullBreachWarned;
    JumpState m_JumpState;
    bool m_JumpInReady;                  // The server has sent the place of the arrival.
public:
    // Null outside of a trade lane.
    TradeLaneRingRuntime* TradeLaneRing;
    OwnedEffectCompanion TradeLaneShipCompanion;
    OwnedEffectCompanion TradeLaneTunnelCompanion;
private:
    struct TradeLaneFlags
    {
        unsigned char Ship;
        unsigned char Oneshot;    // Effects of the current ring that have started: bit 0 splash, bit 1
                                  // enter, bit 2 exit or disrupt.
    };
    TradeLaneFlags m_TradeLaneFlags;
    // Null when the ship does not jump.
    std::unique_ptr<JumpShipEffect> m_JumpEffect;
    // ShipFlag bits.
    unsigned char m_ShipFlags;
};
