// The base class of the AI behaviors. One behavior at a time controls a ship, and IBehaviorManager
// switches between them.
//
// Retail: Common.dll, class Behavior.

#pragma once

#include "Common/Exports.h"
#include "Common/INIReader.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"

#include <cstddef>

struct IObjDB;
class SystemManager;

// These functions return 0 for a null obj.

float Behavior_GetProjectedThrottle(IObjInspect const* obj, float value, ThrustEquipType type);

class CBehavior;

float Behavior_GetSpeed(IObjInspect const* obj, float value, ThrustEquipType type);

// 0 if maxSpeed is not above 0.
float Behavior_GetAngularDistanceTravelled(IObjInspect const* obj, float from, float to, float dt,
                                           float maxSpeed);

// The larger one of the physical radius and the range of the atmosphere. iface must not be null.
float Behavior_GetObjectExtent(IObjInspect const* iface);

// A speed below 0 counts as 0.
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type);

// 0 if time is below 0.
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type);

// The distance until the ship is 1 m/s below its top speed.
float Behavior_GetAccelerationDistance(IObjInspect const* obj, float fromSpeed, int thrustType);

// The distance until the ship stops without throttle.
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed);

float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value);

float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed);

float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed);

float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value);

// node must not be null.
Transform const* Behavior_GetTransform(IObjInspect const* node);

// An attitude up to this is hostile. [NPC] hostile_attitude in decomp_extended.ini.
extern float g_BehaviorHostileAttitude;

struct SystemManagerTimerTable;

// Bits of CBehavior::m_StateFlags.
enum BehaviorStateFlags
{
    // The behavior ends at its next OnUpdate.
    BEHAVIOR_FLAG_DISENGAGE_REQUESTED = 0x1,
    // The behavior carries out a directive.
    BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED = 0x2,
};

// The result of CBehavior::OnUpdate.
enum BehaviorUpdateResult
{
    BEHAVIOR_UPDATE_BUSY = 0,      // the manager must not choose another behavior now
    BEHAVIOR_UPDATE_RUNNING = 1,
    BEHAVIOR_UPDATE_FINISHED = 2,  // the manager chooses again, a player gets the default behavior
    BEHAVIOR_UPDATE_ABORTED = 3,   // the same, owner or target are gone or the time is over
};

// The result of CBehavior::OnEvaluateReadiness, from which the manager gets the weight of the
// behavior.
enum BehaviorReadiness
{
    BEHAVIOR_READINESS_SELECT = 0,     // chosen before all others
    BEHAVIOR_READINESS_WEIGHTED = 1,   // the weight in the state graph
    BEHAVIOR_READINESS_NOT_READY = 2,  // weight 0
    BEHAVIOR_READINESS_DISABLED = 3,   // weight 0
    BEHAVIOR_READINESS_DONE = 4,       // weight 0, and the current behavior ends
};

// Which flags of PathfindManager SetAvoidanceAllowed changes.
enum AvoidanceMask
{
    AVOIDANCE_OBSTACLE_NUDGE = 0x1,
    AVOIDANCE_POINT = 0x2,
};

class CBehavior  // retail: Behavior
{
public:
    virtual ~CBehavior() {}
    // False without owner or sys.
    virtual bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) = 0;
    virtual void SetObjectDB(IObjDB* objectDB);
    // An override calls this one first.
    virtual void OnEngage();
    // An override calls this one last.
    virtual void OnDisengage();
    virtual int OnEvaluateReadiness(float elapsedTime) = 0;
    virtual EvaluateResult Evaluate(unsigned int context) { (void)context; return EVAL_UNAVAILABLE; }
    virtual int OnUpdate() = 0;
    virtual void PostUpdate() {}
    virtual int GetStatus();
    // The type behind directiveOp depends on the behavior. False if the behavior refuses it.
    virtual bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) { (void)directiveOp; return true; }
    virtual bool AllowUserSteering() { return false; }
    virtual void SetDirection(Vector const& dir) { (void)dir; }
    virtual void SetThrottle(float throttle) { (void)throttle; }
    virtual void SetCruise(bool on) { (void)on; }
    virtual void EngageEngine(bool on) { (void)on; }
    virtual void SetAfterburner(bool on);
    virtual void SlideStrafeBurst(StrafeDir dir);
    virtual void BrakeReverse(bool on) { (void)on; }
    virtual bool AllowHeadTracking() { return true; }
    virtual bool CancelBehavior(CancelRequestType request) { (void)request; return true; }
    virtual void OnObjectLeftSystem(unsigned int leftID) { (void)leftID; }
    virtual void OnEvent(BehaviorManagerEvent const* event) { (void)event; }
    // The behavior no longer carries out a directive.
    virtual void CancelNotify();
    virtual IObjRW const* GetTarget() { return nullptr; }
    virtual IObjRW* GetDockTarget() { return nullptr; }

    CBehavior();

    CBehavior(CBehavior const&) = delete;
    CBehavior& operator=(CBehavior const&) = delete;

    bool BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // mask is an AvoidanceMask.
    void SetAvoidanceAllowed(int value, int mask);

    void SetDeltaTime(float value) { m_DeltaTime = value; }

private:
protected:
    int m_UpdateResult;
    IObjRW* m_OwnerContext;           // the ship
    IObjDB* m_ObjectDB;
    // In seconds since the last update.
    float m_DeltaTime;
    IBehaviorManager* m_BehaviorMgr;
    SystemManager* m_SysMgr;
    // BehaviorStateFlags.
    unsigned char m_StateFlags;
    // Never set. OnEvaluateReadiness would answer BEHAVIOR_READINESS_DISABLED.
    bool m_Disabled;

public:
    void ReleaseDirectiveTarget();
};
