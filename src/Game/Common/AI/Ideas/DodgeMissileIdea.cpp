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

// Helpers local to this file.
namespace
{
    Vector DodgeCross(const Vector& dir, const Vector& axis)
    {
        Vector result;
        result.x = (float)((double)dir.y * axis.z - (double)axis.y * dir.z);
        result.y = (float)((double)dir.z * axis.x - (double)axis.z * dir.x);
        result.z = (float)((double)axis.y * dir.x - (double)dir.y * axis.x);
        return result;
    }
} // namespace

// Retail: 0x062d94b0
CDodgeMissileIdea::CDodgeMissileIdea()
    : CBaseIdea()
    , m_MissileWatcher()
    , m_Mode(DODGE_MISSILE_AFTERBURN)
{
}

// A zone to avoid comes before the missile.
// Retail: 0x062d94f0
int CDodgeMissileIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    const IObjRW* const missile = WatchedObject(m_MissileWatcher);
    if (missile == nullptr)
    {
        return IDEA_RESULT_DONE;
    }

    const IBehaviorManager* const manager = m_BehaviorMgr;
    AITarget* const nav = &m_SysMgr->SelfTarget;
    const IObjInspect* const owner = nav->Iface;
    ThrustManager* const thrust = &m_SysMgr->Thrust;

    const double HEAD_ON_COSINE = (double)0.7f;

    if (SteerOutOfZone())
        return IDEA_RESULT_RUNNING;

    Vector command{ 0.0f, 0.0f, 0.0f };

    if (m_Mode == DODGE_MISSILE_SLIDE)
    {
        const Vector& missilePos = missile->GetPosition();
        const Vector& ownPos = nav->Position();
        Vector delta{ missilePos.x - ownPos.x,
                      missilePos.y - ownPos.y,
                      missilePos.z - ownPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        const Matrix& rot = owner->GetTransform().rotation;
        const Vector fwd = MatrixColumn2(rot);
        const double headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;
        if (std::fabs(headOnDot) <= HEAD_ON_COSINE)
        {
            return IDEA_RESULT_RUNNING;
        }

        const Matrix& rot2 = owner->GetTransform().rotation;
        const Vector up{ rot2.e[0][1], rot2.e[1][1], rot2.e[2][1] };
        const Vector cross = DodgeCross(dir, up);

        Vector sideways;
        VecNormalize3(&cross, &sideways);

        thrust->SetNudgeDirection(sideways);
        return IDEA_RESULT_RUNNING;
    }

    if (m_Mode == DODGE_MISSILE_BREAK)
    {
        const Vector& missilePos = missile->GetPosition();
        const Vector& ownPos = nav->Position();
        Vector delta{ missilePos.x - ownPos.x,
                      missilePos.y - ownPos.y,
                      missilePos.z - ownPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        const Matrix& rot = owner->GetTransform().rotation;
        const Vector fwd = MatrixColumn2(rot);
        const double headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;

        const Matrix& rot2 = owner->GetTransform().rotation;
        Vector axis{ 0.0f, 0.0f, 0.0f };
        if (std::fabs(headOnDot) >= HEAD_ON_COSINE)
        {
            axis.x = rot2.e[0][1];
            axis.y = rot2.e[1][1];
            axis.z = rot2.e[2][1];
        }
        else
        {
            axis.x = rot2.e[0][2];
            axis.y = rot2.e[1][2];
            axis.z = rot2.e[2][2];
        }

        const Vector cross = DodgeCross(dir, axis);

        Vector escape;
        VecNormalize3(&cross, &escape);

        const Matrix& rot3 = owner->GetTransform().rotation;
        const Vector upHint{ rot3.e[0][1], rot3.e[1][1], rot3.e[2][1] };
        Matrix basis;
        BuildOrientationBasis(basis, owner->GetTransform().rotation, escape, &upHint);

        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           basis, nullptr);

        const Vector up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(nav, up, basis, throttle, BANK_VECTOR_WORLD);
        command = throttle;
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
void CDodgeMissileIdea::SetWatchObject(const IObjRW* object)
{
    m_MissileWatcher.Set(object);
}

// Retail: 0x062d9a70
void CDodgeMissileIdea::Commit()
{
    const Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_SysMgr->Thrust.SetNudgeDirection(zeroVector);
    m_SysMgr->Thrust.SetAxisThrottle(zeroVector);
    m_SysMgr->Thrust.SetThrustersActive(false);
}
