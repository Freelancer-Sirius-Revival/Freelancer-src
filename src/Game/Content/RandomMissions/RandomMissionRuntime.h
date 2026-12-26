// The parts the random mission runtime machine is built from: message types, name tables,
// triggers, the machine group, texts and objectives.
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionDB.h"
#include "Common/INIReader.h"
#include "Common/StateMachine.h"
#include "Server/Pub.h"

#include <vector>

enum RmFailReason : int;

class INIReader;

const int RM_TEXT_PARAM_NAME_COUNT = 15;
extern const RmNamedValue RM_TEXT_PARAM_NAMES[RM_TEXT_PARAM_NAME_COUNT];

// The values an offer can put into a text.
enum RmTextParam
{
    RM_TEXT_PARAM_NONE = 0,
    RM_TEXT_PARAM_OFFER_GROUP = 1,
    RM_TEXT_PARAM_HOSTILE_GROUP = 2,
    RM_TEXT_PARAM_BIG_SOLAR = 3,
    RM_TEXT_PARAM_OTHER_SOLAR = 4,
    RM_TEXT_PARAM_CRITICAL_LOOT = 5,
    RM_TEXT_PARAM_TARGET_FULL_NAME = 6,
    RM_TEXT_PARAM_REWARD_MONEY = 7,
    RM_TEXT_PARAM_FACTION_REWARD = 8,
    RM_TEXT_PARAM_FACTION_HIT = 9,
    RM_TEXT_PARAM_TIME_TO_RETURN_TO_BATTLE = 10,
    RM_TEXT_PARAM_MISSION_DIFFICULTY = 11,
    RM_TEXT_PARAM_OFFER_BASE = 12,
    RM_TEXT_PARAM_TARGET_ZONE = 13,
    RM_TEXT_PARAM_TARGET_SYSTEM = 14,
};

const int RM_COMM_TRIGGER_NAME_COUNT = 17;
extern const RmNamedValue RM_COMM_TRIGGER_NAMES[RM_COMM_TRIGGER_NAME_COUNT];

const int RM_COMM_TARGET_NAME_COUNT = 12;
extern const RmNamedValue RM_COMM_TARGET_NAMES[RM_COMM_TARGET_NAME_COUNT];

// When a comm sequence is sent.
enum RmCommTrigger
{
    RM_COMM_NONE = 0,
    RM_COMM_IN_SPACE_IN_SYSTEM = 1,
    RM_COMM_IN_SPACE_NOT_IN_SYSTEM = 2,
    RM_COMM_PRE_BATTLE_SPAWN_RANGE = 3,
    RM_COMM_KILLED_ALL_GOING_TO_MAIN = 4,
    RM_COMM_NOT_KILLED_ALL_GOING_TO_MAIN = 5,
    RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE = 6,
    RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE = 7,
    RM_COMM_FIRST_FRIENDLY_SPAWN = 8,
    RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN = 9,
    RM_COMM_FIRST_BIG_SHIP_SPAWN = 10,
    RM_COMM_LEFT_COMBAT_AREA = 11,
    RM_COMM_REENTERED_COMBAT_AREA = 12,
    RM_COMM_GLOBAL_SUCCESS = 13,
    RM_COMM_GLOBAL_FAIL_COMBAT_RANGE = 14,
    RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT = 15,
    RM_COMM_GLOBAL_FAIL_OTHER = 16,
};

// Who speaks or hears a comm sequence. The values up to RM_TARGET_FRIENDLY_SHIP speak, those
// from RM_TARGET_PLAYER on listen.
enum RmCommTarget
{
    RM_TARGET_NONE = 0,
    RM_TARGET_BASE = 1,
    RM_TARGET_BIG_SOLAR = 2,
    RM_TARGET_BIG_SHIP = 3,
    RM_TARGET_DEFENSIVE_SHIP = 4,
    RM_TARGET_FRIENDLY_SHIP = 5,
    RM_TARGET_PLAYER = 6,
    RM_TARGET_ALL_PLAYERS = 7,
    RM_TARGET_PLAYERS_IN_RANGE = 8,
    RM_TARGET_PLAYERS_OUT_OF_RANGE = 9,
    RM_TARGET_PLAYERS_IN_SYSTEM = 10,
    RM_TARGET_PLAYERS_OUT_OF_SYSTEM = 11,
};

extern const unsigned int RM_MSG_START_MACHINE;       // mission to machine
extern const unsigned int RM_MSG_MACHINE_STARTED;     // machine to mission
extern const unsigned int RM_MSG_MACHINE_SUCCEEDED;   // machine to mission
extern const unsigned int RM_MSG_MACHINE_FAILED;      // machine to mission, CRmMachineFailedMessage
extern const unsigned int RM_MSG_REFRESH_OBJECTIVES;
// CRmShipMessage. A group is reported when all its ships are destroyed, and when its last
// living target is.
extern const unsigned int RM_MSG_SHIP_DESTROYED;
extern const unsigned int RM_MSG_GROUP_DESTROYED;
extern const unsigned int RM_MSG_GROUP_TARGETS_DESTROYED;
extern const unsigned int RM_MSG_SOLAR_DESTROYED;         // CRmSolarMessage
// CRmLootMessage.
extern const unsigned int RM_MSG_CRITICAL_LOOT_SPAWNED;
extern const unsigned int RM_MSG_LOOT_DESTROYED;          // shot
extern const unsigned int RM_MSG_LOOT_PICKED_UP;           // ShipID is the ship of the new holder
extern const unsigned int RM_MSG_CRITICAL_LOOT_GONE;       // no critical loot is left in space
extern const unsigned int RM_MSG_LOOT_HOLDER_DOCKED;       // CRmLootPlayerMessage
extern const unsigned int RM_MSG_LOOT_DROPPED;            // ShipID is the ship of the old holder
extern const unsigned int RM_MSG_LOOT_LOST;               // vanished
extern const unsigned int RM_MSG_COUNTDOWN_TICK;          // updates the return-to-battle countdown
extern const unsigned int RM_MSG_SPAWN_GROUP;             // CRmSpawnGroupMessage
extern const unsigned int RM_MSG_CONVERSATION;           // CRmConversationMessage
extern const unsigned int RM_MSG_PLAYER_LEFT;             // CRmPlayerLeftMessage
extern const unsigned int RM_MSG_DROP_LOOT;               // ShipID is the ship of the holder

struct CContentPlayerState;

// CRmTriggerFiredMessage.
extern const unsigned int RM_MSG_TRIGGER_FIRED;

// A trigger sends it to its owner.
class CRmTriggerFiredMessage : public CStateMachineMessage
{
public:
    CRmTriggerFiredMessage(unsigned int cookie, bool final, unsigned int activator);
    CStateMachineMessage* Clone() const override;

    unsigned int Cookie;            // of the trigger
    bool Final;                    // the trigger will not fire again
    unsigned int Activator;         // a ship id, or the serial of a group
};

enum RmTriggerState
{
    RM_TRIGGER_IDLE = 0,
    RM_TRIGGER_ARMED = 1,
    RM_TRIGGER_FIRED = 2,
    RM_TRIGGER_REARM_WAIT = 3,
    RM_TRIGGER_DONE = 4,
};

// One-shot triggers are not armed again.
constexpr float RM_ONE_SHOT_REARM_DELAY = 1.0f;

// Sends a CRmTriggerFiredMessage to its owner once the condition that a subclass tests in
// OnArmed holds.
class CRmTrigger : public CStateMachineMessageHandler
{
public:
    CRmTrigger(unsigned int cookie, unsigned int ownerID, bool oneShot,
               float rearmDelay);

    bool OnStateEvent(const CSMEventData* event, const int& state) override;

    virtual void SetActivator(unsigned int activator);
    virtual bool OnIdle(const CSMEventData* event, const int& state);
    virtual bool OnArmed(const CSMEventData* event, const int& state) = 0;
    virtual bool OnFired(const CSMEventData* event, const int& state);
    virtual bool OnRearmWait(const CSMEventData* event, const int& state);
    virtual bool OnDone(const CSMEventData* event, const int& state);
    virtual void Fire();

private:
    unsigned int m_OwnerID;
    unsigned int m_Activator = 0;     // a ship id, or the serial of a group
    bool m_OneShot;                  // fires only once
    float m_RearmDelay;               // seconds until it is armed again; 0 for at once
    double m_LastFireTime = 0.0;      // game time
    unsigned int m_Cookie;            // tells the owner which trigger has fired
};

// Fires when a player's ship in the system comes within the radius.
class CRmProximityTrigger : public CRmTrigger
{
public:
    CRmProximityTrigger(unsigned int cookie, unsigned int ownerID, StarSystemID systemID,
                        const Vector& center, float radius,
                        const std::vector<CContentPlayerState*>* players);
    bool OnArmed(const CSMEventData* event, const int& state) override;

private:
    Vector m_Center;
    float m_RadiusSq;
    StarSystemID m_SystemID;
    const std::vector<CContentPlayerState*>* m_Players;  // of the runtime machine
};

class CRmTimerTrigger : public CRmTrigger
{
public:
    CRmTimerTrigger(unsigned int cookie, unsigned int ownerID, float delay);
    bool OnArmed(const CSMEventData* event, const int& state) override;

private:
    float m_Delay;
};

// Fires when no player's ship in the system is within the radius. The activator is one of the
// ships within 100 km, if any.
class CRmProximityLeaveTrigger : public CRmTrigger
{
public:
    CRmProximityLeaveTrigger(unsigned int cookie, unsigned int ownerID,
                             StarSystemID systemID, const Vector& center, float radius,
                             const std::vector<CContentPlayerState*>* players);
    bool OnArmed(const CSMEventData* event, const int& state) override;

private:
    Vector m_Center;
    float m_RadiusSq;
    StarSystemID m_SystemID;
    const std::vector<CContentPlayerState*>* m_Players;
};

// A state machine group with two kinds of machines: m_Machines stay until they are removed,
// m_MachinesOfState only until the next state change.
class CRmMachineGroup : public CStateMachineGroup
{
public:
    explicit CRmMachineGroup(IMessageRouter* router);
    ~CRmMachineGroup() override;

    // The machine is removed at the next state change.
    void AddMachineForState(CStateMachineMessageHandler* machine);
    // The machine stays until it is removed.
    void AddMachine(CStateMachineMessageHandler* machine);
    void RemoveMachine(unsigned int id);

protected:
    // Removes the m_MachinesOfState between the exit and the enter event.
    void HandleStateChange() override;

    std::vector<unsigned int> m_Machines;
    std::vector<unsigned int> m_MachinesOfState;
};

class CRmMachineFailedMessage : public CStateMachineMessage
{
public:
    explicit CRmMachineFailedMessage(RmFailReason reason);
    CStateMachineMessage* Clone() const override;

    RmFailReason Reason;
};

// A player has left the group.
class CRmPlayerLeftMessage : public CStateMachineMessage
{
public:
    explicit CRmPlayerLeftMessage(GameClientID playerID);
    CStateMachineMessage* Clone() const override;

    GameClientID PlayerID;
};

class IRmTextParamSource;

// A text with parameters: a string id and the values that Build puts into it.
struct CRmParamText
{
protected:
    FmtStr m_Text;
public:
    int StrID;
protected:
    std::vector<RmTextParam> m_Params;

public:
    CRmParamText();
    virtual ~CRmParamText();
    virtual void Parse(INIReader* reader, unsigned int index);
    // Builds the text once. source gives the values.
    virtual FmtStr* Build(IRmTextParamSource* source);
    virtual bool IsEmpty() const;

    const std::vector<RmTextParam>& GetParams() const { return m_Params; }
};

class CMissionObject;
class CMissionObjective;
class CRmRuntimeMachine;

// An objective of a random mission. The runtime machine makes a mission objective from it.
// The names are those of objective_text in VignetteParams.ini. BuildObjectives turns the pb_
// and mb_ keys into the kill objectives without that prefix, in the target or the ship
// component.
enum RmObjectiveKey
{
    RM_OBJ_GUIDE_TO_PRE_BATTLE = 1,
    RM_OBJ_GUIDE_TO_MAIN_BATTLE = 2,
    RM_OBJ_GUIDE_TO_MAIN_FROM_PRE = 3,            // shown as RM_OBJ_GUIDE_TO_MAIN_BATTLE
    RM_OBJ_KILL_BIG_SOLAR = 4,
    RM_OBJ_KILL_OTHER_SOLARS = 5,
    RM_OBJ_KILL_SHIPS = 6,                     // the ships that are not big ships
    RM_OBJ_KILL_BIG_SHIPS = 7,
    RM_OBJ_DONT_KILL_SHIPS = 8,
    RM_OBJ_RETURN_TO_BATTLE = 9,                // the countdown
    RM_OBJ_DESTROY_LOOT = 0xa,
    RM_OBJ_TRACTOR_LOOT = 0xb,
    RM_OBJ_RETURN_LOOT = 0xc,                  // to the dock of the offer base
    RM_OBJ_JETTISON_LOOT = 0xd,
    RM_OBJ_PB_KILL_SHIPS = 0x13,
    RM_OBJ_PB_KILL_BIG_SHIPS = 0x14,
    RM_OBJ_PB_DONT_KILL_SHIPS = 0x15,
    RM_OBJ_MB_KILL_SHIPS = 0x16,
    RM_OBJ_MB_KILL_BIG_SHIPS = 0x17,
    RM_OBJ_MB_DONT_KILL_SHIPS = 0x18,
};

enum RmObjectiveKind
{
    RM_OBJECTIVE_KIND_TEXT = 1,
    RM_OBJECTIVE_KIND_NAV_MARKER = 2,
    RM_OBJECTIVE_KIND_TARGETS = 3,
    RM_OBJECTIVE_KIND_COUNTDOWN = 4,
};

class CRmObjective : public CRmParamText
{
public:
    CRmObjective() = default;

    virtual CRmObjective* Clone() const;
    virtual RmObjectiveKind GetType() const;
    // A null machine is allowed only when the text has no parameters.
    virtual CMissionObjective* CreateMissionObjective(CMissionObject* mission,
                                                      CRmRuntimeMachine* machine);
    virtual bool GetPosition(Vector* out);
    virtual void SetPosition(Vector position);
    virtual bool GetSystemID(StarSystemID* out);

    void SetObjectiveType(int value) { m_ObjectiveType = value; }

private:
    // The Type of the mission objective that is built.
    int m_ObjectiveType =
        OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED;
public:
    int Key = 0;
private:
};

class CRmObjectiveNavMarker : public CRmObjective
{
public:
    CRmObjectiveNavMarker() = default;
    explicit CRmObjectiveNavMarker(const CRmParamText* source);

    // The marker is part of the text and is built with it only once.
    FmtStr* Build(IRmTextParamSource* source) override;
    CRmObjective* Clone() const override;
    RmObjectiveKind GetType() const override;
    bool GetPosition(Vector* out) override;
    void SetPosition(Vector position) override;
    bool GetSystemID(StarSystemID* out) override;
    virtual void SetMarker(StarSystemID systemID, int value, Vector position);

protected:
    StarSystemID m_MarkerSystemID = NO_SYSTEM_ID;
    int m_MarkerValue = 0;
    Vector m_MarkerPosition = {};
};

struct CContentPlayerState;
class CRmRecordList;

class CRmObjectiveTargets : public CRmObjectiveNavMarker
{
public:
    explicit CRmObjectiveTargets(const CRmParamText* source);

    // Without a nav marker.
    FmtStr* Build(IRmTextParamSource* source) override
    {
        return CRmParamText::Build(source);
    }
    CRmObjective* Clone() const override;
    RmObjectiveKind GetType() const override;
    // Moves the marks of the players from the old objects to the new ones.
    virtual void SetTargets(const std::vector<WorldObjectID>& ids,
                            std::vector<CContentPlayerState*>* players, StarSystemID systemID,
                            Vector position);
    // Marks only living objects with one of the flags.
    virtual void SetTargetRecords(const CRmRecordList* records,
                                  std::vector<CContentPlayerState*>* players,
                                  unsigned int mask, StarSystemID systemID, Vector position);

    // Removes the remaining marks. The mission calls it at its end, because the objective can
    // outlive the player list.
    void ClearTargets();

    const std::vector<WorldObjectID>& GetIDs() const { return m_IDs; }

private:
    std::vector<WorldObjectID> m_IDs;
    // The players the objects are marked for.
    std::vector<CContentPlayerState*>* m_Players = nullptr;
};

// The time a player has left to return to the combat area.
class CRmObjectiveCountdown : public CRmObjectiveNavMarker
{
public:
    // The copy is a plain CRmObjective: it keeps the text that was built, but has no marker or
    // time.
    CRmObjective* Clone() const override
    {
        return CRmObjective::Clone();
    }
    // The seconds come after the optional marker.
    FmtStr* Build(IRmTextParamSource* source) override;
    RmObjectiveKind GetType() const override;
    bool GetPosition(Vector* out) override;
    // A position near the origin keeps the old marker.
    virtual void SetCountdown(int seconds, StarSystemID systemID, int value,
                              Vector position);

private:
    int m_Seconds = 0;
};
