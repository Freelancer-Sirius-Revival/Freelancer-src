// The directives of pub::AI: what a mission or another module can tell an AI ship to do.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#pragma once

#include "PubTypes.h"
#include "Personality.h"

namespace pub { namespace AI {

class COMMON_API CBaseOp  // retail: BaseOp
{
public:
    CBaseOp(OpType type);

    virtual bool Validate() = 0;

    OpType  OperationType;
    // A DirectivePriority. For 0 the directives of an [ObjList] take the priority of the ship.
    uint32_t Priority;

protected:
};

// The comments give the default values.
//
// Tether: the ship stays with another object. The near and far range limit its speed, and a change
// of the range is reported to CContentCallback::TetherObjectEvent. A cruise ratio of 0 is computed
// from the speeds of both ships.

// For CDirectiveGotoOp::MaxSpeed: full throttle.
constexpr float NO_MAX_SPEED = -1.0f;

constexpr int NO_DOCK_PORT = -1;

// For CSetPersonalityParams: the callback stays. Null removes it.
constexpr int KEEP_CALLBACK = -1;

// For CSetFlagParams.
enum SetFlagID
{
    SET_FLAG_OBSTACLE_AVOIDANCE = 0,
    SET_FLAG_FIRE_CONTROL = 1,
    SET_FLAG_NONE = 2,
};

class COMMON_API CDirectiveGotoOp : public CBaseOp  // retail: DirectiveGotoOp
{
public:
    int32_t GotoKind;              // a GotoKind, default none
    Vector  Destination;           // for GOTO_KIND_POINT
    WorldObjectID TargetID;        // for GOTO_KIND_OBJECT, only without Destination
    // For GOTO_KIND_SPLINE. The start is P1 and the end P2; note the order in memory.
    Vector  SplineP1;
    Vector  SplineP2;
    Vector  SplineP0;
    Vector  SplineP3;
    float   ArrivalRange;          // 500, at least 0
    float   MaxSpeed;              // NO_MAX_SPEED
    // The ship does not stop at the destination.
    uint8_t FlyThrough;
    uint8_t GotoCruise;           // "goto_cruise"
    uint8_t GotoNoCruise;         // "goto_no_cruise", not together with GotoCruise
    WorldObjectID TetherObjectID;
    float   TetherNearRange;       // 200
    float   TetherFarRange;        // 500, at least TetherNearRange
    float   TetherCruiseRatio;     // 0
    // The ship does not avoid obstacles.
    uint8_t DisableAvoidance;

    CDirectiveGotoOp();

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveFollowOp : public CBaseOp  // retail: DirectiveFollowOp
{
public:
    WorldObjectID TargetID;        // not 0
    float  FollowDistance;
    // In the space of the leader.
    float  FollowOffsetX;
    float  FollowOffsetY;
    float  FollowOffsetZ;
    float  EngageRange;            // 400

    CDirectiveFollowOp();

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveFaceOp : public CBaseOp  // retail: DirectiveFaceOp
{
public:
    int32_t  Mode;           // a FaceKind, not 0
    WorldObjectID TargetID;  // for FACE_KIND_OBJECT
    Vector   FacePoint;      // for FACE_KIND_POINT
    Matrix   Orientation;    // for FACE_KIND_ORIENTATION
    uint8_t  KillEngine;     // 1

    CDirectiveFaceOp();
    CDirectiveFaceOp& operator=(const CDirectiveFaceOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveStrafeOp : public CBaseOp  // retail: DirectiveStrafeOp
{
public:
    WorldObjectID TargetID;        // not 0

    CDirectiveStrafeOp();
    CDirectiveStrafeOp& operator=(const CDirectiveStrafeOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveTrailOp : public CBaseOp  // retail: DirectiveTrailOp
{
public:
    WorldObjectID TargetID;        // not 0
    float  TrailDistance;

    CDirectiveTrailOp();
    CDirectiveTrailOp& operator=(const CDirectiveTrailOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveRamOp : public CBaseOp  // retail: DirectiveRamOp
{
public:
    WorldObjectID TargetID;

    CDirectiveRamOp();
    CDirectiveRamOp& operator=(const CDirectiveRamOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveTractorBeamOp : public CBaseOp  // retail: DirectiveTractorBeamOp
{
public:
    WorldObjectID TargetID;        // not 0

    CDirectiveTractorBeamOp();
    CDirectiveTractorBeamOp& operator=(const CDirectiveTractorBeamOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveFormationOp : public CBaseOp  // retail: DirectiveFormationOp
{
public:

    CDirectiveFormationOp();
    CDirectiveFormationOp& operator=(const CDirectiveFormationOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveEvadeOp : public CBaseOp  // retail: DirectiveEvadeOp
{
public:
    WorldObjectID ThreatID;

    CDirectiveEvadeOp();
    CDirectiveEvadeOp& operator=(const CDirectiveEvadeOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDrasticEvadeOp : public CBaseOp  // retail: DirectiveDrasticEvadeOp
{
public:
    // A DrasticEvadeMode. Any other value ends the directive at once.
    Uint     Mode;
    // Only for DRASTIC_EVADE_NUDGE, which uses x and y.
    Vector   Nudge;
    float    Duration;

    CDirectiveDrasticEvadeOp();
    CDirectiveDrasticEvadeOp& operator=(const CDirectiveDrasticEvadeOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDockOp : public CBaseOp  // retail: DirectiveDockOp
{
public:
    WorldObjectID DockObjectID;
    // The ring that follows a trade lane ring, 0 for none.
    WorldObjectID NextRingID;
    // Without it the ship chooses a dock itself.
    uint8_t  DockPortSet;
    int32_t  DockPortIndex;        // NO_DOCK_PORT
    WorldObjectID TetherObjectID;
    float    TetherNearRange;      // 200
    float    TetherFarRange;       // 500, at least TetherNearRange
    float    TetherCruiseRatio;    // 0

    CDirectiveDockOp();

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveLaunchOp : public CBaseOp  // retail: DirectiveLaunchOp
{
public:
    WorldObjectID LaunchObjectID;  // not 0
    int32_t DockPortIndex;         // NO_DOCK_PORT, must be set
    // Not TERM_NONE.
    ::TerminalType TerminalType;

    CDirectiveLaunchOp();
    CDirectiveLaunchOp& operator=(const CDirectiveLaunchOp& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveInstantTradelaneOp
class COMMON_API CDirectiveInstantTradelaneOp : public CBaseOp
{
public:
    WorldObjectID TradeLaneID;
    WorldObjectID NextRingID;  // the ring after TradeLaneID, 0 if unknown
    float SpawnOffset;         // in metres from TradeLaneID

    CDirectiveInstantTradelaneOp();
    CDirectiveInstantTradelaneOp& operator=(const CDirectiveInstantTradelaneOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDelayOp : public CBaseOp  // retail: DirectiveDelayOp
{
public:
    float  DelaySeconds;           // not 0

    CDirectiveDelayOp();
    CDirectiveDelayOp& operator=(const CDirectiveDelayOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveCancelOp : public CBaseOp  // retail: DirectiveCancelOp
{
public:

    CDirectiveCancelOp();
    CDirectiveCancelOp& operator=(const CDirectiveCancelOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveWaitForShip : public CBaseOp  // retail: DirectiveWaitForShip
{
public:
    WorldObjectID ShipID;

    CDirectiveWaitForShip();
    CDirectiveWaitForShip& operator=(const CDirectiveWaitForShip& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveWaitForPlayerManeuverOp
class COMMON_API CDirectiveWaitForPlayerManeuverOp : public CBaseOp
{
public:
    // A name for BehaviorTypes::GetBehaviorID.
    const char* BehaviorName;

    CDirectiveWaitForPlayerManeuverOp();
    CDirectiveWaitForPlayerManeuverOp& operator=(const CDirectiveWaitForPlayerManeuverOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveIdleOp : public CBaseOp  // retail: DirectiveIdleOp
{
public:

    CDirectiveIdleOp();
    CDirectiveIdleOp& operator=(const CDirectiveIdleOp& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveGuideOp : public CBaseOp  // retail: DirectiveGuideOp
{
public:
    CDirectiveGotoOp   GotoParams;
    CDirectiveFollowOp FollowParams;
    // GotoParams.TetherObjectID is the ship to guide.
    uint8_t StartFollowing;       // 1, the other ship follows from the start
    float   SampleInterval;        // 10 seconds
    float   CourseAngleThreshold;  // pi / 8, the largest error of its heading
    float   ProgressHighThreshold; // 10 metres closer per sample: it catches up
    float   ProgressLowThreshold;  // -10 metres: it falls behind
    float   GuideRange;            // 400

    CDirectiveGuideOp();
    CDirectiveGuideOp& operator=(const CDirectiveGuideOp& other) = delete;

    bool Validate() override;  // retail: validate
};

struct COMMON_API CSetFlagParams : public CBaseOp  // retail: SetFlagParams
{
    int32_t  FlagID;               // a SetFlagID, not SET_FLAG_NONE
    uint8_t  Enabled;

    CSetFlagParams();
    CSetFlagParams& operator=(const CSetFlagParams& other) = delete;

    bool Validate() override;  // retail: validate
};

// The new behavior of a ship.
struct COMMON_API CSetPersonalityParams : public CBaseOp  // retail: SetPersonalityParams
{
    int32_t            StateGraphID;             // not NO_STATE_GRAPH_ID
    CContentCallback*   ContentCallbackObject;    // KEEP_CALLBACK
    CDirectiveCallback* DirectiveCallbackObject;  // KEEP_CALLBACK
    uint8_t            ValueSet;          // whether Value counts
    Personality Value;

    CSetPersonalityParams();
    CSetPersonalityParams& operator=(const CSetPersonalityParams& other) = delete;

    bool Validate() override;  // retail: validate
};

// The zone that a ship stays in, "StayInRange" of an [ObjList]. See PathfindManager::UserZone.
struct COMMON_API CSetZoneBehaviorParams : public CBaseOp  // retail: SetZoneBehaviorParams
{
    enum InvertMode
    {
        INVERT_NORMAL = 0,
        INVERT_INVERTED = 1,
        INVERT_CLEAR_USER_ZONE = 2,
    };
    enum ZoneMode
    {
        ZONE_SPHERE = 0,   // TargetPoint and Radius
        ZONE_BOX = 1,      // from BoxMin to BoxMax
        ZONE_OBJECT = 2,   // Radius around the object TargetID
    };
    // A ZoneMode.
    int32_t Mode;
    // An InvertMode, default INVERT_CLEAR_USER_ZONE. That one needs no other values.
    int32_t ZoneInvertMode;
    Vector  TargetPoint;
    WorldObjectID TargetID;
    Vector  BoxMin;
    Vector  BoxMax;
    float   Radius;                // not 0

    CSetZoneBehaviorParams();
    CSetZoneBehaviorParams& operator=(const CSetZoneBehaviorParams& other) = delete;

    bool Validate() override;  // retail: validate
};

}} // namespace pub::AI

// What CDirectiveFaceOp faces.
enum FaceKind
{
    FACE_KIND_NONE = 0,
    FACE_KIND_OBJECT = 1,
    FACE_KIND_POINT = 2,
    FACE_KIND_ORIENTATION = 3,
    FACE_KIND_AHEAD = 4,         // straight ahead
};
