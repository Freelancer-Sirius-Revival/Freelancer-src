// The Large Ship (move) behavior: movement for capital ships. It picks a goal point from the AI
// target list (hostile contacts and nearby large ships) and flies there, clear of the other
// targets' avoidance spheres.
//
// The class is declared in LargeShipBehavior.h; Update does the scan and commits the
// Move and Face ideas.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#include "LargeShipBehavior.h"
#include "Common/AISteer.h"
#include "AI/AITargetList.h"
#include "Common/SystemManager.h"
#include "Common/INIReader.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// Retail: 0x062cfe20
CLargeShipBehavior::CLargeShipBehavior(int typeID)
    : CBehavior(typeID)
    , m_AverageGunRange(1500.0f)
    , m_Move()
    , m_Face()
    , m_AvoidanceScanCooldown(0.0f)
    , m_ThreatCooldown(0.0f)
    , m_AvoidanceGoalPos{}
{
}

// Face's watcher is cleared before Move's; ~CBehavior chains after.
// Retail: 0x062cfec0
CLargeShipBehavior::~CLargeShipBehavior()
{
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// The ideas are bound whether or not BindContext succeeds (with whatever m_OwnerContext and
// m_SysMgr hold); the result is only returned.
// Retail: 0x062cff40
bool CLargeShipBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    return bound;
}

// Retail: 0x062cffa0
void CLargeShipBehavior::OnEngage()
{
    CBehavior::OnEngage();

    // pi, restoring CMoveIdea's constructor default.
    m_Move.SetMaxThrustBearing(PI_FLOAT);

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    // Keeps the average gun range, not the maximum.
    float outAverage = 0.0f;
    float outMax = 0.0f;
    if (m_SysMgr->GunGroups.ComputeGunRangeStats(&outAverage, &outMax))
        m_AverageGunRange = outAverage;
}

// Face commits before Move.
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
    (void)elapsedTime;   // argument unread
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    // The mask is tested on the out-parameter; GetType's return value is discarded.
    unsigned objectType = 0;
    m_OwnerContext->GetType(objectType);
    if ((objectType & OBJ_CRUISER) != 0)
    {
        if (m_SysMgr->Targeting.GetTarget() != nullptr)
            mode = BEHAVIOR_READINESS_WEIGHTED;
    }

    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = mode;
    return mode;
}

// Constants and helpers local to this file.
namespace
{
    float const THREAT_HOLD_SECONDS = 30.0f;
    float const SCAN_INTERVAL_SECONDS = 5.0f;
    float const OBSTACLE_CLEARANCE = 500.0f;
    double const NEARBY_SHIP_RANGE = 1500.0;
    double const CROWD_OFFSET = 500.0;
    double const MAX_HEIGHT_CHANGE = 50.0;
    double const MIN_GOAL_DISTANCE = 100.0;
    // SteerTo's throttle, and its arrival ranges at an avoidance goal and at a large target.
    float const STEER_THROTTLE = 0.6f;
    float const AVOIDANCE_GOAL_ARRIVAL_RANGE = 250.0f;
    float const LARGE_TARGET_ARRIVAL_RANGE = 500.0f;

    bool FindHostileCentre(AITargetVector* list, Vector& hostileCentre)
    {
        int hostileCount = 0;
        for (AITarget* candidate = list->Begin; candidate != list->End; ++candidate)
        {
            float attitude = 0.0f;
            float reverseAttitude = 0.0f;
            candidate->GetCachedAttitudes(&attitude, &reverseAttitude);

            if (!(attitude <= g_BehaviorHostileAttitude))
                continue;

            Vector const& pos = candidate->Iface->GetTransform().translation;
            hostileCentre.x += pos.x;
            hostileCentre.y += pos.y;
            hostileCentre.z += pos.z;
            ++hostileCount;
        }

        if (hostileCount == 0)
            return false;
        double const invCount = 1.0 / (double)hostileCount;
        hostileCentre.x = (float)(hostileCentre.x * invCount);
        hostileCentre.y = (float)(hostileCentre.y * invCount);
        hostileCentre.z = (float)(hostileCentre.z * invCount);
        return true;
    }
} // namespace

// Aim away from groups of two or more nearby large ships.
void CLargeShipBehavior::ChooseAvoidanceGoal(SystemManager* sys, AITargetVector* list,
                                             Vector const& selfPos, Vector const& hostileCentre)
{
    Vector nearbyCentre = {0.0f, 0.0f, 0.0f};
    int nearbyCount = 0;
    for (AITarget* candidate = list->Begin; candidate != list->End; ++candidate)
    {
        IObjInspect const* const owner = sys->OwnerObject();
        unsigned const candidateID = candidate->Iface->GetID();
        unsigned const selfID = owner->GetID();
        if (candidateID == selfID)
            continue;

        // This scan requires an exact object type. The obstacle scan below accepts a mask.
        if (candidate->GetFlags() != OBJ_CRUISER &&
            candidate->GetFlags() != OBJ_TRANSPORT &&
            candidate->GetFlags() != OBJ_CAPITAL)
            continue;

        Vector const& pos = candidate->Iface->GetTransform().translation;
        Vector delta = {};
        Vec3Assign(&delta, pos.x - selfPos.x, pos.y - selfPos.y, pos.z - selfPos.z);
        double const distSq = ((double)delta.x * delta.x
                               + (double)delta.z * delta.z)
                            + (double)delta.y * delta.y;
        if (!(CmnAiSteer::InlineFastLength(distSq) < NEARBY_SHIP_RANGE))
            continue;

        ++nearbyCount;  // counted before the refresh
        candidate->RefreshPos();
        nearbyCentre.x += candidate->CachedPos.x;
        nearbyCentre.y += candidate->CachedPos.y;
        nearbyCentre.z += candidate->CachedPos.z;
    }

    if (nearbyCount > 1)
    {
        double const invNearby = 1.0 / (double)nearbyCount;
        Vector toNearbyCentre = {};
        Vec3Assign(&toNearbyCentre,
                   (float)(nearbyCentre.x * invNearby - selfPos.x),
                   (float)(nearbyCentre.y * invNearby - selfPos.y),
                   (float)(nearbyCentre.z * invNearby - selfPos.z));

        // Y and Z are rounded to float before the offset is applied.
        double const invLen = 1.0 / std::sqrt(((double)toNearbyCentre.x * toNearbyCentre.x
                                               + (double)toNearbyCentre.z * toNearbyCentre.z)
                                              + (double)toNearbyCentre.y * toNearbyCentre.y);
        double const pushX = (toNearbyCentre.x * invLen) * CROWD_OFFSET;
        float const normY = (float)(toNearbyCentre.y * invLen);
        float const normZ = (float)(toNearbyCentre.z * invLen);
        double const pushY = (double)normY * CROWD_OFFSET;
        double const pushZ = (double)normZ * CROWD_OFFSET;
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

    // Stay near the ship's current altitude.
    double const ceiling = (double)selfPos.y + MAX_HEIGHT_CHANGE;
    if (ceiling < m_AvoidanceGoalPos.y)
    {
        m_AvoidanceGoalPos.y = (float)ceiling;
    }
    double const floor = (double)selfPos.y - MAX_HEIGHT_CHANGE;
    if (floor > m_AvoidanceGoalPos.y)
    {
        m_AvoidanceGoalPos.y = (float)floor;
    }
}

// Shorten the path at the nearest obstacle. Starting inside any clearance sphere blocks the move.
bool CLargeShipBehavior::CheckAvoidancePath(SystemManager* sys, AITargetVector* list, Vector const& selfPos)
{
    bool blocked = false;
    Vector rayDir = {};
    Vec3Assign(&rayDir,
               m_AvoidanceGoalPos.x - selfPos.x,
               m_AvoidanceGoalPos.y - selfPos.y,
               m_AvoidanceGoalPos.z - selfPos.z);
    float bestHit = 0.0f;
    for (AITarget* candidate = list->Begin; candidate != list->End; ++candidate)
    {
        IObjInspect const* const owner = sys->OwnerObject();
        unsigned const selfID = owner->GetID();
        unsigned const candidateID = candidate->Iface->GetID();
        if (candidateID == selfID)
            continue;
        if ((candidate->GetFlags() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0 && candidate->GetFlags() != OBJ_CAPITAL)
            continue;

        // The ray is normalised again for each obstacle, each component rounded.
        double const rayInv = 1.0 / std::sqrt(((double)rayDir.x * rayDir.x
                                               + (double)rayDir.y * rayDir.y)
                                              + (double)rayDir.z * rayDir.z);
        rayDir.x = (float)(rayDir.x * rayInv);
        rayDir.y = (float)(rayDir.y * rayInv);
        rayDir.z = (float)(rayDir.z * rayInv);

        candidate->RefreshPos();
        float const limit = candidate->CachedRadius + OBSTACLE_CLEARANCE;
        float hit = 0.0f;
        candidate->RefreshPos();  // a second, redundant refresh

        double const dx = (double)selfPos.x - candidate->CachedPos.x;
        double const dy = (double)selfPos.y - candidate->CachedPos.y;
        double const dz = (double)selfPos.z - candidate->CachedPos.z;
        if (CmnAiSteer::InlineFastLength((dz * dz + dy * dy) + dx * dx) < limit)
        {
            blocked = true;
            continue;
        }

        candidate->RefreshPos();  // a third refresh
        if (!RaySphereIntersect(selfPos, rayDir, candidate->CachedPos, limit, &hit))
            continue;
        if (bestHit == 0.0f || hit < bestHit)
            bestHit = hit;
    }

    // Only the Z product rounds to float before adding the ship's position.
    if (bestHit != 0.0f)
    {
        m_AvoidanceGoalPos.x = (float)((double)rayDir.x * bestHit + selfPos.x);
        m_AvoidanceGoalPos.y = (float)((double)rayDir.y * bestHit + selfPos.y);
        float const scaledZ = (float)((double)rayDir.z * bestHit);
        m_AvoidanceGoalPos.z = (float)((double)scaledZ + selfPos.z);
    }
    return !blocked;
}

void CLargeShipBehavior::SteerTo(Vector const& goal, float arrivalRange)
{
    m_Move.SetArrivalRange(arrivalRange);
    m_Move.SetMode(MOVE_MODE_ENGINE);
    m_Move.SetThrottle(STEER_THROTTLE);
    m_Face.SetPosition(goal);
    m_Move.SetPosition(goal);
    m_ThreatCooldown = THREAT_HOLD_SECONDS;
}

// Even during the hold period, scanning refreshes the contacts' cached attitudes.
void CLargeShipBehavior::ScanForAvoidance(bool canChangeGoal)
{
    SystemManager* const sys = m_SysMgr;
    Vector const selfPos = sys->OwnerObject()->GetPosition();
    Vector hostileCentre = {};
    AITargetVector* const list = GetAITargetList(sys)->BuildAITargetList();
    if (FindHostileCentre(list, hostileCentre) && canChangeGoal)
    {
        ChooseAvoidanceGoal(sys, list, selfPos, hostileCentre);
        Vector toGoal = {};
        Vec3Assign(&toGoal,
                   m_AvoidanceGoalPos.x - selfPos.x,
                   m_AvoidanceGoalPos.y - selfPos.y,
                   m_AvoidanceGoalPos.z - selfPos.z);
        double const toGoalSq = ((double)toGoal.x * toGoal.x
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

// A station, cruiser or capital ship is approached directly. Other targets use periodic
// avoidance scans, with the current move and facing updated every tick.
// Retail: 0x062d0050
int CLargeShipBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->Targeting.GetTarget();
    if (handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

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
        target.RefreshPos();
        Vector const threatPos = target.CachedPos;
        SteerTo(threatPos, LARGE_TARGET_ARRIVAL_RANGE);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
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

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}
