// The guide classes CreateGuide builds. Only the files of this folder use them.
//
// Retail: Content.dll.

#pragma once

#include "Guides.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObject.h"
#include "Missions/ObjListDirective.h"

#include <list>
#include <vector>

class CObjListDirective;
struct EquipDesc;
struct EquipDescVector;
struct LootAcquiredMessage;
struct PatrolPath;

// Squared distance to a trade lane from which a fleeing trader heads for the lane, and from
// which a fleeing patrol heads for its path point.
extern float g_GuideLaneEntryRangeSquared;
// A flee point lies at most this far from the ship.
constexpr double FLEE_POINT_DISTANCE = 10000.0;
extern float g_PatrolScanMinAttitude;
extern float g_PatrolScanMaxAttitude;
// A ship of this class does not lead its target to a lane entry.
extern unsigned int g_GuideLargeShipsClass;

Vector GetShipPosition(CContentNpcShip* ship);

// A guide that goes back and forth between two objects.
class CTargetGuide : public CContentGuide
{
public:
    explicit CTargetGuide(CGuideDesc const* desc);
    CTargetGuide(CTargetGuide const& other) = default;

    void Reset() override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    // The base pointers can be null; outDestinationBase is filled only together with
    // outOriginBase.
    void GetTargets(unsigned int* outOriginID, unsigned int* outDestinationID,
                    CContentBase** outOriginBase, CContentBase** outDestinationBase) override;

    virtual void SwapTargets();
    // Gives the ship a delay of 20 to 30 seconds as its only directive.
    virtual void IssueDelayDirective();
    virtual void IssueLaunchDirective();
    // Docks at m_DestinationID.
    virtual void IssueDockDirective();

private:
    unsigned int m_OriginID = 0;
protected:
    unsigned int m_DestinationID = 0;
private:
    CContentBase* m_OriginBase = nullptr;
    CContentBase* m_DestinationBase = nullptr;
};

// The ship waits.
class CNothingGuide final : public CTargetGuide
{
public:
    explicit CNothingGuide(CGuideDesc const* desc);
    CNothingGuide(CNothingGuide const& other) = default;
    ~CNothingGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void OnDirectivesDone() override;

private:
    RefHandle<CObjListDirective> m_DelayDirective;
};

enum GuideRouteType
{
    GUIDE_ROUTE_TRADE = 1,
    GUIDE_ROUTE_PATROL = 2,
    GUIDE_ROUTE_CARGO_SCAN = 3
};

// The state of a route or of the cargo scanner.
enum GuideRouteStatus
{
    GUIDE_ROUTE_IDLE = 0,         // the scanner has no target
    GUIDE_ROUTE_BUSY = 1,
    GUIDE_ROUTE_INACTIVE = 2,     // the scanner is off, or the patrol is not under way
    GUIDE_ROUTE_FINISHED = 3
};

// The base of the routes has no virtual destructor, so a guide deletes its route through the
// derived class.
class CGuideRoute
{
public:
    virtual CGuideRoute* Clone() = 0;
    virtual GuideRouteType GetType() = 0;
    virtual GuideRouteStatus GetStatus() = 0;
    // Only the cargo scanner uses the message.
    virtual GuideRouteStatus HandleEvent(pub::Controller::Message msgID, void const* parms);
    // Appends the next directives to *out.
    virtual GuideRouteStatus Update(std::list<CObjListDirective*>* out) = 0;
    virtual void SetShip(CContentNpcShip* ship);

protected:
    CContentNpcShip* m_Ship = nullptr;

protected:
    CGuideRoute() = default;
    CGuideRoute(CGuideRoute const& other) = default;
    ~CGuideRoute() = default;
};

// The steps of CTradeRoute::Update.
enum TradeRouteState
{
    TRADE_ROUTE_START = 0,          // finds the way from the ship's position
    TRADE_ROUTE_GOTO = 1,           // flies to a point; the next part starts there
    TRADE_ROUTE_DOCK = 2,           // enters a trade lane
    TRADE_ROUTE_FORMATION_WAIT = 3,  // waits for ships that are still in the lane
    TRADE_ROUTE_DONE = 4
};

// The way to within m_Range of m_Center.
class CTradeRoute final : public CGuideRoute
{
public:
    CTradeRoute() = default;
    CTradeRoute(CTradeRoute const& other) = default;
    ~CTradeRoute() = default;

    CGuideRoute* Clone() override;
    GuideRouteType GetType() override;
    GuideRouteStatus GetStatus() override;
    GuideRouteStatus Update(std::list<CObjListDirective*>* out) override;

    // Adds a delay of one second while another ship of the formation is in a trade lane.
    bool AddFormationWaitDirective(std::list<CObjListDirective*>* out);

private:
    friend class CTradeGuide;

    // The next part of the way from start to the target. Without one the route is done.
    void AddPathDirectives(Vector const& start, std::list<CObjListDirective*>* out);

    TradeRouteState m_State = TRADE_ROUTE_START;
    Vector m_Center = {};
    float m_Range = 0.0f;                          // radius of the target + 3000
};

// The steps of CTradeGuide::Start.
enum TradeGuideState
{
    TRADE_GUIDE_ROUTE = 0,        // flies to the destination
    TRADE_GUIDE_DOCK = 1,         // asks to dock
    TRADE_GUIDE_DOCKING = 2,      // waits on the base; without a dock turns back at once
    TRADE_GUIDE_LAUNCH = 3        // launches and flies back
};

// Flies between two bases and carries a good each way.
class CTradeGuide final : public CTargetGuide
{
public:
    explicit CTradeGuide(CGuideDesc const* desc);
    CTradeGuide(CTradeGuide const& other);
    ~CTradeGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone() override;
    void SetShip(CContentNpcShip* ship) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    void SwapTargets() override;

    virtual unsigned int GetTradeGood();
    virtual unsigned int GetReturnGood();

private:
    TradeGuideState m_State = TRADE_GUIDE_ROUTE;
    CTradeRoute* m_Route = nullptr;
    unsigned int m_TradeGood = 0;                  // goes to the destination
    unsigned int m_ReturnGood = 0;                 // comes back from it
};

// The steps of CPatrolRoute::Update.
enum PatrolRouteState
{
    PATROL_ROUTE_START = 1,       // gives the ship the next point
    PATROL_ROUTE_GOTO = 2,        // flies to it
    PATROL_ROUTE_FLEE = 3,        // has given the ship a flee point; goes on as PATROL_ROUTE_GOTO
    PATROL_ROUTE_DONE = 4
};

// The way of a patrol along its zone path.
class CPatrolRoute final : public CGuideRoute
{
public:
    CPatrolRoute() = default;
    CPatrolRoute(CPatrolRoute const& other) = default;
    ~CPatrolRoute() = default;

    CGuideRoute* Clone() override;
    GuideRouteType GetType() override;
    GuideRouteStatus GetStatus() override;
    GuideRouteStatus Update(std::list<CObjListDirective*>* out) override;
    virtual bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, unsigned int& outParam,
                                        float& outFloat);

    // An open path is flown back at its ends.
    void AdvancePoint();
    // The points between the ship and m_EndPoint.
    int GetPointsToGo() const;

private:
    friend class CPatrolGuide;

    void AddPointDirective(std::list<CObjListDirective*>* out);
    bool IsPointReached() const;

    PatrolPath* m_Path = nullptr;
    int m_Direction = 0;                           // 1 or -1
    int m_NextPoint = -1;                          // index into Points
    int m_EndPoint = -1;                           // index into Points
    PatrolRouteState m_State = PATROL_ROUTE_START;
};

// The cargo scanner of a patrol. It picks a ship nearby, trails it, scans its cargo and demands
// the goods its faction looks for ("scan_for_cargo"). It then collects the jettisoned cargo or
// turns hostile. The value 9 has no state.
enum CargoScanState
{
    SCAN_OFF = 0x0,
    SCAN_IDLE = 0x1,
    SCAN_CLOSING_IN = 0x2,
    SCAN_IN_RANGE = 0x3,
    SCAN_CLOSING_IN_AGAIN = 0x4,     // after the "stand by" line
    SCAN_WAIT_STAND_BY = 0x5,        // until the "stand by" line has ended
    SCAN_SCANNING = 0x6,
    SCAN_WAIT_DEMAND = 0x7,         // until the demand has ended
    SCAN_WAIT_ANSWER = 0x8,         // until the player has jettisoned the cargo
    SCAN_JETTISONED = 0xa,
    SCAN_TRACTORING = 0xb,
    SCAN_COLLECTING = 0xc,
    SCAN_HOSTILE = 0xd,
};

class CCargoScanRoute final : public CGuideRoute
{
public:
    explicit CCargoScanRoute(CContentNpcShip* ship);
    CCargoScanRoute(CCargoScanRoute const& other);
    virtual ~CCargoScanRoute();

    CGuideRoute* Clone() override;
    GuideRouteType GetType() override;
    GuideRouteStatus GetStatus() override;
    GuideRouteStatus HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    // Replaces the directives in out by the scanner's own.
    GuideRouteStatus Update(std::list<CObjListDirective*>* out) override;
    void SetShip(CContentNpcShip* ship) override;

    virtual void SetScanEnabled(bool enabled);
    virtual void Reset();
    virtual void AddTractorBeamDirective(unsigned int targetID, std::list<CObjListDirective*>* list);
    // Also makes the target the ship's forced target.
    virtual void AddGotoShipDirective(unsigned int targetID, std::list<CObjListDirective*>* list);

    // Also true while a target is set.
    bool FindScanTarget();
    // One heartbeat.
    void HandleTimer(float deltaSeconds);
    // Queues a scan comm to m_TargetID.
    void QueueScanEvent(GcsEventType type, unsigned int lootTakerID);

private:
    void SelectScanCargo(EquipDescVector* cargo);
    void AddTrailDirective();
    // The target can be scanned by others again.
    void ReleaseTarget();
    void OnCommComplete(pub::Controller::CommCompleteMessage const& done);
    void OnLootAcquired(LootAcquiredMessage const& acquired);
    void OnCargoJettisoned(pub::Controller::CargoJettisonedMessage const& jettisoned);
    void OnLootSpawned(pub::Controller::LootSpawnedMessage const& spawned);
    void OnObjectDestroyed(ObjectDestroyedMessage const& destroyed);
    void OnSystemExit(pub::Controller::SystemExitMessage const& systemExit);
    void OnCombatState(pub::Controller::CombatStateMessage const& combat);
    // Resets the scan and returns true when the target is gone or flies in a trade lane.
    bool ResetIfTargetLost();
    // Leaves a running timer alone.
    void StartLootTimer();
    // One step of the scan. Returns true when the next step follows at once.
    bool RunStep(float deltaSeconds);
    // Parts of RunStep with the same result.
    bool ScanTarget();
    bool AskNpcForCargo();

    MissionDirectiveList m_Directives;            // for the next Update
    CargoScanState m_State = SCAN_OFF;
    // The range at which the ship can scan; s_CargoScanRange once scanning is possible.
    int m_ScanRange = -1;
    int m_CargoCount = -1;                         // of the found cargo
    unsigned int m_TargetID = 0;                   // the scanned ship
    unsigned int m_CommSpeakerID = 0;              // of the last comm
    unsigned int m_CargoGoodID = 0;                // the good found
    // Valid only during SCAN_SCANNING.
    EquipDesc const* m_Cargo = nullptr;
    std::vector<unsigned int> m_ScannedIDs;
    std::vector<unsigned int> m_LootIDs;           // the jettisoned cargo
    float m_AnswerTimer = 0.0f;                    // seconds in SCAN_WAIT_ANSWER
    float m_ScanChance = 0.0f;                     // from the pilot's job or the faction
    float m_LootTimer = -1.0f;                     // seconds until it is collected, -1 when off
    bool m_ScanEnabled = true;
    bool m_ScanAnnounce = true;                   // "scan_announce" of the faction
};

// The steps of CPatrolGuide::Start.
enum PatrolGuideState
{
    PATROL_GUIDE_BEGIN = 0,
    PATROL_GUIDE_ROUTE = 1,       // flies along the path
    PATROL_GUIDE_DOCK = 2,        // docks at m_DestinationID without scanning
    PATROL_GUIDE_DOCKED = 3,      // waits on the base; without a dock turns back at once
    PATROL_GUIDE_LAUNCH = 4,      // launches and flies back to a random point of the other end
    PATROL_GUIDE_SCAN = 5         // follows the cargo scanner
};

// A ship on patrol along a zone path.
class CPatrolGuide final : public CTargetGuide
{
public:
    explicit CPatrolGuide(CGuideDesc const* desc);
    CPatrolGuide(CPatrolGuide const& other);
    ~CPatrolGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone() override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void SetShip(CContentNpcShip* ship) override;
    void OnScanStateChange(bool scanning) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;

    virtual int GetPathPointsToGo();

private:
    bool m_Undocked = true;                       // false from docking to the launch
    bool m_ScanState = true;                      // what the ship last asked for
    PatrolGuideState m_State = PATROL_GUIDE_BEGIN;
    CPatrolRoute* m_Route = nullptr;
    CCargoScanRoute* m_Scanner = nullptr;
};

// The distance range of the next wander point ([Wander] min_waypoint_distance and
// max_waypoint_distance of decomp_extended.ini).
extern float g_WanderMinRange;
extern float g_WanderMaxRange;

// Flies to random points inside a zone.
class CWanderGuide final : public CTargetGuide
{
public:
    explicit CWanderGuide(CGuideDesc const* desc);
    CWanderGuide(CWanderGuide const& other) = default;
    ~CWanderGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void OnDirectivesDone() override;

private:
    // These replace m_Directive.
    void SetGotoDirective(Vector const& destination, float arrivalRange);
    void SetDelayDirective(float seconds);

    // A random point around the ship, in the zone and with a free way to it.
    bool PickFreePoint(Vector const& shipPosition, Vector* outPoint);

    RefHandle<CObjListDirective> m_Directive;
    unsigned int const* m_Zone = nullptr;          // id of the zone, null for no limit
    float m_MinRange = g_WanderMinRange;
    float m_MaxRange = g_WanderMaxRange;
    float m_Height = 500.0f;                       // y of the wander points
};

// A guide from a line of a [MetaBehavior].
class CFLineGuide : public CContentGuide
{
public:
    explicit CFLineGuide(CMetaBehavior const* desc);
    CFLineGuide(CFLineGuide const& other) = default;

    FixedString<0x100> const& GetLine() const { return m_Line; }

private:
    FixedString<0x100> m_Line;
};

// The states of the goto guide; the dock guide adds the last two.
enum GotoGuideState
{
    GOTO_NONE = 0,
    GOTO_START = 1,              // until the first heartbeat
    GOTO_APPROACH = 2,           // flies to the start of the leg
    GOTO_WAIT_FOR_TARGET = 3,      // waits and tells the target to follow
    GOTO_COMBAT = 4,             // the target or the ship is in combat
    GOTO_LEAD_TO_WAYPOINT = 5,     // leads the target to m_Waypoint at a trade lane
    GOTO_LEAD_TO_LEG_END = 6,       // leads the target to the end of the leg
    GOTO_TRADE_LANE = 7,          // enters the trade lane
    GOTO_FOLLOW_PATH = 8,         // follows the path to m_Waypoint
    GOTO_LEG_DONE = 9,            // takes the next leg
    // Leads the target to m_Destination.
    GOTO_DESTINATION = 10,
    GOTO_DOCK_GUIDE_DOCKING = 12,      // docks at m_DockTargetID
    GOTO_DOCK_GUIDE_DOCKED = 13
};

// Leads a target, usually the player, along a path to a point.
class CGotoGuide : public CFLineGuide
{
public:
    explicit CGotoGuide(CMbGotoGuide const* desc);
    CGotoGuide(CGotoGuide const& other) = default;
    ~CGotoGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone() override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void SetShip(CContentNpcShip* ship) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    void RefreshTarget() override;

    // Asks for a restart when the state changes.
    void SetState(GotoGuideState newState);
    // One heartbeat.
    void HandleTimer(float deltaSeconds, NNPathLeg const& leg, double approachSquared);
    // Starts again when a restart is asked for.
    void FinishEvent();
    bool IsTargetOnPath(int kind, unsigned int objectID);
    bool FindLaneEntryNearTarget();
    bool FindLegPointNearTarget();
    // A leg of zeros when there is none.
    NNPathLeg GetFirstLeg() const;

protected:
    // The guide and the list each hold a reference.
    void KeepAndQueue(CObjListDirective* newObject, MissionDirectiveList* list);
    // From the ship to m_Destination. Without a system the path stays as it is.
    void RebuildPath();

    Vector m_FirstPosition = {};                   // offset at which the target follows
    Vector m_Destination = {};
    float m_Range = 0.0f;
    FixedString<0x30> m_TargetName;
    unsigned int m_TargetID = 0;
    bool m_Cruise = false;
    bool m_NoCruise = false;
    bool m_StartFollowing = true;
    // The last directive handed out.
    RefHandle<CObjListDirective> m_Directive;
    GotoGuideState m_State = GOTO_START;
    GotoGuideState m_PrevState = GOTO_NONE;
    ScriptPriority m_Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE; // of the directives
    std::list<NNPathLeg> m_Path;
    Vector m_Waypoint = {};
    float m_Timer = 0.0f;                          // seconds in GOTO_WAIT_FOR_TARGET
    int m_NagCount = 0;                            // reminders in GOTO_WAIT_FOR_TARGET
    // Ships that fight the target or the ship.
    std::list<unsigned int> m_CombatIDs;
    bool m_Restart = false;                       // Start does nothing without it
    bool m_NodeEndSent = false;                   // the target was told that the point is reached

private:
    void RemoveCombatant(unsigned int objectID);
    // Parts of HandleTimer, each for one state.
    void UpdateApproach(NNPathLeg const& leg, double approachSquared);
    void UpdateWait(float deltaSeconds, NNPathLeg const& leg);
    void UpdateLegDone();
    // Goes on to the next leg, or to the destination.
    void FinishLeg();
    // Leads the target to destination.
    void QueueGuideDirective(Vector const& destination, float range, bool flyThrough,
                             ScriptPriority priority, MissionDirectiveList* list);
};

// Leads a target along a path to a dock and docks there.
class CDockGuide final : public CGotoGuide
{
public:
    explicit CDockGuide(CMbDockGuide const* desc);
    CDockGuide(CDockGuide const& other);
    ~CDockGuide() override = default;

    CContentGuide* Clone() override;
    void Start() override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void RefreshTarget() override;

private:
    // Asks for a restart.
    void SetDockState(GotoGuideState newState);

    unsigned int m_DockTargetID = 0;
    bool m_DockRestart = false;                   // Start gives the ship the dock directive
    bool m_Docking = false;                       // the way to the dock is done
};

// *slot releases its old directive and holds a reference on the new one.
void AssignDirective(CObjListDirective** slot, CObjListDirective* newObject);
// Replaces the ship's directives and starts them.
void IssueOnlyDirective(CContentNpcShip* ship, CObjListDirective* directive);
