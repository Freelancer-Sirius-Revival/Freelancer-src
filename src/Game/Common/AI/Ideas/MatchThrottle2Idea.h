// A ship follows another one with the same speed.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#pragma once

#include "Idea.h"
#include "Common/SystemManager.h"

#include <cstddef>

class CMatchThrottle2Idea : public CBaseIdea  // retail: MatchThrottle2Idea
{
public:
    CMatchThrottle2Idea();

    bool SetContext(IObjRW* object, SystemManager* sys, IBehaviorManager* manager) override;

    IdeaResult Update(float deltaTime) override;

    // Switches the cruise engine on with the other ship.
    void SyncCruise(float deltaTime) override;

    // With m_KeepThrottleOnCommit the throttle and the cruise engine stay as they are.
    void Commit() override;

    // Flies to point, at the speed of object. object must not be null.
    void SetWatchAndPosition(const IObjRW* object, const Vector& point);

    // Keeps distance metres away from object. object must not be null.
    void SetWatchAndDistance(const IObjRW* object, float distance);

    void SetMatchCruise(bool value) { m_MatchCruise = value; }
    void SetKeepThrottleOnCommit(bool value) { m_KeepThrottleOnCommit = value; }
    void SetMatchNudge(bool value) { m_MatchNudge = value; }
    void SetAllowAfterburner(bool value) { m_AllowAfterburner = value; }

    void SetCatchUpRange(float range) { m_CatchUpRange = range; }

    // In radians.
    void SetMaxBearing(float angle) { m_MaxBearing = angle; }

private:
    void UpdateThrottleBias(float closing, float ownSpeed, float watchedSpeed, bool watchedCruise);
    void ApplyThrottle(float throttle, ThrottleMode mode, float distance);
    Vector ComputeAimVector(const IObjRW* watched, float distance);
    void UpdateNudgeMatch(const IObjRW* watched);

    BaseWatcher m_Watcher;          // the ship to follow
    Vector m_Position;
    // In metres. 0 uses m_Position.
    float m_Distance;
    float m_ThrottleBias;           // added to the throttle that has the speed of the other ship
    // In radians. A ship that looks further away from the point does not catch up.
    float m_MaxBearing;
    // Use the cruise engine when the other ship does.
    bool m_MatchCruise;
    bool m_KeepThrottleOnCommit;
    // Slide with the other ship.
    bool m_MatchNudge;
    bool m_AllowAfterburner;
    bool m_CatchingUp;
    float m_ClosingFloor;           // in metres, below 0. For a point further behind the ship
    float m_ClosingBias;
    // The distance to the point in metres, divided by this, is added to the throttle. The time to
    // reach the full cruise speed in seconds, plus 300.
    float m_CruiseClosingDivisor;
    // The same for the engine, plus 50.
    float m_EngineClosingDivisor;
    float m_ClosingWindow;          // in metres, closer to the point the throttle is not changed
    float m_CatchUpRange;           // in metres
};
