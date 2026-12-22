// A ship breaks away from another one: straight on, to the side or backwards.
//
// Retail: Common.dll, class BreakAwayIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// The EvadeBreakStyleWeight keys of the personality have the same names.
enum BreakStyle
{
    BREAK_STYLE_OUTRUN = 0,     // straight on, until the other ship is far away
    BREAK_STYLE_SIDEWAYS = 1,
    BREAK_STYLE_REVERSE = 2,    // backwards, until the other ship is ahead of this one
};

class CBreakAwayIdea : public CBaseIdea  // retail: BreakAwayIdea
{
public:
    CBreakAwayIdea();

    // IDEA_RESULT_DONE at the end of the maneuver.
    int Update(float deltaTime) override;

    // A ReverseStatus.
    int EvaluateBreakAwayClearance();

    // object can be null. Clears AlongWatchedHeading.
    void SetWatchObject(IObjRW const* object);

    short GetKind() const override { return 0x52; }

    // The afterburner of a player stays as it is.
    void Commit() override;

    void SetBreakStyle(int value) { m_BreakStyle = value; }
    void SetThrottle(float value) { m_Throttle = value; }
    void SetAttemptReverseTime(float value) { m_AttemptReverseTime = value; }
    void SetReverseDistance(float value) { m_ReverseDistance = value; }
    void SetIntervalTime(float value) { m_IntervalTime = value; }
    void SetAfterburnerDelay(float value) { m_AfterburnerDelay = value; }
    void SetTurnThrottle(float value) { m_TurnThrottle = value; }
    void SetRollThrottle(float value) { m_RollThrottle = value; }

    void ClearWatcher() { m_Picker.Watcher.Set(nullptr); }
    void SetPickerWeights(float left, float right, float up, float down) { m_Picker.SetWeights(left, right, up, down); }
    void SetPickerWatchObject(IObjRW const* object) { m_Picker.SetWatchObject(object); }

private:
    void ApplyZoneAvoidance(IBehaviorManager* manager, Vector const& probeDir);
    void DrawBreakFrame();
    int UpdateReverseBreak(float deltaTime);
    int UpdateSidewaysBreak(IBehaviorManager* manager, float deltaTime);
    int UpdateOutrunBreak(float deltaTime);

    enum ReverseStatus
    {
        REVERSE_IN_PROGRESS = 0,
        REVERSE_CLEAR = 1,
        REVERSE_NOT_READY = 2,    // the other ship is not behind this one, or too far away
    };

    DirectionPicker m_Picker;
    // A BreakStyle.
    int m_BreakStyle;
    // In metres. The maneuver ends at this distance.
    float m_BreakAwayRange;
    float m_Throttle;
    // In seconds.
    float m_AttemptReverseElapsed;
    float m_AttemptReverseTime;          // in seconds
    // In seconds.
    float m_ReverseHoldElapsed;
    // In metres. The ship only starts to fly backwards within this distance.
    float m_ReverseDistance;
    float m_ReverseHoldTime;             // in seconds
    bool m_Reversing;
    // The orientation for BREAK_STYLE_SIDEWAYS.
    Matrix m_BreakFrame;
    // In seconds since the last choice of a direction.
    float m_IntervalElapsed;
    float m_IntervalTime;                // in seconds
    // In seconds.
    float m_AfterburnerDelay;
    // In seconds.
    float m_AfterburnerElapsed;
    float m_TurnThrottle;
    float m_RollThrottle;
};
