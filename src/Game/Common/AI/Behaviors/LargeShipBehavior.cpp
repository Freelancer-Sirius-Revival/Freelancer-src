// A cruiser flies to its target, or keeps near the hostile ships and away from other large ships.
//
// Declared in LargeShipBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#include "LargeShipBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/INIReader.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// Retail: 0x062cfe20
CLargeShipBehavior::CLargeShipBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_AvoidanceScanCooldown(0.0f)
    , m_ThreatCooldown(0.0f)
    , m_AvoidanceGoalPos{}
{
}

// Retail: 0x062cfec0
CLargeShipBehavior::~CLargeShipBehavior()
{
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// Retail: 0x062cff40
bool CLargeShipBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    const bool bound = BindContext(owner, manager, sys);

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    return bound;
}

// Retail: 0x062cffa0
void CLargeShipBehavior::OnEngage()
{
    CBehavior::OnEngage();

    m_Move.SetMaxThrustBearing(PI_FLOAT);

    SetAvoidanceAllowed(false);
}

// Retail: 0x062d09e0
void CLargeShipBehavior::OnDisengage()
{
    m_Face.Commit();
    m_Move.Commit();

    CBehavior::OnDisengage();
}

// Retail: 0x062cfff0
int CLargeShipBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    unsigned objectType = 0;
    m_OwnerContext->GetType(objectType);
    if ((objectType & OBJ_CRUISER) != 0)
    {
        if (m_SysMgr->Targeting.GetTarget() != nullptr)
            mode = BEHAVIOR_READINESS_WEIGHTED;
    }

    return mode;
}

// Constants and helpers local to this file.
namespace
{
    const float THREAT_HOLD_SECONDS = 30.0f;
    const float SCAN_INTERVAL_SECONDS = 5.0f;
    const float OBSTACLE_CLEARANCE = 500.0f;
    const double NEARBY_SHIP_RANGE = 1500.0;
    const double CROWD_OFFSET = 500.0;
    const double MAX_HEIGHT_CHANGE = 50.0;
    const double MIN_GOAL_DISTANCE = 100.0;
    const float STEER_THROTTLE = 0.6f;
    const float AVOIDANCE_GOAL_ARRIVAL_RANGE = 250.0f;
    const float LARGE_TARGET_ARRIVAL_RANGE = 500.0f;

    bool FindHostileCentre(std::vector<AITarget>& list, Vector& hostileCentre)
    {
        int hostileCount = 0;
        for (AITarget& candidate : list)
        {
            float attitude = 0.0f;
            float reverseAttitude = 0.0f;
            candidate.GetCachedAttitudes(&attitude, &reverseAttitude);

            if (attitude > g_BehaviorHostileAttitude)
                continue;

            const Vector& pos = candidate.Iface->GetTransform().translation;
            hostileCentre += pos;
            ++hostileCount;
        }

        if (hostileCount == 0)
            return false;
        const double invCount = 1.0 / (double)hostileCount;
        hostileCentre.x = (float)(hostileCentre.x * invCount);
        hostileCentre.y = (float)(hostileCentre.y * invCount);
        hostileCentre.z = (float)(hostileCentre.z * invCount);
        return true;
    }
} // namespace

// The goal is the centre of the hostile ships, moved away from a group of other large ships.
void CLargeShipBehavior::ChooseAvoidanceGoal(const SystemManager* sys, std::vector<AITarget>& list,
                                             const Vector& selfPos, const Vector& hostileCentre)
{
    Vector nearbyCentre = {0.0f, 0.0f, 0.0f};
    int nearbyCount = 0;
    for (AITarget& candidate : list)
    {
        const IObjInspect* const owner = sys->OwnerObject();
        const unsigned candidateID = candidate.Iface->GetID();
        const unsigned selfID = owner->GetID();
        if (candidateID == selfID)
            continue;

        // Only these exact types, CheckAvoidancePath tests a mask.
        if (candidate.GetFlags() != OBJ_CRUISER &&
            candidate.GetFlags() != OBJ_TRANSPORT &&
            candidate.GetFlags() != OBJ_CAPITAL)
            continue;

        const Vector& pos = candidate.Iface->GetTransform().translation;
        Vector delta = {};
        Vec3Assign(&delta, pos.x - selfPos.x, pos.y - selfPos.y, pos.z - selfPos.z);
        const double distSq = ((double)delta.x * delta.x
                               + (double)delta.z * delta.z)
                            + (double)delta.y * delta.y;
        if (CmnAiSteer::InlineFastLength(distSq) >= NEARBY_SHIP_RANGE)
            continue;

        ++nearbyCount;
        nearbyCentre += candidate.Position();
    }

    if (nearbyCount > 1)
    {
        const double invNearby = 1.0 / (double)nearbyCount;
        Vector toNearbyCentre = {};
        Vec3Assign(&toNearbyCentre,
                   (float)(nearbyCentre.x * invNearby - selfPos.x),
                   (float)(nearbyCentre.y * invNearby - selfPos.y),
                   (float)(nearbyCentre.z * invNearby - selfPos.z));

        // The rounding of y and z reaches the physics.
        const double invLen = 1.0 / std::sqrt(((double)toNearbyCentre.x * toNearbyCentre.x
                                               + (double)toNearbyCentre.z * toNearbyCentre.z)
                                              + (double)toNearbyCentre.y * toNearbyCentre.y);
        const double pushX = (toNearbyCentre.x * invLen) * CROWD_OFFSET;
        const float normY = (float)(toNearbyCentre.y * invLen);
        const float normZ = (float)(toNearbyCentre.z * invLen);
        const double pushY = (double)normY * CROWD_OFFSET;
        const double pushZ = (double)normZ * CROWD_OFFSET;
        Vector goal = {};
        Vec3Assign(&goal,
                   (float)(hostileCentre.x - pushX),
                   (float)(hostileCentre.y - pushY),
                   (float)(hostileCentre.z - pushZ));
        m_AvoidanceGoalPos = goal;
    }
    else
    {
        m_AvoidanceGoalPos = hostileCentre;
    }

    // Stays near the height of the ship.
    const double ceiling = (double)selfPos.y + MAX_HEIGHT_CHANGE;
    if (ceiling < m_AvoidanceGoalPos.y)
    {
        m_AvoidanceGoalPos.y = (float)ceiling;
    }
    const double floor = (double)selfPos.y - MAX_HEIGHT_CHANGE;
    if (floor > m_AvoidanceGoalPos.y)
    {
        m_AvoidanceGoalPos.y = (float)floor;
    }
}

// Ends the way at the first obstacle. False if the ship is already too close to one.
bool CLargeShipBehavior::CheckAvoidancePath(const SystemManager* sys, std::vector<AITarget>& list,
                                            const Vector& selfPos)
{
    bool blocked = false;
    Vector rayDir = {};
    Vec3Assign(&rayDir,
               m_AvoidanceGoalPos.x - selfPos.x,
               m_AvoidanceGoalPos.y - selfPos.y,
               m_AvoidanceGoalPos.z - selfPos.z);
    float bestHit = 0.0f;
    for (AITarget& candidate : list)
    {
        const IObjInspect* const owner = sys->OwnerObject();
        const unsigned selfID = owner->GetID();
        const unsigned candidateID = candidate.Iface->GetID();
        if (candidateID == selfID)
            continue;
        if ((candidate.GetFlags() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0 && candidate.GetFlags() != OBJ_CAPITAL)
            continue;

        const double rayInv = 1.0 / std::sqrt(((double)rayDir.x * rayDir.x
                                               + (double)rayDir.y * rayDir.y)
                                              + (double)rayDir.z * rayDir.z);
        rayDir.x = (float)(rayDir.x * rayInv);
        rayDir.y = (float)(rayDir.y * rayInv);
        rayDir.z = (float)(rayDir.z * rayInv);

        const float limit = candidate.Radius() + OBSTACLE_CLEARANCE;
        float hit = 0.0f;

        const Vector& candidatePos = candidate.Position();
        const double dx = (double)selfPos.x - candidatePos.x;
        const double dy = (double)selfPos.y - candidatePos.y;
        const double dz = (double)selfPos.z - candidatePos.z;
        if (CmnAiSteer::InlineFastLength((dz * dz + dy * dy) + dx * dx) < limit)
        {
            blocked = true;
            continue;
        }

        if (!RaySphereIntersect(selfPos, rayDir, candidatePos, limit, &hit))
            continue;
        if (bestHit == 0.0f || hit < bestHit)
            bestHit = hit;
    }

    // The rounding of z reaches the physics.
    if (bestHit != 0.0f)
    {
        m_AvoidanceGoalPos.x = (float)((double)rayDir.x * bestHit + selfPos.x);
        m_AvoidanceGoalPos.y = (float)((double)rayDir.y * bestHit + selfPos.y);
        const float scaledZ = (float)((double)rayDir.z * bestHit);
        m_AvoidanceGoalPos.z = (float)((double)scaledZ + selfPos.z);
    }
    return !blocked;
}

void CLargeShipBehavior::SteerTo(const Vector& goal, float arrivalRange)
{
    m_Move.SetArrivalRange(arrivalRange);
    m_Move.SetMode(MOVE_MODE_ENGINE);
    m_Move.SetThrottle(STEER_THROTTLE);
    m_Face.SetPosition(goal);
    m_Move.SetPosition(goal);
    m_ThreatCooldown = THREAT_HOLD_SECONDS;
}

// Building the list also updates the attitudes of the contacts.
void CLargeShipBehavior::ScanForAvoidance(bool canChangeGoal)
{
    SystemManager* const sys = m_SysMgr;
    const Vector selfPos = sys->OwnerObject()->GetPosition();
    Vector hostileCentre = {};
    std::vector<AITarget>& list = sys->TargetList.Build();
    if (FindHostileCentre(list, hostileCentre) && canChangeGoal)
    {
        ChooseAvoidanceGoal(sys, list, selfPos, hostileCentre);
        Vector toGoal = {};
        Vec3Assign(&toGoal,
                   m_AvoidanceGoalPos.x - selfPos.x,
                   m_AvoidanceGoalPos.y - selfPos.y,
                   m_AvoidanceGoalPos.z - selfPos.z);
        const double toGoalSq = ((double)toGoal.x * toGoal.x
                                 + (double)toGoal.z * toGoal.z)
                              + (double)toGoal.y * toGoal.y;
        if (CmnAiSteer::InlineFastLength(toGoalSq) < MIN_GOAL_DISTANCE)
            return;

        if (CheckAvoidancePath(sys, list, selfPos))
        {
            SteerTo(m_AvoidanceGoalPos, AVOIDANCE_GOAL_ARRIVAL_RANGE);
            return;
        }
    }

    m_Move.Commit();
    m_Face.Commit();
}

// Retail: 0x062d0050
int CLargeShipBehavior::OnUpdate()
{
    const IObjRW* const handle = m_SysMgr->Targeting.GetTarget();
    if (handle == nullptr)
        return BEHAVIOR_UPDATE_FINISHED;

    AITarget target = {};
    target.Init(m_OwnerContext, handle);

    bool threatCooldownExpired = false;
    m_ThreatCooldown -= m_DeltaTime;
    if (m_ThreatCooldown <= 0.0f)
    {
        m_ThreatCooldown = 0.0f;
        threatCooldownExpired = true;
    }

    if ((target.GetFlags() & (OBJ_STATION | OBJ_CRUISER | OBJ_CAPITAL)) != 0)
    {
        const Vector threatPos = target.Position();
        SteerTo(threatPos, LARGE_TARGET_ARRIVAL_RANGE);
        return BEHAVIOR_UPDATE_RUNNING;
    }

    m_AvoidanceScanCooldown -= m_DeltaTime;
    if (m_AvoidanceScanCooldown < 0.0f)
    {
        m_AvoidanceScanCooldown = SCAN_INTERVAL_SECONDS;
        ScanForAvoidance(threatCooldownExpired);
    }

    m_Face.Update(m_DeltaTime);
    m_Move.Update(m_DeltaTime);

    return BEHAVIOR_UPDATE_RUNNING;
}
