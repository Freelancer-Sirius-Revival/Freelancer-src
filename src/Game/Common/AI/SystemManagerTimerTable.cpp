// SystemManagerTimerTable: the AI's target list and threat timer table,
// with the sustained-threshold timers, the candidate scan, the missile-reaction tests and
// FindClosestObstacleToAvoid.
//
// The class is declared in SystemManager.h; the hostile candidate list it builds is in
// AITargetList.cpp.
//
// Retail: Common.dll.

#include "Common/SystemManager.h"
#include "Behavior.h"
#include "Common/DamageList.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/AISteer.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "DACOM/DACOM.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "Common/Equip.h"
#include "Common/PathfindManager.h"
#include "Common/Spatial.h"
#include "Math/X87Trig.h"

#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <new>

// Constants local to this file.
namespace
{
    // m_MinMissileImpactTime while no missile closes on the owner.
    constexpr float NO_MISSILE_IMPACT_TIME = FLT_MAX;
    // How long the evade-break, evade-dodge-more and brake-reverse damage timers hold; the
    // personality gives no trigger time for them.
    constexpr float FIXED_DAMAGE_TRIGGER_TIME = 1.0f;
    // FindClosestObstacleToAvoid: below this speed nothing is dodged.
    constexpr double MIN_AVOID_SPEED = 5.0;
    // Half the owner's full-throttle trade-lane speed must exceed MIN_TRADELANE_READINESS.
    constexpr double TRADELANE_READINESS_SCALE = 0.5;
    constexpr double MIN_TRADELANE_READINESS = 1.0;
    // The look-ahead time adds this many seconds to the time spent accelerating.
    constexpr double LOOK_AHEAD_EXTRA_TIME = 6.0;
    // The owner's archetype box is inflated by this factor.
    constexpr float OWNER_BOX_INFLATION = 1.5f;
    // The start of the nearest-obstacle search.
    constexpr float BEST_OBSTACLE_DISTANCE_START = 1.0e12f;
    // Objects with a larger radius (planets, stations) are not dodged.
    constexpr float MAX_DODGED_RADIUS = 1000.0f;
    // A wingman of the same formation is tested over this much shorter look-ahead time.
    constexpr float FORMATION_MATE_LOOK_AHEAD_TIME = 0.3f;
    // HasHostileInMineCone: the contact moves faster than 10 (squared below), on a heading
    // above this cosine with the owner's, with an attitude at or below HOSTILE_ATTITUDE.
    constexpr double MINE_TARGET_MIN_SPEED_SQUARED = 100.0;
    constexpr float MINE_TARGET_PARALLEL_COSINE = 0.95f;
    constexpr float HOSTILE_ATTITUDE = -0.6f;

    // The indices of a box laid out {MinX, MaxX, MinY, MaxY, MinZ, MaxZ}, the layout
    // TransformedBoxesIntersect takes.
    enum AabbIndex
    {
        AABB_MIN_X = 0,
        AABB_MAX_X = 1,
        AABB_MIN_Y = 2,
        AABB_MAX_Y = 3,
        AABB_MIN_Z = 4,
        AABB_MAX_Z = 5,
    };
} // namespace

// The Active bytes of the first six SustainedThresholdTimer slots.

// Retail: 0x062e8810
bool SystemManagerTimerTable::IsEvadeBreakDamageTimerActive() const
{
    return m_Timers[TIMER_EVADE_BREAK_DAMAGE].Active != 0;
}

// Retail: 0x062e8820
bool SystemManagerTimerTable::IsEvadeDodgeMoreDamageTimerActive() const
{
    return m_Timers[TIMER_EVADE_DODGE_MORE_DAMAGE].Active != 0;
}

// Retail: 0x062e8860
bool SystemManagerTimerTable::IsBrakeReverseDamageTimerActive() const
{
    return m_Timers[TIMER_BRAKE_REVERSE_DAMAGE].Active != 0;
}

// Retail: 0x062e8830
bool SystemManagerTimerTable::IsEngineKillFaceDamageTimerActive() const
{
    return m_Timers[TIMER_ENGINE_KILL_FACE_DAMAGE].Active != 0;
}

// Retail: 0x062e8850
bool SystemManagerTimerTable::IsAfterburnerDamageTimerActive() const
{
    return m_Timers[TIMER_AFTERBURNER_DAMAGE].Active != 0;
}

// Retail: 0x062e8840
bool SystemManagerTimerTable::IsRollDamageTimerActive() const
{
    return m_Timers[TIMER_ROLL_DAMAGE].Active != 0;
}

// Retail: 0x062e7400
IObjRW* SystemManagerTimerTable::FindObjectDockingAtBase(IObjInspect const* baseIface) const
{
    if (baseIface == nullptr)
        return nullptr;

    if ((GetObjectTypeOrZero(baseIface) & (OBJ_MOON | OBJ_PLANET)) == 0)
        return nullptr;

    unsigned baseID = 0;
    baseIface->GetBase(baseID); // the result is ignored

    ObjDBCursor iterState(OBJ_DOCKING_RING);

    IObjDB* const objDB = m_ObjectDB;

    IObjRW* candidate = objDB->GetNext(&iterState);
    while (candidate != nullptr)
    {
        unsigned dockTarget = 0; // zeroed before every call
        candidate->GetDockTarget(dockTarget);
        if (dockTarget == baseID)
            return candidate;

        candidate = objDB->GetNext(&iterState);
    }
    return nullptr;
}

// Retail: 0x062e74a0
IObjRW* SystemManagerTimerTable::FindVerifiedObject(unsigned const* id) const
{
    if (*id == 0)
        return nullptr;

    IObjDB* const db = m_ObjectDB;
    if (db == nullptr)
        return nullptr;

    IObjRW* const found = db->FindByID(id);
    if (found == nullptr)
        return nullptr;

    if (found->GetID() != *id)
        return nullptr;

    return found;
}

// Retail: 0x062e74e0
bool SystemManagerTimerTable::GetOwnScanList(ScanList const*& outList, unsigned filterMask)
{
    // The watched own ship is the only gate.
    CWatchable const* const listHandle = m_Owner->Watcher.Target();
    if (listHandle == nullptr)
        return false;
    IObjRW* const providerBase = ObjRwFromWatchable(listHandle);
    if (providerBase == nullptr)
        return false;

    EquipStatus scratch{};
    providerBase->GetEquipmentStatus(scratch, m_ScannerEquipID);

    if ((scratch.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
        return false;

    IObjRW* const providerBase2 = m_Owner->OwnerObject();

    int const result = providerBase2->GetScanlist(outList, filterMask, m_KeepCache != 0);
    return result == 0;
}

// Only a positive impact time at or below the threshold triggers a reaction.
// Retail: 0x062e8910
bool SystemManagerTimerTable::IsMissileWithinEvadeBreakTime() const
{
    float const best = m_MinMissileImpactTime;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeBreakMissileReactionTime;
}

// Retail: 0x062e8940
bool SystemManagerTimerTable::IsMissileWithinEvadeSlideTime() const
{
    float const best = m_MinMissileImpactTime;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeSlideMissileReactionTime;
}

// Retail: 0x062e8970
bool SystemManagerTimerTable::IsMissileWithinEvadeAfterburnTime() const
{
    float const best = m_MinMissileImpactTime;
    if (!(best > 0.0f))
        return false;
    return best <= m_Owner->PersonalityData.MissileReaction.EvadeAfterburnMissileReactionTime;
}

// Retail: 0x062e6af0
void SystemManagerTimerTable::Construct()
{
    // Every member starts at zero: m_BestCandidateWatcher through its constructor, the others
    // here or in the steps below.
    m_ObjectDB = nullptr;
    m_Owner = nullptr;
    m_ScannerEquipID = 0;
    m_Targets = AITargetVector{};
    m_Built = 0;
    m_KeepCache = 0;
    m_MaxCombinedHealth = 0.0f;
    m_DamageLevel = 0.0f;
    Field_0xdc = 0;
    Field_0xf0 = 0;

    SustainedThresholdTimer* const timers = this->m_Timers;
    for (int i = 0; i < TIMER_CHANNEL_COUNT; ++i)
    {
        timers[i].Active = 0;
        timers[i].TriggerThreshold = 100.0f;
        timers[i].Duration = 1.0f;
        timers[i].Accumulator = 0.0f;
    }

    m_DecayScale = 0.5f;

    // An empty, self-referential circular-list sentinel head (raw storage, no constructor runs).
    SystemManagerTimerListNode* const node =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    node->Next = node;
    node->Prev = node;
    m_ListHeadNode = node;
    m_ListCount = 0;

    m_MinMissileImpactTime = NO_MISSILE_IMPACT_TIME;
}

// Frees the timer list, a std::list whose node is {Next, Prev, BaseWatcher}.
// Retail: 0x062d4c90
void SystemManagerTimerTable::DestroyTimerList()
{
    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* node = head->Next;
    while (node != head)
    {
        SystemManagerTimerListNode* const next = node->Next;
        SystemManagerTimerListNode* const prev = node->Prev;
        prev->Next = next;
        next->Prev = prev;
        node->Watcher.~BaseWatcher();
        ::operator delete(node);
        --m_ListCount;
        node = next;
    }
    ::operator delete(head);
    m_ListHeadNode = nullptr;
    m_ListCount = 0;
}

// Retail: 0x062d2700
SystemManagerTimerTable::~SystemManagerTimerTable()
{
    DestroyTimerList();
    ::operator delete(m_Targets.Begin);
    m_Targets.Begin = nullptr;
    m_Targets.End = nullptr;
    m_Targets.Cap = nullptr;
}

// source is the {owner id, missile id} block Server's StarSystem::CreateGuided sends. The data
// is not an object: the missile is looked up by id.
// Retail: 0x062e8720
void SystemManagerTimerTable::AppendTimerListEntry(void* source)
{
    if (source == nullptr)
        return;

    // The m_ObjectDB set by SystemManager::SetObjectDB.
    BehaviorMissileLaunchedEvent const* const launch = static_cast<BehaviorMissileLaunchedEvent const*>(source);
    IObjRW* const candidate = m_ObjectDB->FindByID(&launch->MissileID);

    BaseWatcher scratch;
    if (candidate != nullptr)
        scratch.Set(candidate);

    // std::list _Buynode(Head, Head->Prev): a null Prev means the new node itself.
    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* prev = head->Prev;

    SystemManagerTimerListNode* const newNode =
        static_cast<SystemManagerTimerListNode*>(::operator new(sizeof(SystemManagerTimerListNode)));
    newNode->Next = head;
    if (prev == nullptr)
        prev = newNode;
    newNode->Prev = prev;
    head->Prev = newNode;
    newNode->Prev->Next = newNode;

    // The watcher constructor overload that takes scratch's watched pointer.
    CWatchable* scratchTarget = const_cast<CWatchable*>(scratch.Target());
    new (&newNode->Watcher) BaseWatcher(&scratchTarget);

    ++m_ListCount;

    scratch.Set(nullptr);
}

// Collisions and zone damage do not trigger damage reactions.
// Retail: 0x062e86d0
void SystemManagerTimerTable::AccumulateTimerLevel(void* eventData)
{
    if (eventData == nullptr)
        return;
    BehaviorDamageEvent const* const damage = static_cast<BehaviorDamageEvent const*>(eventData);
    int const ownerID = (int)m_Owner->SelfTarget.Iface->GetID();
    int const damagedID = (int)damage->ObjID;
    int const cause = damage->Cause;
    if (damagedID == ownerID && (int)DamageCause::GUN <= cause && cause <= (int)DamageCause::MINE)
        m_DamageLevel += damage->Damage;
}

// One best > 0 test covers the three compares. Each compare is true on less or equal.
// Retail: 0x062e8870
bool SystemManagerTimerTable::HasMissileReactionTarget() const
{
    float const best = m_MinMissileImpactTime;
    if (!(best > 0.0f))
        return false;

    pub::AI::Personality::MissileReactionStruct const& reaction = m_Owner->PersonalityData.MissileReaction;
    return best <= reaction.EvadeBreakMissileReactionTime || best <= reaction.EvadeSlideMissileReactionTime ||
           best <= reaction.EvadeAfterburnMissileReactionTime;
}

// m_MaxCombinedHealth is the maximum shield plus the maximum hit points.
// Retail: 0x062e6c60
bool SystemManagerTimerTable::Arm(SystemManager* owner)
{
    if (owner == nullptr)
        return false;

    if (!IsWatcherLive(owner->Watcher))
        return false;

    this->m_Owner = owner;

    // The watcher is re-read here.
    IObjRW* const object = owner->OwnerObject();
    // The scanner equipment id the AI target list rebuild is gated on.
    if (object->FindEquipment(&m_ScannerEquipID, 1, EQUIP_TYPE_SCANNER) != 0)
        return false;

    float hitPts = 0.0f;
    float maxHitPts = 0.0f;
    (void)object->GetStatus(hitPts, maxHitPts);

    float maxShield = 0.0f;
    bool shieldActive = false;
    (void)object->GetShieldStatus(hitPts, maxShield, shieldActive);

    m_Built = 0;
    m_KeepCache = 0;
    m_MaxCombinedHealth = maxShield + maxHitPts;

    return true;
}

// ============================================================================
// Rebuilds the timer thresholds from the personality. Each slot gets
// TriggerThreshold = <percent> * m_MaxCombinedHealth and Duration = <time>
// (FIXED_DAMAGE_TRIGGER_TIME for slots 0-2).
// ============================================================================
// Retail: 0x062e72d0
bool SystemManagerTimerTable::RefreshTimerThresholdsFromPersonality()
{
    SystemManager* const sys = m_Owner;
    if (sys == nullptr)
        return true;

    pub::AI::Personality const& p = sys->PersonalityData;
    pub::AI::Personality::DamageReactionStruct const& d = p.DamageReaction;
    pub::AI::Personality::FormationUseStruct const& f = p.FormationParams;

    float const scale = m_MaxCombinedHealth;

    SustainedThresholdTimer* const timers = this->m_Timers;

    timers[TIMER_EVADE_BREAK_DAMAGE].TriggerThreshold = d.EvadeBreakDamageTriggerPercent * scale;
    timers[TIMER_EVADE_BREAK_DAMAGE].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    timers[TIMER_EVADE_DODGE_MORE_DAMAGE].TriggerThreshold = d.EvadeDodgeMoreDamageTriggerPercent * scale;
    timers[TIMER_EVADE_DODGE_MORE_DAMAGE].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    timers[TIMER_BRAKE_REVERSE_DAMAGE].TriggerThreshold = d.BrakeReverseDamageTriggerPercent * scale;
    timers[TIMER_BRAKE_REVERSE_DAMAGE].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    timers[TIMER_ENGINE_KILL_FACE_DAMAGE].TriggerThreshold = d.EngineKillFaceDamageTriggerPercent * scale;
    timers[TIMER_ENGINE_KILL_FACE_DAMAGE].Duration = d.EngineKillFaceDamageTriggerTime;

    timers[TIMER_AFTERBURNER_DAMAGE].TriggerThreshold = d.AfterburnerDamageTriggerPercent * scale;
    timers[TIMER_AFTERBURNER_DAMAGE].Duration = d.AfterburnerDamageTriggerTime;

    timers[TIMER_ROLL_DAMAGE].TriggerThreshold = d.RollDamageTriggerPercent * scale;
    timers[TIMER_ROLL_DAMAGE].Duration = d.RollDamageTriggerTime;

    timers[TIMER_FIRE_GUNS_DAMAGE].TriggerThreshold = d.FireGunsDamageTriggerPercent * scale;
    timers[TIMER_FIRE_GUNS_DAMAGE].Duration = d.FireGunsDamageTriggerTime;

    timers[TIMER_DROP_MINES_DAMAGE].TriggerThreshold = d.DropMinesDamageTriggerPercent * scale;
    timers[TIMER_DROP_MINES_DAMAGE].Duration = d.DropMinesDamageTriggerTime;

    timers[TIMER_FIRE_MISSILES_DAMAGE].TriggerThreshold = d.FireMissilesDamageTriggerPercent * scale;
    timers[TIMER_FIRE_MISSILES_DAMAGE].Duration = d.FireMissilesDamageTriggerTime;

    timers[TIMER_BREAK_FORMATION_DAMAGE].TriggerThreshold = f.BreakFormationDamageTriggerPercent * scale;
    timers[TIMER_BREAK_FORMATION_DAMAGE].Duration = f.BreakFormationDamageTriggerTime;

    timers[TIMER_BREAK_APART_FORMATION_DAMAGE].TriggerThreshold = f.BreakApartFormationDamageTriggerPercent * scale;
    timers[TIMER_BREAK_APART_FORMATION_DAMAGE].Duration = f.BreakApartFormationDamageTriggerTime;

    return true;
}

// ============================================================================
// The missile-reaction candidate scan.
// The nearest closing candidate within EvadeMissileDistance wins; the tail then
// computes a time-to-impact estimate:
//     BestDistance / (|CandidateVel| - |OwnerVel| * dot(norm OwnerVel, norm CandidateVel))
// kept unrounded, and commits it to m_MinMissileImpactTime only when strictly less than
// the previous value and strictly greater than zero (unordered fails both).
// SystemManagerTimerTable::HasMissileReactionTarget compares that against three
// MissileReaction time thresholds. The owner's GetVelocity is called twice in the tail; the
// values are identical.
// ============================================================================
// Retail: 0x062e6d40
void SystemManagerTimerTable::UpdateCandidateScan(float /*deltaTime*/)
{
    m_BestCandidateWatcher.Set(nullptr);

    // Only m_ListCount is tested.
    if (m_ListCount == 0)
    {
        m_MinMissileImpactTime = NO_MISSILE_IMPACT_TIME;
        return;
    }

    SystemManagerTimerListNode* const head = m_ListHeadNode;
    SystemManagerTimerListNode* cur = head->Next;
    if (cur == head)
    {
        m_MinMissileImpactTime = NO_MISSILE_IMPACT_TIME;
        return;
    }

    bool found = false;
    float bestDistance = FLT_MAX;
    Vector bestCandidateVelocity = { 0.0f, 0.0f, 0.0f };

    while (true)
    {
        CWatchable const* const watched = cur->Watcher.Target();

        // A dead watcher target is gone: unlink, destroy, free and keep walking -- the list's
        // garbage collector.
        if (!IsLiveWatchable(watched))
        {
            SystemManagerTimerListNode* const next = cur->Next;
            SystemManagerTimerListNode* const prev = cur->Prev;
            prev->Next = next;
            next->Prev = prev;
            cur->Watcher.~BaseWatcher();
            ::operator delete(cur);
            --m_ListCount;
            cur = next;
        }
        else
        {
            IObjRW* const candidate =
                ObjRwFromWatchable(watched);

            SystemManager* const owner = this->m_Owner;

            // Lazily cached centre/radius.
            owner->SelfTarget.RefreshPos();

            Vector const& candidatePos = candidate->GetPosition();
            Vector delta;
            Vec3Assign(&delta,
                owner->SelfTarget.CachedPos.x - candidatePos.x,
                owner->SelfTarget.CachedPos.y - candidatePos.y,
                owner->SelfTarget.CachedPos.z - candidatePos.z);

            // Keep only candidates closing on the owner (strictly positive, unrounded dot).
            Vector const candidateVelocity = candidate->GetVelocity();
            double const along = ((double)delta.z * candidateVelocity.z +
                                  (double)delta.y * candidateVelocity.y) +
                                 (double)delta.x * candidateVelocity.x;

            if (along > 0.0)
            {
                // Unrounded for both strict compares.
                double const distance = std::sqrt(
                    ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                    (double)delta.x * delta.x);

                float const maxRange = owner->PersonalityData.MissileReaction.EvadeMissileDistance;

                if (distance < maxRange && distance < bestDistance)
                {
                    bestDistance = (float)distance;
                    bestCandidateVelocity = candidate->GetVelocity();
                    m_BestCandidateWatcher.Set(watched);
                    found = true;
                }
            }

            cur = cur->Next;
        }

        if (m_ListCount == 0 || cur == head)
            break;
    }

    if (!found)
    {
        m_MinMissileImpactTime = NO_MISSILE_IMPACT_TIME;
        return;
    }

    // ---- the x87 tail (see the header comment) ----
    Vector ownerVelocity = this->m_Owner->SelfTarget.Iface->GetVelocity();

    Vector ownerDirection;
    Vector candidateDirection;
    (void)VecNormalize3(&ownerVelocity, &ownerDirection);
    (void)VecNormalize3(&bestCandidateVelocity, &candidateDirection);
    float const dot = ClampedDot3(ownerDirection, candidateDirection);

    // GetVelocity() is called a second time.
    ownerVelocity = this->m_Owner->SelfTarget.Iface->GetVelocity();

    // Everything below stays on the x87 stack until the final store.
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

// ============================================================================
// All reactions test the same damage level before it decays.
// ============================================================================
// Retail: 0x062e7010
void SystemManagerTimerTable::Update(float deltaTime)
{
    UpdateCandidateScan(deltaTime);

    // Every timer slot steps against the current level.
    for (int slot = 0; slot < TIMER_CHANNEL_COUNT; ++slot)
        (void)m_Timers[slot].Update(deltaTime, m_DamageLevel);

    // Decay only while the old m_DamageLevel is positive. The unrounded difference is tested, so
    // only a strictly negative result clamps to 0.
    if (!(m_DamageLevel > 0.0f))
        return;

    double const newLevel = m_DamageLevel -
        (double)m_DecayScale * m_MaxCombinedHealth * deltaTime;
    m_DamageLevel = (float)newLevel;
    if (newLevel < 0.0)
        m_DamageLevel = 0.0f;
}

using namespace CmnAiSteer;

// ============================================================================
// FindClosestObstacleToAvoid, the "pick the obstacle worth dodging" scan, and
// HasHostileInMineCone.
// ============================================================================


// Helpers local to this file.
namespace
{
    // Scales a radius before a collision test.
    float const AI_OBSTACLE_RADIUS_SCALE = 1.0f;

    // GetScanlist's type mask and the per-candidate type re-test.
    unsigned const AVOID_SCAN_TYPE_MASK =
        OBJ_SATELLITE | OBJ_MISSION_SATELLITE | OBJ_SHIP_MASK | OBJ_ASTEROID;

    // The owner's own AITarget. Duplicates AITargetList.cpp's
    // OwnerElementOf(), which has internal linkage there.
    AITarget* AITargetOwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }
} // namespace

// Sweep boxes for asteroids and formation mates, spheres for other contacts. Return the
// nearest predicted collision by current distance, regardless of impact time.
// Retail: 0x062e7a30
IObjInspect* SystemManagerTimerTable::FindClosestObstacleToAvoid(unsigned excludeID,
                                                                 unsigned typeMask)
{
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = AITargetOwnerElementOf(sys);

    // ---- too slow to need to dodge anything ----
    Vector const ownerVelocity = ownerElem->Iface->GetVelocity();
    // The rounded Speed is used later, but the test compares the unrounded length
    // (unordered continues).
    double const speedExact = LengthX87(ownerVelocity);
    float const speed = (float)speedExact;
    if (speedExact < MIN_AVOID_SPEED)
        return nullptr;

    // ---- the owner's frame and swept radius ----
    Transform const& ownerXform = ownerElem->Iface->GetTransform();
    ownerElem->RefreshPos();
    float const ownerRadiusScaled = ownerElem->CachedRadius * AI_OBSTACLE_RADIUS_SCALE;

    // GetNegatedIfaceDirection returns the negated column 2 of the rotation -- this module's "forward",
    // so the dot test below reads as "is the candidate ahead".
    Vector heading{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&heading, sys->OwnerObject());

    // ---- engine-readiness gate ----
    // The scale is a double, so the product is evaluated in double; a NaN readiness goes on.
    double const readiness =
        (double)(Behavior_GetSpeed(sys->OwnerObject(), 1.0f,
                                   THRUST_EQUIP_TRADELANE)) * TRADELANE_READINESS_SCALE;
    if (readiness <= MIN_TRADELANE_READINESS)
        return nullptr;

    // ---- the look-ahead horizon ----
    // `acceleration distance / speed + LOOK_AHEAD_EXTRA_TIME` is a time; reach is how far the
    // ship travels in it. lookAheadTime is the rounded value, but reachSq is built from the unrounded time and
    // rounded once.
    double const lookAheadTimeExact =
        (double)(Behavior_GetAccelerationDistance(sys->OwnerObject(), 0.0f,
                                                              THRUST_EQUIP_TRADELANE)) / speed
        + LOOK_AHEAD_EXTRA_TIME;
    float const lookAheadTime = (float)lookAheadTimeExact;
    double const reach = lookAheadTimeExact * speed;
    float const reachSq = (float)(reach * reach);

    // ---- the owner's own archetype box, inflated ----
    // Interleaved {MinX, MaxX, MinY, MaxY, MinZ, MaxZ}, the Aabb layout
    // TransformedBoxesIntersect takes. When GetArchetypeExtents fails, the six values stay zero
    // and are still used.
    float ownerBox[AABB_MAX_Z + 1] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    {
        Vector ownerMin{ 0.0f, 0.0f, 0.0f };
        Vector ownerMax{ 0.0f, 0.0f, 0.0f };
        if (sys->OwnerObject()->GetArchetypeExtents(ownerMin, ownerMax) == 0)
        {
            ownerBox[AABB_MIN_X] = ownerMin.x * OWNER_BOX_INFLATION;
            ownerBox[AABB_MAX_X] = ownerMax.x * OWNER_BOX_INFLATION;
            ownerBox[AABB_MIN_Y] = ownerMin.y * OWNER_BOX_INFLATION;
            ownerBox[AABB_MAX_Y] = ownerMax.y * OWNER_BOX_INFLATION;
            ownerBox[AABB_MIN_Z] = ownerMin.z * OWNER_BOX_INFLATION;
            ownerBox[AABB_MAX_Z] = ownerMax.z * OWNER_BOX_INFLATION;
        }
    }

    // ---- who the owner is flying formation with ----
    IObjRW* ownerFormationLeader = nullptr;
    sys->OwnerObject()->GetFormationLeader(ownerFormationLeader);

    // ---- the scanner, and its scan list ----
    IObjRW* const scanner = sys->OwnerObject();
    if (scanner == nullptr)
        return nullptr;

    EquipStatus status = {};

    ScanList const* list = nullptr;
    scanner->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) == 0)
    {
        // A destroyed scanner leaves List null: "no obstacle".
        sys->OwnerObject()->GetScanlist(list, AVOID_SCAN_TYPE_MASK, m_KeepCache != 0);
    }
    if (list == nullptr)
        return nullptr;

    // ---- one pass over the scanner's contacts ----
    // Count is compared unsigned and re-read every iteration.
    IObjInspect* result = nullptr;
    float bestDistance = BEST_OBSTACLE_DISTANCE_START;

    // One scratch record, re-Init()ed per candidate and zeroed once, as
    // SystemManagerTimerTable::BuildAITargetList does.
    AITarget candidate{};

    for (unsigned index = 0; index < (unsigned)list->GetCount(); ++index)
    {
        IObjRW* const candidateObj =
            WatchedObject(list->GetEntries()[index]);
        if (candidateObj == nullptr)
            continue;

        // The owner is the attitude reference, the contact becomes candidate.Iface.
        candidate.Init(sys->OwnerObject(), candidateObj);

        // The caller's own type filter.
        if ((candidate.GetFlags() & typeMask) == 0)
            continue;

        candidate.RefreshPos();

        // Is it ahead? Kept when in the forward half-space (reject on a strict dot < 0). The
        // sum stays unrounded, in this operand order.
        Vector const toCandidate = Sub(candidate.CachedPos, ownerXform.translation);
        double const aheadDot =
            ((double)heading.x * toCandidate.x + (double)heading.z * toCandidate.z) +
            (double)heading.y * toCandidate.y;
        if (aheadDot < 0.0)
            continue;

        // Inside the look-ahead? Reject on a strict toCandidateLenSq > reachSq (unrounded vs
        // float).
        double const toCandidateLenSq =
            ((double)toCandidate.x * toCandidate.x + (double)toCandidate.z * toCandidate.z) +
            (double)toCandidate.y * toCandidate.y;
        if (toCandidateLenSq > reachSq)
            continue;

        if (candidate.Iface->GetID() == excludeID)
            continue;

        // Never dodge yourself. The owner is asked first, then the candidate.
        {
            unsigned const ownerID = ownerElem->Iface->GetID();
            unsigned const candidateID = candidate.Iface->GetID();
            if (candidateID == ownerID)
                continue;
        }

        // The scan-list mask re-applied; the scanner can return contacts outside it.
        if ((candidate.GetFlags() & AVOID_SCAN_TYPE_MASK) == 0)
            continue;

        // Too big to dodge (planets, stations): reject on a strict radius > MAX_DODGED_RADIUS.
        candidate.RefreshPos();
        if (candidate.CachedRadius > MAX_DODGED_RADIUS)
            continue;

        // ---- pick the geometry arm and the horizon ----
        float effectiveTime = lookAheadTime;
        // Asteroids take the box test.
        bool useBoxTest = (candidate.GetFlags() & OBJ_ASTEROID) != 0;

        IObjRW* candidateLeader = nullptr;
        candidate.Iface->GetFormationLeader(candidateLeader);
        if (candidateLeader != nullptr && ownerFormationLeader != nullptr)
        {
            // The candidate's leader is asked first.
            unsigned const candidateLeaderID = candidateLeader->GetID();
            unsigned const ownerLeaderID = ownerFormationLeader->GetID();
            if (candidateLeaderID == ownerLeaderID)
            {
                // A wingman in the same formation gets the tight box test over
                // a much shorter horizon -- you are supposed to fly close to it.
                useBoxTest = true;
                effectiveTime = FORMATION_MATE_LOOK_AHEAD_TIME;
            }
        }

        // ---- both bodies' travel over the horizon ----
        candidate.RefreshPos();
        Vector const candidatePos = candidate.CachedPos;
        Vector const candidateVelocity = candidate.Iface->GetVelocity();
        float const ownerTravel = effectiveTime * speed;
        // The unrounded length times effectiveTime, rounded once.
        float const candidateTravel =
            (float)(LengthX87(candidateVelocity) * effectiveTime);

        bool wouldCollide = false;
        if (useBoxTest)
        {
            // ---- oriented-box sweep ----
            Vector candidateMin{ 0.0f, 0.0f, 0.0f };
            Vector candidateMax{ 0.0f, 0.0f, 0.0f };
            // Unlike the owner's extents, a failing query here rejects the candidate.
            if (candidate.Iface->GetArchetypeExtents(candidateMin, candidateMax) != 0)
                continue;

            // The box swept along its own local -Z. OWNER_BOX_INFLATION applies only to the
            // owner, not to the candidate.
            float const candidateBox[AABB_MAX_Z + 1] = {
                candidateMin.x, candidateMax.x,
                candidateMin.y, candidateMax.y,
                candidateMin.z - candidateTravel, candidateMax.z
            };

            // The owner's swept Z minimum changes per candidate; it is saved and restored.
            float const savedOwnerMinZ = ownerBox[AABB_MIN_Z];
            ownerBox[AABB_MIN_Z] = savedOwnerMinZ - ownerTravel;

            Transform const& candidateXform = candidate.Iface->GetTransform();
            wouldCollide = TransformedBoxesIntersect(ownerXform, ownerBox,
                                                      candidateXform, candidateBox);

            ownerBox[AABB_MIN_Z] = savedOwnerMinZ;
        }
        else
        {
            // ---- swept-sphere time of impact ----
            float const candidateRadiusScaled =
                GetAITargetEffectiveRadius(&candidate) * AI_OBSTACLE_RADIUS_SCALE;

            // The candidate's forward (negated column 2), as for the owner.
            Transform const& candidateXform = candidate.Iface->GetTransform();
            Vector const candidateForward{ -candidateXform.rotation.e[0][2],
                                           -candidateXform.rotation.e[1][2],
                                           -candidateXform.rotation.e[2][2] };

            // Where each body ends up after effectiveTime on its current heading. candidateEnd
            // rounds twice (the scaled forward is built first); ownerEnd keeps each product
            // unrounded and rounds the sum once.
            Vector const candidateEnd = Add(candidatePos, Scale(candidateForward, candidateTravel));
            Vector const ownerEnd{
                (float)((double)heading.x * ownerTravel + ownerXform.translation.x),
                (float)((double)heading.y * ownerTravel + ownerXform.translation.y),
                (float)((double)heading.z * ownerTravel + ownerXform.translation.z) };

            // impactTime is never read; only the boolean is used.
            float impactTime = 0.0f;
            wouldCollide = SweptSphereCollisionTime(ownerRadiusScaled,
                                                     ownerXform.translation, ownerEnd,
                                                     candidateRadiusScaled,
                                                     candidatePos, candidateEnd,
                                                     &impactTime);
        }

        if (!wouldCollide)
            continue;

        // ---- nearest wins ----
        // The fast length CmnAiSteer::InlineFastLength. The new best must be
        // strictly nearer; ties and NaN keep the earlier candidate.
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

// Look behind the ship for a hostile on a nearly parallel course within mine range.
// Retail: 0x062e8400
bool SystemManagerTimerTable::HasHostileInMineCone(float maxAngle, float maxRange)
{
    // The loop re-reads End on every pass.
    AITargetVector* const list = BuildAITargetList();
    for (AITarget* elem = list->Begin; elem != list->End; ++elem)
    {
        if ((elem->GetFlags() & OBJ_SHIP_MASK) == 0)
            continue;

        elem->RefreshPos();
        AITarget* const own = &m_Owner->SelfTarget;
        own->RefreshPos();

        // The vector points from the contact to us. A positive dot puts it behind us.
        Vector d;
        d.x = own->CachedPos.x - elem->CachedPos.x;
        d.y = own->CachedPos.y - elem->CachedPos.y;
        d.z = own->CachedPos.z - elem->CachedPos.z;

        // The rounded dot is kept for the cosine below; the unrounded one must be
        // strictly positive.
        Matrix const& ownRotA = own->Iface->GetTransform().rotation;
        Vector const ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        double const dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        float const dotF = (float)dot;
        if (!(dot > 0.0))
            continue;

        double const distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (!((double)maxRange * maxRange > distSq))
            continue;

        Vector const velocity = elem->Iface->GetVelocity();
        double const speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (!(speedSq > MINE_TARGET_MIN_SPEED_SQUARED))
            continue;

        // Headings nearly parallel: dot strictly above MINE_TARGET_PARALLEL_COSINE.
        Matrix const& ownRotB = own->Iface->GetTransform().rotation;
        Vector const ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        Matrix const& tgtRot = elem->Iface->GetTransform().rotation;
        Vector const tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        double const heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (!(heading > (double)MINE_TARGET_PARALLEL_COSINE))
            continue;

        // Only a hostile attitude (<= HOSTILE_ATTITUDE) goes on.
        float attitude;
        float reverseAttitude;
        elem->GetCachedAttitudes(&attitude, &reverseAttitude);
        if (!(attitude <= HOSTILE_ATTITUDE))
            continue;

        // cos = dotF / |d| capped at 1.0f and rounded; inside maxAngle returns true.
        double const ratio = (double)dotF / std::sqrt(distSq);
        float const cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (std::acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}
