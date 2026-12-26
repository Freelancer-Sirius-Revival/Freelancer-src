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
void AITarget::Init(const IObjInspect* newAttitudeRef, const IObjInspect* newIface)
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

const Vector& AITarget::Position()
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
        const IObjInspect* const refIface = AttitudeRefIface;
        const IObjInspect* const otherIface = Iface;

        CachedAttitude = 0.0f;
        CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && otherIface != nullptr)
        {
            const int result = refIface->GetAttitudeTowardsSymmetrical(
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
    const float radius = target->Radius();

    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Constants and helpers local to this file.
namespace
{
    const float HOSTILE_ATTITUDE_LOOSE = -0.2f;
    const unsigned SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    const unsigned SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // In metres. An object further away is not found.
    const float MAX_CONSIDERED_DISTANCE = 100000.0f;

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

    IObjInspect* RecoverObjInspect(const CWatchable* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    // The enlarged box of the ship. It stays zero without extents, and is used all the same.
    void GetInflatedOwnerBox(const IObjRW* owner, float (&outBox)[AABB_MAX_Z + 1])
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
    bool BoxesWouldCollide(const Transform& ownerXform, const float (&ownerBox)[AABB_MAX_Z + 1],
                           float ownerTravel, const AITarget& candidate, float candidateTravel)
    {
        Vector candidateMin{ 0.0f, 0.0f, 0.0f };
        Vector candidateMax{ 0.0f, 0.0f, 0.0f };
        if (candidate.Iface->GetArchetypeExtents(candidateMin, candidateMax) != 0)
            return false;

        const float longOwnerBox[AABB_MAX_Z + 1] = {
            ownerBox[AABB_MIN_X], ownerBox[AABB_MAX_X],
            ownerBox[AABB_MIN_Y], ownerBox[AABB_MAX_Y],
            ownerBox[AABB_MIN_Z] - ownerTravel, ownerBox[AABB_MAX_Z]
        };
        const float longCandidateBox[AABB_MAX_Z + 1] = {
            candidateMin.x, candidateMax.x,
            candidateMin.y, candidateMax.y,
            candidateMin.z - candidateTravel, candidateMax.z
        };
        return TransformedBoxesIntersect(ownerXform, longOwnerBox,
                                         candidate.Iface->GetTransform(), longCandidateBox);
    }

    // Whether the spheres meet while the ship flies to ownerEnd and the candidate flies
    // candidateTravel metres forward.
    bool SpheresWouldCollide(const Vector& ownerPos, const Vector& ownerEnd, float ownerRadius,
                             AITarget& candidate, float candidateTravel)
    {
        const Vector candidatePos = candidate.Position();
        const float candidateRadius =
            GetAITargetEffectiveRadius(&candidate) * AI_OBSTACLE_RADIUS_SCALE;

        const Transform& candidateXform = candidate.Iface->GetTransform();
        const Vector candidateForward{ -candidateXform.rotation.e[0][2],
                                       -candidateXform.rotation.e[1][2],
                                       -candidateXform.rotation.e[2][2] };
        const Vector candidateEnd = Add(candidatePos, Scale(candidateForward, candidateTravel));

        float impactTime = 0.0f;
        return SweptSphereCollisionTime(ownerRadius, ownerPos, ownerEnd,
                                        candidateRadius, candidatePos, candidateEnd,
                                        &impactTime);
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

    const SystemManager* const sys = m_Owner;
    m_Built = true;

    const ScanList* list = nullptr;

    const IObjInspect* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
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

    const IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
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
bool AITargetList::GetOwnScanList(const ScanList*& outList, unsigned filterMask) const
{
    const CWatchable* const listHandle = m_Owner->Watcher.Target();
    if (listHandle == nullptr)
        return false;
    const IObjRW* const providerBase = ObjRwFromWatchable(listHandle);
    if (providerBase == nullptr)
        return false;

    EquipStatus scratch{};
    providerBase->GetEquipmentStatus(scratch, m_ScannerEquipID);

    if ((scratch.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
        return false;

    const IObjRW* const providerBase2 = m_Owner->OwnerObject();

    const int result = providerBase2->GetScanlist(outList, filterMask, m_KeepCache);
    return result == 0;
}

// Retail: 0x062e74a0
IObjRW* AITargetList::FindVerifiedObject(unsigned id) const
{
    if (id == 0)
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
IObjRW* AITargetList::FindObjectDockingAtBase(const IObjInspect* baseIface) const
{
    if (baseIface == nullptr)
        return nullptr;

    if ((GetObjectTypeOrZero(baseIface) & (OBJ_MOON | OBJ_PLANET)) == 0)
        return nullptr;

    unsigned baseID = 0;
    baseIface->GetBase(baseID);

    ObjDBCursor iterState(OBJ_DOCKING_RING);

    IObjDB* const objDB = m_ObjectDB;

    IObjRW* candidate = objDB->GetNext(&iterState);
    while (candidate != nullptr)
    {
        unsigned dockTarget = 0;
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
    const bool ownerIsPlayer = ownerElem->Iface->IsPlayer();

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
        const unsigned ownerID = ownerElem->Iface->GetID();
        const unsigned candidateTargetID = candidateTarget->GetID();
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
        if ((ownerIsPlayer ? reverseAttitude : attitude) > HOSTILE_ATTITUDE_LOOSE)
        {
            continue;
        }

        const Vector& targetPos = target.Position();
        const Vector& ownPos = ownerElem->Position();
        const double dx = (double)targetPos.x - ownPos.x;
        const double dy = (double)targetPos.y - ownPos.y;
        const double dz = (double)targetPos.z - ownPos.z;
        const double distanceSq = (dz * dz + dy * dy) + dx * dx;
        const double distance = CmnAiSteer::InlineFastLength(distanceSq);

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

    const IObjInspect* const ownerObj = RecoverObjInspect(m_Owner->Watcher.Target());
    Vector ownerPosition;
    GetIfacePositionOrZero(&ownerPosition, ownerObj);

    std::vector<AITarget>& targets = Build();
    AITarget* const ownerElem = OwnerElementOf(m_Owner);
    const bool ownerIsPlayer = ownerElem->Iface->IsPlayer();

    for (AITarget& target : targets)
    {
        if ((target.GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        float attitude = 0.0f;
        float reverseAttitude = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        // A player is neutral to every NPC, so there the attitude of the other ship counts. The
        // original always tests the attitude of the owner, and with HOSTILE_ATTITUDE.
        if ((ownerIsPlayer ? reverseAttitude : attitude) > HOSTILE_ATTITUDE)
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

        const double distance = Distance3(&ownerPosition, &target.Position());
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
IObjInspect* AITargetList::FindClosestObstacleToAvoid(unsigned excludeID, unsigned typeMask)
{
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = &sys->SelfTarget;

    const Vector ownerVelocity = ownerElem->Iface->GetVelocity();
    const double speedExact = LengthX87(ownerVelocity);
    const float speed = (float)speedExact;
    if (speedExact < MIN_AVOID_SPEED)
        return nullptr;

    const Transform& ownerXform = ownerElem->Iface->GetTransform();
    const float ownerRadiusScaled = ownerElem->Radius() * AI_OBSTACLE_RADIUS_SCALE;

    Vector heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&heading, sys->OwnerObject());

    const double readiness =
        (double)(Behavior_GetSpeed(sys->OwnerObject(), 1.0f,
                                   THRUST_EQUIP_TRADELANE)) * TRADELANE_READINESS_SCALE;
    if (readiness <= MIN_TRADELANE_READINESS)
        return nullptr;

    // In seconds. reach is the distance that the ship flies in this time.
    const double lookAheadTimeExact =
        (double)(Behavior_GetAccelerationDistance(sys->OwnerObject(), 0.0f,
                                                              THRUST_EQUIP_TRADELANE)) / speed
        + LOOK_AHEAD_EXTRA_TIME;
    const float lookAheadTime = (float)lookAheadTimeExact;
    const double reach = lookAheadTimeExact * speed;
    const float reachSq = (float)(reach * reach);

    float ownerBox[AABB_MAX_Z + 1];
    GetInflatedOwnerBox(sys->OwnerObject(), ownerBox);

    IObjRW* ownerFormationLeader = nullptr;
    sys->OwnerObject()->GetFormationLeader(ownerFormationLeader);

    const IObjRW* const scanner = sys->OwnerObject();
    if (scanner == nullptr)
        return nullptr;

    EquipStatus status = {};

    const ScanList* list = nullptr;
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
        const IObjRW* const candidateObj =
            WatchedObject(list->GetEntries()[index]);
        if (candidateObj == nullptr)
            continue;

        candidate.Init(sys->OwnerObject(), candidateObj);

        if ((candidate.GetFlags() & typeMask) == 0)
            continue;

        // Behind the ship.
        const Vector toCandidate = Sub(candidate.Position(), ownerXform.translation);
        const double aheadDot =
            ((double)heading.x * toCandidate.x + (double)heading.z * toCandidate.z) +
            (double)heading.y * toCandidate.y;
        if (aheadDot < 0.0)
            continue;

        // Too far away.
        const double toCandidateLenSq =
            ((double)toCandidate.x * toCandidate.x + (double)toCandidate.z * toCandidate.z) +
            (double)toCandidate.y * toCandidate.y;
        if (toCandidateLenSq > reachSq)
            continue;

        if (candidate.Iface->GetID() == excludeID)
            continue;

        {
            const unsigned ownerID = ownerElem->Iface->GetID();
            const unsigned candidateID = candidate.Iface->GetID();
            if (candidateID == ownerID)
                continue;
        }

        if ((candidate.GetFlags() & AVOID_SCAN_TYPE_MASK) == 0)
            continue;

        if (candidate.Radius() > MAX_DODGED_RADIUS)
            continue;

        float effectiveTime = lookAheadTime;
        bool useBoxTest = (candidate.GetFlags() & OBJ_ASTEROID) != 0;

        IObjRW* candidateLeader = nullptr;
        candidate.Iface->GetFormationLeader(candidateLeader);
        if (candidateLeader != nullptr && ownerFormationLeader != nullptr)
        {
            const unsigned candidateLeaderID = candidateLeader->GetID();
            const unsigned ownerLeaderID = ownerFormationLeader->GetID();
            if (candidateLeaderID == ownerLeaderID)
            {
                // Ships of one formation have to fly close to each other.
                useBoxTest = true;
                effectiveTime = FORMATION_MATE_LOOK_AHEAD_TIME;
            }
        }

        const Vector candidatePos = candidate.Position();
        const Vector candidateVelocity = candidate.Iface->GetVelocity();
        const float ownerTravel = effectiveTime * speed;
        const float candidateTravel =
            (float)(LengthX87(candidateVelocity) * effectiveTime);

        bool wouldCollide;
        if (useBoxTest)
        {
            wouldCollide = BoxesWouldCollide(ownerXform, ownerBox, ownerTravel,
                                             candidate, candidateTravel);
        }
        else
        {
            const Vector ownerEnd{
                (float)((double)heading.x * ownerTravel + ownerXform.translation.x),
                (float)((double)heading.y * ownerTravel + ownerXform.translation.y),
                (float)((double)heading.z * ownerTravel + ownerXform.translation.z) };
            wouldCollide = SpheresWouldCollide(ownerXform.translation, ownerEnd, ownerRadiusScaled,
                                               candidate, candidateTravel);
        }
        if (!wouldCollide)
            continue;

        const double dx = (double)candidatePos.x - ownerXform.translation.x;
        const double dy = (double)candidatePos.y - ownerXform.translation.y;
        const double dz = (double)candidatePos.z - ownerXform.translation.z;
        const double separationSq = (dz * dz + dy * dy) + dx * dx;
        const double distance = InlineFastLength(separationSq);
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

        const Matrix& ownRotA = own->Iface->GetTransform().rotation;
        const Vector ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        const double dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        const float dotF = (float)dot;
        if (dot <= 0.0)
            continue;

        const double distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (distSq >= (double)maxRange * maxRange)
            continue;

        const Vector velocity = target.Iface->GetVelocity();
        const double speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (speedSq <= MINE_TARGET_MIN_SPEED_SQUARED)
            continue;

        const Matrix& ownRotB = own->Iface->GetTransform().rotation;
        const Vector ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        const Matrix& tgtRot = target.Iface->GetTransform().rotation;
        const Vector tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        const double heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (heading <= (double)MINE_TARGET_PARALLEL_COSINE)
            continue;

        float attitude;
        float reverseAttitude;
        target.GetCachedAttitudes(&attitude, &reverseAttitude);
        if (attitude > HOSTILE_ATTITUDE)
            continue;

        const double ratio = (double)dotF / std::sqrt(distSq);
        const float cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (X87Acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}

// Retail: 0x062e8720
void AITargetList::OnMissileLaunched(const BehaviorMissileLaunchedEvent& launch)
{
    const IObjRW* const candidate = m_ObjectDB->FindByID(&launch.MissileID);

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

    m_LaunchedMissiles.remove_if([](const BaseWatcher& missile) { return !IsLiveWatchable(missile.Target()); });

    bool found = false;
    float bestDistance = FLT_MAX;
    Vector bestCandidateVelocity = { 0.0f, 0.0f, 0.0f };

    for (const BaseWatcher& missile : m_LaunchedMissiles)
    {
        const CWatchable* const watched = missile.Target();
        const IObjRW* const candidate =
            ObjRwFromWatchable(watched);

        SystemManager* const owner = m_Owner;

        const Vector& candidatePos = candidate->GetPosition();
        const Vector& ownPos = owner->SelfTarget.Position();
        Vector delta;
        Vec3Assign(&delta,
            ownPos.x - candidatePos.x,
            ownPos.y - candidatePos.y,
            ownPos.z - candidatePos.z);

        const Vector candidateVelocity = candidate->GetVelocity();
        const double along = ((double)delta.z * candidateVelocity.z +
                              (double)delta.y * candidateVelocity.y) +
                             (double)delta.x * candidateVelocity.x;

        if (along > 0.0)
        {
            const double distance = std::sqrt(
                ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                (double)delta.x * delta.x);

            const float maxRange = owner->PersonalityData.MissileReaction.EvadeMissileDistance;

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

    const Vector ownerVelocity = m_Owner->SelfTarget.Iface->GetVelocity();

    Vector ownerDirection;
    Vector candidateDirection;
    (void)VecNormalize3(&ownerVelocity, &ownerDirection);
    (void)VecNormalize3(&bestCandidateVelocity, &candidateDirection);
    const float dot = ClampedDot3(ownerDirection, candidateDirection);

    const double candidateSpeed = std::sqrt(
        ((double)bestCandidateVelocity.y * bestCandidateVelocity.y +
         (double)bestCandidateVelocity.z * bestCandidateVelocity.z) +
        (double)bestCandidateVelocity.x * bestCandidateVelocity.x);
    const double ownerSpeed = std::sqrt(
        ((double)ownerVelocity.z * ownerVelocity.z +
         (double)ownerVelocity.y * ownerVelocity.y) +
        (double)ownerVelocity.x * ownerVelocity.x);

    const double closingRate = candidateSpeed - ownerSpeed * dot;
    const double estimate = bestDistance / closingRate;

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
    const float best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;

    const pub::AI::Personality::MissileReactionStruct& reaction = m_Owner->PersonalityData.MissileReaction;
    return best <= reaction.EvadeBreakMissileReactionTime || best <= reaction.EvadeSlideMissileReactionTime ||
           best <= reaction.EvadeAfterburnMissileReactionTime;
}

// Retail: 0x062e8910
bool AITargetList::IsMissileWithinEvadeBreakTime() const
{
    const float best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeBreakMissileReactionTime;
}

// Retail: 0x062e8940
bool AITargetList::IsMissileWithinEvadeSlideTime() const
{
    const float best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeSlideMissileReactionTime;
}

// Retail: 0x062e8970
bool AITargetList::IsMissileWithinEvadeAfterburnTime() const
{
    const float best = m_MinMissileImpactTime;
    if (best <= 0.0f)
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeAfterburnMissileReactionTime;
}
