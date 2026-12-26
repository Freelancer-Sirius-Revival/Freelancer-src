// A ship dodges in a new direction after each interval.
//
// Retail: Common.dll, class DodgeIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

class PathfindManager;

// The EvadeDodgeStyleWeight keys of the personality have the same names.
enum DodgeStyle
{
    DODGE_STYLE_WAGGLE = 0,
    DODGE_STYLE_WAGGLE_RANDOM = 1,
    DODGE_STYLE_SLIDE = 2,
    DODGE_STYLE_CORKSCREW = 3,
};

class CDodgeIdea : public CBaseIdea  // retail: DodgeIdea
{
public:
    CDodgeIdea();

    int Update(float deltaTime) override;

    void Commit() override;

    // For the waggle styles, instead of the forward direction of the ship.
    void SetPreferredForward(const Vector& value);

    void SetIntervalTime(float value) { m_IntervalTime = value; }
    void SetIntervalTimeVariancePercent(float value) { m_IntervalTimeVariancePercent = value; }
    void SetConeAngle(float value) { m_ConeAngle = value; }
    void SetConeAngleVariancePercent(float value) { m_ConeAngleVariancePercent = value; }
    void SetWaggleAxisConeAngle(float value) { m_WaggleAxisConeAngle = value; }
    void SetRollAngle(float value) { m_RollAngle = value; }
    void SetDodgeDistance(float value) { m_DodgeDistance = value; }
    void SetTurnThrottle(float value) { m_TurnThrottle = value; }
    void SetThrottle(float value) { m_Throttle = value; }
    void SetDodgeStyle(int value) { m_DodgeStyle = value; }
    void SetSlideThrottle(float value) { m_SlideThrottle = value; }
    void SetCorkscrewTurnThrottle(float value) { m_CorkscrewThrottle.x = value; }
    void SetCorkscrewRollThrottle(float value) { m_CorkscrewThrottle.z = value; }
    void SetRollFlipDirection(unsigned char value) { m_RollFlipDirection = value; }

    void ClearWatcher() { m_Picker.Watcher.Set(nullptr); }
    void SetPickerWeights(float left, float right, float up, float down) { m_Picker.SetWeights(left, right, up, down); }
    void SetPickerWatchObject(const IObjRW* object) { m_Picker.SetWatchObject(object); }

private:
    void DrawNextManeuver(SystemManager* sys, PathfindManager* pathfind);
    void DrawWaggleFrame(const SystemManager* sys);
    void DrawRandomWaggleFrame(SystemManager* sys);
    float ComputeDodgeThrottle(SystemManager* sys);
    void ApplyBankedStyleSteering(SystemManager* sys, const IBehaviorManager* manager, Matrix& frame,
                                  bool scaleTurnThrottle);
    void ApplySlideSteering(SystemManager* sys, const IBehaviorManager* manager, const PathfindManager* pathfind,
                            float deltaTime);

    DirectionPicker m_Picker;
    float m_IntervalTime;                // in seconds
    // From 0 to 1. The interval is shorter by up to this part.
    float m_IntervalTimeVariancePercent;
    // In radians.
    float m_ConeAngle;
    // From 0 to 1. The angle is smaller by up to this part.
    float m_ConeAngleVariancePercent;
    // In radians.
    float m_WaggleAxisConeAngle;
    float m_RollAngle;                   // in radians
    // In metres. The ship keeps this distance, times m_DodgeDistanceScale, to the ship that it
    // follows.
    float m_DodgeDistance;
    float m_DodgeDistanceScale;
    float m_DodgeDistanceVariance;
    Vector m_PreferredForward;
    bool m_HasPreferredForward;
    // The orientation for the waggle styles.
    Matrix m_WorkingFrame;
    // In seconds.
    float m_IntervalTimeLeft;
    float m_TurnThrottle;
    float m_Throttle;
    // A DodgeStyle.
    int m_DodgeStyle;
    // The ship slides at a right angle to this direction.
    Vector m_SlideDirection;
    float m_SlideThrottle;
    // In the space of the ship: x turns, z rolls.
    Vector m_CorkscrewThrottle;
    // The roll direction changes with each interval.
    bool m_RollFlipDirection;
    // The afterburner is on because of damage.
    bool m_DamageAfterburner;
    // A ship that is too far behind flies at this many times the speed of the other one.
    float m_ChaseSpeedScale;
};
