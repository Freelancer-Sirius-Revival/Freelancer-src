// The mission trigger conditions: one class per Cnd_* key of a mission ini [Trigger] section.
//
// A [Trigger] section has one condition; each class below names the messages it is tested on.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

class INIReader;
struct CMissionScript;

// The condition of one trigger.
class CCnd
{
public:
    explicit CCnd(CMissionScript* mission);
    virtual ~CCnd();

    virtual void Parse(INIReader& reader) = 0;
    // On activation of the trigger eventID is -1 and eventParms null.
    virtual bool Matches(pub::Controller::Message eventID, void const* eventParms) = 0;
    // Runs on activation and when the trigger is armed again.
    virtual void OnActivate();
    virtual void OnMissionEnd();
    virtual void Save(FILE* file);
    virtual void Load(INIReader* reader);

protected:
    CMissionScript* m_Mission;
};

// Cnd_BaseEnter (message BASE_ENTER) and Cnd_BaseExit (BASE_EXIT).
class CCndBaseEnter : public CCnd
{
public:
    explicit CCndBaseEnter(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    UniverseBaseID m_BaseID; // 0 matches any base
};

class CCndBaseExit : public CCnd
{
public:
    explicit CCndBaseExit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    UniverseBaseID m_BaseID;
};

// Cnd_CargoScanned: message CARGO_SCANNED.
class CCndCargoScanned : public CCnd
{
public:
    explicit CCndCargoScanned(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ScannerLabel;
    FixedString<0x30> m_ScannedLabel;
    WorldObjectID m_ScannerID;
    WorldObjectID m_ScannedID;
};

// Cnd_CharSelect: message GF_OBJ_SELECT.
class CCndCharSelect : public CCnd
{
public:
    explicit CCndCharSelect(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    BaseRoomID m_LocationID;
    FixedString<0x20> m_Character;
    UniverseBaseID m_BaseID;
};

// Cnd_CommComplete: message COMM_COMPLETE.
class CCndCommComplete : public CCnd
{
public:
    explicit CCndCommComplete(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_SourceLabel;  // optional
    VoiceLineID m_CommID;
};

// CCndCmpToPlane::m_Side, the "inside" / "outside" of the script line.
enum CndPlaneSide
{
    CND_PLANE_INSIDE = 0,
    CND_PLANE_OUTSIDE = 1
};

// Cnd_CmpToPlane: message HEARTBEAT.
class CCndCmpToPlane : public CCnd
{
public:
    explicit CCndCmpToPlane(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    float m_PlaneA;
    float m_PlaneB;
    float m_PlaneC;
    float m_PlaneD;
    CndPlaneSide m_Side;
    WorldObjectID m_ObjectID;
};

// Which destructions Cnd_Destroyed counts. SILENT and EXPLODE are compared with
// ObjectDestroyedMessage's Kind.
enum CndDestroyedMode
{
    CND_DESTROYED_SILENT = 0x0,
    CND_DESTROYED_EXPLODE = 0x1,
    CND_DESTROYED_ALL_IGNORE_LANDING = 0x3e6,   // any kind while the player has a ship; the default
    CND_DESTROYED_ALL = 0x3e7,                  // any kind
};

// Cnd_Destroyed: message OBJECT_DESTROYED.
class CCndDestroyed : public CCnd
{
public:
    explicit CCndDestroyed(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    int m_Count;
    int m_Needed;                // -1 waits for the last object of the label
    unsigned int m_Label;
    FixedString<0x30> m_KillerLabel; // optional
    WorldObjectID m_KillerObjID;
    CndDestroyedMode m_Mode;
};

// Cnd_DistCircle: message HEARTBEAT.
class CCndDistCircle : public CCnd
{
public:
    explicit CCndDistCircle(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    FixedString<0x30> m_CircleObj;
    WorldObjectID m_CircleObjID;
    Vector m_LastPosition;       // of the previous tick
    Vector m_CircleCenter;
    Vector m_Normal;             // axis of the circle
    float m_Radius;
    float m_PlaneOffset;         // -dot(m_Normal, position of the object)
};

// When the timer of Cnd_DistShip and Cnd_DistVec runs.
enum CndTickMode
{
    CND_TICK_ALWAYS = 0,
    CND_TICK_TOWARDS = 1,      // while the distance does not grow
    CND_TICK_AWAY = 2,         // while the distance does not shrink
};

// The distance and the timer of Cnd_DistShip and Cnd_DistVec. The condition matches when the
// timer has run out inside or outside the distance.
struct DistanceTimer
{
    void Reset();
    // True when the condition matches. A distance on the wrong side starts the timer again.
    bool Tick(float distanceSq, float deltaSeconds);
    void Save(FILE* file, char const* key) const;
    void Load(INIReader* reader, char const* key);

    float LimitSq = 0.0f;
    bool Inside = false;
    float TimeLeft = 0.0f;           // seconds
    float Interval = 0.0f;           // seconds
    CndTickMode Mode = CND_TICK_ALWAYS;
    float LastDistanceSq = 0.0f;     // of the last tick
};

// Cnd_DistShip: message HEARTBEAT.
class CCndDistShip : public CCnd
{
public:
    explicit CCndDistShip(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_ObjectA;
    FixedString<0x30> m_ObjectB;
    DistanceTimer m_Timer;
};

// Cnd_DistVec: message HEARTBEAT.
class CCndDistVec : public CCnd
{
public:
    explicit CCndDistVec(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    Vector m_Position;
    FixedString<0x30> m_ObjectLabel;
    DistanceTimer m_Timer;
};

// Cnd_DistVecLbl: message HEARTBEAT.
class CCndDistVecLbl : public CCnd
{
public:
    explicit CCndDistVecLbl(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

    // Every object in range advances the timer, every one outside resets it.
    bool MatchesAny(float deltaSeconds);
    // The timer runs only while every object is in range.
    bool MatchesAll(float deltaSeconds);

private:
    Vector m_Position;
    unsigned int m_Label;
    float m_DistanceSq;
    bool m_Inside;
    bool m_Any;
    float m_TickTimer;       // seconds left
    float m_TickInterval;    // seconds
};

// Cnd_EncLaunched: message ENCOUNTER_LAUNCHED, which carries a std::list of the launched
// encounter ids.
class CCndEncLaunched : public CCnd
{
public:
    explicit CCndEncLaunched(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_EncounterID;
};

// Cnd_HasMsn: message HEARTBEAT.
class CCndHasMsn : public CCnd
{
public:
    explicit CCndHasMsn(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    bool m_WantsNoMission;
};

// Cnd_HealthDec: message OBJECT_DAMAGED.
class CCndHealthDec : public CCnd
{
public:
    explicit CCndHealthDec(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_ObjectLabel;
    FixedString<0x30> m_AttackerLabel; // optional
    float m_Health;                // relative health, 0 to 1
    WorldObjectID m_ObjectID;
    WorldObjectID m_AttackerID;
};

// Cnd_InSpace: message HEARTBEAT.
class CCndInSpace : public CCnd
{
public:
    explicit CCndInSpace(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    bool m_InSpace;
};

// Cnd_InTradelane: message HEARTBEAT.
class CCndInTradelane : public CCnd
{
public:
    explicit CCndInTradelane(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_ObjectLabel;
    bool m_InLane;
};

// Cnd_InZone: message HEARTBEAT.
class CCndInZone : public CCnd
{
public:
    explicit CCndInZone(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    bool m_InZone;
    unsigned int m_ZoneFlags;    // Universe::ZONE_PROP_* mask
    FixedString<0x30> m_ObjectLabel;
};

// Cnd_JumpgateAct: message JUMPGATE_ACT.
class CCndJumpgateAct : public CCnd
{
public:
    explicit CCndJumpgateAct(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_Jumpgate;
    WorldObjectID m_GateID;
};

// Cnd_JumpInComplete: message JUMP_IN_COMPLETE.
class CCndJumpInComplete : public CCnd
{
public:
    explicit CCndJumpInComplete(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    StarSystemID m_SystemID; // 0 matches any system
};

// Cnd_LaunchComplete: message LAUNCH_COMPLETE.
class CCndLaunchComplete : public CCnd
{
public:
    explicit CCndLaunchComplete(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    FixedString<0x30> m_BaseObj;      // optional
    FixedString<0x30> m_ShipLabel;
    WorldObjectID m_BaseObjID;
    WorldObjectID m_ShipID;
};

// Cnd_LocEnter (message LOCATION_ENTER) and Cnd_LocExit (LOCATION_EXIT).
class CCndLocEnter : public CCnd
{
public:
    explicit CCndLocEnter(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    BaseRoomID m_LocationID;
    UniverseBaseID m_BaseID;
};

class CCndLocExit : public CCnd
{
public:
    explicit CCndLocExit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    BaseRoomID m_LocationID;
    UniverseBaseID m_BaseID;
};

// Cnd_LootAcquired: message LOOT_ACQUIRED.
class CCndLootAcquired : public CCnd
{
public:
    explicit CCndLootAcquired(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    unsigned int m_LootLabel;
    FixedString<0x30> m_ShipLabel;
    int m_Count;
    int m_Needed;                // -1 for every object of the label
};

// CCndMsnResponse::m_Response, the "accept" / "reject" of the script line.
enum CndMsnResponse
{
    CND_MSN_RESPONSE_ACCEPT = 0,
    CND_MSN_RESPONSE_REJECT = 1
};

// Cnd_MsnResponse: message MISSION_RESPONSE.
class CCndMsnResponse : public CCnd
{
public:
    explicit CCndMsnResponse(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    CndMsnResponse m_Response;
};

// A ship label and the system the ship was last seen entering or leaving.
struct NpcSystemEntry
{
    FixedString<0x30> Label;
    StarSystemID SystemID;
};

// Cnd_NPCSystemEnter: messages NPC_SYSTEM_ENTER, HEARTBEAT and NPC_SHIP_CREATED.
class CCndNpcSystemEnter : public CCnd
{
public:
    explicit CCndNpcSystemEnter(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    bool OnSystemEnter(pub::Controller::NpcSystemEnterMessage const& msg);
    void OnShipCreated(CContentNpcShip const* npc);
    // The condition matches after this time.
    void StartDelay(float seconds);

    std::list<NpcSystemEntry> m_Ships;       // always contains "Player"
    // The ships a loaded save still waits for. NPC_SHIP_CREATED removes the created ship.
    std::list<NpcSystemEntry> m_Awaited;
    std::list<NpcSystemEntry> m_Pending;     // working copy of m_Ships
    StarSystemID m_SystemID;
    bool m_AnySystem;
    bool m_DelayRunning;
    float m_DelayStart;                       // mission time
    float m_Delay;                            // seconds
};

// Cnd_NPCSystemExit: message NPC_SYSTEM_EXIT.
class CCndNpcSystemExit : public CCnd
{
public:
    explicit CCndNpcSystemExit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    std::list<NpcSystemEntry> m_Ships;
    std::list<NpcSystemEntry> m_Awaited;     // as in CCndNpcSystemEnter
    std::list<NpcSystemEntry> m_Pending;
    StarSystemID m_SystemID;
    bool m_AnySystem;
};

// Cnd_PlayerLaunch: message PLAYER_LAUNCH.
class CCndPlayerLaunch : public CCnd
{
public:
    explicit CCndPlayerLaunch(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
};

// Cnd_PlayerManeuver: message PLAYER_MANEUVER.
class CCndPlayerManeuver : public CCnd
{
public:
    explicit CCndPlayerManeuver(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    int m_BehaviorID;
    FixedString<0x30> m_TargetLabel; // optional
    bool m_Inverse;
    WorldObjectID m_TargetID;
};

// Cnd_PopUpDialog: message POP_UP_DIALOG.
class CCndPopUpDialog : public CCnd
{
public:
    explicit CCndPopUpDialog(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_ButtonMask; // a POP_UP_BUTTON_* flag
};

// Cnd_ProjHit: message OBJECT_DAMAGED.
class CCndProjHit : public CCnd
{
public:
    explicit CCndProjHit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_TargetLabel;
    FixedString<0x30> m_ShooterLabel;  // optional
    int m_Needed;
    WorldObjectID m_TargetID;
    WorldObjectID m_ShooterID;
    int m_Count;
};

// Cnd_ProjHitShipToLbl: message OBJECT_DAMAGED.
class CCndProjHitShipToLbl : public CCnd
{
public:
    explicit CCndProjHitShipToLbl(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    unsigned int m_TargetLabel;
    FixedString<0x30> m_ShooterLabel; // optional
    int m_Needed;
    WorldObjectID m_ShooterID;
    int m_Count;
};

// Cnd_RTCDone: message RTC_DONE.
class CCndRTCDone : public CCnd
{
public:
    explicit CCndRTCDone(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x80> m_RTCFile;
};

// Cnd_RumorHeard: message RUMOR_HEARD.
class CCndRumorHeard : public CCnd
{
public:
    explicit CCndRumorHeard(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    BaseRoomID m_LocationID;
    FixedString<0x20> m_Rumor;
    UniverseBaseID m_BaseID;
};

// Cnd_SpaceEnter (message SPACE_ENTER) and Cnd_SpaceExit (SPACE_EXIT).
class CCndSpaceEnter : public CCnd
{
public:
    explicit CCndSpaceEnter(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    StarSystemID m_SystemID;
};

class CCndSpaceExit : public CCnd
{
public:
    explicit CCndSpaceExit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    StarSystemID m_SystemID;
};

// Cnd_SystemEnter: message SYSTEM_ENTER.
class CCndSystemEnter : public CCnd
{
public:
    explicit CCndSystemEnter(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    StarSystemID m_FromSystemID; // optional
    StarSystemID m_SystemID;
};

// Cnd_SystemExit: message SYSTEM_EXIT.
class CCndSystemExit : public CCnd
{
public:
    explicit CCndSystemExit(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    StarSystemID m_SystemID;
    StarSystemID m_ToSystemID; // optional
};

// Cnd_TetherBroke: message TETHER_OBJECT.
class CCndTetherBroke : public CCnd
{
public:
    explicit CCndTetherBroke(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    FixedString<0x30> m_ShipA;
    FixedString<0x30> m_ShipB;
    bool m_Tethered;
    float m_DistanceSq;         // the tether breaks beyond this
    // Optional. Below this distance time counts only while the distance does not shrink.
    float m_InnerDistanceSq;
    float m_LastDistanceSq;         // of the last check
    float m_BreakDuration;         // seconds beyond the distance that break the tether
    float m_ElapsedBeyond;         // seconds
    float m_LastCheckTime;         // mission time
};

// -1 when one of the objects has no location.
double __cdecl GetObjectDistanceSq(WorldObjectID idA, WorldObjectID idB);

// Cnd_Timer: message HEARTBEAT. m_RunOnBase also counts the time while the player is docked.
class CCndTimer : public CCnd
{
public:
    explicit CCndTimer(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;
    void Save(FILE* file) override;
    void Load(INIReader* reader) override;

private:
    float m_Elapsed;
    float m_Duration;
    bool m_RunOnBase;
};

// Cnd_TLEntered: message TRADELANE_ENTER.
class CCndTlEntered : public CCnd
{
public:
    explicit CCndTlEntered(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_ShipLabel;
    FixedString<0x30> m_RingA;
    FixedString<0x30> m_RingB;
    WorldObjectID m_RingAID;
    WorldObjectID m_RingBID;
};

// Cnd_TLExited: message TRADELANE_EXIT.
class CCndTlExited : public CCnd
{
public:
    explicit CCndTlExited(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    FixedString<0x30> m_ShipLabel;
    FixedString<0x30> m_RingA;
    FixedString<0x30> m_RingB;     // optional
    WorldObjectID m_RingBID;
    WorldObjectID m_RingAID;   // 0 ("ANY") matches any ring
};

// Cnd_True: message HEARTBEAT; always matches.
class CCndTrue : public CCnd
{
public:
    explicit CCndTrue(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
};

// Cnd_WatchTrigger: message HEARTBEAT.
class CCndWatchTrigger : public CCnd
{
public:
    explicit CCndWatchTrigger(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;

private:
    unsigned int m_WatchedTriggerID;
    unsigned int m_WantedState;      // CreateID of ACTIVE, INACTIVE, COMPLETE, ON or OFF
};

// CCndWatchVibe::m_Compare, the fourth value of the script line.
enum CndVibeCompare
{
    CND_VIBE_LESS = 0,      // "lt", less or equal
    CND_VIBE_GREATER = 1,   // "gt", greater or equal
    CND_VIBE_EQUAL = 2      // "eq"
};

// Cnd_WatchVibe: message HEARTBEAT.
class CCndWatchVibe : public CCnd
{
public:
    explicit CCndWatchVibe(CMissionScript* mission);
    void Parse(INIReader& reader) override;
    bool Matches(pub::Controller::Message eventID, void const* eventParms) override;
    void OnActivate() override;

private:
    CndVibeCompare m_Compare;
    FixedString<0x30> m_ObjectA;
    FixedString<0x30> m_ObjectB;
    WorldObjectID m_ObjectAID;
    WorldObjectID m_ObjectBID;
    float m_Value;
};
