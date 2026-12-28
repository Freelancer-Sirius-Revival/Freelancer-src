// A ship dodges a missile.
//
// Retail: Common.dll, class DodgeMissileIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// The MissileReaction times of the personality decide which one is used.
enum DodgeMissileMode
{
    DODGE_MISSILE_AFTERBURN = 0,   // straight on with the afterburner
    DODGE_MISSILE_BREAK = 1,       // turns at a right angle to the missile
    DODGE_MISSILE_SLIDE = 2,       // slides to the side, not for a missile from the side
};

class CDodgeMissileIdea : public CBaseIdea  // retail: DodgeMissileIdea
{
public:
    CDodgeMissileIdea();

    // IDEA_RESULT_DONE without a missile.
    IdeaResult Update(float deltaTime) override;

    void Commit() override;

    // object can be null.
    void SetWatchObject(IObjRW const* object);

    void SetMode(DodgeMissileMode value) { m_Mode = value; }

private:
    void SlideFromMissile(IObjRW const* missile);
    Vector ComputeBreakThrottle(IObjRW const* missile);

    BaseWatcher m_MissileWatcher;

    DodgeMissileMode m_Mode;
};
