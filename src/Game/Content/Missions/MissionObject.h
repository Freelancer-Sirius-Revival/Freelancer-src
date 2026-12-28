// The mission object base class: the ships, solars, loot and players of a mission, filled from
// the [Msn*] sections of its ini. CMissionScript and CDestroyMission derive from it. The
// objectives are declared in MissionObjective.h, the NN path in MissionNNPath.h.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "Guides/Guides.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "MissionDialogs.h"
#include "ObjListDirective.h"
#include "MissionNNPath.h"
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Server/SpaceObjInfo.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct ObjectDestroyedMessage;
class CContentGuide;
class CObjListDirective;
class CRandEncParams;
class CRandEncPopulator;
struct CContentPlayerState;
struct CSystemInfo;

enum MissionState : int
{
    MISSION_STATE_UNKNOWN = -1,
    MISSION_STATE_FAIL = 0,
    MISSION_STATE_SUCCEED = 1,
    MISSION_STATE_NO_STATE = 2
};

// One "cargo = good, count" of a mission ship.
struct MissionShipCargo
{
    TradeGoodID GoodID;
    int Count;
};

// One ship of a [MsnShip] or [MsnFormation] section.
class CMissionShip
{
public:
    CMissionShip();
    CMissionShip(CMissionShip const& other);
    CMissionShip& operator=(CMissionShip const& other);
    virtual ~CMissionShip();

    FixedString<0x30> Nickname;
    IDString NpcID;                                  // "npc"
    std::list<unsigned int> LabelIDs;                 // of the nickname and the labels
    bool Jumper;
    // The value of the ini, restored when the ship is destroyed. "original_jump_flag" in the
    // save.
    bool OriginalJumpFlag;
    // Priority of the ship's directives, "ol_priority" in the save.
    int Priority;
    bool RandomName;
    IDString InitObjectives;
    MissionDirectiveList Directives;                 // only from a snapshot or a save
    IDString InitMetaBehavior;
    // From a snapshot.
    ContentGuideHandle Guide;
    std::vector<MissionShipCargo> Cargo;
    int HitPoints;                                    // -1 when not given
    int OriginalHitPoints;                            // restored on respawn
    float Radius;                                     // 0 with "arrival_obj"
};

// One [MsnShip] or [MsnFormation] section. A formation copies the first ship of each [MsnShip]
// it names, whose record then leaves the list.
struct MissionShipGroup
{
    MissionShipGroup();

    FixedString<0x30> Nickname;
    CSystemInfo* System;                              // null when unknown or not given
    Matrix Orientation;
    Vector Position;
    float RelPosHeading;                              // "rel_pos" value 0, in radians
    FixedString<0x30> RelPosObj;                          // "rel_pos" value 1
    float RelPosRange;                                // "rel_pos" value 2
    bool RelPos;
    bool OrientationFlag;                                // "orientation" was given
    FixedString<0x30> ArrivalObj;                         // "arrival_obj" value 0
    // The object the ships launch from, 0 for none. The save writes it in place of the position
    // and orientation.
    WorldObjectID ArrivalObjID;
    int ArrivalDockIndex;                             // "arrival_obj" value 1
    IDString Formation;                              // transport_liberty when not given
    std::vector<CMissionShip> Ships;
};

// Mission loot and solars distinguish objects that left space from those awaiting a spawn.
enum MissionObjectSpawnState : unsigned int
{
    MISSION_OBJECT_UNSPAWNED = 0,
    MISSION_OBJECT_SPAWNED = 1,
    MISSION_OBJECT_DESTROYED = 2
};

// One [MsnLoot] section.
struct MissionLoot
{
    MissionLoot();

    bool HasLabel(unsigned int labelID) const;

    FixedString<0x30> Nickname;
    WorldObjectID SpaceObjID;                         // 0 until it is spawned
    // Holds the values of archetype, string_id, velocity, position, orientation,
    // angular_velocity, equip_amount and health.
    pub::SpaceObj::LootInfo Info;
    FixedString<0x30> RelPosObj;
    Vector RelPosOffset;
    bool RelPos;
    std::list<unsigned int> LabelIDs;                 // of the nickname and the labels
    // SUBOBJ_ID_NONE until the loot is picked up.
    unsigned short SubObjID;
    // "can_jettison", inverted.
    bool CannotJettison;
};

// One [MsnSolar] section.
struct MissionSolar
{
    MissionSolar();

    bool HasLabel(unsigned int labelID) const;

    WorldObjectID SpaceObjID;                         // 0 until it is spawned
    MissionObjectSpawnState SpawnState;
    pub::AI::Personality PilotPersonality;
    bool Pilot;                                      // a pilot was found
    float Radius;
    FixedString<0x30> Nickname;
    Matrix Orientation;
    Vector Position;
    GameArchetypeID ArchetypeID;
    StarSystemID SystemID;
    unsigned int LoadoutID;
    int VibeHandle;
    ReputationGroupID Faction;                        // reputation group; -1 for none
    UniverseBaseID BaseID;
    VoiceProfileID VoiceID;
    unsigned int CostumeID;
    std::list<unsigned int> LabelIDs;                 // of the nickname and the labels
    Costume SpaceCostume;                             // "costume"
    FmtStr Name;                                      // "string_id"
    unsigned char Visit;                              // 0x80 for "visit = unknowable"
};

// One formation of a [MsnRandEnc].
struct MissionRandEncArm
{
    IDString Name{};                     // CreateID("%s_frm%d")
    ShipFormationID FormationRef = NO_FORMATION_ID;     // of the ships
    unsigned int ID = 0;                 // the same id, a label of the ships
    std::list<WorldObjectID> MemberIDs;  // SpaceObj ids
};

// One [MsnRandEnc] section. A copy shares Params and Populator.
struct MissionRandEnc
{
    MissionRandEnc();
    MissionRandEnc(MissionRandEnc const& other) = default;
    MissionRandEnc& operator=(MissionRandEnc const&) = delete;
    ~MissionRandEnc() = default;

    FixedString<0x20> Nickname;
    bool Enabled;
    IDString NicknameID;
    unsigned int FormationIndex;                      // number in the name of the next arm
    std::list<MissionRandEncArm> Arms;
    RefHandle<CRandEncParams> Params;                // "encounter_type"
    RefHandle<CRandEncPopulator> Populator;          // "encounter_type"
    // Ships of the encounter created so far. Set to 0 when the encounter starts and when all
    // ships exist.
    unsigned int NpcCount;
};

// Where a mission ship with "jumper" set is. It follows the player through jump gates and
// holes. In any state but JUMPER_IN_SYSTEM no system owns the ship, so the mission destructor
// deletes it.
enum MissionJumperState
{
    JUMPER_IN_SYSTEM = 0,
    JUMPER_JUMPED_ALONE = 1,        // the NPC jumped on its own; placed at the launch object
    JUMPER_WAITING_FOR_TIMER = 2,    // the player jumped; brought in once the jump timer passes
};

struct MissionJumper
{
    CContentNpcShip* Npc;
    MissionJumperState State;
};

// A formation of a random encounter to create again after a load or a respawn of the player.
struct MissionRandEncRespawn
{
    MissionRandEncRespawn();

    IDString EncounterID;                            // id of the [MsnRandEnc]
    // The formation the ships were created in; its ships share this record.
    ShipFormationID FormationRef;
    Transform Placement;
    int Count;
    // The class ids of each ship, with weight 1.0.
    std::list<RandEncShipChoice> Choices;
    std::list<FixedString<0x30>> Names;
    // Of the leader. Empty when it has a guide.
    MissionDirectiveList Directives;
    int Priority;                                     // "ol_priority"
    int HitPoints;                                    // the leader's, "hit_pts"
};

// The mission's record of one player: the objectives and what was last sent of them.
class CMissionPlayer
{
public:
    CMissionPlayer(GameClientID playerID, CMissionObject* mission);
    virtual ~CMissionPlayer();
    // False also forgets the objectives sent so far.
    virtual void SetForceResendObjectives(bool value);
    virtual bool GetForceResendObjectives() const;

    void SendObjectives();
    void ClearObjectives();
    // Sends one empty objective in place of the current ones.
    void SendPlaceholderObjective();

    GameClientID GetPlayerID() const { return m_PlayerID; }
    MissionOwnedObjectiveList const& GetObjectives() const { return m_Objectives; }
    MissionOwnedObjectiveList& GetObjectives() { return m_Objectives; }
    bool IsTradelanePathChecked() const { return m_TradelanePathChecked; }
    void MarkTradelanePathChecked() { m_TradelanePathChecked = true; }
    void ClearTradelanePathChecked() { m_TradelanePathChecked = false; }

private:
    GameClientID m_PlayerID;
    MissionOwnedObjectiveList m_Objectives;
    CMissionObject* m_Mission;
public:
    CContentPlayerState* PlayerState;
private:
    bool m_TradelanePathChecked;                           // checked once per trade lane ride
    bool m_ForceResendObjectives;                          // m_SentObjectives is not used
    MissionOwnedObjectiveList m_SentObjectives;            // clones of what was sent
};

// One [Invulnerables] row. MaxHPLoss is a fraction of the hit points.
struct MissionInvulnerable
{
    FixedString<0x30> Nickname;
    float MaxHPLoss;
    bool PlayerCanDamage;
};

// The attitude of A towards B, set again after a respawn or a load. A party is a mission label
// or, with an empty name, a reputation.
struct MissionVibeInfo
{
    FixedString<0x30> ObjectA;
    FixedString<0x30> ObjectB;
    int RepA;                                             // used when ObjectA is empty
    int RepB;                                             // used when ObjectB is empty
    float Attitude;
};

// True when the object's type has a bit of OBJ_SOLAR_NO_WAYPOINT_MASK.
bool __cdecl IsSpaceObjTypeSet(WorldObjectID objID);
// True on success.
bool __cdecl GetSpaceObjAttitude(WorldObjectID fromID, WorldObjectID toID, float* outAttitude);

extern unsigned int const ID_LOCAL_OBJECTIVE;
extern FixedString<0x30> const PLAYER_LABEL;
extern unsigned int const ID_MISSION_RANDOM_ENCOUNTER;

// Seconds between two heartbeats of a mission.
constexpr float MISSION_HEARTBEAT_INTERVAL = 0.0333333351f;

class CMissionObject : public IDLL
{
public:
    CMissionObject(ContentControllerID controllerID, void const* parms);
    ~CMissionObject() override;

    void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    // Creates the record on first use.
    virtual CMissionPlayer* GetOrCreatePlayer(GameClientID playerID);
    // Null for an unknown player.
    virtual CMissionPlayer* FindPlayer(GameClientID playerID);
    // The state of the player PlayerID, or null when they are not logged in.
    CContentPlayerState* GetPlayerState() const;
    // Null also when the player has no ship or is in no system.
    CContentPlayerState* GetPlayerStateInSpace() const;
    virtual void RemovePlayer(CMissionPlayer* player);
    virtual void RemovePlayerByID(GameClientID playerID);
    // The record with the lowest player id, or null.
    virtual CMissionPlayer* GetFirstPlayer() const;

    virtual StarSystemID GetTargetSystemID();
    virtual ConnectionType GetJumpPreference() const;
    // Replaces the path objectives of list by those of legs, inserted before *where, or at the
    // start of the list when where is null. False when the path starts within 1.0 of the old
    // one, which leaves the list as it is.
    virtual bool BuildPathObjectives(CSystemInfo const* system, std::list<NNPathLeg>* legs,
                                     MissionObjectiveList* list, int firstIDs, int legIDs,
                                     int targetIDs, WorldObjectID targetObjectID, int firstType,
                                     int legType, int targetType,
                                     std::list<CMissionObjective*>::iterator const* where);
    virtual bool FailOnPlayerDeath();
    virtual bool FailOnGroupMemberDeath(GameClientID memberID);
    virtual bool FailOnSoloPlayerDeath();
    virtual bool FailOnPlayerLeave();
    virtual bool FailOnGroupMemberLeave(GameClientID memberID);
    virtual void SetPlayer(GameClientID playerID);
    virtual void UpdateObjectiveTimer(pub::Controller::Message messageID, void const* messageParms);
    virtual void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms);
    // Removes every player, empties the tables of the mission and sets PendingDestroy.
    virtual void EndMission();
    virtual void OnMissionSucceed();
    virtual void OnMissionFail();
    // Reads [MsnLoot], [MsnSolar], [MsnShip], [MsnFormation], [MsnRandEnc], [ObjList],
    // [MetaBehavior], [Dialog], [Mission] and [NNObjective].
    virtual void LoadMission(INIReader* reader);
    virtual MissionState MissionStateFromName(char const* name);
    virtual char const* MissionStateToName(int state);
    // A jumper has come into its new system.
    virtual void OnNpcSystemEnter(pub::Controller::NpcSystemEnterMessage const& arrival);

    // "Player" is the player's ship. 0 when there is no such ship.
    WorldObjectID GetLabelShipID(FixedString<0x30> const& label);
    // The NPC with this nickname, else as FindFormationNpc.
    CContentNpcShip* FindNpcByName(FixedString<0x30> const& label);
    CContentNpcShip* FindNpcByNickname(FixedString<0x30> const& nickname);
    // The first live NPC of the [MsnShip] or [MsnFormation] with this name, else of the random
    // encounter formation.
    CContentNpcShip* FindFormationNpc(FixedString<0x30> const& label);
    // The first live NPC of the formation, or null.
    CContentNpcShip* FindRandEncFormationNpc(FixedString<0x30> const& label);
    // Looks for a ship, then a loot, then a solar.
    WorldObjectID GetLabelObjectID(FixedString<0x30> const& label);
    // Case-sensitive. 0 when the loot is not spawned.
    WorldObjectID GetLootID(FixedString<0x30> const& label) const;
    // Also finds a solar of the universe. 0 when it does not exist.
    WorldObjectID GetSolarID(FixedString<0x30> const& label) const;
    CContentNpcShip* FindNpcByID(WorldObjectID id);
    MissionLoot* FindLootByID(WorldObjectID spaceObjID);
    // The ship with this nickname in any record, or null.
    CMissionShip* FindMissionShip(FixedString<0x30> const& nickname);
    // Null when neither a mission ship nor a [MsnSolar] has this nickname.
    Costume* GetMissionCostume(FixedString<0x30> const& nickname);
    MissionSolar* FindSolarByID(WorldObjectID objID);
    // Empty when the object does not belong to the mission.
    FixedString<0x30> GetMissionObjectName(WorldObjectID objID);
    // Also adds the name to MarkObjNames or removes it. False when the object could not be
    // marked.
    bool MarkMissionObject(WorldObjectID objID, MarkObjMode mode, FixedString<0x30> name);
    MissionJumper* FindJumperNpc(FixedString<0x30> const& nickname);
    // Removes the object from every table of the mission, then tests whether the death of a
    // player fails the mission.
    void OnObjectDestroyed(ObjectDestroyedMessage const& destroyed);
    // The objectives are renumbered when a visible rep_inst objective names the new leader.
    void OnFormationLeaderChanged(pub::Controller::FormationLeaderChangedMessage const& changed);
    // Marks the NPC and adds it to the jumpers, its random encounter and LabelObjects.
    void OnNpcShipCreated(CContentNpcShip* npc);
    // Takes the jumpers out of the system when the player's ship jumps, or the one NPC that
    // jumped.
    void OnShipJump(WorldObjectID shipID);
    // Brings the waiting jumpers in when JumpDelay seconds have passed.
    void UpdateJumpers(float deltaTime);
    // Spawns the records of RespawnShips and RandEncRespawns and empties both lists. The hit
    // points are reset unless keepHitPoints is set.
    void RespawnMissionObjects(bool keepHitPoints);
    // Rebuilds RespawnShips, RandEncRespawns, RespawnSolars and VibeInfos from the live
    // objects.
    void SnapshotMissionObjects();
    // Only the solars of the player's system are included.
    void SnapshotVibeInfos();
    void ApplyVibeInfos();
    void SaveMission(FILE* file);
    void SaveRandEncs(FILE* file);
    // Resets the reader first.
    void LoadMissionSave(INIReader* reader);
    void LoadRandEncsSave(INIReader* reader);
    void LoadVibeInfos(INIReader* reader);
    // Compares the nickname of the record and of each of its ships. Null when there is none.
    MissionShipGroup* FindMissionShipGroup(FixedString<0x30> const& nickname);
    // False when one of the ships has no NPC.
    bool IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b);
    // Places the jumpers that jumped alone next to the object the player arrives at. The others
    // wait for the timer.
    void PlaceJumpersAtLaunch(pub::Controller::SystemEnterMessage const& systemEnter);
    // An arm without ships is removed.
    void RemoveRandEncMember(WorldObjectID objID);
    // The NPC itself is not deleted.
    void RemoveJumperNpc(WorldObjectID objID);
    // Only enabled encounters get the message.
    void NotifyRandEncs(pub::Controller::Message messageID, void const* messageParms);
    void AttachRandEncNpc(CContentNpcShip* npc);
    // Also applies the [Invulnerables] and [Decloaked] rows.
    void RegisterNpc(CContentNpcShip* npc);
    // Makes the object invulnerable when an [Invulnerables] row has the nickname.
    void ApplyInvulnerability(WorldObjectID objectID, FixedString<0x30> const& nickname);
    // Switches the cloak off when a [Decloaked] row has the nickname.
    void ApplyDecloak(WorldObjectID objectID, FixedString<0x30> const& nickname);
    bool HasObjectLabel(WorldObjectID objID, unsigned int labelID);
    void RemoveObjectLabels(WorldObjectID objID);
    // The objects with this label, in the order of their creation.
    std::vector<WorldObjectID> GetLabelledObjects(unsigned int labelID) const;

    // Changes the first objective with this nickname of every player. True when there was one.
    bool SetObjectiveVisible(unsigned int nicknameID, bool visible);
    // Objectives already sent also change on the client.
    void SetObjectiveState(unsigned int nicknameID, int state);
    // Also on the clients.
    void ClearObjectives();
    void HideAllObjectives();
    void RenumberAllObjectives();
    // Only the first visible objective has a number. A hidden objective gets index -1.
    void RenumberObjectives(GameClientID playerID);
    bool IsPlayerDocked(GameClientID playerID) const;
    // Spawns in the group's system, or in the player's without one. An unknown formation
    // cancels the group; a missing NPC or ship archetype skips one ship.
    void SpawnMissionShipGroup(MissionShipGroup const* group);
    // Spawns in the player's system, at an empty spot when the place is taken. False without a
    // player or system, or when CreateSolar fails.
    bool SpawnMissionSolarRecord(MissionSolar* solar);
    // Spawns in the player's system.
    void SpawnMissionLoot(MissionLoot* loot);
    // Spawns every [MsnSolar] with this name and returns the last result. placement may be
    // null.
    bool SpawnMissionSolar(FixedString<0x30> const& name, Transform const* placement);
    // Reset the solar spawn states before destroying mission objects in the player's system.
    void DestroyMissionObjects();

private:
    typedef std::multimap<ShipFormationID, CContentNpcShip*> FormationNpcs;

    void ResolveShipPlacement(MissionShipGroup const& group, float radius, Transform& placement);
    void SetInitialShipOrders(CMissionShip const& ship, ContentNpcShipParams& params);

    void SaveShipPlacement(MissionShipGroup& group, CContentNpcShip const* npc, CSystemInfo const* npcSystem,
                           CSystemInfo const* playerSystem, bool jumper);
    void SnapshotSingleShip(CContentNpcShip* npc, CSystemInfo const* playerSystem);
    void SnapshotEncounterShip(CContentNpcShip* npc);
    void SnapshotFormation(FormationNpcs const& formationNpcs, ShipFormationID formationRef,
                           CSystemInfo const* playerSystem);
    // Adds the attitudes of one object towards the player, the ships and solars of the mission
    // and SolarReps, for SolarReps in both directions.
    void SnapshotVibesOf(WorldObjectID objectID, FixedString<0x30> const& nickname,
                         StarSystemID systemID);
    void LoadSavedShip(INIReader* reader, std::vector<CMissionShip>& pendingShips,
                       MissionDirectiveList& objectiveList, MissionMetaBehaviorList& metaList);
    void LoadSavedEncounter(INIReader* reader, MissionDirectiveList& objectiveList);
    void LoadSavedWing(INIReader* reader, std::vector<CMissionShip>& pendingShips);

    void LoadMissionHeaderValues(INIReader* reader);
    // Reads a [MsnRandEnc] section.
    void LoadRandEnc(INIReader* reader);

    // Appends the state of the mission to the save, except while TriggerSavePending is set.
    void OnPlayerSave(pub::Controller::PlayerSaveMessage const& save);
    void OnPlayerLoad(pub::Controller::PlayerLoadMessage const& load);
    // Spawns the solars of RespawnSolars.
    void OnPlayerLaunch(pub::Controller::PlayerLaunchMessage const& launch);
    // The player has logged out or left the group.
    void OnPlayerLeft(GameClientID playerID);
    void OnGroupMemberJoined(GameClientID playerID);
    void OnAbortMission(pub::Controller::AbortMissionMessage const& abort);
    void OnDockEvent(pub::Controller::DockEventMessage const& dock);
    // Respawns the ships that SnapshotMissionObjects has recorded and restores the attitudes.
    void OnSpaceEnter(pub::Controller::SpaceEnterMessage const& spaceEnter);
    void OnSpaceExit(pub::Controller::SpaceExitMessage const& spaceExit);

public:
    ContentControllerID ControllerID;
    CContentPlayerState* PlayerState;                 // cached
    GameClientID PlayerID;
    unsigned int Reward;                              // cash, split over the group
    float HeartbeatInterval;
    // Set from Act_Save until the save is written. The save then holds [TriggerSave] instead of
    // the mission's scripts and objects.
    bool TriggerSavePending;
    bool PendingDestroy;

    std::list<MissionJumper> Jumpers;
    // The destination of the gate the player's ship jumped through.
    StarSystemID JumpSystemID = NO_SYSTEM_ID;
    WorldObjectID JumpGateID = NO_OBJECT_ID;
    // JumpPending: a jumper waits for the timer. JumpTimer: seconds since the player arrived,
    // -1 while idle.
    bool JumpPending;
    float JumpTimer;
    std::map<GameClientID, CMissionPlayer*> Players;

    FmtStr MissionTitle;
    FmtStr MissionOffer;
    // Also sent with the objectives.
    RmMissionType MissionType;

    bool Destroyed;
    float ObjectiveResendTimer;                       // seconds
    // Formations of random encounters to create again when the player enters space.
    std::list<MissionRandEncRespawn> RandEncRespawns;

    std::list<MissionRandEnc> RandEncs;

    // By SpaceObj id.
    std::map<WorldObjectID, CContentNpcShip*> NpcObjects;
    std::list<MissionShipGroup> MissionShips;
    std::list<MissionSolar> MissionSolars;
    std::list<MissionLoot> MissionLoots;
    // The players whose ship is docking or docked. The destruction of such a ship does not fail
    // the mission.
    std::vector<GameClientID> DockedPlayerIDs;
    // Label id -> SpaceObj id of each object with the label.
    std::multimap<unsigned int, WorldObjectID> LabelObjects;
    // By nickname id.
    std::map<unsigned int, MissionDirectiveList> ObjLists;
    // By nickname id.
    std::map<unsigned int, MissionMetaBehaviorList> MetaBehaviors;
    // By nickname id. Of two dialogs with one id the first is kept.
    std::map<unsigned int, MissionDialog> Dialogs;
    // [MsnShip] records to spawn again when the player enters space.
    std::list<MissionShipGroup> RespawnShips;
    // [MsnSolar] names to spawn again when the player launches.
    std::list<FixedString<0x30>> RespawnSolars;

    std::list<FixedString<0x30>> MarkObjNames;
    std::list<MissionInvulnerable> Invulnerables;
    std::list<FixedString<0x30>> DecloakedNames;

    // Attitudes to set again when the player enters space.
    std::vector<MissionVibeInfo> VibeInfos;
    // Reputations of solars that do not belong to the mission.
    std::vector<int> SolarReps;

    // The [NPC] blocks by nickname id.
    std::map<unsigned int, MsnNpc> MissionNpcs;

    // The npc_ship_file of [Mission].
    NpcShipArchMap NpcShipArchs;
    // Seconds the jumpers wait after the player has arrived.
    int JumpDelay;
};
