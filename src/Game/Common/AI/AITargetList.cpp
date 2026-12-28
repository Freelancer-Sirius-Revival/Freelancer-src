// The objects near an AI ship: what its scanner sees, the missiles that follow it and the objects in
// its way. AITarget keeps the values of one object.
//
// Retail: Common.dll.

#include "Common/AITargetList.h"

#include "Common/AISteer.h"
#include "Common/CmnMisc.h"
#include "Common/Csys.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"
#include "AISteerInternal.h"
#include "Behavior.h"
#include "Math/X87Trig.h"
#include "X86Math/X86Math.h"

#include <cfloat>
#include <cmath>

using namespace CmnAiSteer;

// Retail: 0x062d09b0
void AITarget::Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface)
{
    AttitudeRefIface = const_cast<IObjInspect*>(newAttitudeRef);
    Iface = const_cast<IObjInspect*>(newIface);
    AttitudeValid = 0;
    FlagsValid = 0;
    m_PositionValid = false;
}

// Retail: 0x062c47c0
void AITarget::ReadPosition()
{
    if (m_PositionValid)
        return;
    m_PositionValid = true;
    Iface->GetPhysicalRadius(m_Radius, m_Position);
}

Vector const& AITarget::Position()
{
    ReadPosition();
    return m_Position;
}

float AITarget::Radius()
{
    ReadPosition();
    return m_Radius;
}

// Retail: 0x062ca1b0
unsigned AITarget::GetFlags()
{
    if (FlagsValid == 0)
    {
        Iface->GetType(CachedFlags);
        FlagsValid = 1;
    }
    return CachedFlags;
}

// Retail: 0x062e6a80
void AITarget::GetCachedAttitudes(float* outAttitude, float* outReverseAttitude)
{
    if (AttitudeValid == 0)
    {
        IObjInspect const* const refIface = AttitudeRefIface;
        IObjInspect const* const otherIface = Iface;

        CachedAttitude = 0.0f;
        CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && otherIface != nullptr)
        {
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                CachedAttitude, otherIface, CachedReverseAttitude);
            if (result != 0)
            {
                CachedAttitude = 0.0f;
                CachedReverseAttitude = 0.0f;
            }
        }

        AttitudeValid = 1;
    }

    *outAttitude = CachedAttitude;
    *outReverseAttitude = CachedReverseAttitude;
}

// Retail: 0x062e6070
float GetAITargetEffectiveRadius(AITarget* target)
{
    float const radius = target->Radius();

    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Constants and helpers local to this file.
namespace
{
    float const HOSTILE_ATTITUDE_LOOSE = -0.2f;
    unsigned const SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    unsigned const SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // In metres. An object further away is not found.
    float const MAX_CONSIDERED_DISTANCE = 100000.0f;

    // No missile is coming.
    constexpr float NO_MISSILE_IMPACT_TIME = FLT_MAX;

    // In m/s. A slower ship does not avoid anything.
    constexpr double MIN_AVOID_SPEED = 5.0;
    // A ship that reaches 2 m/s or less in a trade lane does not avoid anything.
    constexpr double TRADELANE_READINESS_SCALE = 0.5;
    constexpr double MIN_TRADELANE_READINESS = 1.0;
    // In seconds.
    constexpr double LOOK_AHEAD_EXTRA_TIME = 6.0;
    // Makes the box of the ship larger.
    constexpr float OWNER_BOX_INFLATION = 1.5f;
    constexpr float BEST_OBSTACLE_DISTANCE_START = 1.0e12f;
    // In metres. Larger objects, such as planets and stations, are not avoided here.
    constexpr float MAX_DODGED_RADIUS = 1000.0f;
    // In seconds. Ships of the same formation fly close to each other.
    constexpr float FORMATION_MATE_LOOK_AHEAD_TIME = 0.3f;
    constexpr float AI_OBSTACLE_RADIUS_SCALE = 1.0f;
    constexpr unsigned AVOID_SCAN_TYPE_MASK =
        OBJ_SATELLITE | OBJ_MISSION_SATELLITE | OBJ_SHIP_MASK | OBJ_ASTEROID;

    // In (m/s) squared, and the cosine between the directions of the two ships.
    constexpr double MINE_TARGET_MIN_SPEED_SQUARED = 100.0;
    constexpr float MINE_TARGET_PARALLEL_COSINE = 0.95f;

    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    // The enlarged box of the ship. It stays zero without extents, and is used all the same.
    void GetInflatedOwnerBox(IObjRW const* owner, float (&outBox)[AABB_MAX_Z + 1])
    {
        for (float& side : outBox)
            side = 0.0f;
        Vector ownerMin{ 0.0f, 0.0f, 0.0f };
        Vector ownerMax{ 0.0f, 0.0f, 0.0f };
        if (owner->GetArchetypeExtents(ownerMin, ownerMax) != 0)
            return;
        outBox[AABB_MIN_X] = ownerMin.x * OWNER_BOX_INFLATION;
        outBox[AABB_MAX_X] = ownerMax.x * OWNER_BOX_INFLATION;
        outBox[AABB_MIN_Y] = ownerMin.y * OWNER_BOX_INFLATION;
        outBox[AABB_MAX_Y] = ownerMax.y * OWNER_BOX_INFLATION;
        outBox[AABB_MIN_Z] = ownerMin.z * OWNER_BOX_INFLATION;
        outBox[AABB_MAX_Z] = ownerMax.z * OWNER_BOX_INFLATION;
    }

    // Whether the boxes meet when each is lengthened by the way of its object. false for a
    // candidate without extents.
    bool BoxesWouldCollide(Transform const& ownerXform, float const (&ownerBox)[AABB_MAX_Z + 1],
                           float ownerTravel, AITarget const& candidate, float candidateTravel)
    {
        Vector candidateMin{ 0.0f, 0.0f, 0.0f };
        Vector candidateMax{ 0.0f, 0.0f, 0.0f };
        if (candidate.Iface->GetArchetypeExtents(candidateMin, candidateMax) != 0)
            return false;

        float const longOwnerBox[AABB_MAX_Z + 1] = {
            ownerBox[AABB_MIN_X], ownerBox[AABB_MAX_X],
            ownerBox[AABB_MIN_Y], ownerBox[AABB_MAX_Y],
            ownerBox[AABB_MIN_Z] - ownerTravel, ownerBox[AABB_MAX_Z]
        };
        float const longCandidateBox[AABB_MAX_Z + 1] = {
            candidateMin.x, candidateMax.x,
            candidateMin.y, candidateMax.y,
            candidateMin.z - candidateTravel, candidateMax.z
        };
        return TransformedBoxesIntersect(ownerXform, longOwnerBox,
                                         candidate.Iface->GetTransform(), longCandidateBox);
    }

    // Whether the spheres meet while the ship flies to ownerEnd and the candidate flies
    // candidateTravel metres forward.
    bool SpheresWouldCollide(Vector const& ownerPos, Vector const& ownerEnd, float ownerRadius,
                             AITarget& candidate, float candidateTravel)
    {
        Vector const candidatePos = candidate.Position();
        float const candidateRadius =
            GetAITargetEffectiveRadius(&candidate) * AI_OBSTACLE_RADIUS_SCALE;

        Transform const& candidateXform = candidate.Iface->GetTransform();
        Vector const candidateForward{ -candidateXform.rotation.e[0][2],
                                       -candidateXform.rotation.e[1][2],
                                       -candidateXform.rotation.e[2][2] };
        Vector const candidateEnd = Add(candidatePos, Scale(candidateForward, candidateTravel));

        float impactTime = 0.0f;
        return SweptSphereCollisionTime(ownerRadius, ownerPos, ownerEnd,
                                        candidateRadius, candidatePos, candidateEnd,
                                        &impactTime);
    }

    // The way of the ship in the next seconds.
    struct OwnerCourse
    {
        Transform const& Placement;
        Vector Heading;
        float Speed;
        float Radius;
        float Box[AABB_MAX_Z + 1];
        float LookAheadTime;
        IObjRW* FormationLeader;
    };

    // Whether the ship and the candidate would hit each other if both keep their courses.
    bool IsOnCollisionCourse(OwnerCourse const& course, AITarget& candidate)
    {
        float effectiveTime = course.LookAheadTime;
        bool useBoxTest = (candidate.GetFlags() & OBJ_ASTEROID) != 0;

        IObjRW* candidateLeader = nullptr;
        candidate.Iface->GetFormationLeader(candidateLeader);
        if (candidateLeader != nullptr && course.FormationLeader != nullptr &&
            candidateLeader->GetID() == course.FormationLeader->GetID())
        {
            // Ships of one formation have to fly close to each other.
            useBoxTest = true;
            effectiveTime = FORMATION_MATE_LOOK_AHEAD_TIME;
        }

        Vector const candidateVelocity = candidate.Iface->GetVelocity();
        float const ownerTravel = effectiveTime * course.Speed;
        float const candidateTravel =
            (float)(LengthX87(candidateVelocity) * effectiveTime);

        if (useBoxTest)
        {
            return BoxesWouldCollide(course.Placement, course.Box, ownerTravel,
                                     candidate, candidateTravel);
        }

        Vector const& ownerPos = course.Placement.translation;
        Vector const ownerEnd{
            (float)((double)course.Heading.x * ownerTravel + ownerPos.x),
            (float)((double)course.Heading.y * ownerTravel + ownerPos.y),
            (float)((double)course.Heading.z * ownerTravel + ownerPos.z) };
        return SpheresWouldCollide(ownerPos, ownerEnd, course.Radius, candidate, candidateTravel);
    }
} // namespace

// A ship without a scanner still has an owner here, but the list stays empty.
// Retail: 0x062e6c60
bool AITargetList::Init(SystemManager* owner)
{
    if (!IsWatcherLive(owner->Watcher))
        return false;

    m_Owner = owner;
    if (owner->OwnerObject()->FindEquipment(&m_ScannerEquipID, 1, EQUIP_TYPE_SCANNER) != 0)
        return false;

    m_Built = false;
    m_KeepCache = false;
    return true;
}

// Retail: 0x062e77e0
void AITargetList::Reset()
{
    m_Built = false;
    m_Targets.clear();
}

// Fills the list from the scanner. With m_KeepCache a list that exists stays as it is.
// Retail: 0x062e7580
std::vector<AITarget>& AITargetList::Build()
{
    if (!m_KeepCache)
    {
        m_Targets.clear();
    }

    if (m_Built && m_KeepCache)
    {
        return m_Targets;
    }

    SystemManager const* const sys = m_Owner;
    m_Built = true;

    ScanList const* list = nullptr;

    IObjInspect const* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObj == nullptr)
    {
        return m_Targets;
    }

    EquipStatus status;
    status.Flags = 0;
    status.EquipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return m_Targets;
    }

    IObjInspect const* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache) != 0)
    {
        return m_Targets;
    }

    m_Targets.reserve((std::size_t)list->GetCount());

    for (int index = 0; index < list->GetCount(); ++index)
    {
        IObjInspect* const candidate = RecoverObjInspect(list->GetEntries()[index].Target());
        if (candidate == nullptr)
        {
            continue;
        }

        AITarget local = {};
        local.AttitudeRefIface = RecoverObjInspect(m_Owner->Watcher.Target());
        local.Iface = candidate;

        candidate->GetType(local.CachedFlags);
        local.FlagsValid = 1;
        if ((local.CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        m_Targets.push_back(local);
    }

    return m_Targets;
}

// Retail: 0x062e74e0
bool AITargetList::GetOwnScanList(ScanList const*& outList, unsigned filterMask) const
{
    CWatchable const* const listHandle = m_Owner->Watcher.Target();
    if (listHandle == nullptr)
        return false;
    IObjRW const* const providerBase = ObjRwFromWatchable(listHandle);
    if (providerBase == nullptr)
        return false;

    EquipStatus scratch{};
    providerBase->GetEquipmentStatus(scratch, m_ScannerEquipID);

    if ((scratch.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
        return false;

    IObjRW const* const providerBase2 = m_Owner->OwnerObject();

    int const result = providerBase2->GetScanlist(outList, filterMask, m_KeepCache);
    return result == 0;
}

// Retail: 0x062e74a0
IObjRW* AITargetList::FindVerifiedObject(WorldObjectID id) const
{
    if (id == NO_OBJECT_ID)
        return nullptr;

    IObjDB* const db = m_ObjectDB;
    if (db == nullptr)
        return nullptr;

    IObjRW* const found = db->FindByID(&id);
    if (found == nullptr || found->GetID() != id)
        return nullptr;

    return found;
}

// Retail: 0x062e7400
IObjRW* AITargetList::FindObjectDockingAtBase(IObjInspect const* baseIface) const
{
    if (baseIface == nullptr)
        return nullptr;

    if ((GetObjectTypeOrZero(baseIface) & (OBJ_MOON | OBJ_PLANET)) == 0)
        return nullptr;

    UniverseBaseID baseID = NO_BASE_ID;
    baseIface->GetBase(baseID);

    ObjDBCursor iterState(OBJ_DOCKING_RING);

    IObjDB* const objDB = m_ObjectDB;

    IObjRW* candidate = objDB->GetNext(&iterState);
    while (candidate != nullptr)
    {
        UniverseBaseID dockTarget = NO_BASE_ID;
        candidate->GetDockTarget(dockTarget);
        if (dockTarget == baseID)
            return candidate;

        candidate = objDB->GetNext(&iterState);
    }
    return nullptr;
}

// Retail: 0x062e7820
float AITargetList::GetClosestTrailingShipDistance()
{
    float best = FLT_MAX;

    std::vector<AITarget>& targets = Build();
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = OwnerElementOf(sys);

    for (AITarget& target : targets)
    {
        if ((target.GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        if (target.Iface->IsPlayer())
        {
            continue;
        }

        IObjRW* candidateTarget = nullptr;
        target.Iface->GetTarget(candidateTarget);
        if (candidateTarget == nullptr)
        {
            continue;
        }

        // Only ships that target this one.
        WorldObjectID const ownerID = ownerElem->Iface->GetID();
        WorldObjectID const candidateTargetID = candidateTarget->GetID();
        if (candidateTargetID != ownerID)
        {
            continue;
        }

        if (!IsTargetCoAlignedAndBehind(&target, ownerElem, 0.0f))
        {
            continue;
        }

        // The attitude of the other ship. A player is neutral to every NPC.
        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (reverseAttitude > HOSTILE_ATTITUDE_LOOSE)
        {
            continue;
        }

        Vector const& targetPos = target.Position();
        Vector const& ownPos = ownerElem->Position();
        double const dx = (double)targetPos.x - ownPos.x;
        double const dy = (double)targetPos.y - ownPos.y;
        double const dz = (double)targetPos.z - ownPos.z;
        double const distanceSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = CmnAiSteer::InlineFastLength(distanceSq);

        if (distance < best)
        {
            best = (float)distance;
        }
    }

    return best;
}

// A maxClearance below 0 is no limit.
// Retail: 0x062e8280
IObjInspect* AITargetList::FindClosestHostileTarget(float maxClearance)
{
    IObjInspect* bestIface = nullptr;
    float bestDistance = MAX_CONSIDERED_DISTANCE;

    IObjInspect const* const ownerObj = RecoverObjInspect(m_Owner->Watcher.Target());
    Vector ownerPosition;
    GetIfacePositionOrZero(&ownerPosition, ownerObj);

    std::vector<AITarget>& targets = Build();
    AITarget* const ownerElem = OwnerElementOf(m_Owner);

    for (AITarget& target : targets)
    {
        if ((target.GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (attitude > HOSTILE_ATTITUDE)
        {
            continue;
        }

        if (maxClearance >= 0.0f)
        {
            if (GetInterceptClearance(ownerElem, &target) >= maxClearance)
            {
                continue;
            }
        }

        double const distance = Distance3(&ownerPosition, &target.Position());
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            bestIface = target.Iface;
        }
    }

    return bestIface;
}

// The nearest object that the ship would hit on its way.
// Retail: 0x062e7a30
IObjInspect* AITargetList::FindClosestObstacleToAvoid(WorldObjectID excludeID, unsigned typeMask)
{
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = &sys->SelfTarget;

    Vector const ownerVelocity = ownerElem->Iface->GetVelocity();
    double const speedExact = LengthX87(ownerVelocity);
    float const speed = (float)speedExact;
    if (speedExact < MIN_AVOID_SPEED)
        return nullptr;

    Transform const& ownerXform = ownerElem->Iface->GetTransform();
    float const ownerRadiusScaled = ownerElem->Radius() * AI_OBSTACLE_RADIUS_SCALE;

    Vector heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&heading, sys->OwnerObject());

    double const readiness =
        (double)(Behavior_GetSpeed(sys->OwnerObject(), 1.0f,
                                   THRUST_EQUIP_TRADELANE)) * TRADELANE_READINESS_SCALE;
    if (readiness <= MIN_TRADELANE_READINESS)
        return nullptr;

    // In seconds. reach is the distance that the ship flies in this time.
    double const lookAheadTimeExact =
        (double)(Behavior_GetAccelerationDistance(sys->OwnerObject(), 0.0f,
                                                              THRUST_EQUIP_TRADELANE)) / speed
        + LOOK_AHEAD_EXTRA_TIME;
    float const lookAheadTime = (float)lookAheadTimeExact;
    double const reach = lookAheadTimeExact * speed;
    float const reachSq = (float)(reach * reach);

    OwnerCourse course{ ownerXform, heading, speed, ownerRadiusScaled, {}, lookAheadTime, nullptr };
    GetInflatedOwnerBox(sys->OwnerObject(), course.Box);
    sys->OwnerObject()->GetFormationLeader(course.FormationLeader);

    IObjRW const* const scanner = sys->OwnerObject();
    if (scanner == nullptr)
        return nullptr;

    EquipStatus status = {};

    ScanList const* list = nullptr;
    scanner->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) == 0)
    {
        sys->OwnerObject()->GetScanlist(list, AVOID_SCAN_TYPE_MASK, m_KeepCache);
    }
    if (list == nullptr)
        return nullptr;

    IObjInspect* result = nullptr;
    float bestDistance = BEST_OBSTACLE_DISTANCE_START;

    AITarget candidate{};

    for (unsigned index = 0; index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW const* const candidateObj =
            WatchedObject(list->GetEntries()[index]);
        if (candidateObj == nullptr)
            continue;

        candidate.Init(sys->OwnerObject(), candidateObj);

        if ((candidate.GetFlags() & typeMask) == 0)
            continue;

        // Behind the ship.
        Vector const toCandidate = Sub(candidate.Position(), ownerXform.translation);
        double const aheadDot =
            ((double)heading.x * toCandidate.x + (double)heading.z * toCandidate.z) +
            (double)heading.y * toCandidate.y;
        if (aheadDot < 0.0)
            continue;

        // Too far away.
        double const toCandidateLenSq =
            ((double)toCandidate.x * toCandidate.x + (double)toCandidate.z * toCandidate.z) +
            (double)toCandidate.y * toCandidate.y;
        if (toCandidateLenSq > reachSq)
            continue;

        if (candidate.Iface->GetID() == excludeID)
            continue;

        if (candidate.Iface->GetID() == ownerElem->Iface->GetID())
            continue;

        if ((candidate.GetFlags() & AVOID_SCAN_TYPE_MASK) == 0)
            continue;

        if (candidate.Radius() > MAX_DODGED_RADIUS)
            continue;

        if (!IsOnCollisionCourse(course, candidate))
            continue;

        Vector const candidatePos = candidate.Position();
        double const dx = (double)candidatePos.x - ownerXform.translation.x;
        double const dy = (double)candidatePos.y - ownerXform.translation.y;
        double const dz = (double)candidatePos.z - ownerXform.translation.z;
        double const separationSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = InlineFastLength(separationSq);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            result = candidate.Iface;
        }
    }

    return result;
}

// Whether a hostile ship follows this one. maxAngle is in radians, maxRange in metres.
// Retail: 0x062e8400
bool AITargetList::HasHostileInMineCone(float maxAngle, float maxRange)
{
    std::vector<AITarget>& list = Build();
    for (AITarget& target : list)
    {
        if ((target.GetFlags() & OBJ_SHIP_MASK) == 0)
            continue;

        AITarget* const own = &m_Owner->SelfTarget;

        // From the other ship to this one.
        Vector d = own->Position() - target.Position();

        Matrix const& ownRotA = own->Iface->GetTransform().rotation;
        Vector const ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        double const dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        float const dotF = (float)dot;
        if (dot <= 0.0)
            continue;

        double const distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (distSq >= (double)maxRange * maxRange)
            continue;

        Vector const velocity = target.Iface->GetVelocity();
        double const speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (speedSq <= MINE_TARGET_MIN_SPEED_SQUARED)
            continue;

        Matrix const& ownRotB = own->Iface->GetTransform().rotation;
        Vector const ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        Matrix const& tgtRot = target.Iface->GetTransform().rotation;
        Vector const tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        double const heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (heading <= (double)MINE_TARGET_PARALLEL_COSINE)
            continue;

        float attitude;
        float reverseAttitude;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (attitude > HOSTILE_ATTITUDE)
            continue;

        double const ratio = (double)dotF / std::sqrt(distSq);
        float const cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (X87Acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}

// Retail: 0x062e8720
void AITargetList::OnMissileLaunched(BehaviorMissileLaunchedEvent const& launch)
{
    IObjRW const* const candidate = m_ObjectDB->FindByID(&launch.MissileID);

    BaseWatcher& missile = m_LaunchedMissiles.emplace_back();
    if (candidate != nullptr)
        missile.Set(candidate);
}

// Finds the nearest missile that comes closer and is within EvadeMissileDistance.
// m_MinMissileImpactTime keeps the shortest time as long as there is one.
// Retail: 0x062e6d40
void AITargetList::UpdateIncomingMissile()
{
    m_IncomingMissileWatcher.Set(nullptr);

    m_LaunchedMissiles.remove_if([](BaseWatcher const& missile) { return !IsLiveWatchable(missile.Target()); });

    bool found = false;
    float bestDistance = FLT_MAX;
    Vector bestCandidateVelocity = { 0.0f, 0.0f, 0.0f };

    for (BaseWatcher const& missile : m_LaunchedMissiles)
    {
        CWatchable const* const watched = missile.Target();
        IObjRW const* const candidate =
            ObjRwFromWatchable(watched);

        SystemManager* const owner = m_Owner;

        Vector const& candidatePos = candidate->GetPosition();
        Vector const& ownPos = owner->SelfTarget.Position();
        Vector delta;
        Vec3Assign(&delta,
            ownPos.x - candidatePos.x,
            ownPos.y - candidatePos.y,
            ownPos.z - candidatePos.z);

        Vector const candidateVelocity = candidate->GetVelocity();
        double const along = ((double)delta.z * candidateVelocity.z +
                              (double)delta.y * candidateVelocity.y) +
                             (double)delta.x * candidateVelocity.x;

        if (along > 0.0)
        {
            double const distance = std::sqrt(
                ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                (double)delta.x * delta.x);

            float const maxRange = owner->PersonalityData.MissileReaction.EvadeMissileDistance;

            if (distance < maxRange && distance < bestDistance)
            {
                bestDistance = (float)distance;
                bestCandidateVelocity = candidate->GetVelocity();
                m_IncomingMissileWatcher.Set(watched);
                found = true;
            }
        }
    }

    if (!found)
    {
        m_MinMissileImpactTime = NO_MISSILE_IMPACT_TIME;
        return;
    }

    Vector const ownerVelocity = m_Owner->SelfTarget.Iface->GetVelocity();

    Vector ownerDirection;
    Vector candidateDirection;
    (void)VecNormalize3(&ownerVelocity, &ownerDirection);
    (void)VecNormalize3(&bestCandidateVelocity, &candidateDirection);
    float const dot = ClampedDot3(ownerDirection, candidateDirection);

    double const candidateSpeed = std::sqrt(
        ((double)bestCandidateVelocity.y * bestCandidateVelocity.y +
         (double)bestCandidateVelocity.z * bestCandidateVelocity.z) +
        (double)bestCandidateVelocity.x * bestCandidateVelocity.x);
    double const ownerSpeed = std::sqrt(
        ((double)ownerVelocity.z * ownerVelocity.z +
         (double)ownerVelocity.y * ownerVelocity.y) +
        (double)ownerVelocity.x * ownerVelocity.x);

    double const closingRate = candidateSpeed - ownerSpeed * dot;
    double const estimate = bestDistance / closingRate;

    if (estimate < m_MinMissileImpactTime && estimate > 0.0)
        m_MinMissileImpactTime = (float)estimate;
}

IObjRW* AITargetList::GetIncomingMissile() const
{
    return WatchedObject(m_IncomingMissileWatcher);
}

// Retail: 0x062e8870
bool AITargetList::HasMissileReactionTarget() const
{
    float const best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;

    pub::AI::Personality::MissileReactionStruct const& reaction = m_Owner->PersonalityData.MissileReaction;
    return best <= reaction.EvadeBreakMissileReactionTime || best <= reaction.EvadeSlideMissileReactionTime ||
           best <= reaction.EvadeAfterburnMissileReactionTime;
}

// Retail: 0x062e8910
bool AITargetList::IsMissileWithinEvadeBreakTime() const
{
    float const best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeBreakMissileReactionTime;
}

// Retail: 0x062e8940
bool AITargetList::IsMissileWithinEvadeSlideTime() const
{
    float const best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeSlideMissileReactionTime;
}

// Retail: 0x062e8970
bool AITargetList::IsMissileWithinEvadeAfterburnTime() const
{
    float const best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeAfterburnMissileReactionTime;
}
