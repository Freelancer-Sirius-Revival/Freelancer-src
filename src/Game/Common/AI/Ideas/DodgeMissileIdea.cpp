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
    Vector DodgeCross(Vector const& dir, Vector const& axis)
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

    IObjRW* const missile = WatchedObject(m_MissileWatcher);
    if (missile == nullptr)
    {
        return IDEA_RESULT_DONE;
    }

    IBehaviorManager* const manager = m_Context;
    AITarget* const nav = &m_Handle->SelfTarget;
    IObjInspect const* const owner = nav->Iface;
    ThrustManager* const thrust = &m_Handle->Thrust;

    // In radians.
    float const SPREAD_ANGLE = PI_FLOAT / 16.0f;
    double const HEAD_ON_COSINE = (double)0.7f;

    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
    {
        Matrix frame;
        BuildOrientationBasis(frame, owner->GetTransform().rotation, probeDir, nullptr);

        Matrix spread;
        BuildRandomSpreadFrame(spread, frame, SPREAD_ANGLE, 0.0f);

        float turnAngle = 0.0f;
        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           spread, &turnAngle);

        Vector command{ 0.0f, 0.0f, 0.0f };
        if (turnAngle > SPREAD_ANGLE)
        {
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(nav, up, spread, throttle, BANK_VECTOR_WORLD);
            command = throttle;
        }

        thrust->SetAxisThrottle(command);
        thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return IDEA_RESULT_RUNNING;
    }

    Vector command{ 0.0f, 0.0f, 0.0f };

    if (m_Mode == DODGE_MISSILE_SLIDE)
    {
        nav->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - nav->CachedPos.x,
                      missilePos.y - nav->CachedPos.y,
                      missilePos.z - nav->CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;
        if (!(std::fabs(headOnDot) > HEAD_ON_COSINE))
        {
            return IDEA_RESULT_RUNNING;
        }

        Matrix const& rot2 = owner->GetTransform().rotation;
        Vector const up{ rot2.e[0][1], rot2.e[1][1], rot2.e[2][1] };
        Vector const cross = DodgeCross(dir, up);

        Vector sideways;
        VecNormalize3(&cross, &sideways);

        thrust->SetNudgeDirection(sideways);
        return IDEA_RESULT_RUNNING;
    }

    if (m_Mode == DODGE_MISSILE_BREAK)
    {
        nav->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - nav->CachedPos.x,
                      missilePos.y - nav->CachedPos.y,
                      missilePos.z - nav->CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;

        Matrix const& rot2 = owner->GetTransform().rotation;
        Vector axis{ 0.0f, 0.0f, 0.0f };
        if (!(std::fabs(headOnDot) < HEAD_ON_COSINE))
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

        Vector const cross = DodgeCross(dir, axis);

        Vector escape;
        VecNormalize3(&cross, &escape);

        Matrix const& rot3 = owner->GetTransform().rotation;
        Vector const upHint{ rot3.e[0][1], rot3.e[1][1], rot3.e[2][1] };
        Matrix basis;
        BuildOrientationBasis(basis, owner->GetTransform().rotation, escape, &upHint);

        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           basis, nullptr);

        Vector const up = manager->GetShipUpDirection();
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
void CDodgeMissileIdea::SetWatchObject(IObjRW const* object)
{
    m_MissileWatcher.Set(object);
}

// Retail: 0x062d9a70
void CDodgeMissileIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);
    m_Handle->Thrust.SetAxisThrottle(zeroVector);
    m_Handle->Thrust.SetThrustersActive(false);
}
