// An NPC launches from a base or a ship, with its shield off and with a time limit.
//
// Declared in LaunchBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LaunchBehavior.

#include "LaunchBehavior.h"

#include <cmath>

#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"

#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"
#include "Common/INIReader.h"
#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "AI/AISteerInternal.h"
#include "Common/DecompExtended.h"

namespace
{
    // angle is in radians.
    // Retail: 0x062ce320
    void RotateBasisRowsXZ(Matrix& basis, double angle)
    {
        const double cos = X87Cos(angle);
        const double sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double x = basis.e[row][0];
            const double z = basis.e[row][2];
            basis.e[row][0] = (float)(x * cos - sin * z);
            basis.e[row][2] = (float)(cos * z + x * sin);
        }
    }

    float s_LaunchExitBaySpeed = 15.0f;
    float s_LaunchBerthExitThrottle = 0.5f;

    const DecompExtended::Key LAUNCH_KEYS[] = {
        DecompExtended::Float("Launch", "exit_bay_throttle_scale", &s_LaunchExitBaySpeed,
                            15.0f, DecompExtended::SIDE_BOTH, "m/s",
                            "Speed of a ship that flies out of a bay, if its launch path is not "
                            "straight.")
            .AtLeast(0.01),
        DecompExtended::Float("Launch", "berth_exit_throttle", &s_LaunchBerthExitThrottle, 0.5f,
                            DecompExtended::SIDE_BOTH, "fraction of full throttle",
                            "Throttle of a ship at the end of its launch from a berth of a "
                            "station.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_LaunchKeysRegistration(LAUNCH_KEYS);
} // namespace

namespace
{
    // In seconds.
    constexpr float LAUNCH_DWELL_DURATION = 3.5f;
    constexpr float PLAYER_LAUNCH_TIMEOUT = 15.0f;
    constexpr float NPC_LAUNCH_TIMEOUT = 60.0f;

    constexpr int LAUNCH_REFUSED_PORT = -2;

    // In metres.
    constexpr float STRAIGHT_LAUNCH_ARRIVAL_RANGE = 25.0f;
    constexpr float BAY_EXIT_ARRIVAL_RANGE = 5.0f;
    constexpr float FLY_OUT_ARRIVAL_RANGE = 15.0f;

    // In radians.
    constexpr float TURN_AROUND_FACING_TOLERANCE = PI_FLOAT / 8.0f;
} // namespace

// Retail: 0x062cd640
CLaunchBehavior::CLaunchBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_LaunchState(LAUNCH_STATE_NONE)
    , m_TargetWatcher()
    , m_SystemID(NO_SYSTEM_ID)
    , m_DockPortIndex(0)
    , m_StraightLaunch(false)
    , m_LaunchDwellElapsed(0.0f)
    , m_TotalLaunchElapsed(0.0f)
    , m_LaunchTimeout(0.0f)
    , m_LaunchOffset{}
    , m_OuterPoint{}
    , m_MiddlePoint{}
    , m_DockPoint{}
    , m_LaunchExitSpeed(s_LaunchExitBaySpeed)
    , m_HalfThrottleOnExit(false)
    , m_FlipHeadingOnExit(false)
{
}

// Retail: 0x062cd700
CLaunchBehavior::~CLaunchBehavior()
{
    m_TargetWatcher.Set(nullptr);
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// Retail: 0x062cd790
bool CLaunchBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))
        return false;

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Move.SetMode(MOVE_MODE_ENGINE);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_LaunchTimeout = IsSelfPlayer() ? PLAYER_LAUNCH_TIMEOUT : NPC_LAUNCH_TIMEOUT;

    return true;
}

// The shield is off until the ship has left.
// Retail: 0x062cd830
void CLaunchBehavior::OnEngage()
{
    CBehavior::OnEngage();

    m_SystemID = FetchSystemID();

    m_SysMgr->GunGroups.SetShieldActive(false);

    m_LaunchState = LAUNCH_STATE_DWELL;
    m_StraightLaunch = false;
    m_LaunchDwellElapsed = 0.0f;
    m_TotalLaunchElapsed = 0.0f;

    SetAvoidanceAllowed(false);
}

// Retail: 0x062cd8b0
void CLaunchBehavior::OnDisengage()
{
    m_Move.Commit();
    m_Face.Commit();

    CBehavior::OnDisengage();

    m_SysMgr->GunGroups.SetShieldActive(true);

    SetAvoidanceAllowed(true);

    m_DirectiveAccepted = false;
    m_DisengageRequested = true;

    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_LAUNCH, pub::AI::DIRECTIVE_RESULT_COMPLETED);
}

// Retail: 0x062cd910
BehaviorReadiness CLaunchBehavior::OnEvaluateReadiness()
{
    const BehaviorUpdateResult lastResult = GetStatus();
    if (lastResult == BEHAVIOR_UPDATE_FINISHED || lastResult == BEHAVIOR_UPDATE_ABORTED)
        return BEHAVIOR_READINESS_NOT_READY;
    return m_DirectiveAccepted ? BEHAVIOR_READINESS_SELECT : BEHAVIOR_READINESS_NOT_READY;
}

// Retail: 0x062cdf30
bool CLaunchBehavior::OnApplyDirective(const pub::AI::CBaseOp* directiveOp)
{
    const pub::AI::CDirectiveLaunchOp* const op = static_cast<const pub::AI::CDirectiveLaunchOp*>(directiveOp);
    const IObjRW* const found = FindLaunchObject(m_SysMgr, op);
    const CWatchable* const foundWatchable = found;

    if (foundWatchable != m_TargetWatcher.Target())
        m_TargetWatcher.Set(foundWatchable);

    m_DockPortIndex = op->DockPortIndex;

    if (WatchedObject(m_TargetWatcher) != nullptr)
    {
        m_DirectiveAccepted = true;
        return true;
    }

    m_DirectiveAccepted = false;
    return false;
}

// Retail: 0x062cd950
BehaviorUpdateResult CLaunchBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
        return BEHAVIOR_UPDATE_ABORTED;
    if (m_TargetWatcher.Target() == nullptr)
        return BEHAVIOR_UPDATE_ABORTED;

    // A ship that has changed the system has launched.
    if (m_SystemID != FetchSystemID())
        return BEHAVIOR_UPDATE_FINISHED;

    if (m_TotalLaunchElapsed > m_LaunchTimeout)
        return BEHAVIOR_UPDATE_ABORTED;
    m_TotalLaunchElapsed += m_DeltaTime;

    switch (m_LaunchState)
    {
    case LAUNCH_STATE_DWELL:
    {
        if (m_LaunchDwellElapsed > LAUNCH_DWELL_DURATION)
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
        m_LaunchDwellElapsed += m_DeltaTime;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_PLAN_APPROACH:
    {
        ComputeLaunchApproachTransform();
        m_LaunchState = LAUNCH_STATE_AWAIT_PORT;
        [[fallthrough]];
    }
    case LAUNCH_STATE_AWAIT_PORT:
    {
        if (m_DockPortIndex >= 0)
        {
            StartLaunchSequence();
            m_LaunchState = LAUNCH_STATE_EXIT_BAY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == pub::AI::NO_DOCK_PORT)
        {
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == LAUNCH_REFUSED_PORT)
        {
            OnDisengage();
            return BEHAVIOR_UPDATE_ABORTED;
        }
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_EXIT_BAY:
    {
        if (m_StraightLaunch)
        {
            m_Move.SetArrivalRange(STRAIGHT_LAUNCH_ARRIVAL_RANGE);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_LaunchState = LAUNCH_STATE_FLY_OUT;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_Face.SetBasis(m_MiddlePoint.rotation);
        m_Face.Update(m_DeltaTime);
        m_Move.SetPosition(m_MiddlePoint.translation);
        m_Move.SetArrivalRange(BAY_EXIT_ARRIVAL_RANGE);
        m_Move.SetMode(MOVE_MODE_NUDGE);
        m_Move.SetThrottleForSpeed(m_LaunchExitSpeed);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        const IdeaResult tickResult = m_Move.Update(m_DeltaTime);
        if (tickResult != IDEA_RESULT_DONE)
            return BEHAVIOR_UPDATE_BUSY;
        m_Move.SetArrivalRange(FLY_OUT_ARRIVAL_RANGE);
        m_LaunchState = LAUNCH_STATE_FLY_OUT;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_FLY_OUT:
        return UpdateFlyOut();
    case LAUNCH_STATE_TURN_AROUND:
    {
        m_Face.SetFacingTolerance(TURN_AROUND_FACING_TOLERANCE);
        m_Face.SetBasis(m_OuterPoint.rotation);
        const IdeaResult tickResult = m_Face.Update(m_DeltaTime);
        if (tickResult != IDEA_RESULT_DONE)
            return BEHAVIOR_UPDATE_BUSY;
        m_DirectiveAccepted = false;
        m_DisengageRequested = true;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    default:
        return BEHAVIOR_UPDATE_BUSY;
    }
}

BehaviorUpdateResult CLaunchBehavior::UpdateFlyOut()
{
    m_Face.SetBasis(m_OuterPoint.rotation);
    m_Face.Update(m_DeltaTime);
    m_Move.SetPosition(m_OuterPoint.translation);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    const IdeaResult tickResult = m_Move.Update(m_DeltaTime);

    const Vector wayOut = m_OuterPoint.translation - m_MiddlePoint.translation;

    // The ship has passed the point.
    const Vector& ownPos = m_SysMgr->SelfTarget.Position();
    const double pastX = (double)ownPos.x - m_OuterPoint.translation.x;
    const double pastY = (double)ownPos.y - m_OuterPoint.translation.y;
    const double pastZ = (double)ownPos.z - m_OuterPoint.translation.z;
    if (tickResult != IDEA_RESULT_DONE)
    {
        const double dot = (wayOut.z * pastZ + wayOut.y * pastY) + wayOut.x * pastX;
        if (dot <= 0.0)
            return BEHAVIOR_UPDATE_BUSY;
    }

    m_Move.Commit();
    m_SysMgr->GunGroups.SetShieldActive(true);

    if (m_HalfThrottleOnExit)
        m_SysMgr->Thrust.SetThrottle(s_LaunchBerthExitThrottle, THROTTLE_MODE_ENGINE);

    if (m_FlipHeadingOnExit)
    {
        RotateBasisRowsXZ(m_OuterPoint.rotation, (double)PI_FLOAT);

        m_LaunchState = LAUNCH_STATE_TURN_AROUND;
        return BEHAVIOR_UPDATE_BUSY;
    }

    m_DirectiveAccepted = false;
    m_DisengageRequested = true;
    return BEHAVIOR_UPDATE_FINISHED;
}

StarSystemID CLaunchBehavior::FetchSystemID() const
{
    const Universe::ISystem* const system = m_ObjectDB->GetZoneDB();
    return system->GetID();
}

IObjRW* CLaunchBehavior::FindLaunchObject(const SystemManager* sysMgr, const pub::AI::CDirectiveLaunchOp* op)
{
    return sysMgr->TargetList.FindVerifiedObject(op->LaunchObjectID);
}

bool CLaunchBehavior::IsSelfPlayer() const
{
    const SystemManager* const sys = m_SysMgr;
    return sys->SelfTarget.Iface->IsPlayer();
}

// A ship without the hardpoint hpmount launches with its centre.
void CLaunchBehavior::ComputeLaunchApproachTransform()
{
    const IObjRW* const launchTarget = WatchedObject(m_TargetWatcher);

    launchTarget->GetDockHardpoints(m_DockPortIndex, nullptr, &m_DockPoint, &m_MiddlePoint,
                                    &m_OuterPoint, nullptr);

    Vector hardpointPos;
    Matrix hardpointOrient;
    if (m_OwnerContext->GetHardpoint("hpmount", &hardpointPos, &hardpointOrient) != 0)
        return;

    SystemManager* const sys = m_SysMgr;

    m_LaunchOffset = hardpointPos - sys->SelfTarget.Position();

    const Transform& ownerXform = sys->SelfTarget.Iface->GetTransform();

    m_LaunchOffset = InverseRotateVector(ownerXform.rotation, m_LaunchOffset);

    m_Move.SetOffset(m_LaunchOffset);
}

// A straight way out needs no stop at the middle point.
// Retail: 0x062cdfa0
bool CLaunchBehavior::StartLaunchSequence()
{
    const CWatchable* const watched = m_TargetWatcher.Target();
    if (watched == nullptr)
        return false;
    const IObjRW* const launchTarget = ObjRwFromWatchable(watched);

    TerminalType type;
    launchTarget->GetDockHardpoints(m_DockPortIndex, &type, &m_DockPoint, &m_MiddlePoint,
                                    &m_OuterPoint, nullptr);

    Vector scratch = m_MiddlePoint.translation - m_DockPoint.translation;
    Vector dockToMiddle;
    VecNormalize3(&scratch, &dockToMiddle);

    scratch = m_OuterPoint.translation - m_MiddlePoint.translation;
    Vector middleToOuter;
    VecNormalize3(&scratch, &middleToOuter);

    const float bendCos = ClampedDot3(dockToMiddle, middleToOuter);

    const Vector middleZ = MatrixColumn2(m_MiddlePoint.rotation);
    const float middleFacingCos = ClampedDot3(middleZ, dockToMiddle);

    scratch = MatrixColumn2(m_DockPoint.rotation) + middleZ + MatrixColumn2(m_OuterPoint.rotation);
    Vector meanFacing;
    VecNormalize3(&scratch, &meanFacing);

    const double meanFacingCos = ClampedDot3(dockToMiddle, meanFacing);

    const double straightBendCos = 0.999;
    const double straightMiddleCos = 0.99;
    const double straightMeanCos = 0.9999;
    if (bendCos > straightBendCos && middleFacingCos > straightMiddleCos && meanFacingCos > straightMeanCos)
        m_StraightLaunch = true;
    else
        m_StraightLaunch = false;

    switch ((int)type)
    {
    case TERM_BERTH:
        m_HalfThrottleOnExit = true;
        [[fallthrough]];
    case TERM_RING:
    case TERM_JUMP:
    case TERM_AIRLOCK:
        RotateBasisRowsXZ(m_DockPoint.rotation, (double)PI_FLOAT);
        RotateBasisRowsXZ(m_MiddlePoint.rotation, (double)PI_FLOAT);
        RotateBasisRowsXZ(m_OuterPoint.rotation, (double)PI_FLOAT);
        return true;
    case TERM_PAD:
        m_StraightLaunch = false;
        m_FlipHeadingOnExit = true;
        return true;
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        // Not in the original: a player's ship keeps its heading after backing out.
        m_StraightLaunch = false;
        m_FlipHeadingOnExit = !IsSelfPlayer();
        return true;
    default:
        return true;
    }
}
