// Flies the ship to an object, to a point or in a direction.
//
// Retail: Common.dll, class MoveIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

class PathfindManager;

// What moves the ship: the engine, the nudge without the engine, or the cruise engine.
enum MoveMode
{
    MOVE_MODE_ENGINE = 0,
    MOVE_MODE_TRADELANE = 1,
    MOVE_MODE_CRUISE = 2,
};

enum MoveTargetKind
{
    MOVE_TARGET_NONE = 0,
    MOVE_TARGET_OBJECT = 1,
    MOVE_TARGET_POINT = 2,
    MOVE_TARGET_DIRECTION = 3,
};

// What the ship does near its target.
enum MoveStopStyle
{
    MOVE_STOP_THROTTLE_CUT = 0,
    MOVE_STOP_IDEA = 1,          // uses m_EmbeddedStop
    MOVE_STOP_FLY_THROUGH = 2,    // does not slow down
};

class CMoveIdea : public CBaseIdea  // retail: MoveIdea
{
public:
    CMoveIdea();

    bool SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context) override;

    // IDEA_RESULT_DONE on arrival, IDEA_RESULT_FAILED when the throttle did not change.
    int Update(float deltaTime) override;

    short GetKind() const override { return 6; }

    // The throttle stays as it is in trade lane mode and with MOVE_STOP_FLY_THROUGH.
    void Commit() override;

    void SetPosition(Vector const& pos);

    // dir must not be 0.
    void SetDirection(Vector const& dir);

    // Forward in the orientation.
    void SetDirectionFrom(Matrix const* src);

    // object can be null.
    void SetWatchObject(IObjRW const* object);

    // Clears the throttle or nudge of the old mode, but not the engine throttle on the change to
    // cruise.
    void SetMode(int newMode);

    void SetMaxThrustBearing(float value);

    void SetArrivalRange(float value);

    void SetThrottle(float value);

    // value is a speed in m/s for the current mode.
    void SetThrottleScale(float value);

    // A MoveStopStyle.
    void SetStopStyle(int value);

    void SetKillEngineOffBearing(unsigned char value);

    void SetOffset(Vector const& value) { m_Offset = value; }

    void MoveToPoint(Vector const& pos);

    void EnterCruiseMode();

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    int UpdateCruiseMode(Vector const& goal, bool withinBrakingRange, float deltaTime);
    int UpdateTradelaneMode(Vector const& goal, Vector const& lead, bool withinBrakingRange);
    int UpdateEngineMode(Vector const& goal, PathfindManager const* pathfind, bool withinBrakingRange, float deltaTime);

    BaseWatcher m_Watcher;          // for MOVE_TARGET_OBJECT
    Vector m_Position;              // for MOVE_TARGET_POINT
    Vector m_Direction;             // for MOVE_TARGET_DIRECTION, length 1
    int m_Mode;                     // a MoveMode
    // In radians. The ship only accelerates when the goal is within this angle.
    float m_MaxThrustBearing;
    // In metres.
    float m_ArrivalRange;
    float m_Throttle;
    // A MoveStopStyle.
    int m_StopStyle;
    MoveTargetKind m_TargetKind;
    // In the space of the ship, from its centre. This point flies to the target.
    Vector m_Offset;
    // Switches the engine off when the goal is outside of m_MaxThrustBearing.
    bool m_KillEngineOffBearing;
    float m_MaxSpeed;               // in m/s
    float m_MaxAngularSpeedXY;
    CStopIdea m_EmbeddedStop;
};
