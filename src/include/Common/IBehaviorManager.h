// IBehaviorManager, the AI of a ship: its behaviors, directives and events.
//
// Retail: Common.dll, class IBehaviorManager.

#pragma once

#include "Exports.h"
#include "IObjInspectImpl.h"
#include "StrafeDir.h"
#include "PubStateGraph.h"

#include <cstddef>
#include <list>

class SystemManager;
class PathfindManager;
class CBehavior;
class IBehaviorManager;

COMMON_API CBehavior* __cdecl CreateBehavior(int typeID);  // retail: CREATE_BEHAVIOR

COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj);

enum NotificationMode : unsigned
{
    NOTIFICATION_MODE_QUEUE = 0,   // send to the followers of the target
    NOTIFICATION_MODE_INSERT = 1,  // only for the target
};

// What a leader tells its followers.
enum FormationNotification : unsigned
{
    FORMATION_NOTIFY_UPDATE_FORMATION = 0,  // a follower updates its formation, then as CLEAR_ATTACK
    FORMATION_NOTIFY_CLEAR_ATTACK = 1,      // ends the forced attack formation
    FORMATION_NOTIFY_SET_ATTACK = 2,        // starts the forced attack formation
    FORMATION_NOTIFY_RELAY_CLEAR = 3,       // CLEAR_ATTACK for the receiver's own followers
};

// An action that waits for its timer. An action without a delay runs at once and is not queued.
struct QueuedNotification
{
    NotificationMode Mode = NOTIFICATION_MODE_QUEUE;
    BaseWatcher QueueTarget;
    BaseWatcher InsertTarget;
    FormationNotification Notification = FORMATION_NOTIFY_UPDATE_FORMATION;
    float Timer = 0.0f;  // in seconds
};

int const BEHAVIOR_REGISTRY_SIZE = STATE_GRAPH_BEHAVIORS;

// A candidate for the next behavior.
struct BehaviorScore
{
    float Weight;
    int BehaviorIndex;
};

// An event for the AI. Data belongs to EventType.
struct BehaviorManagerEvent
{
    enum Type
    {
        EVENT_DAMAGE_TAKEN = 0,       // BehaviorDamageEvent
        EVENT_MUNITION_HIT = 1,       // MunitionImpact, ignored
        EVENT_SET_MANEUVER = 2,       // SetManeuverInfo
        EVENT_OBJECT_LEFT_SYSTEM = 3,  // BehaviorLeftSystemEvent
        EVENT_TRADELANE = 4,         // BehaviorTradelaneEvent
        EVENT_DOCK_REQUEST = 5,       // BehaviorDockRequestEvent
        EVENT_MISSILE_LAUNCHED = 6,   // BehaviorMissileLaunchedEvent
        EVENT_OBJECT_DYING = 7,       // the object id; a dead leader is ignored from then on
    };
    int EventType;
    void* Data;
};

// What the leader of a formation does in a trade lane.
struct BehaviorTradelaneEvent
{
    unsigned char EnteringLane;
    unsigned char ExitRequested;  // leave the lane with the leader
    unsigned char MidLane;        // join between two rings, without docking
    float SpawnOffset;  // in metres from the first ring
    WorldObjectID ShipID;
    WorldObjectID EntranceID;
    WorldObjectID ExitID;  // the ring after EntranceID, which gives the direction
};

// The object has taken damage.
struct BehaviorDamageEvent
{
    StarSystemID SystemID;
    WorldObjectID InflictorID;
    WorldObjectID ObjID;              // the damaged object
    EquipType DamagedEquipType;
    Archetype::CollisionGroup::GroupType CollisionGroupType;
    int Cause;                        // a DamageCause
    float Damage;                     // in hit points
    float RelativeDamage;
    float RelativeHealth;
};

// A ship has left the system, or was removed.
struct BehaviorLeftSystemEvent
{
    WorldObjectID GateID;   // 0 for none
    unsigned int GateType;  // the OBJ_ type
    WorldObjectID ShipID;
};

// A ship has asked to dock.
struct BehaviorDockRequestEvent
{
    WorldObjectID TargetID;
    unsigned int TargetType;  // the OBJ_ type
    WorldObjectID ShipID;
    unsigned char PortSet;   // whether the request names a dock
};

// A guided missile was fired at this ship.
struct BehaviorMissileLaunchedEvent
{
    WorldObjectID OwnerID;   // the ship that has fired
    WorldObjectID MissileID;
};

enum CombatAIFlags
{
    // Off for players and solars.
    COMBAT_AI_FLAG_TARGETING = 0x1,
};

// What the ship of the player docks with.
enum DockingPortStatus
{
    DOCKING_PORT_STATUS_NONE = 0,
    DOCKING_PORT_STATUS_DOCK = 1,       // not a trade lane ring
    DOCKING_PORT_STATUS_TRADELANE = 2,
};

class IBehaviorManager
{
public:
    explicit IBehaviorManager(IObjRW* owner);
    ~IBehaviorManager();

    COMMON_API bool AllowHeadTracking();  // retail: allow_head_tracking
    COMMON_API bool CancelBehavior(CancelRequestType request);  // retail: cancel_behavior
    COMMON_API bool EnableAllManeuvers();  // retail: enable_all_maneuvers
    COMMON_API bool EnableManeuver(int maneuver, bool enable);  // retail: enable_maneuver
    // retail: external_player_evaluate
    COMMON_API EvaluateResult ExternalPlayerEvaluate(int behaviorIndex);
    COMMON_API bool GetCameraLevelStatus() const;  // retail: get_camera_level_status
    COMMON_API float GetClosestTrailingShip() const;  // retail: get_closest_trailing_ship
    COMMON_API IDirectiveInfo const* GetCurrentDirective() const;  // retail: get_current_directive
    COMMON_API IObjRW const* GetDebuggerTarget() const;  // retail: get_debugger_target
    // retail: get_docking_port
    COMMON_API bool GetDockingPort(IObjRW const*& outPort, int& outIndex);
    COMMON_API WorldObjectID GetParentID() const;  // retail: get_parent_id
    // retail: get_personality
    COMMON_API void GetPersonality(pub::AI::Personality& outPersonality);
    COMMON_API pub::AI::ScanResponse GetScanResponse() const;  // retail: get_scan_response
    COMMON_API const Vector GetShipUpDirection() const;  // retail: get_ship_up_direction
    COMMON_API IStateGraph const* GetStateGraph() const;  // retail: get_state_graph
    COMMON_API SystemManager* GetSys() const;  // retail: get_sys
    COMMON_API bool GetUserTurningInputState() const;  // retail: get_user_turning_input_state
    COMMON_API bool LockManeuvers(bool lock);  // retail: lock_maneuvers
    COMMON_API void RefreshStateGraph();  // retail: refresh_state_graph
    COMMON_API void ResetCurrentBehaviorDirection();  // retail: reset_current_behavior_direction
    enum IBehaviorCameraMode
    {
        CAMERA_MODE_NORMAL = 0,
        CAMERA_MODE_LEVEL = 1
    };

    COMMON_API void SetCameraMode(IBehaviorCameraMode mode);  // retail: set_camera_mode
    // retail: set_content_callback
    COMMON_API void SetContentCallback(pub::AI::CContentCallback* callback);
    // retail: set_current_directive
    COMMON_API bool SetCurrentDirective(IDirectiveInfo const& dir, pub::AI::CBaseOp const* op);
    // retail: set_directive_callback
    COMMON_API void SetDirectiveCallback(pub::AI::CDirectiveCallback* callback);

    // Removes callback from all slots. An object calls this before it is deleted.
    void ClearDirectiveCallback(pub::AI::CDirectiveCallback const* callback);
    // retail: set_directive_priority
    COMMON_API pub::AI::OpRtype SetDirectivePriority(pub::AI::DirectivePriority priority);
    // retail: set_personality
    COMMON_API void SetPersonality(pub::AI::Personality const& personality);
    COMMON_API void SetShipUpDirection(Vector const& dir);  // retail: set_ship_up_direction
    COMMON_API void SetStateGraph(int graphID, bool force);  // retail: set_state_graph
    COMMON_API void SetTurnSensitivity(float sensitivity);  // retail: set_turn_sensitivity
    // 1 - sensitivity, with sensitivity limited to 0 to 0.9.
    float GetTurnSensitivityFactor() const;
    // Null if the owner is gone. Do not keep the pointer.
    IObjRW* OwnerObject() const { return ObjRwFromWatchable(m_OwnerWatcher.Target()); }
    COMMON_API void SetUserTurningInputState(bool state);  // retail: set_user_turning_input_state
    COMMON_API void SubmitCameraUp(Vector const& up);  // retail: submit_camera_up
    // retail: update_current_behavior_afterburner
    COMMON_API void UpdateCurrentBehaviorAfterburner(bool on);
    // retail: update_current_behavior_auto_avoidance
    COMMON_API void UpdateCurrentBehaviorAutoAvoidance(bool on);
    // retail: update_current_behavior_auto_level
    COMMON_API void UpdateCurrentBehaviorAutoLevel(bool on);
    // retail: update_current_behavior_brake_reverse
    COMMON_API void UpdateCurrentBehaviorBrakeReverse(bool on);
    COMMON_API void UpdateCurrentBehaviorCruise(bool on);  // retail: update_current_behavior_cruise
    // retail: update_current_behavior_direction
    COMMON_API void UpdateCurrentBehaviorDirection(Vector const& dir);
    // retail: update_current_behavior_engage_engine
    COMMON_API void UpdateCurrentBehaviorEngageEngine(bool on);
    // retail: update_current_behavior_slide_strafe_burst
    COMMON_API void UpdateCurrentBehaviorSlideStrafeBurst(StrafeDir dir);
    // retail: update_current_behavior_throttle
    COMMON_API void UpdateCurrentBehaviorThrottle(float throttle);
    COMMON_API void UpdateLevelCamera(bool enable);  // retail: update_level_camera

    // duration is the delay in seconds.
    void UpdateNotificationQueue(float dt);
    void QueueNotification(IObjRW const* target, FormationNotification notification, float duration);
    void InsertNotification(IObjRW const* target, FormationNotification notification, float duration);

    void UpdateBehaviorTick(float dt);

    // directiveArg is given to the new behavior, and the result is whether it accepts. force
    // restarts the current behavior. False if a player may not use the behavior.
    bool SetCurrentBehavior(int newIndex, bool force, pub::AI::CBaseOp const* directiveArg);

    void NotifyDirectiveCallbacks();

    // A behavior reports that it has ended. The callbacks hear of it in the next update.
    void SetDirectiveResult(int completedBehavior, pub::AI::DirectiveResult directiveResult);

    // With a level camera, makes up the y axis again if the ship is not too steep.
    void RelevelShipUpDirection();

    // False without a content callback.
    bool RequestFleeDestination(WorldObjectID objectID, pub::AI::CContentCallback::FleeReason reason,
                                pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, WorldObjectID& outParam, float& outRadius);

    // Only for a following ship out of combat. False if nothing was reported.
    bool NotifyFollowEvent(WorldObjectID objectID1, WorldObjectID objectID2,
                           pub::AI::CContentCallback::FollowStatusType status, float distance);

    // The same for Goto and Dock.
    bool NotifyTetherEvent(WorldObjectID objectID1, WorldObjectID objectID2,
                           pub::AI::CContentCallback::TetherStatusType status, Vector const& position);

    // The same for Guide.
    bool NotifyGuideEvent(WorldObjectID selfID, WorldObjectID watchedID,
                          pub::AI::CContentCallback::LeadProgressType progress, float clearance,
                          Vector const& point);

    // Null disconnects.
    void ConnectObjectDB(IObjDB* objectDB);

    virtual void OnEvent(BehaviorManagerEvent const* event);

private:
    // The part of OnEvent for EVENT_OBJECT_LEFT_SYSTEM.
    void OnObjectLeftSystem(BehaviorManagerEvent const* event);
    // The steps of UpdateBehaviorTick, in this order.
    void UpdateTargeting(float dt);
    void ReportTargetInSights(IObjRW const* target);
    void ReapplyCommandedDirection();
    void ReportScanState();
    // Whether it is time to choose a behavior again.
    bool AdvanceBehaviorTimers(float dt);
    // Also switches to the default behavior.
    void CompleteDirective();
    // Only for the ship of the player.
    void UpdatePlayerControlState(int behaviorStatus);
    // Null for none.
    IObjRW* FindLeaderDockTarget();
    bool IsWithinDockProbeRange(IObjRW const* target) const;
    void ReevaluateBehavior();
    // Fills m_BehaviorScores and returns their number.
    int ScoreCandidateBehaviors(int& preferredBehavior);
    int DrawWeightedBehavior(int scoreCount);
    void TickCurrentBehavior(bool reevaluate);

public:
    PathfindManager* GetPathfind() const { return m_Pathfind; }
    int GetCurrentBehaviorIndex() const { return m_CurrentBehaviorIndex; }
    IObjDB* GetObjectDB() const { return m_ObjectDB; }
    BaseWatcher const& GetOwnerWatcher() const { return m_OwnerWatcher; }
    pub::AI::CContentCallback* GetContentCbPtr() const { return m_ContentCbPtr; }
    unsigned GetContentCbCreationType() const { return m_ContentCbCreationType; }
    bool GetAllowUserSteering() const { return m_AllowUserSteering; }
    DockingPortStatus GetDockingPortStatus() const { return m_DockingPortStatus; }
    CBehavior* const* GetBehaviorDispatchTable() const { return m_BehaviorDispatchTable; }

private:
    // Null for BEHAVIOR_NONE.
    CBehavior* CurrentBehavior() const;

    IStateGraph* m_StateGraph;
    SystemManager* m_Sys;
    // Owned.
    PathfindManager* m_Pathfind;
    BehaviorScore m_BehaviorScores[BEHAVIOR_REGISTRY_SIZE];
    unsigned m_ManeuverMask;
    unsigned char m_LockManeuversByte;
    int m_CurrentBehaviorIndex;
    IDirectiveInfo m_DirectiveStorage;
    // In seconds. Every 3 seconds the behavior is chosen again.
    float m_ReevaluateTimer;
    float m_BehaviorDeltaTime;
    unsigned char m_BehaviorDirty;
    float m_ElapsedTime;
    // In seconds.
    float m_AttackOverrideTimer;
    float m_AttackOverridePeriod;
    // 0 for none.
    WorldObjectID m_InSightsTargetID;
    IObjDB* m_ObjectDB;
    BaseWatcher m_OwnerWatcher;
    // Whether the ship can scan others: it flies somewhere, is out of combat and has no important
    // directive.
    unsigned char m_ScanState;
    unsigned char m_LevelCameraFlag;
    static int const DIRECTIVE_CALLBACK_CAPACITY = 5;
    pub::AI::CDirectiveCallback* m_DirectiveCallbacks[DIRECTIVE_CALLBACK_CAPACITY];
    pub::AI::CContentCallback* m_ContentCbPtr;
    unsigned m_ContentCbCreationType;
    // BEHAVIOR_NONE if nothing has to be reported.
    pub::AI::DirectiveResult m_PendingDirectiveResult;
    int m_PendingCompletedBehavior;
    unsigned m_DefaultBehaviorIndex;
    Vector m_LastCommandedDirection;
    Vector m_ShipUpDirection;
    Vector m_CameraUp;
    unsigned char m_UserTurningInputState;
    IBehaviorCameraMode m_CameraLevelStatus;
    // A list, because an action can add or remove others while it runs.
    std::list<QueuedNotification> m_NotificationQueue;
    float m_TurnSensitivity;
    bool m_AllowUserSteering;
    unsigned char m_DockingPortFlag;
    DockingPortStatus m_DockingPortStatus;
    // The ship is dying, so its AI is off.
    unsigned char m_TickSuppressedFlag;
    // One for each BehaviorTypeID, owned.
    CBehavior* m_BehaviorDispatchTable[BEHAVIOR_REGISTRY_SIZE];
    unsigned char m_CombatAIFlags;
};

namespace BehaviorTypes
{
    COMMON_API int __cdecl GetBehaviorID(char const* name);  // retail: get_behavior_id
    COMMON_API char const* __cdecl GetBehaviorName(int id);  // retail: get_behavior_name
}

// The numbers are also the rows and columns of a state graph.
enum BehaviorTypeID
{
    BEHAVIOR_NONE = -1,  // "BEHAVIOR_ID_NONE", no behavior or an unknown name
    BEHAVIOR_NULL = 0,
    BEHAVIOR_BUZZ = 1,
    BEHAVIOR_GOTO = 2,
    BEHAVIOR_TRAIL = 3,
    BEHAVIOR_FLEE = 4,
    BEHAVIOR_EVADE = 5,
    BEHAVIOR_IDLE = 6,
    BEHAVIOR_DOCK = 7,
    BEHAVIOR_LAUNCH = 8,
    BEHAVIOR_INSTANT_TRADE_LANE = 9,
    BEHAVIOR_FORMATION = 10,
    BEHAVIOR_LARGE_SHIP = 11,
    BEHAVIOR_CRUISE = 12,
    BEHAVIOR_STRAFE = 13,
    BEHAVIOR_GUIDE = 14,
    BEHAVIOR_FACE = 15,
    BEHAVIOR_LOOT = 16,
    BEHAVIOR_FOLLOW = 17,
    BEHAVIOR_DRASTIC_EVADE = 18,
    BEHAVIOR_FREE_FLIGHT = 19,
    BEHAVIOR_DELAY = 20,
};
