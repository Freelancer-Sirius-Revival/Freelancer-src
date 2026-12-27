// Default values and tests of the orders to the AI. The orders are declared in DirectiveOps.h.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#include "Common/DirectiveOps.h"
#include "Common/IObjInspectImpl.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

#include "Common/DecompExtended.h"
#include "Math/Math3D.h"

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_GOTO_TETHER_NEAR_RANGE = 200.0f;
} // namespace

// Variables local to this file.
namespace
{
    // In metres.
    float s_GotoTetherNearRange = DEFAULT_GOTO_TETHER_NEAR_RANGE;

    const DecompExtended::Key GOTO_OP_KEYS[] = {
        DecompExtended::Float("Goto", "default_tether_near_range", &s_GotoTetherNearRange,
                            DEFAULT_GOTO_TETHER_NEAR_RANGE,
                            DecompExtended::SIDE_SERVER, "m",
                            "Near range of the tether of a goto order that names a tether "
                            "object but no ranges of its own; a guide also keeps its escort "
                            "within it. At most the far range, 500.")
            .Range(0.0, 500.0),
    };

    DecompExtended::Registration s_GotoOpKeysRegistration(GOTO_OP_KEYS);
} // namespace

namespace pub { namespace AI {

// Retail: 0x062a8740
CBaseOp::CBaseOp(OpType type)
    : OperationType(type)
    , Priority(DIR_PRI_NONE)
{
}

CDirectiveGotoOp::CDirectiveGotoOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_GOTO_OP)
    , GotoKind(GOTO_KIND_NONE)
    , Destination{0.0f, 0.0f, 0.0f}
    , TargetID(NO_OBJECT_ID)
    , SplineP1{0.0f, 0.0f, 0.0f}
    , SplineP2{0.0f, 0.0f, 0.0f}
    , SplineP0{0.0f, 0.0f, 0.0f}
    , SplineP3{0.0f, 0.0f, 0.0f}
    , ArrivalRange(500.0f)
    , MaxSpeed(NO_MAX_SPEED)
    , FlyThrough(0), GotoCruise(0), GotoNoCruise(0)
    , TetherObjectID(NO_OBJECT_ID)
    , TetherNearRange(s_GotoTetherNearRange)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0.0f)
    , DisableAvoidance(0)
{
}

// False for two destinations or two opposite cruise settings. The behavior tests GotoKind later.
// Retail: 0x062daea0
bool CDirectiveGotoOp::Validate()
{
    if (TargetID != NO_OBJECT_ID &&
        (Destination.x != 0.0f || Destination.y != 0.0f || Destination.z != 0.0f))
        return false;
    if (ArrivalRange < 0.0f)
        return false;
    if (GotoCruise != 0 && GotoNoCruise != 0)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

CDirectiveFollowOp::CDirectiveFollowOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FOLLOW_OP)
    , TargetID(NO_OBJECT_ID)
    , FollowDistance(150.0f)
    , FollowOffsetX(0.0f)
    , FollowOffsetY(0.0f)
    , FollowOffsetZ(0.0f)
    , EngageRange(400.0f)
{
}

bool CDirectiveFollowOp::Validate()
{
    return TargetID != NO_OBJECT_ID;
}

// Retail: 0x062dafb0
CDirectiveFaceOp::CDirectiveFaceOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FACE_OP)
    , Mode(FACE_KIND_NONE)
    , TargetID(NO_OBJECT_ID)
    , FacePoint{0.0f, 0.0f, 0.0f}
    , Orientation(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)
    , KillEngine(1)
{
}

// Retail: 0x062dafe0
bool CDirectiveFaceOp::Validate()
{
    if (Mode == FACE_KIND_NONE)
        return false;
    if (Mode == FACE_KIND_OBJECT && TargetID == NO_OBJECT_ID)
        return false;
    return true;
}

CDirectiveStrafeOp::CDirectiveStrafeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_STRAFE_OP)
    , TargetID(NO_OBJECT_ID)
{
}

bool CDirectiveStrafeOp::Validate()
{
    return TargetID != NO_OBJECT_ID;
}

CDirectiveTrailOp::CDirectiveTrailOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRAIL_OP)
    , TargetID(NO_OBJECT_ID)
    , TrailDistance(150.0f)
{
}

bool CDirectiveTrailOp::Validate()
{
    return TargetID != NO_OBJECT_ID;
}

CDirectiveRamOp::CDirectiveRamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_RAM_OP)
    , TargetID(NO_OBJECT_ID)
{
}

bool CDirectiveRamOp::Validate()
{
    return TargetID != NO_OBJECT_ID;
}

CDirectiveTractorBeamOp::CDirectiveTractorBeamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP)
    , TargetID(NO_OBJECT_ID)
{
}

bool CDirectiveTractorBeamOp::Validate()
{
    return TargetID != NO_OBJECT_ID;
}

CDirectiveFormationOp::CDirectiveFormationOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FORMATION_OP)
{
}

// Retail: 0x0627a710
bool CDirectiveFormationOp::Validate()
{
    return true;
}

CDirectiveEvadeOp::CDirectiveEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_EVADE_OP)
    , ThreatID(NO_OBJECT_ID)
{
}

// Retail: 0x062db1a0
bool CDirectiveEvadeOp::Validate()
{
    return ThreatID != NO_OBJECT_ID;
}

CDirectiveDrasticEvadeOp::CDirectiveDrasticEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP)
    , Mode(0)
    , Nudge()
    , Duration(1.0f)
{
}

// Retail: 0x0627a710
bool CDirectiveDrasticEvadeOp::Validate()
{
    return true;
}

CDirectiveDockOp::CDirectiveDockOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DOCK_OP)
    , DockObjectID(NO_OBJECT_ID)
    , NextRingID(NO_OBJECT_ID)
    , DockPortSet(0)
    , DockPortIndex(NO_DOCK_PORT)
    , TetherObjectID(NO_OBJECT_ID)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0.0f)
{
}

// Retail: 0x062db100
bool CDirectiveDockOp::Validate()
{
    if (DockObjectID == NO_OBJECT_ID)
        return false;
    if (DockPortSet != 0 && DockPortIndex == NO_DOCK_PORT)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

CDirectiveLaunchOp::CDirectiveLaunchOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_LAUNCH_OP)
    , LaunchObjectID(NO_OBJECT_ID)
    , DockPortIndex(NO_DOCK_PORT)
    , TerminalType(TERM_NONE)
{
}

// Retail: 0x062db160
bool CDirectiveLaunchOp::Validate()
{
    if (LaunchObjectID == NO_OBJECT_ID)
        return false;
    if (DockPortIndex == NO_DOCK_PORT)
        return false;
    return TerminalType != TERM_NONE;
}

CDirectiveInstantTradelaneOp::CDirectiveInstantTradelaneOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP)
    , TradeLaneID(NO_OBJECT_ID)
    , NextRingID(NO_OBJECT_ID)
    , SpawnOffset(0.0f)
{
}

bool CDirectiveInstantTradelaneOp::Validate()
{
    return TradeLaneID != NO_OBJECT_ID;
}

CDirectiveDelayOp::CDirectiveDelayOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DELAY_OP)
    , DelaySeconds(0.0f)
{
}

// Retail: 0x062db1d0
bool CDirectiveDelayOp::Validate()
{
    return DelaySeconds != 0.0f;
}

CDirectiveCancelOp::CDirectiveCancelOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_CANCEL_OP)
{
}

// Retail: 0x0627a710
bool CDirectiveCancelOp::Validate()
{
    return true;
}

// Retail: 0x062db250
CDirectiveWaitForShip::CDirectiveWaitForShip()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP)
    , ShipID(NO_OBJECT_ID)
{
}

// Retail: 0x062db270
bool CDirectiveWaitForShip::Validate()
{
    return ShipID != NO_OBJECT_ID;
}

CDirectiveWaitForPlayerManeuverOp::CDirectiveWaitForPlayerManeuverOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP)
    , BehaviorName(nullptr)
{
}

// Retail: 0x062db230
bool CDirectiveWaitForPlayerManeuverOp::Validate()
{
    int id = BehaviorTypes::GetBehaviorID(BehaviorName);
    return id < BEHAVIOR_REGISTRY_SIZE && id != BEHAVIOR_NONE;
}

CDirectiveIdleOp::CDirectiveIdleOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_IDLE_OP)
{
}

// Retail: 0x0627a710
bool CDirectiveIdleOp::Validate()
{
    return true;
}

// Retail: 0x062db2a0
CDirectiveGuideOp::CDirectiveGuideOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_GUIDE_OP)
    , GotoParams()
    , FollowParams()
    , StartFollowing(1)    , SampleInterval(10.0f)
    , CourseAngleThreshold(PI_FLOAT / 8.0f)
    , ProgressHighThreshold(10.0f)
    , ProgressLowThreshold(-10.0f)
    , GuideRange(400.0f)
{
}

// Retail: 0x062db350
bool CDirectiveGuideOp::Validate()
{
    return GotoParams.Validate() && FollowParams.Validate();
}

// Retail: 0x062dadf0
CSetFlagParams::CSetFlagParams()
    : CBaseOp(OP_TYPE_SET_FLAG_PARAMS)
    , FlagID(SET_FLAG_NONE)
    , Enabled(0)
{
}

// Retail: 0x062dae10
bool CSetFlagParams::Validate()
{
    return FlagID != SET_FLAG_NONE;
}

// Retail: 0x062dad10
CSetPersonalityParams::CSetPersonalityParams()
    : CBaseOp(OP_TYPE_SET_PERSONALITY_PARAMS)
    , StateGraphID(NO_STATE_GRAPH_ID)
    , ContentCallbackObject((CContentCallback*)KEEP_CALLBACK)
    , DirectiveCallbackObject((CDirectiveCallback*)KEEP_CALLBACK)
    , ValueSet(0)
    , Value()
{
}

// Retail: 0x062dad50
bool CSetPersonalityParams::Validate()
{
    return StateGraphID != NO_STATE_GRAPH_ID;
}

// Retail: 0x062dad60
CSetZoneBehaviorParams::CSetZoneBehaviorParams()
    : CBaseOp(OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS)
    , Mode(ZONE_SPHERE)
    , ZoneInvertMode(INVERT_CLEAR_USER_ZONE)
    , TargetPoint{0.0f, 0.0f, 0.0f}
    , TargetID(NO_OBJECT_ID)
    , BoxMin{0.0f, 0.0f, 0.0f}
    , BoxMax{0.0f, 0.0f, 0.0f}
    , Radius(0.0f)
{
}

// Only INVERT_CLEAR_USER_ZONE is valid without a radius and a centre.
// Retail: 0x062dad90
bool CSetZoneBehaviorParams::Validate()
{
    if (ZoneInvertMode == INVERT_CLEAR_USER_ZONE)
        return true;

    if (Radius == 0.0f)
        return false;
    if (TargetID == NO_OBJECT_ID)
    {
        return ((double)TargetPoint.x * TargetPoint.x + (double)TargetPoint.y * TargetPoint.y) +
               (double)TargetPoint.z * TargetPoint.z > 0.0;
    }
    return true;
}

}} // namespace pub::AI
