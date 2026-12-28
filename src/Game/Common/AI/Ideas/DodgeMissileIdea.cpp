// A ship dodges a missile.
//
// Declared in DodgeMissileIdea.h.
//
// Retail: Common.dll, class DodgeMissileIdea.

#include "DodgeMissileIdea.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // The missile is ahead of the ship or behind it.
    double const HEAD_ON_COSINE = (double)0.7f;
} // namespace

// Retail: 0x062d94b0
CDodgeMissileIdea::CDodgeMissileIdea()
    : CBaseIdea()
    , m_MissileWatcher()
    , m_Mode(DODGE_MISSILE_AFTERBURN)
{
}

// Slides at right angles to the missile if it is ahead of the ship or behind it.
void CDodgeMissileIdea::SlideFromMissile(IObjRW const* missile)
{
    AITarget* const nav = &m_SysMgr->SelfTarget;
    IObjInspect const* const owner = nav->Iface;

    Vector const& missilePos = missile->GetPosition();
    Vector const& ownPos = nav->Position();
    Vector delta = missilePos - ownPos;

    Vector dir{ 0.0f, 0.0f, 0.0f };
    VecNormalize3(&delta, &dir);

    double const headOnDot =
        DotZyx(dir, ForwardDirection(owner->GetTransform().rotation));
    if (std::fabs(headOnDot) <= HEAD_ON_COSINE)
    {
        return;
    }

    Vector const up = MatrixColumn1(owner->GetTransform().rotation);
    Vector cross;
    VecCross3(&cross, &dir, &up);

    Vector sideways;
    VecNormalize3(&cross, &sideways);

    m_SysMgr->Thrust.SetNudgeDirection(sideways);
}

// The turn away from the missile.
Vector CDodgeMissileIdea::ComputeBreakThrottle(IObjRW const* missile)
{
    AITarget* const nav = &m_SysMgr->SelfTarget;
    IObjInspect const* const owner = nav->Iface;

    Vector const& missilePos = missile->GetPosition();
    Vector const& ownPos = nav->Position();
    Vector delta = missilePos - ownPos;

    Vector dir{ 0.0f, 0.0f, 0.0f };
    VecNormalize3(&delta, &dir);

    Matrix const& orientation = owner->GetTransform().rotation;
    double const headOnDot = DotZyx(dir, ForwardDirection(orientation));

    Vector const axis = (std::fabs(headOnDot) >= HEAD_ON_COSINE) ? MatrixColumn1(orientation)
                                                                 : MatrixColumn2(orientation);
    Vector cross;
    VecCross3(&cross, &dir, &axis);

    Vector escape;
    VecNormalize3(&cross, &escape);

    Vector const upHint = MatrixColumn1(orientation);
    Matrix basis;
    BuildOrientationBasis(basis, orientation, escape, &upHint);

    Vector throttle = TurnHelper::GetAngularThrottle(orientation, basis, nullptr);

    Vector const up = m_BehaviorMgr->GetShipUpDirection();
    ComputeBankedSteeringFrame(nav, up, basis, throttle, BANK_VECTOR_WORLD);
    return throttle;
}

// A zone to avoid comes before the missile.
// Retail: 0x062d94f0
IdeaResult CDodgeMissileIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    IObjRW const* const missile = WatchedObject(m_MissileWatcher);
    if (missile == nullptr)
    {
        return IDEA_RESULT_DONE;
    }

    ThrustManager* const thrust = &m_SysMgr->Thrust;

    if (SteerOutOfZone())
        return IDEA_RESULT_RUNNING;

    Vector command{ 0.0f, 0.0f, 0.0f };

    if (m_Mode == DODGE_MISSILE_SLIDE)
    {
        SlideFromMissile(missile);
        return IDEA_RESULT_RUNNING;
    }

    if (m_Mode == DODGE_MISSILE_BREAK)
    {
        command = ComputeBreakThrottle(missile);
    }
    else if (m_Mode != DODGE_MISSILE_AFTERBURN)
    {
        return IDEA_RESULT_RUNNING;
    }

    thrust->SetAxisThrottle(command);
    thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
    thrust->SetThrustersActive(true);
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062d9ae0
void CDodgeMissileIdea::SetWatchObject(IObjRW const* object)
{
    m_MissileWatcher.Set(object);
}

// Retail: 0x062d9a70
void CDodgeMissileIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_SysMgr->Thrust.SetNudgeDirection(zeroVector);
    m_SysMgr->Thrust.SetAxisThrottle(zeroVector);
    m_SysMgr->Thrust.SetThrustersActive(false);
}
