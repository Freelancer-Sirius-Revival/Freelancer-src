// The random mission runtime machine: it runs one offer of a DestroyMission. Its three
// sub-machines keep the records of the solars, ships and loot that it created.
//
// Retail: Content.dll.

#pragma once

#include "Missions/MissionObject.h"
#include "RandomMission.h"
#include "RandomMissionOffer.h"
#include "RandomMissionRuntime.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

class CContentNpcShip;
class CObjListStayInRange;
class CRandomMissionObject;
struct CContentPlayerState;
struct LootAcquiredMessage;

class CRmSolarMessage : public CStateMachineMessage
{
public:
    CRmSolarMessage(unsigned int type, WorldObjectID objectID);
    CStateMachineMessage* Clone() const override;

    WorldObjectID ObjectID;
};

class CRmLootMessage : public CStateMachineMessage
{
public:
    CRmLootMessage(unsigned int type, WorldObjectID objectID, WorldObjectID shipID);
    CStateMachineMessage* Clone() const override;

    WorldObjectID ObjectID;
    // The ship for pickup and drop, the ship or killer for critical loot that is gone, else 0.
    WorldObjectID ShipID;
};

// RM_MSG_LOOT_HOLDER_DOCKED.
class CRmLootPlayerMessage : public CStateMachineMessage
{
public:
    CRmLootPlayerMessage(unsigned int type, WorldObjectID objectID, WorldObjectID shipID,
                         UniverseBaseID baseID);
    CStateMachineMessage* Clone() const override;

    WorldObjectID ObjectID;
    WorldObjectID ShipID;
    UniverseBaseID BaseID;
};

class CRmShipMessage : public CStateMachineMessage
{
public:
    CRmShipMessage(unsigned int type, unsigned int group, WorldObjectID objectID);
    CStateMachineMessage* Clone() const override;

    unsigned int Group;                             // serial of the ship group
    WorldObjectID ObjectID;
};

// RM_MSG_SPAWN_GROUP; Cookie is the serial of the ship group.
class CRmCookieMessage : public CStateMachineMessage
{
public:
    explicit CRmCookieMessage(unsigned int cookie);
    CStateMachineMessage* Clone() const override;

    unsigned int Cookie;
};

// RM_MSG_CONVERSATION. The message owns its conversation.
class CRmConversationMessage : public CStateMachineMessage
{
public:
    // Copies source.
    explicit CRmConversationMessage(CRmConversationBase* source);
    // Shares the conversation; Clone gives its copy one of its own.
    CRmConversationMessage(CRmConversationMessage const& other) = default;
    CRmConversationMessage& operator=(CRmConversationMessage const&) = delete;
    ~CRmConversationMessage() override;
    CStateMachineMessage* Clone() const override;

    CRmConversationBase* Conversation;
};

enum RmRecordState
{
    RM_RECORD_ANY = 0,
    RM_RECORD_ALIVE = 2,
    // Loot is in this state when it was shot or has vanished.
    RM_RECORD_DESTROYED = 3,
    // Loot that a player has picked up.
    RM_RECORD_TRACTORED = 4,
};


// The record of a spawned object.
class CRmSpawnRecord
{
public:
    CRmSpawnRecord();
    virtual ~CRmSpawnRecord();

    bool Hostile = true;
    FixedString<0x30> Name;
    RmRecordState State = RM_RECORD_ALIVE;
    unsigned int Flags = 0;                         // RmRecordFlags
    // Towards the players.
    float Attitude = NO_ATTITUDE;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    // Only for ships.
    CContentNpcShip* NpcShip = nullptr;
    std::vector<RmLootSpawn> Loot;
};

class CRmSolarRecord : public CRmSpawnRecord
{
public:
    RmSolarType SolarType = RM_SOLAR_NONE;
    int Reputation = -1;
};

class CRmShipRecord : public CRmSpawnRecord
{
public:
    // Only the first ship of a group with a target is RM_SHIP_KIND_BIG.
    RmShipKind Kind = RM_SHIP_KIND_NONE;
    unsigned int Group = 0;                         // serial of the group
};

class CRmLootRecord : public CRmSpawnRecord
{
public:
    // The object the loot came from.
    WorldObjectID ParentID = NO_OBJECT_ID;
    int Units = 0;                                  // that nobody has picked up
    RmLootKind Kind = RM_LOOT_NONE;
    RmCriticalLootMode CriticalLootMode = RM_CRITICAL_LOOT_NONE;
    GameClientID HolderID = NO_CLIENT_ID;           // player id, 0 for nobody
    unsigned short CargoSlot = 0;
    // Known once the loot is picked up.
    TradeGoodID GoodID = NO_GOOD_ID;
};

// Does not own the records.
class CRmRecordList
{
public:
    // Null for id 0.
    virtual CRmSpawnRecord* FindByID(WorldObjectID id);
    // Compares case-sensitively.
    virtual CRmSpawnRecord* FindByName(FixedString<0x30> name);

    std::list<CRmSpawnRecord*> Records;
};

// The records of a sub-machine, which it owns. Its queries return lists that do not.
class CRmOwnedRecordList : public CRmRecordList
{
public:
    CRmOwnedRecordList() = default;
    CRmOwnedRecordList(CRmOwnedRecordList const&) = delete;
    CRmOwnedRecordList& operator=(CRmOwnedRecordList const&) = delete;
    ~CRmOwnedRecordList();
};

class CRmSubMachine : public CStateMachineMessageHandler
{
public:
    explicit CRmSubMachine(unsigned int ownerID);

    // Public because SendImmediateMessage is protected.
    void SendToOwner(CStateMachineMessage* message);

    unsigned int GetOwnerID() const { return m_OwnerID; }

private:
    unsigned int m_OwnerID;
};

class CRmSolarMachine : public CRmSubMachine
{
public:
    explicit CRmSolarMachine(unsigned int ownerID);

    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // RM_SOLAR_NONE, RM_RECORD_ANY and mask 0 match everything.
    CRmRecordList Query(RmSolarType kind, RmRecordState state, unsigned int mask);

    CRmOwnedRecordList Records;
};

class CRmShipMachine : public CRmSubMachine
{
public:
    explicit CRmShipMachine(unsigned int ownerID);

    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // A value of 0 matches everything.
    CRmRecordList Query(RmShipKind kind, RmRecordState state, unsigned int mask);
    // Empty for the group -1.
    CRmRecordList QueryGroup(unsigned int group);

    CRmOwnedRecordList Records;
};

class CRmLootMachine : public CRmSubMachine
{
public:
    explicit CRmLootMachine(unsigned int ownerID);

    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // A value of 0 matches everything.
    CRmRecordList Query(RmCriticalLootMode criticalLootMode, RmLootKind kind,
                        WorldObjectID parentID, RmRecordState state, GameClientID holderID);

    CRmOwnedRecordList Records;

private:
    // Takes the loot from its holder and creates it again next to the ship. It keeps its record.
    void DropLoot(CRmLootMessage const& drop);
    void OnObjectDestroyed(ObjectDestroyedMessage const& destroyed);
    void OnLootAcquired(LootAcquiredMessage const& acquired);
    // Reports to the owner when record was the last critical loot in space.
    void ReportCriticalLootGone(CRmLootRecord const* record, WorldObjectID shipID);
    void OnDockEvent(pub::Controller::DockEventMessage const& dock);
    void OnSystemUnloaded(StarSystemID systemID);
};

// Fires when at most this many hostile ships are alive.
class CRmShipCountTrigger : public CRmTrigger
{
public:
    CRmShipCountTrigger(unsigned int cookie, unsigned int ownerID, CRmRecordList* records,
                        int threshold);

    bool OnArmed(CSMEventData const* event, int const& state) override;
    virtual int CountAlive() const;

private:
    CRmRecordList* m_Records;                         // of the ship machine
    int m_Threshold;
};

// Fires when a ship of one kind has at most this percentage of its health.
class CRmShipHealthTrigger : public CRmTrigger
{
public:
    CRmShipHealthTrigger(unsigned int cookie, unsigned int ownerID, CRmRecordList* records,
                         int threshold, RmShipKind kind);

    bool OnArmed(CSMEventData const* event, int const& state) override;
    // In percent; -1 when no ship of the kind is alive.
    virtual int GetLowestHealth();

private:
    CRmRecordList* m_Records;                         // of the ship machine
    int m_Threshold;
    RmShipKind m_Kind;
};

// The size of the mission area around the target and the main battle: no other ships appear in
// it, the loss of a player's ship counts there, and the players in it get the flag of the area
// after a success.
constexpr float RM_AREA_RANGE = 10000.0f;

// Keeps NPCs within [RandomMission] npc_leash_range of the centre of their group or of the main
// battle.
RefHandle<CObjListStayInRange> MakeRmStayInRange(Vector const& center);

class CRmRuntimeMachine : public CRmMachineGroup, public IRmTextParamSource
{
public:
    explicit CRmRuntimeMachine(CRmOffer* offer);
    ~CRmRuntimeMachine() override;

    virtual void Shutdown();
    // The system of the first active objective that has one, else the system of the offer.
    virtual StarSystemID GetSystemID();
    virtual CRmSpawnRecord* FindSolarByName(FixedString<0x30> name) const;
    virtual CRmSpawnRecord* FindShipByName(FixedString<0x30> name) const;
    // Sets the speaker of the line, or its listeners.
    virtual bool ResolveLine(bool speaker, CRmLine* line, CContentPlayerState const* player);
    // A mission that has ended is not saved.
    virtual bool CanSave() const;
    virtual bool OnIdle(CSMEventData const* event, int const& state);
    virtual bool OnWaitStart(CSMEventData const* event, int const& state);
    virtual bool OnStarted(CSMEventData const* event, int const& state);
    // Only for the players in this machine's system.
    virtual void RefreshObjectives();
    virtual void SendPlaceholderObjectives();
    virtual void UpdatePlayerObjectives(GameClientID playerID);
    // The path to the first objective.
    virtual bool UpdatePathObjectives(CMissionPlayer* player, bool* changed);
    // The text of the path objectives, one of three per machine type. 0 for another type.
    int DrawPathTextID() const;
    // The two halves of ResolveLine. False when nobody fits.
    bool ResolveSpeaker(CRmLine* line) const;
    bool ResolveListeners(CRmLine* line, CContentPlayerState const* player);
    virtual void OnPlayerJoined(GameClientID playerID);
    virtual void SetPlayerAttitudes(CContentPlayerState const* player);
    virtual void SpawnSolars(std::list<RmSolarSpawn> const* solars);
    virtual bool SpawnSolar(RmSolarSpawn const* solar);
    // notFirst: the group is not the first of its component.
    virtual bool SpawnShipGroup(RmShipGroup* group, bool notFirst);
    virtual bool SpawnLoot(RmLootSpawn* loot);
    // The loot is created at the destroyed object.
    virtual void SpawnRecordLoot(CRmSpawnRecord* record);
    virtual void OnSucceeded() = 0;

    std::vector<CContentPlayerState*>* GetMissionPlayers() const;
    std::map<GameClientID, CContentPlayerState*>* GetMissionPlayerMap() const;

protected:
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

    // Takes the objective over and builds the mission objective from it.
    void AddObjective(int key, CRmObjective* objective);
    void InsertObjective(int key, CRmObjective* objective,
                         std::vector<CRmObjective*>::iterator where);
    // False without an objective of this key.
    bool RebuildObjective(int key);
    // The objective is not freed. False without an objective of this key.
    bool RemoveObjective(int key);
    std::vector<CRmObjective*>::iterator FindObjective(int key);
    bool HasObjective(int key);

    // The place of the entry in m_Objectives, which has a path objective in front when there is
    // a path.
    std::list<CMissionObjective*>::iterator ObjectiveListPosition(
        std::vector<CRmObjective*>::iterator where);

private:
    // Everything but the position and the directives.
    void FillShipParams(RmShipGroup const& group, CRmShipSpawn const& ship,
                        ContentNpcShipParams* params);
    // The object is not known yet.
    CRmShipRecord MakeShipRecord(RmShipGroup const& group, CRmShipSpawn const& ship);
    // Completes the records with the created ships, sets the pilots' jobs and copies the records
    // to the ship machine. Both lists have the same order.
    void AddSpawnedShips(std::vector<CRmShipRecord>* records,
                         std::list<CContentNpcShip*> const& created);
    void SetSpawnedAttitudes(std::vector<CRmShipRecord> const& records);

protected:
    CRmSolarMachine* m_Solars = nullptr;              // owned by the group
    CRmShipMachine* m_Ships = nullptr;                // owned by the group
    CRmLootMachine* m_Loot = nullptr;                 // owned by the group
    // Built from m_ActiveObjectives, in the same order, after the path objectives.
    MissionObjectiveList m_Objectives;
    std::vector<CRmObjective*> m_ActiveObjectives;
    CRandomMissionObject* m_Mission;
    RefHandle<CRmOffer> m_Offer;
    Vector m_Position = {};                           // centre of the mission area
    // The comm sequences for the first ship of each kind are sent only once.
    bool m_DefensiveShipSpawnSent = false;
    bool m_BigShipSpawnSent = false;
    bool m_FriendlySpawnSent = false;
    // From here on docking fails the mission in single player.
    bool m_AreaReached = false;
    RmFailReason m_FailReason = RM_FAIL_UNKNOWN_0;
};

// The seconds that a player has to return to the combat area ([RandomMission]
// return_to_battle_time_sp and _mp of decomp_extended.ini).
float GetRmReturnToBattleTime();

// The states of the runtime and the vignette machine. State 4 does not exist.
enum RmMachineState
{
    RM_STATE_IDLE = 0,
    RM_STATE_WAIT_START = 1,
    RM_STATE_STARTED = 2,
    RM_STATE_START = 3,
    RM_STATE_SUCCEEDED = 5,
    RM_STATE_FAILED = 6,
    RM_STATE_DONE = 7,
    RM_STATE_PRE_BATTLE = 8,
    RM_STATE_TARGET_BATTLE = 9,
    RM_STATE_APPROACH_MAIN = 10,
    RM_STATE_MAIN_BATTLE = 11,
    RM_STATE_CRITICAL_LOOT = 12,
};

class CRmVignetteMachine : public CRmRuntimeMachine
{
public:
    explicit CRmVignetteMachine(CRmVignetteOffer* offer);
    ~CRmVignetteMachine() override;

    bool GetTextParam(RmTextParam param, FmtStr* out) override;

    // Ends the encounter: the ships and solars stay as ordinary objects, the critical loot is
    // destroyed.
    void Shutdown() override;
    // Shows the reward. Players near the mission area get a timer for it.
    void OnSucceeded() override;
    // Also takes the critical loot from the players.
    virtual void UnmarkObjects(std::vector<CContentPlayerState*> const& players);

protected:
    bool OnStateEvent(CSMEventData const* event, int const& state) override;

private:
    // One function per state.
    bool HandleAnyState(CSMEventData const* event);
    bool HandleStart(CSMEventData const* event);
    bool HandlePreBattle(CSMEventData const* event);
    bool HandleTargetBattle(CSMEventData const* event);
    bool HandleApproachMain(CSMEventData const* event);
    bool HandleMainBattle(CSMEventData const* event);
    bool HandleCriticalLoot(CSMEventData const* event);
    bool HandleSucceeded(CSMEventData const* event);
    bool HandleFailed(CSMEventData const* event);
    bool HandleDone(CSMEventData const* event);

    // The ships are no longer targets, and their marks are removed.
    void ClearShipTargets();
    void ClearSolarTargets();
    // Spawns the group, unless it was spawned before, and prepares the triggers for the next
    // one. cookie goes to those triggers.
    void SpawnGroupWithTriggers(unsigned int serial, CRmShipComponent* component,
                                unsigned int cookie);
    // Removes the kill objective once no target ship of this kind is left.
    void OnFlaggedShipsLost(WorldObjectID objectID);
    bool HasTargetObjectives();
    bool HasLootObjective();
    void SendSystemConversations(GameClientID playerID, StarSystemID systemID);
    // Adds or extends the kill objective for the targets of a spawned group.
    void MarkGroupTargets(CRmRecordList const* members, CRmObjectiveMap* map);
    bool IsMissionPlayer(GameClientID playerID) const;
    // Removes the countdown when nothing else is active. False while another objective is.
    bool DropLoneCountdown();
    // Removes the countdown, which belongs to no objective map, and deletes it.
    void DeleteCountdown();
    // The fired message of the trigger with this cookie, else null. A trigger that fires only
    // once is removed.
    CRmTriggerFiredMessage const* TakeFiredTrigger(CSMEventData const* event, unsigned int cookie);
    // Until the state changes, watches for a player who comes within radius of center.
    void WatchApproach(unsigned int cookie, Vector const& center, float radius);
    // Until the state changes, watches for the players leaving the combat area around center.
    void WatchLeave(unsigned int cookie, Vector const& center);
    // The holder drops the loot.
    void SendDropLoot(CRmLootRecord const* record);

    void OnCriticalLootSpawned(WorldObjectID lootID);
    void OnPlayerShipDestroyed(ObjectDestroyedMessage const* destroyed);
    void OnLeftCombatArea(CRmTriggerFiredMessage const* fired, unsigned int reenterCookie,
                          unsigned int countdownCookie);
    void OnReenteredCombatArea(CRmTriggerFiredMessage const* fired, unsigned int leaveCookie);
    void OnReturnCountdownOver(CRmTriggerFiredMessage const* fired);
    void OnReturnCountdownTick();
    void OnTargetBattleOver();
    // The ships of the target battle fly to the main battle.
    void SendShipsToMainBattle();
    void OnSolarDestroyedOnApproach(WorldObjectID solarID);
    void OnCriticalLootPickedUp(CRmLootMessage const* picked);
    void OnCriticalLootDropped(WorldObjectID lootID);
    void OnCriticalLootDestroyed(CRmLootMessage const* destroyed);
    // The loot no longer exists, although nobody destroyed it.
    void OnCriticalLootLost(WorldObjectID lootID);
    void OnCriticalLootHolderDocked(CRmLootPlayerMessage const* docked);
    // Shows the objective when a target solar of this type is left.
    void AddSolarObjective(RmSolarType type, RmObjectiveKey key);
    void StartMainBattle(unsigned int nextGroupCookie);
    void OnMainBattleSolarDestroyed(WorldObjectID solarID);

    // The area triggers use it, with a margin ([RandomMission] combat_area_margin). It is
    // larger from the end of the target battle to the main battle. HandleStart sets it.
    float m_AreaRadius = 0.0f;
    // The game time at which the players left the combat area; -1 while they are in it.
    float m_LeftAreaTime = -1.0f;
    RefHandle<CRmVignetteOffer> m_VignetteOffer;
};

// False, with *out null, when the offer has no machine type.
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out);
