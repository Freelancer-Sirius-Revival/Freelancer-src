// The AI of one ship: its behaviors, the current directive and the waiting notifications.
//
// Declared in IBehaviorManager.h.
//
// Retail: Common.dll, Common\Ai\IBehaviorManager.cpp.

#include "Common/IObjInspectImpl.h"
#include "Decomp/BitCast.h"
#include "Behavior.h"
#include "AI/Behaviors/DockBehavior.h"

#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "AITargetList.h"

#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Common/PubAI.h"
#include "Common/PathfindManager.h"
#include "Common/PlayerStartStates.h"
#include "Server/IServerTypes.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "AISteerInternal.h"

// Constants and types local to this file.
namespace
{
    float const LEVEL_CAMERA_THRESHOLD = 0.707f;
    float const STEERING_FRAME_MARGIN = 0.1f;

    float const BEHAVIOR_REEVALUATION_PERIOD = 3.0f;
    float const BEHAVIOR_TICK_PERIOD = 0.2f;
    float const DIRECTIVE_WEIGHT = 0.001f;
    float const MIN_BEHAVIOR_DRAW = 1.0e-5f;
    // In seconds.
    constexpr float ATTACK_OVERRIDE_PERIOD = 1.0f;
    constexpr int PLAYER_STATE_GRAPH_ID = 0;
    constexpr float MAX_TURN_SENSITIVITY = 0.9f;
    // For ReportTargetInSights. The range is in metres.
    constexpr float IN_SIGHTS_HEADING_COSINE = -0.7f;
    constexpr float IN_SIGHTS_RANGE = 600.0f;
    constexpr float DOCK_PROBE_RANGE_SQUARED = 1000.0f * 1000.0f;
    // A behavior with this weight is chosen without a random number.
    constexpr float SELECTED_BEHAVIOR_WEIGHT = 1.0f;

    // All queries of one update share the same target list.
    struct TimerTableKeepCacheScope
    {
        explicit TimerTableKeepCacheScope(SystemManagerTimerTable* table)
            : Table(table)
        {
            Table->SetKeepCache(1);
        }

        // Retail: 0x062d3410
        ~TimerTableKeepCacheScope()
        {
            Table->SetKeepCache(0);
        }

        TimerTableKeepCacheScope(TimerTableKeepCacheScope const&) = delete;
        TimerTableKeepCacheScope& operator=(TimerTableKeepCacheScope const&) = delete;

        SystemManagerTimerTable* Table;
    };
} // namespace

#include <intrin.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>

// Retail: 0x062d2220
IBehaviorManager::IBehaviorManager(IObjRW* owner)
{
    memset(m_BehaviorScores, 0, sizeof(m_BehaviorScores));
    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
        m_BehaviorDispatchTable[index] = nullptr;

    m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
    m_DirectiveStorage.Priority = pub::AI::DIR_PRI_NONE;
    m_DirectiveStorage.BehaviorID = (unsigned int)BEHAVIOR_NONE;

    m_AllowUserSteering = true;
    m_DockingPortFlag = 0;
    m_DockingPortStatus = DOCKING_PORT_STATUS_NONE;
    m_TickSuppressedFlag = 0;
    m_StateGraph = nullptr;

    m_OwnerWatcher.Set(owner != nullptr ? static_cast<CWatchable const*>(owner) : nullptr);

    m_ObjectDB = nullptr;
    m_BehaviorDirty = 0;
    m_ScanState = 1;
    m_CombatAIFlags = COMBAT_AI_FLAG_TARGETING;
    for (int index = 0; index < DIRECTIVE_CALLBACK_CAPACITY; ++index)
        m_DirectiveCallbacks[index] = nullptr;
    m_ContentCbPtr = nullptr;
    m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_COMPLETED;
    m_PendingCompletedBehavior = BEHAVIOR_NONE;

    m_Pathfind = new PathfindManager(this);

    m_Sys = new SystemManager();
    (void)m_Sys->Init(owner, this);

    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
    {
        m_BehaviorDispatchTable[index] = CreateBehavior(index);
        (void)m_BehaviorDispatchTable[index]->SetContext(owner, this, m_Sys);
    }

    m_CurrentBehaviorIndex = BEHAVIOR_NULL;

    // Spreads the work of the ships over time. The order of the calls changes the random numbers
    // that follow.
    m_ReevaluateTimer = (float)std::rand() * RAND_UNIT_SCALE * BEHAVIOR_REEVALUATION_PERIOD;
    m_ElapsedTime = 0.0f;
    m_BehaviorDeltaTime = (float)std::rand() * RAND_UNIT_SCALE * BEHAVIOR_TICK_PERIOD;
    m_AttackOverrideTimer = (float)std::rand() * RAND_UNIT_SCALE * ATTACK_OVERRIDE_PERIOD;
    m_AttackOverridePeriod = ATTACK_OVERRIDE_PERIOD;

    // [Player] level_camera is only for the player's ship.
    bool const isPlayer = owner != nullptr && owner->IsPlayer();
    m_DefaultBehaviorIndex = isPlayer ? BEHAVIOR_FREE_FLIGHT : BEHAVIOR_IDLE;

    m_LevelCameraFlag = (!isPlayer || PlayerStart::g_LevelCamera) ? 1 : 0;
    m_LastCommandedDirection = {0.0f, 0.0f, 0.0f};
    m_ShipUpDirection.x = 0.0f;
    m_ShipUpDirection.y = 1.0f;
    m_ShipUpDirection.z = 0.0f;
    m_CameraUp.x = 0.0f;
    m_CameraUp.y = 1.0f;
    m_CameraUp.z = 0.0f;
    m_UserTurningInputState = 0;
    m_CameraLevelStatus = CAMERA_MODE_NORMAL;
    m_ManeuverMask = 0;
    m_LockManeuversByte = 0;
    m_InSightsTargetID = 0;
    m_TurnSensitivity = 0.75f;
    m_ContentCbCreationType = pub::AI::CContentCallback::CREATION_NONE;
}

// Retail: 0x062d2530
IBehaviorManager::~IBehaviorManager()
{
    if (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
        m_CurrentBehaviorIndex = BEHAVIOR_NONE;

    delete m_Pathfind;
    m_Pathfind = nullptr;

    delete m_Sys;
    m_Sys = nullptr;

    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
    {
        if (m_BehaviorDispatchTable[index] != nullptr)
        {
            delete m_BehaviorDispatchTable[index];
            m_BehaviorDispatchTable[index] = nullptr;
        }
    }

}

// Retail: 0x062d2830
void IBehaviorManager::ConnectObjectDB(IObjDB* objectDB)
{
    m_ObjectDB = objectDB;

    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
    {
        if (m_BehaviorDispatchTable[index] == nullptr)
            break;
        m_BehaviorDispatchTable[index]->SetObjectDB(m_ObjectDB);
    }

    m_Sys->SetObjectDB(objectDB);
    m_Pathfind->SetObjectDB(objectDB);
}

// Retail: 0x062d43e0
bool IBehaviorManager::AllowHeadTracking()
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return false;
    return m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->AllowHeadTracking();
}

// Retail: 0x062d43c0
bool IBehaviorManager::CancelBehavior(CancelRequestType request)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return true;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    return current->CancelBehavior(request);
}

// Retail: 0x062d4a90
bool IBehaviorManager::EnableAllManeuvers()
{
    m_ManeuverMask = 0;
    return true;
}

// Retail: 0x062d4a40
bool IBehaviorManager::EnableManeuver(int maneuver, bool enable)
{
    // The bit of a behavior is one higher than its number.
    if (maneuver == BEHAVIOR_NONE)
        return false;
    unsigned bit = 2u << ((unsigned)maneuver & 0x1f);
    if (enable)
    {
        m_ManeuverMask &= ~bit;
    }
    else
    {
        m_ManeuverMask |= bit;
    }
    return true;
}

// With locked maneuvers only the current behavior can answer.
// Retail: 0x062d3f40
EvaluateResult IBehaviorManager::ExternalPlayerEvaluate(int behaviorIndex)
{
    if (m_LockManeuversByte != 0 && behaviorIndex != m_CurrentBehaviorIndex)
        return EVAL_UNAVAILABLE;
    if ((m_ManeuverMask & (2u << ((unsigned int)behaviorIndex & 0x1f))) != 0)
        return EVAL_UNAVAILABLE;

    CBehavior* const current = m_BehaviorDispatchTable[behaviorIndex];
    unsigned int const contextParam = BitCast<unsigned int>(m_ElapsedTime);
    return current->Evaluate(contextParam);
}

// Retail: 0x062d4310
bool IBehaviorManager::GetCameraLevelStatus()
{
    if (m_CameraLevelStatus == CAMERA_MODE_LEVEL)
        return m_LevelCameraFlag != 0;
    return false;
}

// Retail: 0x062d4a30
float IBehaviorManager::GetClosestTrailingShip() const
{
    return GetAITargetList(m_Sys)->GetClosestTrailingShipDistance();
}

// Retail: 0x062d3e70
IDirectiveInfo const* IBehaviorManager::GetCurrentDirective()
{
    return &m_DirectiveStorage;
}

// Retail: 0x062d49d0
IObjRW const* IBehaviorManager::GetDebuggerTarget() const
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return nullptr;
    IObjRW const* const target = m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->GetTarget();
    if (target != nullptr)
        return target;
    return m_Sys->Targeting.GetTarget();
}

// Retail: 0x062d4b30
bool IBehaviorManager::GetDockingPort(IObjRW const*& outPort, int& outIndex)
{
    if (m_CurrentBehaviorIndex != BEHAVIOR_DOCK || m_DockingPortFlag == 0 || m_DockingPortStatus != DOCKING_PORT_STATUS_DOCK)
        return false;

    CDockBehavior const* const dock = static_cast<CDockBehavior const*>(m_BehaviorDispatchTable[BEHAVIOR_DOCK]);
    if (dock == nullptr)
        return false;

    outPort = dock->GetWatchedTarget();
    outIndex = dock->GetDockPortIndex();
    return true;
}

// Retail: 0x062d4a10
unsigned IBehaviorManager::GetParentID()
{
    return m_Sys->SelfTarget.Iface->GetID();
}

// Retail: 0x062d4430
void IBehaviorManager::GetPersonality(pub::AI::Personality& outPersonality)
{
    outPersonality = m_Sys->PersonalityData;
}

// Retail: 0x062d2b00
pub::AI::ScanResponse IBehaviorManager::GetScanResponse()
{
    return m_Sys->Targeting.GetScanResponse();
}

// Retail: 0x062d4370
const Vector IBehaviorManager::GetShipUpDirection()
{
    return m_ShipUpDirection;
}

IStateGraph const* IBehaviorManager::GetStateGraph()
{
    return m_StateGraph;
}

SystemManager* IBehaviorManager::GetSys()
{
    return m_Sys;
}

// Retail: 0x062d43b0
bool IBehaviorManager::GetUserTurningInputState()
{
    return m_UserTurningInputState != 0;
}

// Retail: 0x062d4b90
bool IBehaviorManager::LockManeuvers(bool lock)
{
    m_LockManeuversByte = lock;
    return true;
}

// Retail: 0x062d2890
void IBehaviorManager::RefreshStateGraph()
{
    if (m_StateGraph != nullptr)
    {
        int graphID = m_StateGraph->ID;
        SetStateGraph(graphID, true);
    }
}

// Retail: 0x062d3b10
void IBehaviorManager::ResetCurrentBehaviorDirection()
{
    m_BehaviorDirty = 1;
    CBehavior* const behaviorObj = (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
                                       ? m_BehaviorDispatchTable[m_CurrentBehaviorIndex]
                                       : nullptr;
    if (behaviorObj != nullptr)
    {
        Vector zeroDir = {0.0f, 0.0f, 0.0f};
        behaviorObj->SetDirection(zeroDir);
    }
    m_LastCommandedDirection = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x062da4d0
void IBehaviorManager::SetCameraMode(IBehaviorManager::IBehaviorCameraMode mode)
{
    m_CameraLevelStatus = mode;
}

// Retail: 0x062d3ef0
void IBehaviorManager::SetContentCallback(pub::AI::CContentCallback* callback)
{
    m_ContentCbPtr = callback;
    if (callback != nullptr)
    {
        m_ContentCbCreationType = (unsigned)callback->GetCreationType();
    }
}

// A directive of low priority does not cancel the others. The result is then true, even if the
// behavior refuses it.
// Retail: 0x062d3d70
bool IBehaviorManager::SetCurrentDirective(IDirectiveInfo const& dir,
                                              pub::AI::CBaseOp const* op)
{
    m_DirectiveStorage = dir;

    if (dir.Kind == DIRECTIVE_INFO_CANCEL)
    {
        m_DirectiveStorage.BehaviorID = 0;
        if (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->CancelNotify();
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        m_Sys->FormationLeaders.SetFollowLeader(nullptr);
        return true;
    }

    if (m_DirectiveStorage.Priority == pub::AI::DIR_PRI_LOW && dir.Kind == DIRECTIVE_INFO_BEHAVIOR)
    {
        SetCurrentBehavior((int)dir.BehaviorID, false, op);
        return true;
    }

    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
        m_BehaviorDispatchTable[index]->CancelNotify();

    if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR)
        return SetCurrentBehavior((int)m_DirectiveStorage.BehaviorID, true, op);

    SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
    return true;
}

// Retail: 0x062d3eb0
void IBehaviorManager::SetDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    // Without a free slot the callback is not stored.
    for (int i = 0; i < DIRECTIVE_CALLBACK_CAPACITY; ++i)
    {
        if (m_DirectiveCallbacks[i] == nullptr || m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = callback;
            return;
        }
    }
}

// Retail: 0x062d3f10
void IBehaviorManager::ClearDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    for (int i = 0; i < DIRECTIVE_CALLBACK_CAPACITY; ++i)
    {
        if (m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = nullptr;
        }
    }
}

// Retail: 0x062d3e80
pub::AI::OpRtype IBehaviorManager::SetDirectivePriority(
    pub::AI::DirectivePriority priority)
{
    if (m_DirectiveStorage.Kind != DIRECTIVE_INFO_CANCEL)
    {
        m_DirectiveStorage.Priority = priority;
        return pub::AI::OP_R_TYPE_ACCEPTED;
    }
    return pub::AI::OP_R_TYPE_NO_DIRECTIVE;
}

// Retail: 0x062d4400
void IBehaviorManager::SetPersonality(pub::AI::Personality const& personality)
{
    m_Sys->PersonalityData = personality;
    m_Sys->NotifyPersonalityChanged();
}

// Retail: 0x062d4350
void IBehaviorManager::SetShipUpDirection(Vector const& dir)
{
    m_ShipUpDirection = dir;
}

// Also cancels the current directive. A player always has graph 0.
// Retail: 0x062d28b0
void IBehaviorManager::SetStateGraph(int graphID, bool force)
{
    if (m_StateGraph != nullptr)
    {
        int currentGraphID = m_StateGraph->ID;
        if (currentGraphID == graphID && !force)
            return;
    }

    int effectiveGraphID = graphID;
    IObjInspect const* const self = OwnerObject();
    if (self->IsPlayer())
    {
        m_CombatAIFlags &= (unsigned char)~COMBAT_AI_FLAG_TARGETING;
        effectiveGraphID = PLAYER_STATE_GRAPH_ID;
    }

    // Solars do not look for targets either.
    unsigned int type = (unsigned int)force;
    OwnerObject()->GetType(type);
    if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        m_CombatAIFlags &= (unsigned char)~COMBAT_AI_FLAG_TARGETING;

    IStateGraph const* newGraph = pub::StateGraph::GetStateGraphInternal(effectiveGraphID);
    if (newGraph == m_StateGraph)
        return;
    m_StateGraph = const_cast<IStateGraph*>(newGraph);
    if (newGraph == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "IBehaviorManager: state graph not found in database!");
        return;
    }

    IDirectiveInfo dir;
    dir.Kind = DIRECTIVE_INFO_CANCEL;
    dir.Priority = pub::AI::DIR_PRI_NONE;
    dir.BehaviorID = (unsigned)BEHAVIOR_NONE;
    SetCurrentDirective(dir, nullptr);
}

// Retail: 0x062d4aa0
void IBehaviorManager::SetTurnSensitivity(float sensitivity)
{
    // Stores 1 minus the sensitivity.
    m_TurnSensitivity = sensitivity;
    if (!(m_TurnSensitivity > 0.0f))
    {
        m_TurnSensitivity = 0.0f;
    }
    else if (!(m_TurnSensitivity < MAX_TURN_SENSITIVITY))
    {
        m_TurnSensitivity = MAX_TURN_SENSITIVITY;
    }
    m_TurnSensitivity = 1.0f - m_TurnSensitivity;
}

// Retail: 0x062d4b20
float IBehaviorManager::GetTurnSensitivityFactor() const
{
    return m_TurnSensitivity;
}

// Retail: 0x062d43a0
void IBehaviorManager::SetUserTurningInputState(bool state)
{
    m_UserTurningInputState = state ? 1 : 0;
}

// Retail: 0x062d4330
void IBehaviorManager::SubmitCameraUp(Vector const& up)
{
    m_CameraUp = up;
}

// Retail: 0x062d3c60
void IBehaviorManager::UpdateCurrentBehaviorAfterburner(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetAfterburner(on);
}

// Retail: 0x062d3d40
void IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance(bool on)
{
    m_Sys->Thrust.SetAutoAvoidance(on);
}

// Retail: 0x062d3cf0
void IBehaviorManager::UpdateCurrentBehaviorAutoLevel(bool on)
{
    m_Sys->Thrust.SetAutoLevel(on ? 1 : 0);

    Vector zeroDir = {0.0f, 0.0f, 0.0f};
    UpdateCurrentBehaviorDirection(zeroDir);
}

// Retail: 0x062d3cc0
void IBehaviorManager::UpdateCurrentBehaviorBrakeReverse(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->BrakeReverse(on);
}

// Retail: 0x062d3be0
void IBehaviorManager::UpdateCurrentBehaviorCruise(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;

    if (m_Pathfind != nullptr && m_Pathfind->IsCruiseUnobstructed())
    {
        m_BehaviorDirty = 1;
        current->SetCruise(on);
        return;
    }

    ObjAffectOf(OwnerObject())->PlayShipVoice(SHIP_VOICE_CRUISE_BLOCKED, 0);
}

// In level camera mode the input is turned into ship space. m_LastCommandedDirection keeps the
// input itself.
// Retail: 0x062d3690
void IBehaviorManager::UpdateCurrentBehaviorDirection(Vector const& dir)
{

    // z has no limit.
    Vector clamped = dir;
    if (clamped.x < -1.0) clamped.x = -1.0f;
    if (clamped.x > 1.0) clamped.x = 1.0f;
    if (clamped.y < -1.0) clamped.y = -1.0f;
    if (clamped.y > 1.0) clamped.y = 1.0f;

    bool const isZero = (((double)clamped.z * clamped.z + (double)clamped.y * clamped.y) +
                          (double)clamped.x * clamped.x) == 0.0;
    m_UserTurningInputState = isZero ? 0 : 1;

    if (m_CurrentBehaviorIndex != BEHAVIOR_NONE && m_BehaviorDispatchTable[m_CurrentBehaviorIndex] != nullptr)
    {
        CBehavior* const behaviorObj = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
        m_BehaviorDirty = 1;

        if (m_CameraLevelStatus != CAMERA_MODE_LEVEL || m_LevelCameraFlag == 0)
        {
            behaviorObj->SetDirection(clamped);
        }
        else
        {
            IObjInspect const* const ship = OwnerObject();
            Matrix const shipRotation = ship->GetTransform().rotation;

            Matrix frame;
            frame.e[0][0] = 1.0f;
            frame.e[1][1] = 1.0f;
            frame.e[2][2] = 1.0f;

            if (m_LevelCameraFlag != 0)
            {
                Matrix const shipRotation2 = ship->GetTransform().rotation;
                if (isZero)
                {
                    Vector const worldUp{ 0.0f, 1.0f, 0.0f };
                    Vector const column2 = MatrixColumn2(shipRotation2);
                    double const dotUp = ((double)column2.z * worldUp.z +
                                          (double)column2.y * worldUp.y) +
                                         (double)column2.x * worldUp.x;
                    if (LEVEL_CAMERA_THRESHOLD > std::fabs(dotUp))
                    {
                        // As in RelevelShipUpDirection.
                        m_LevelCameraFlag = 0;
                        if (m_Sys->Thrust.CheckSteeringGate())
                        {
                            frame.e[0][0] = 0.0f;
                            frame.e[0][1] = 1.0f;
                            frame.e[0][2] = 0.0f;
                            m_ShipUpDirection = Vector{ 0.0f, 1.0f, 0.0f };
                        }
                        m_LevelCameraFlag = 1;
                    }
                }
            }
            // While the player steers, the up direction of the camera counts.
            if (!isZero)
                m_ShipUpDirection = m_CameraUp;

            Vector const forward{ -shipRotation.e[0][2], -shipRotation.e[1][2], -shipRotation.e[2][2] };
            Vector const upHint = m_ShipUpDirection;
            float const frameThreshold = (float)((double)STEERING_FRAME_MARGIN + LEVEL_CAMERA_THRESHOLD);
            Vector steer;
            if (BuildPerpendicularFrame(forward, &frame, frameThreshold, &upHint))
            {
                Vector const column0{ frame.e[0][0], frame.e[1][0], frame.e[2][0] };
                Vector const local0 = InverseRotateVector(shipRotation, column0);
                Vector const column1{ frame.e[0][1], frame.e[1][1], frame.e[2][1] };
                Vector const local1 = InverseRotateVector(shipRotation, column1);

                steer.x = (float)((double)local0.x * clamped.x -
                                             (double)local1.x * clamped.y);
                steer.y = (float)((double)local1.y * clamped.y -
                                             (double)local0.y * clamped.x);
                steer.z = clamped.z;
            }
            else
            {
                steer = Vector{ 0.0f, 0.0f, 0.0f };
            }
            behaviorObj->SetDirection(steer);
        }
    }

    m_LastCommandedDirection = clamped;
}

// Retail: 0x062d3bb0
void IBehaviorManager::UpdateCurrentBehaviorEngageEngine(bool on)
{
    // Unlike the others, this does not set m_BehaviorDirty.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    current->EngageEngine(on);
}

// Retail: 0x062d3c90
void IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst(StrafeDir dir)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SlideStrafeBurst(dir);
}

// Retail: 0x062d3b80
void IBehaviorManager::UpdateCurrentBehaviorThrottle(float throttle)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetThrottle(throttle);
}

// Retail: 0x062d3d60
void IBehaviorManager::UpdateLevelCamera(bool enable)
{
    m_LevelCameraFlag = enable ? 1 : 0;
}

// Runs the entries whose time is over. A duration of 0 keeps them from entering the queue again.
// Retail: 0x062d4450
void IBehaviorManager::UpdateNotificationQueue(float dt)
{
    for (auto it = m_NotificationQueue.begin(); it != m_NotificationQueue.end();)
    {
        it->Timer -= dt;
        if (!(it->Timer <= 0.0f))
        {
            ++it;
            continue;
        }

        if (it->Mode == NOTIFICATION_MODE_QUEUE)
            QueueNotification(WatchedObject(it->QueueTarget), it->Notification, 0.0f);
        else if (it->Mode == NOTIFICATION_MODE_INSERT)
            InsertNotification(WatchedObject(it->InsertTarget), it->Notification, 0.0f);

        // The call above can add entries, so the next one is read only now.
        it = m_NotificationQueue.erase(it);
    }
}

// Notifies the followers of target after duration seconds.
// Retail: 0x062d4520
void IBehaviorManager::QueueNotification(IObjRW* target, FormationNotification notification, float duration)
{
    if (duration > 0.0f)
    {
        QueuedNotification& entry = m_NotificationQueue.emplace_back();
        entry.Mode = NOTIFICATION_MODE_QUEUE;
        entry.QueueTarget.Set(target);
        entry.Notification = notification;
        entry.Timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    int const NOTIFICATION_FOLLOWER_CAPACITY = 16;
    IObjRW* followerBuf[NOTIFICATION_FOLLOWER_CAPACITY];
    int const count = target->GetFormationFollowers(followerBuf, NOTIFICATION_FOLLOWER_CAPACITY);
    for (int i = 0; i < count; ++i)
    {
        if (followerBuf[i] != nullptr)
            InsertNotification(followerBuf[i], notification, 0.0f);
    }
}

// Notifies one ship after duration seconds.
// Retail: 0x062d4750
void IBehaviorManager::InsertNotification(IObjRW* target, FormationNotification notification, float duration)
{
    if (duration > 0.0f)
    {
        QueuedNotification& entry = m_NotificationQueue.emplace_back();
        entry.Mode = NOTIFICATION_MODE_INSERT;
        CWatchable const* selfWatched = m_OwnerWatcher.Target();
        entry.QueueTarget.Set(selfWatched);
        entry.InsertTarget.Set(target);
        entry.Notification = notification;
        entry.Timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    CObject const* owner = target->Cobject();
    if (owner == nullptr)
        return;
    CObject* ownerObj = const_cast<CObject*>(owner);
    if (!IsObjectClass(ownerObj, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* mgr = static_cast<CEqObj*>(ownerObj)->GetBehaviorInterface();
    if (mgr == nullptr)
        return;

    switch (notification)
    {
    case FORMATION_NOTIFY_UPDATE_FORMATION:
        if (mgr->m_CurrentBehaviorIndex == BEHAVIOR_FORMATION && mgr->m_BehaviorDispatchTable[BEHAVIOR_FORMATION] != nullptr)
        {
            mgr->m_BehaviorDispatchTable[BEHAVIOR_FORMATION]->OnUpdate();
        }
        [[fallthrough]];
    case FORMATION_NOTIFY_CLEAR_ATTACK:
        mgr->m_Sys->FormationLeaders.SetForceAttackFormation(0);
        break;
    case FORMATION_NOTIFY_SET_ATTACK:
        mgr->m_Sys->FormationLeaders.SetForceAttackFormation(1);
        break;
    case FORMATION_NOTIFY_RELAY_CLEAR:
        {
            mgr->QueueNotification(mgr->OwnerObject(), FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
        }
        break;
    default:
        break;
    }
}

// Retail: 0x062d2b10
void IBehaviorManager::UpdateBehaviorTick(float dt)
{
    if (m_TickSuppressedFlag != 0)
        return;
    if (m_OwnerWatcher.Target() == nullptr)
        return;

    TimerTableKeepCacheScope const keepCacheScope(&m_Sys->Timers);

    UpdateNotificationQueue(dt);

    if (m_StateGraph == nullptr)
    {
        return;
    }

    m_Sys->Update(dt);
    m_Sys->FormationLeaders.SyncFormationLeader();

    bool const isPlayer = m_Sys->SelfTarget.Iface->IsPlayer();

    if ((m_CombatAIFlags & COMBAT_AI_FLAG_TARGETING) != 0)
        UpdateTargeting(dt);

    if (!isPlayer)
    {
        m_Sys->GunGroups.ScanAutoTurretTargets(dt);
        m_Sys->GunGroups.FireAutoTurrets();
    }

    m_Pathfind->Update(dt);

    if (OwnerObject()->IsPlayer())
        ReapplyCommandedDirection();

    if (m_ContentCbPtr != nullptr)
        ReportScanState();

    bool const reevaluationDue = AdvanceBehaviorTimers(dt);
    bool const forcedOrder = m_DirectiveStorage.IsAlwaysExecute();
    bool const wasIdle = m_CurrentBehaviorIndex == BEHAVIOR_IDLE;
    if (wasIdle)
        m_ReevaluateTimer = 0.0f;

    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* currentBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (currentBehavior == nullptr)
        return;

    // A forced directive still tests whether it is done, but no other behavior is chosen. An idle
    // ship chooses at every update.
    bool reevaluate = wasIdle || (reevaluationDue && !forcedOrder);
    if (wasIdle || reevaluationDue)
    {
        int const polled = currentBehavior->OnEvaluateReadiness(m_ElapsedTime);
        if (polled == BEHAVIOR_READINESS_DONE)
        {
            // OnEvaluateReadiness can change m_CurrentBehaviorIndex.
            int const finishedIndex = m_CurrentBehaviorIndex;
            m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_FAILED;
            m_PendingCompletedBehavior = finishedIndex;
            if (finishedIndex != BEHAVIOR_NONE)
                CompleteDirective();
            m_PendingCompletedBehavior = BEHAVIOR_NONE;
            return;
        }
    }

    int const behaviorStatus = currentBehavior->GetStatus();
    if (behaviorStatus == BEHAVIOR_UPDATE_FINISHED || behaviorStatus == BEHAVIOR_UPDATE_ABORTED)
        reevaluate = true;
    if (behaviorStatus == BEHAVIOR_UPDATE_BUSY)
        reevaluate = false;

    // A threat interrupts even a busy behavior, but not a forced directive.
    if (!forcedOrder)
    {
        if (m_Sys->Timers.IsEngineKillFaceDamageTimerActive() && m_CurrentBehaviorIndex != BEHAVIOR_FACE)
            reevaluate = true;
        if (m_Sys->Timers.HasMissileReactionTarget() && m_CurrentBehaviorIndex != BEHAVIOR_EVADE)
            reevaluate = true;
    }

    if (OwnerObject()->IsPlayer())
    {
        UpdatePlayerControlState(behaviorStatus);
        reevaluate = false;
    }

    if (m_LockManeuversByte != 0)
        reevaluate = false;

    if (reevaluate)
        ReevaluateBehavior();

    TickCurrentBehavior(reevaluate);

    // A result only counts for the current behavior, or for a launch.
    if (m_PendingCompletedBehavior != BEHAVIOR_NONE &&
        (m_PendingCompletedBehavior == m_CurrentBehaviorIndex || m_PendingCompletedBehavior == BEHAVIOR_LAUNCH))
        CompleteDirective();
    m_PendingCompletedBehavior = BEHAVIOR_NONE;
}

void IBehaviorManager::UpdateTargeting(float dt)
{
    double const sumD = (double)dt + (double)m_AttackOverrideTimer;
    m_AttackOverrideTimer = (float)sumD;
    if (sumD > (double)m_AttackOverridePeriod)
    {
        m_AttackOverrideTimer = (float)std::fmod((double)m_AttackOverrideTimer,
                                                           (double)m_AttackOverridePeriod);
        m_Sys->Targeting.UpdateAttackTargetOverride();
    }

    // m_InSightsTargetID stays as it is.
    IObjRW* const target = m_Sys->Targeting.GetTarget();
    if (target == nullptr)
        return;

    m_Sys->GunGroups.RunFireControlTick(target);

    ReportTargetInSights(target);
}

// Reports a target once when it comes into sight.
void IBehaviorManager::ReportTargetInSights(IObjRW* target)
{
    AITarget* const selfRecord = &m_Sys->SelfTarget;
    bool inSights = false;
    if (m_ContentCbPtr != nullptr
        && !m_Sys->SelfTarget.Iface->IsPlayer()
        && IsAlignedAndOutsideHeadingCone(selfRecord, target, IN_SIGHTS_HEADING_COSINE)
        && IsWithinInterceptRangeOfIface(selfRecord, target, IN_SIGHTS_RANGE))
    {
        inSights = true;
    }

    if (inSights)
    {
        if (m_InSightsTargetID != target->GetID())
        {
            unsigned int const targetID = target->GetID();
            m_InSightsTargetID = targetID;
            m_ContentCbPtr->ShipInSightsEvent(targetID);
        }
    }
    else
    {
        m_InSightsTargetID = 0;
    }
}

// Repeats the last steering input of the player.
void IBehaviorManager::ReapplyCommandedDirection()
{
    double const magSq = (double)m_LastCommandedDirection.x * m_LastCommandedDirection.x
                       + (double)m_LastCommandedDirection.y * m_LastCommandedDirection.y
                       + (double)m_LastCommandedDirection.z * m_LastCommandedDirection.z;
    if (magSq != 0.0)
        UpdateCurrentBehaviorDirection(m_LastCommandedDirection);
}

// Reports only a change.
void IBehaviorManager::ReportScanState()
{
    bool scanState = (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_COMBAT_OVER) && (m_CurrentBehaviorIndex == BEHAVIOR_GOTO)
                         && (m_DirectiveStorage.Kind == DIRECTIVE_INFO_CANCEL || m_DirectiveStorage.Priority == pub::AI::DIR_PRI_LOW);
    if (scanState != (m_ScanState != 0))
    {
        m_ScanState = scanState ? 1 : 0;
        m_ContentCbPtr->ScanStateChange(scanState);
    }
}

bool IBehaviorManager::AdvanceBehaviorTimers(float dt)
{
    double const elapsed = (double)dt + m_ReevaluateTimer;
    m_ReevaluateTimer = (float)elapsed;
    m_BehaviorDeltaTime = dt + m_BehaviorDeltaTime;
    m_ElapsedTime = dt + m_ElapsedTime;
    if (!(elapsed >= BEHAVIOR_REEVALUATION_PERIOD))
        return false;
    m_ReevaluateTimer = (float)std::fmod((double)m_ReevaluateTimer, (double)BEHAVIOR_REEVALUATION_PERIOD);
    return true;
}

// Ends the directive and returns to the default behavior.
void IBehaviorManager::CompleteDirective()
{
    m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
    SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
    NotifyDirectiveCallbacks();
}

// A finished behavior of a player's ship ends at once.
void IBehaviorManager::UpdatePlayerControlState(int behaviorStatus)
{
    if (behaviorStatus == BEHAVIOR_UPDATE_FINISHED || behaviorStatus == BEHAVIOR_UPDATE_ABORTED)
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);

    m_AllowUserSteering = true;
    m_DockingPortFlag = 0;
    m_DockingPortStatus = DOCKING_PORT_STATUS_NONE;

    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE || m_CurrentBehaviorIndex == BEHAVIOR_FREE_FLIGHT)
        return;

    CBehavior* const active = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    m_AllowUserSteering = active->AllowUserSteering();
    if (behaviorStatus == BEHAVIOR_UPDATE_BUSY || m_LockManeuversByte != 0)
        m_DockingPortFlag = 1;

    IObjRW* target = nullptr;
    bool proximityGated = false;
    if (m_CurrentBehaviorIndex == BEHAVIOR_DOCK)
    {
        target = active->GetDockTarget();
    }
    else if (m_CurrentBehaviorIndex == BEHAVIOR_FORMATION)
    {
        proximityGated = true;
        target = FindLeaderDockTarget();
    }

    if (target == nullptr)
        return;

    unsigned targetType = 0;
    target->GetType(targetType);

    // The target of the leader only counts within range.
    if (proximityGated && !IsWithinDockProbeRange(target))
        return;

    m_DockingPortStatus = ((targetType & OBJ_TRADELANE_RING) != 0)
                              ? DOCKING_PORT_STATUS_TRADELANE
                              : DOCKING_PORT_STATUS_DOCK;
}

// Null if the leader does not dock.
IObjRW* IBehaviorManager::FindLeaderDockTarget()
{
    IObjRW* const partner = m_Sys->FormationLeaders.GetCurrentLeader();
    if (partner == nullptr)
        return nullptr;

    if (!SinglePlayer())
    {
        // In multiplayer the object of the leader knows its target.
        IObjRW* target = nullptr;
        if (partner->GetBehaviorID() == BEHAVIOR_DOCK)
            partner->GetTarget(target);
        return target;
    }

    // In single player its dock behavior knows it.
    CObject const* const partnerObj = partner->Cobject();
    if (partnerObj == nullptr || !IsObjectClass(partnerObj, CObject::CLASS_SHIP))
        return nullptr;
    IBehaviorManager* const partnerMgr =
        static_cast<CEqObj*>(const_cast<CObject*>(partnerObj))->GetBehaviorInterface();
    if (partnerMgr == nullptr || partnerMgr->m_CurrentBehaviorIndex != BEHAVIOR_DOCK)
        return nullptr;
    return partnerMgr->m_BehaviorDispatchTable[BEHAVIOR_DOCK]->GetDockTarget();
}

bool IBehaviorManager::IsWithinDockProbeRange(IObjRW* target)
{
    Vector const& selfPos = OwnerObject()->GetPosition();
    Vector const& tgtPos = target->GetPosition();
    double const dx = (double)tgtPos.x - selfPos.x;
    double const dy = (double)tgtPos.y - selfPos.y;
    double const dz = (double)tgtPos.z - selfPos.z;
    return ((dz * dz + dy * dy) + dx * dx) < DOCK_PROBE_RANGE_SQUARED;
}

// Without a possible behavior the directive fails, and the ship returns to its default behavior.
void IBehaviorManager::ReevaluateBehavior()
{
    int preferredBehavior = BEHAVIOR_NONE;
    int const scoreCount = ScoreCandidateBehaviors(preferredBehavior);
    if (scoreCount == 0)
    {
        if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR)
        {
            m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_FAILED;
            m_PendingCompletedBehavior = (int)m_DirectiveStorage.BehaviorID;
            m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
        }
        if (m_CurrentBehaviorIndex != (int)m_DefaultBehaviorIndex)
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        return;
    }

    if (preferredBehavior == BEHAVIOR_NONE)
        preferredBehavior = DrawWeightedBehavior(scoreCount);
    SetCurrentBehavior(preferredBehavior, false, nullptr);
}

// The last behavior with SELECTED_BEHAVIOR_WEIGHT wins without a random number. All the others are
// still asked.
int IBehaviorManager::ScoreCandidateBehaviors(int& preferredBehavior)
{
    int scoreCount = 0;
    for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
    {
        CBehavior* const candidate = m_BehaviorDispatchTable[index];

        // OnEvaluateReadiness can change the graph and the current behavior.
        float weight = m_StateGraph->Weights[m_CurrentBehaviorIndex][index];

        // A directive replaces the weight of the graph, even a weight of 0.
        if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR && (int)m_DirectiveStorage.BehaviorID == index)
            weight = DIRECTIVE_WEIGHT;
        if (weight == 0.0f)
            continue;

        int const verdict = candidate->OnEvaluateReadiness(m_ElapsedTime);
        if (verdict == BEHAVIOR_READINESS_SELECT)
            weight = SELECTED_BEHAVIOR_WEIGHT;
        else if (verdict >= BEHAVIOR_READINESS_NOT_READY && verdict <= BEHAVIOR_READINESS_DONE)
            continue;

        if (!(weight > 0.0f))
            continue;

        m_BehaviorScores[scoreCount].Weight = weight;
        m_BehaviorScores[scoreCount].BehaviorIndex = index;
        if (weight == SELECTED_BEHAVIOR_WEIGHT)
            preferredBehavior = index;
        ++scoreCount;
    }
    return scoreCount;
}

// Chooses by weight at random.
int IBehaviorManager::DrawWeightedBehavior(int scoreCount)
{
    double total = 0.0;
    for (int index = 0; index < scoreCount; ++index)
    {
        total += m_BehaviorScores[index].Weight;
        m_BehaviorScores[index].Weight = (float)total;
    }
    float const totalWeight = (float)total;
    double const unit = (double)rand() / (RAND_MAX + 1.0);
    float const pick = (float)(((double)totalWeight - MIN_BEHAVIOR_DRAW) * unit + MIN_BEHAVIOR_DRAW);

    // Rounding can put the number above the last sum.
    int picked = 0;
    while (picked < scoreCount - 1 && !(m_BehaviorScores[picked].Weight > pick))
        ++picked;
    int const chosen = m_BehaviorScores[picked].BehaviorIndex;

    if (chosen == BEHAVIOR_NONE)
        __debugbreak();
    return chosen;
}

// The behavior runs every BEHAVIOR_TICK_PERIOD, or at once after an input or a new choice.
void IBehaviorManager::TickCurrentBehavior(bool reevaluate)
{
    CBehavior* const tickBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (m_BehaviorDeltaTime >= BEHAVIOR_TICK_PERIOD || m_BehaviorDirty != 0 || reevaluate)
    {
        tickBehavior->SetDeltaTime(m_BehaviorDeltaTime);
        tickBehavior->OnUpdate();
        m_BehaviorDeltaTime = 0.0f;
        m_BehaviorDirty = 0;
    }

    tickBehavior->PostUpdate();
}

void IBehaviorManager::NotifyDirectiveCallbacks()
{
    for (int index = 0; index < DIRECTIVE_CALLBACK_CAPACITY; ++index)
    {
        pub::AI::CDirectiveCallback* const cb = m_DirectiveCallbacks[index];
        if (cb != nullptr)
            cb->OnDirectiveComplete(m_PendingCompletedBehavior, m_PendingDirectiveResult);
    }
}

// Retail: 0x062d29a0
void IBehaviorManager::SetDirectiveResult(int completedBehavior, pub::AI::DirectiveResult directiveResult)
{
    m_PendingDirectiveResult = directiveResult;
    m_PendingCompletedBehavior = completedBehavior;
}

// Retail: 0x062d35c0
void IBehaviorManager::RelevelShipUpDirection(bool apply)
{
    if (m_LevelCameraFlag == 0)
        return;

    Matrix const rotation = OwnerObject()->GetTransform().rotation;
    if (!apply)
        return;

    double const forwardY =
        std::fabs(((double)rotation.e[2][2] + rotation.e[0][2]) * 0.0f + rotation.e[1][2]);
    if (!(LEVEL_CAMERA_THRESHOLD > forwardY))
        return;

    // CheckSteeringGate reads m_LevelCameraFlag, which must be off here.
    m_LevelCameraFlag = 0;
    if (m_Sys->Thrust.CheckSteeringGate())
    {
        m_ShipUpDirection = Vector{ 0.0f, 1.0f, 0.0f };
    }
    m_LevelCameraFlag = 1;
}

// Retail: 0x062d2ad0
bool IBehaviorManager::RequestFleeDestination(Uint objectID,
                                              pub::AI::CContentCallback::FleeReason reason,
                                              pub::AI::CContentCallback::FleeDestinationType& outType,
                                              Vector& outPosition, Uint& outParam, float& outRadius)
{
    if (m_ContentCbPtr != nullptr)
        return m_ContentCbPtr->RequestFleeDestination(objectID, reason, outType, outPosition,
                                                      outParam, outRadius);
    return false;
}

// Retail: 0x062d29c0
bool IBehaviorManager::NotifyFollowEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::FollowStatusType status,
                                         float distance)
{
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_FOLLOW)
        return false;
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->FollowEvent(objectID1, objectID2, status, distance);
        return true;
    }
    return false;
}

// Retail: 0x062d2a10
bool IBehaviorManager::NotifyTetherEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::TetherStatusType status,
                                         Vector const& position)
{
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED)
        return false;
    if (m_CurrentBehaviorIndex != BEHAVIOR_GOTO && m_CurrentBehaviorIndex != BEHAVIOR_DOCK)
        return false;
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->TetherObjectEvent(objectID1, objectID2, status, position);
        return true;
    }
    return false;
}

// Retail: 0x062d2a70
bool IBehaviorManager::NotifyGuideEvent(unsigned selfID, unsigned watchedID, int eventCode,
                                        float clearance, Vector const* point)
{
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_GUIDE)
        return false;

    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->LeadObjectEvent(
            selfID, watchedID, (pub::AI::CContentCallback::LeadProgressType)eventCode, clearance, *point);
        return true;
    }

    return false;
}

// The new behavior also starts if it refuses the directive. The result is then false.
// Retail: 0x062d3420
bool IBehaviorManager::SetCurrentBehavior(int newIndex, bool force, pub::AI::CBaseOp const* directiveArg)
{
    int effectiveIndex = newIndex;

    if (m_Sys->SelfTarget.Iface->IsPlayer())
    {
        if ((m_ManeuverMask & (2u << ((unsigned)newIndex & 31))) != 0)
            return false;
        if (m_LockManeuversByte != 0)
            return false;

        // A player's ship releases its controls instead of becoming idle.
        if (newIndex == BEHAVIOR_IDLE)
        {
            effectiveIndex = (int)m_DefaultBehaviorIndex;
            ThrustManager* const thrust = &m_Sys->Thrust;
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
            Vector zero = {0.0f, 0.0f, 0.0f};
            thrust->SetAxisThrottle(zero);
            zero = {0.0f, 0.0f, 0.0f};
            thrust->SetNudgeDirection(zero);
            thrust->SetStrafeDir(STRAFE_NONE);
            thrust->SetThrustersActive(false);
        }
    }

    if (m_CurrentBehaviorIndex == effectiveIndex && !force)
        return true;

    CBehavior* const outgoing = (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
                                   ? m_BehaviorDispatchTable[m_CurrentBehaviorIndex]
                                   : nullptr;
    CBehavior* const incoming = (effectiveIndex != BEHAVIOR_NONE)
                                   ? m_BehaviorDispatchTable[effectiveIndex]
                                   : nullptr;

    bool result = true;

    if (outgoing != nullptr)
        outgoing->OnDisengage();

    if (incoming != nullptr)
    {
        if (directiveArg != nullptr)
            result = incoming->OnApplyDirective(directiveArg);
        incoming->OnEngage();
    }

    m_CurrentBehaviorIndex = effectiveIndex;

    IObjRW* const watchedObj = OwnerObject();
    CObject const* const owned = watchedObj->Cobject();
    if (owned != nullptr && IsObjectClass(owned, CObject::CLASS_EQ_OBJ))
    {
        static_cast<CEqObj*>(const_cast<CObject*>(owned))->BehaviorIndex = effectiveIndex;
    }

    return result;
}

// The current behavior gets only the events of trade lanes and of objects that leave through a
// gate.
// Retail: 0x062d3f90
void IBehaviorManager::OnEvent(BehaviorManagerEvent const* event)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    if ((unsigned int)event->EventType > (unsigned int)BehaviorManagerEvent::EVENT_OBJECT_DYING)
        return;

    void* const data = event->Data;
    FormationLeaderState* const formation = &m_Sys->FormationLeaders;
    switch (event->EventType)
    {
    case BehaviorManagerEvent::EVENT_DAMAGE_TAKEN:
        m_Sys->Timers.AccumulateTimerLevel(data);
        return;

    case BehaviorManagerEvent::EVENT_MUNITION_HIT:
        return;

    case BehaviorManagerEvent::EVENT_SET_MANEUVER:
    {
        // The maneuver that the directive asked for is done.
        SetManeuverInfo const* const maneuver = static_cast<SetManeuverInfo const*>(data);
        if (m_DirectiveStorage.Kind != DIRECTIVE_INFO_MANEUVER)
            return;
        int const oldTarget = (int)m_DirectiveStorage.BehaviorID;
        if ((int)maneuver->ManeuverID != oldTarget)
            return;
        m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
        m_DirectiveStorage.BehaviorID = (unsigned)BEHAVIOR_NONE;
        m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_COMPLETED;
        m_PendingCompletedBehavior = oldTarget;
        return;
    }

    case BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM:
    {
        BehaviorLeftSystemEvent* const left = static_cast<BehaviorLeftSystemEvent*>(data);
        unsigned int& leftID = left->ShipID;
        unsigned int const& leftFlags = left->GateType;

        m_Sys->GunGroups.ClearGunTargets();

        CObject const* const watchedCobj =
            OwnerObject()->Cobject();
        if (watchedCobj != nullptr &&
            IsObjectClass(watchedCobj, CObject::CLASS_SHIP))
            static_cast<CShip*>(const_cast<CObject*>(watchedCobj))->LeavingSystemUpdate(leftID);

        if (leftID == m_Sys->SelfTarget.Iface->GetID())
            formation->SetLeaderExitGateID(0);

        m_Sys->ClearFormationLeaderWatcherIfTarget((int)leftID);

        for (int index = 0; index < BEHAVIOR_REGISTRY_SIZE; ++index)
        {
            CBehavior* const entry = m_BehaviorDispatchTable[index];
            if (entry != nullptr)
                entry->OnObjectLeftSystem(leftID);
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
        {
            IObjRW* leader = nullptr;
            OwnerObject()->GetFormationLeader(leader);
            if (leader != nullptr &&
                leader->GetID() == leftID)
            {
                IObjRW* const self = OwnerObject();
                unsigned int const leaderID = leader->GetID();
                if (leaderID != self->GetID())
                    formation->SetLeaderExitGateID(left->GateID);
            }
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(event);
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) == 0)
            return;
        if (!m_Sys->SelfTarget.Iface->IsPlayer())
            return;
        if (m_CurrentBehaviorIndex != BEHAVIOR_FORMATION)
            return;
        if (leftID != m_Sys->SelfTarget.Iface->GetID())
            return;
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
        return;
    }

    case BehaviorManagerEvent::EVENT_TRADELANE:
    {
        // The behavior needs the order of the leader when it handles the event.
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(data);
        IObjRW* const watched = m_Sys->FormationLeaders.GetCurrentLeader();
        if (watched != nullptr && watched->GetID() == lane->ShipID)
        {
            formation->SetDirectiveOrder(lane->EnteringLane, lane->EntranceID, lane->ExitID,
                                         lane->MidLane, lane->SpawnOffset);
        }
        m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(event);
        return;
    }

    case BehaviorManagerEvent::EVENT_DOCK_REQUEST:
    {
        BehaviorDockRequestEvent const* const request = static_cast<BehaviorDockRequestEvent const*>(data);
        IObjRW* const watched = m_Sys->FormationLeaders.GetCurrentLeader();
        if (watched == nullptr)
            return;
        if (watched->GetID() !=
            request->ShipID)
            return;
        if ((request->TargetType & (OBJ_DOCKING_RING | OBJ_STATION)) == 0)
            return;
        formation->SetLeaderDockTargetID(request->TargetID,
                        request->HasPort);
        return;
    }

    case BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED:
        m_Sys->Timers.AppendTimerListEntry(data);
        return;

    case BehaviorManagerEvent::EVENT_OBJECT_DYING:
        // After the death of its ship the AI stops.
        if (*static_cast<unsigned int const*>(data) ==
            m_Sys->SelfTarget.Iface->GetID())
        {
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
            m_TickSuppressedFlag = 1;
            return;
        }
        m_Sys->FormationLeaders.SuppressCurrentLeader();
        return;
    }
}
