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

// Helpers local to this file.
namespace
{
    // angle is in radians.
    // Retail: 0x062ce320
    void RotateBasisRowsXZ(Matrix& basis, double angle)
    {
        double const cos = X87Cos(angle);
        double const sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const x = basis.e[row][0];
            double const z = basis.e[row][2];
            basis.e[row][0] = (float)(x * cos - sin * z);
            basis.e[row][2] = (float)(cos * z + x * sin);
        }
    }

    float s_LaunchExitBayThrottleScale = 15.0f;
    float s_LaunchBerthExitThrottle = 0.5f;

    const DecompExtended::Key LAUNCH_KEYS[] = {
        DecompExtended::Float("Launch", "exit_bay_throttle_scale", &s_LaunchExitBayThrottleScale,
                            15.0f, DecompExtended::SIDE_BOTH, "factor",
                            "Throttle scale of a ship flying out of a bay on a launch path that "
                            "is not straight.")
            .AtLeast(0.01),
        DecompExtended::Float("Launch", "berth_exit_throttle", &s_LaunchBerthExitThrottle, 0.5f,
                            DecompExtended::SIDE_BOTH, "fraction of full throttle",
                            "Engine throttle a ship launched from a station berth sets as it "
                            "leaves the fly-out point.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_LaunchKeysRegistration(LAUNCH_KEYS);
} // namespace

// Constants local to this file.
namespace
{
    // In seconds.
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
    , m_SystemID(0)
    , m_DockPortIndex(0)
    , m_StraightLaunch(false)
    , m_LaunchDwellDuration(3.5f)
    , m_LaunchDwellElapsed(0.0f)
    , m_TotalLaunchElapsed(0.0f)
    , m_LaunchTimeout(0.0f)
    , m_LaunchOffset{}
    , m_DockPoint2{}
    , m_LaunchBasis{}
    , m_DockPoint1{}
    , m_DockPoint1Basis{}
    , m_DockMount{}
    , m_DockMountBasis{}
    , m_LaunchThrottleScale(s_LaunchExitBayThrottleScale)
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
void CLaunchBehavior::Engage()
{
    CBehavior::OnEngage();

    m_SystemID = FetchSystemID();

    m_SysMgr->GunGroups.SetShieldActive(0);

    m_LaunchState = LAUNCH_STATE_DWELL;
    m_StraightLaunch = false;
    m_LaunchDwellElapsed = 0.0f;
    m_TotalLaunchElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
}

// Retail: 0x062cd8b0
void CLaunchBehavior::Disengage()
{
    m_Move.Commit();
    m_Face.Commit();

    CBehavior::OnDisengage();

    m_SysMgr->GunGroups.SetShieldActive(1);

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);

    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_LAUNCH, pub::AI::DIRECTIVE_RESULT_COMPLETED);
}

// Retail: 0x062cd910
int CLaunchBehavior::SetModeFromFlags()
{
    BehaviorReadiness mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? BEHAVIOR_READINESS_SELECT : BEHAVIOR_READINESS_NOT_READY;
    if (m_UpdateResult == BEHAVIOR_UPDATE_FINISHED || m_UpdateResult == BEHAVIOR_UPDATE_ABORTED)
        mode = BEHAVIOR_READINESS_NOT_READY;
    if (m_Disabled)
    {
        return BEHAVIOR_READINESS_DISABLED;
    }
    return mode;
}

// Retail: 0x062cdf30
bool CLaunchBehavior::ApplyDirective(pub::AI::CDirectiveLaunchOp const* op)
{
    IObjRW* const found = FindLaunchObject(m_SysMgr, op);
    CWatchable const* const foundWatchable = found;

    if (foundWatchable != m_TargetWatcher.Target())
        m_TargetWatcher.Set(foundWatchable);

    m_DockPortIndex = op->DockPortIndex;

    if (WatchedObject(m_TargetWatcher) != nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return true;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// Retail: 0x062cd950
int CLaunchBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    if (m_TargetWatcher.Target() == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    // A ship that has changed the system has launched.
    if (m_SystemID != FetchSystemID())
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (m_TotalLaunchElapsed > m_LaunchTimeout)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    m_TotalLaunchElapsed += m_DeltaTime;

    switch (m_LaunchState)
    {
    case LAUNCH_STATE_DWELL:
    {
        if (m_LaunchDwellElapsed > m_LaunchDwellDuration)
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
        m_LaunchDwellElapsed += m_DeltaTime;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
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
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == pub::AI::NO_DOCK_PORT)
        {
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == LAUNCH_REFUSED_PORT)
        {
            Disengage();
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_EXIT_BAY:
    {
        if (m_StraightLaunch)
        {
            m_Move.SetArrivalRange(STRAIGHT_LAUNCH_ARRIVAL_RANGE);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_LaunchState = LAUNCH_STATE_FLY_OUT;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_Face.SetBasis(m_DockPoint1Basis);
        m_Face.Update(m_DeltaTime);
        m_Move.SetPosition(m_DockPoint1);
        m_Move.SetArrivalRange(BAY_EXIT_ARRIVAL_RANGE);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_Move.SetThrottleScale(m_LaunchThrottleScale);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        int tickResult = m_Move.Update(m_DeltaTime);
        if (tickResult != IDEA_RESULT_DONE)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        m_Move.SetArrivalRange(FLY_OUT_ARRIVAL_RANGE);
        m_LaunchState = LAUNCH_STATE_FLY_OUT;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_FLY_OUT:
    {
        m_Face.SetBasis(m_LaunchBasis);
        m_Face.Update(m_DeltaTime);
        m_Move.SetPosition(m_DockPoint2);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        int tickResult = m_Move.Update(m_DeltaTime);

        float const delta1X = m_DockPoint2.x - m_DockPoint1.x;
        float const delta1Y = m_DockPoint2.y - m_DockPoint1.y;
        float const delta1Z = m_DockPoint2.z - m_DockPoint1.z;

        SystemManager* const sys = m_SysMgr;
        sys->SelfTarget.RefreshPos();

        // The ship has passed the point.
        double const delta2X = (double)sys->SelfTarget.CachedPos.x - m_DockPoint2.x;
        double const delta2Y = (double)sys->SelfTarget.CachedPos.y - m_DockPoint2.y;
        double const delta2Z = (double)sys->SelfTarget.CachedPos.z - m_DockPoint2.z;
        if (tickResult != IDEA_RESULT_DONE)
        {
            double const dot = (delta1Z * delta2Z + delta1Y * delta2Y) + delta1X * delta2X;
            if (!(dot > 0.0))
            {
                m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
                return BEHAVIOR_UPDATE_BUSY;
            }
        }

        m_Move.Commit();
        m_SysMgr->GunGroups.SetShieldActive(1);

        if (m_HalfThrottleOnExit)
            m_SysMgr->Thrust.SetThrottle(s_LaunchBerthExitThrottle, THROTTLE_MODE_ENGINE);

        if (m_FlipHeadingOnExit)
        {
            RotateBasisRowsXZ(m_LaunchBasis, (double)PI_FLOAT);

            m_LaunchState = LAUNCH_STATE_TURN_AROUND;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    case LAUNCH_STATE_TURN_AROUND:
    {
        m_Face.SetFacingTolerance(TURN_AROUND_FACING_TOLERANCE);
        m_Face.SetBasis(m_LaunchBasis);
        int tickResult = m_Face.Update(m_DeltaTime);
        if (tickResult != IDEA_RESULT_DONE)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    default:
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
}

unsigned CLaunchBehavior::FetchSystemID() const
{
    Universe::ISystem const* const system = m_ObjectDB->GetZoneDB();
    return system->GetID();
}

IObjRW* CLaunchBehavior::FindLaunchObject(SystemManager* sysMgr, pub::AI::CDirectiveLaunchOp const* op)
{
    return sysMgr->Timers.FindVerifiedObject(&op->LaunchObjectID);
}

bool CLaunchBehavior::IsSelfPlayer()
{
    SystemManager const* const sys = m_SysMgr;
    return sys->SelfTarget.Iface->IsPlayer();
}

// A ship without the hardpoint hpmount launches with its centre.
void CLaunchBehavior::ComputeLaunchApproachTransform()
{
    IObjRW* const launchTarget = WatchedObject(m_TargetWatcher);

    Transform dock;
    Transform middle;
    Transform outer;
    launchTarget->GetDockHardpoints(m_DockPortIndex, nullptr,
                                    &dock, &middle, &outer, nullptr);

    m_DockMount = dock.translation;
    m_DockMountBasis = dock.rotation;
    m_DockPoint1 = middle.translation;
    m_DockPoint1Basis = middle.rotation;
    m_DockPoint2 = outer.translation;
    m_LaunchBasis = outer.rotation;

    Vector hardpointPos;
    Matrix hardpointOrient;
    if (m_OwnerContext->GetHardpoint("hpmount", &hardpointPos, &hardpointOrient) != 0)
        return;

    SystemManager* const sys = m_SysMgr;

    sys->SelfTarget.RefreshPos();

    m_LaunchOffset.x = hardpointPos.x - sys->SelfTarget.CachedPos.x;
    m_LaunchOffset.y = hardpointPos.y - sys->SelfTarget.CachedPos.y;
    m_LaunchOffset.z = hardpointPos.z - sys->SelfTarget.CachedPos.z;

    Transform const& ownerXform = sys->SelfTarget.Iface->GetTransform();

    m_LaunchOffset = InverseRotateVector(ownerXform.rotation, m_LaunchOffset);

    m_Move.SetOffset(m_LaunchOffset);
}

// A straight way out needs no stop at the middle point.
// Retail: 0x062cdfa0
bool CLaunchBehavior::StartLaunchSequence()
{
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched == nullptr)
        return false;
    IObjRW const* const launchTarget = ObjRwFromWatchable(watched);

    TerminalType type;
    Transform dock;
    Transform middle;
    Transform outer;
    launchTarget->GetDockHardpoints(m_DockPortIndex, &type,
                                    &dock, &middle, &outer, nullptr);
    m_DockMount = dock.translation;
    m_DockMountBasis = dock.rotation;
    m_DockPoint1 = middle.translation;
    m_DockPoint1Basis = middle.rotation;
    m_DockPoint2 = outer.translation;
    m_LaunchBasis = outer.rotation;

    Vector scratch;
    scratch.x = m_DockPoint1.x - m_DockMount.x;
    scratch.y = m_DockPoint1.y - m_DockMount.y;
    scratch.z = m_DockPoint1.z - m_DockMount.z;
    Vector dir1;
    VecNormalize3(&scratch, &dir1);

    scratch.x = m_DockPoint2.x - m_DockPoint1.x;
    scratch.y = m_DockPoint2.y - m_DockPoint1.y;
    scratch.z = m_DockPoint2.z - m_DockPoint1.z;
    Vector dir2;
    VecNormalize3(&scratch, &dir2);

    float const dot1 = ClampedDot3(dir1, dir2);

    Vector middleZ;
    middleZ.x = m_DockPoint1Basis.e[0][2];
    middleZ.y = m_DockPoint1Basis.e[1][2];
    middleZ.z = m_DockPoint1Basis.e[2][2];
    float const dot2 = ClampedDot3(middleZ, dir1);

    Vector launchZ;
    launchZ.x = m_LaunchBasis.e[0][2];
    launchZ.y = m_LaunchBasis.e[1][2];
    launchZ.z = m_LaunchBasis.e[2][2];
    Vector mountZ;
    mountZ.x = m_DockMountBasis.e[0][2];
    mountZ.y = m_DockMountBasis.e[1][2];
    mountZ.z = m_DockMountBasis.e[2][2];
    Vector sum;
    sum.x = mountZ.x + middleZ.x;
    sum.y = mountZ.y + middleZ.y;
    sum.z = mountZ.z + middleZ.z;

    scratch.x = sum.x + launchZ.x;
    scratch.y = sum.y + launchZ.y;
    scratch.z = sum.z + launchZ.z;
    Vector dir3;
    VecNormalize3(&scratch, &dir3);

    double const dot3 = ClampedDot3(dir1, dir3);

    double const straightDot1 = 0.999;
    double const straightDot2 = 0.99;
    double const straightDot3 = 0.9999;
    if (dot1 > straightDot1 && dot2 > straightDot2 && dot3 > straightDot3)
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
        RotateBasisRowsXZ(m_DockMountBasis, (double)PI_FLOAT);
        RotateBasisRowsXZ(m_DockPoint1Basis, (double)PI_FLOAT);
        RotateBasisRowsXZ(m_LaunchBasis, (double)PI_FLOAT);
        return true;
    case TERM_PAD:
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        m_StraightLaunch = false;
        m_FlipHeadingOnExit = true;
        return true;
    default:
        return true;
    }
}
