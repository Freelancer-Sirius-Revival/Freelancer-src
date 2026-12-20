// SystemManagerGunGroupManager: the AI's gun groups on a ship, covering
// construction, slot timing, hardpoint resolution, the auto-turret target scan and the
// per-tick timers.
//
// The fire passes are in AIFireControl.cpp; the class is declared in
// SystemManager.h.
//
// Retail: Common.dll.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Common/CmnMisc.h"
#include "Common/IObjInspectImpl.h"
#include "AITargetList.h"
#include "Common/Object.h"
#include "Common/ELauncher.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>

// Constants local to this file.
namespace
{
    // rand() times this is a fraction in [0, 1) (1/32768).
    constexpr float RAND_UNIT_SCALE = 3.0517578125e-05f;
    // The period of the auto-turret target scan.
    constexpr float AUTO_TURRET_SCAN_PERIOD = 1.0f;
    // An auto turret's fire interval is AutoTurretIntervalTime scaled by a random factor in
    // [0.75, 1.25).
    constexpr double AUTO_TURRET_INTERVAL_MIN_SCALE = 0.75;
    constexpr double AUTO_TURRET_INTERVAL_SCALE_SPREAD = 0.5;
    // A torpedo's or mine dropper's fire interval is MissileLaunchIntervalTime scaled by a
    // random factor in [0.8, 1.2).
    constexpr float LAUNCH_INTERVAL_MIN_SCALE = 0.8f;
    constexpr float LAUNCH_INTERVAL_SCALE_SPREAD = 1.2f - 0.8f;
    // PopulateSlots: a munition kind that maps to no slot kind.
    constexpr int NO_SLOT_KIND = -1;
    // Auto turrets look for targets within this multiple of the gun range.
    constexpr double AUTO_TURRET_RANGE_SCALE = 1.2;
    // An attitude at or below this is hostile.
    constexpr float HOSTILE_ATTITUDE = -0.6f;
    // The angle (radians) a target may lie beyond an auto turret's joint limits.
    constexpr float AUTO_TURRET_JOINT_MARGIN = 0.3f;
    // A line-of-fire record is refreshed after this many seconds and dropped after
    // LINE_OF_FIRE_MAX_AGE.
    constexpr double LINE_OF_FIRE_REFRESH_AGE = 1.0;
    constexpr float LINE_OF_FIRE_MAX_AGE = 10.0f;
} // namespace

// Helpers local to this file.
namespace
{
    // The constructor's per-slot loop.
    void InitGunGroupArray(GunGroupSlot* slots)
    {
        for (int i = 0; i < GUN_GROUP_CAPACITY; ++i)
        {
            GunGroupSlot& slot = slots[i];
            slot.AutoTurret = 0;
            slot.SeekerMunition = 0;
            slot.FireTick = 0;
            slot.BurstTime = 3.0f;
            slot.NoBurstTime = 1.5f;
            slot.FireInterval = 0.5f;
            slot.Phase = 0.0f;
        }
    }
} // namespace

// Retail: 0x062e9330
void SystemManagerGunGroupManager::Construct()
{
    // Every member starts at zero: m_TargetWatcher through its constructor, the members the
    // steps below do not write here.
    m_LastGunFireResult = 0;
    m_AimOffset = {0.0f, 0.0f, 0.0f};
    m_ScanTimer = 0.0f;
    for (int i = 0; i < GUN_GROUP_CAPACITY; ++i)
    {
        m_Guns[i].HardpointID = SUBOBJ_ID_NONE;
        m_Guns[i].MunitionKind = GunGroupSlot::KIND_PLAIN;
        m_MineDroppers[i].HardpointID = SUBOBJ_ID_NONE;
        m_MineDroppers[i].MunitionKind = GunGroupSlot::KIND_PLAIN;
    }
    m_MineDropperCount = 0;
    m_CmDroppers = CmDropperWatcher();

    m_ScanPeriod = AUTO_TURRET_SCAN_PERIOD;

    InitGunGroupArray(m_Guns);
    InitGunGroupArray(m_MineDroppers);

    // Every m_LineOfFireCache record starts unused and due for a refresh.
    for (int i = 0; i < LINE_OF_FIRE_CACHE_CAPACITY; ++i)
    {
        LauncherFireCacheSlot& slot = m_LineOfFireCache[i];
        slot.InUse = 0;
        slot.TargetID = 0;
        slot.HardpointID = SUBOBJ_ID_NONE;
        slot.NeedsRefresh = 1;
        slot.Age = 0.0f;
        slot.RefreshTimer = 0.0f;
        slot.Blocked = 0;
    }

    m_Owner = nullptr;
    m_Enabled = 1;

    m_GunFireIntervalTime = 0.5f;
    m_AutoTurretIntervalTime = 0.5f;
    m_MissileLaunchIntervalVariance = 0.5f;
    m_GunFireNoBurstIntervalTime = 2.0f;
    m_AutoTurretNoBurstIntervalTime = 2.0f;

    m_TargetType = 0;
    m_CruiseHeldTime = 0.0f;
    m_GunCount = 0;
    m_FireAllGuns = 0;

    m_GunFireBurstIntervalVariance = 0.3f;
    m_AutoTurretBurstIntervalVariance = 0.3f;
    m_MissileLaunchAllowOutOfRange = 0.0f;
    m_WideConeAngle = PI_FLOAT / 32.0f;

    m_AimRefreshTimer = 0.0f;

    m_GunFireIntervalVariance = 0.2f;
    m_GunFireBurstIntervalTime = 4.0f;
    m_AutoTurretBurstIntervalTime = 4.0f;
    m_MissileLaunchIntervalTime = 3.0f;
    m_MissileLaunchConeAngle = PI_FLOAT;
    m_MineLaunchInterval = 5.0f;
    m_MineLaunchConeAngle = PI_FLOAT / 8.0f;
    m_GunFireAccuracyConeAngle = 0.05f;
    m_GunRange = 1100.0f;
    m_MissileLaunchRange = 800.0f;
}

// Helpers local to this file.
namespace
{
    // rand() * 2^-15 (a float constant), kept unrounded by every user below.
    double RandUnit()
    {
        return (double)rand() * (double)RAND_UNIT_SCALE;
    }

    // The jitter term RandomizeSlotTiming repeats five times: neg = -half is stored as a
    // float, the rest stays unrounded until the final store.
    float JitterAround(float half, float scale)
    {
        float const neg = -half;
        double const unit = RandUnit();
        return (float)((((double)half - neg) * unit + neg) * scale + scale);
    }
} // namespace

// Stagger the first shot over one firing interval, including slots with fixed timing.
// Retail: 0x062e9500
void SystemManagerGunGroupManager::RandomizeSlotTiming(GunGroupSlot* slot)
{
    int const munitionKind = slot->MunitionKind;

    bool applyJitter = true;
    float fireInterval = 0.0f;
    switch (munitionKind)
    {
    case GunGroupSlot::KIND_PLAIN:
        if (slot->AutoTurret == 0)
        {
            slot->BurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireNoBurstIntervalTime);
            fireInterval = JitterAround(m_GunFireIntervalVariance, m_GunFireIntervalTime);
        }
        else
        {
            slot->BurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretNoBurstIntervalTime);
            fireInterval = (float)((RandUnit() * AUTO_TURRET_INTERVAL_SCALE_SPREAD + AUTO_TURRET_INTERVAL_MIN_SCALE) *
                                   m_AutoTurretIntervalTime);
        }
        break;
    case GunGroupSlot::KIND_SEEKER:
        fireInterval = JitterAround(m_MissileLaunchIntervalVariance, m_MissileLaunchIntervalTime);
        break;
    case GunGroupSlot::KIND_TORPEDO:
    case GunGroupSlot::KIND_MINE_DROPPER:
        slot->BurstTime = 0.0f;
        slot->NoBurstTime = 0.0f;
        fireInterval = (float)((RandUnit() * (double)LAUNCH_INTERVAL_SCALE_SPREAD + (double)LAUNCH_INTERVAL_MIN_SCALE) *
                               m_MissileLaunchIntervalTime);
        break;
    case GunGroupSlot::KIND_CRUISE_DISRUPTOR:
        slot->FireInterval = m_Owner->PersonalityData.MissileParams.AntiCruiseMissileIntervalTime;
        applyJitter = false;
        break;
    default:
        applyJitter = false;
        break;
    }

    if (applyJitter)
        slot->FireInterval = fireInterval;

    // Phase = S * Unit - S, in [-S, 0).
    float const neg = -slot->FireInterval;
    double const unit = RandUnit();
    slot->Phase = (float)(-(double)neg * unit + neg);
}

// Classify the hardpoints and activate inactive equipment on NPCs.
// Retail: 0x062e9770
int SystemManagerGunGroupManager::PopulateSlots(unsigned short const* sourceIDs, int maxCount,
                                                GunGroupSlot* slots, bool mineDroppers)
{
    if (sourceIDs == nullptr || slots == nullptr)
        return 0;

    int count = 0;
    if (maxCount > 0)
    {
        GunGroupSlot* slot = slots;
        do
        {
            unsigned short const id = sourceIDs[count];
            if (id == SUBOBJ_ID_NONE)
                break;
            slot->HardpointID = id;
            slot->AutoTurret = 0;
            slot->MunitionKind = GunGroupSlot::KIND_UNCLASSIFIED;
            ++count;
            ++slot;
        } while (count < maxCount);
    }

    if (count == 0)
        return 0;

    // One EquipStatus built once and reused by every GetEquipmentStatus call below; the
    // callee only rewrites its flag bits.
    EquipStatus status{};

    unsigned short const* sourceCursor = sourceIDs;
    GunGroupSlot* slot = slots;
    for (int remaining = count; remaining != 0; --remaining)
    {
        if (mineDroppers)
        {
            slot->MunitionKind = GunGroupSlot::KIND_MINE_DROPPER;
        }
        else
        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_MUNITION_KIND, 0.0f);
            if (result == 0)
            {
                int newKind = NO_SLOT_KIND;
                switch (val.IntValue)
                {
                case MUNITION_KIND_PLAIN: newKind = GunGroupSlot::KIND_PLAIN; break;
                case MUNITION_KIND_SEEKER: newKind = GunGroupSlot::KIND_SEEKER; break;
                case MUNITION_KIND_TORPEDO: newKind = GunGroupSlot::KIND_TORPEDO; break;
                case MUNITION_KIND_CRUISE_DISRUPTOR: newKind = GunGroupSlot::KIND_CRUISE_DISRUPTOR; break;
                default: break; // any other kind leaves the field untouched
                }
                if (newKind != NO_SLOT_KIND)
                    slot->MunitionKind = newKind;
            }
        }

        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_AUTO_TURRET, 0.0f);
            if (result == 0 && val.Flag != 0)
                slot->AutoTurret = 1;
        }

        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_SEEKER, 0.0f);
            if (result == 0)
                slot->SeekerMunition = val.Flag;
        }

        // A non-player ship whose Status bit 0 is clear toggles the item on.
        if (m_Owner->OwnerObject()->GetEquipmentStatus(status, slot->HardpointID) == 0 &&
            !m_Owner->OwnerObject()->IsPlayer() &&
            (status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == 0)
        {
            m_Owner->OwnerObject()->ToggleItem(sourceCursor, true, -1);
        }

        ++sourceCursor;
        ++slot;
    }

    return count;
}

// A failed FindEquipment leaves that count at 0. False only without an own
// ship.
// Retail: 0x062e9990
bool SystemManagerGunGroupManager::ResolveHardpoints()
{
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    m_GunCount = 0;
    {
        unsigned short gunIDs[GUN_GROUP_CAPACITY];
        int const result = m_Owner->OwnerObject()->FindEquipment(gunIDs, GUN_GROUP_CAPACITY, EQUIP_TYPE_GUN);
        if (result == 0)
            m_GunCount = PopulateSlots(gunIDs, GUN_GROUP_CAPACITY, m_Guns, false);
    }

    m_MineDropperCount = 0;
    {
        unsigned short mineDropperIDs[GUN_GROUP_CAPACITY];
        int const result = m_Owner->OwnerObject()->FindEquipment(mineDropperIDs, GUN_GROUP_CAPACITY, EQUIP_TYPE_MINE_DROPPER);
        if (result == 0)
            m_MineDropperCount = PopulateSlots(mineDropperIDs, GUN_GROUP_CAPACITY, m_MineDroppers, true);
    }

    return true;
}

// True even when FindEquipment fails.
// Retail: 0x062e9a60
bool SystemManagerGunGroupManager::SetShieldActive(int mode)
{
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    unsigned short hardpointID = SUBOBJ_ID_NONE;
    int const result = m_Owner->OwnerObject()->FindEquipment(&hardpointID, 1, EQUIP_TYPE_SHIELD);
    if (result == 0)
    {
        m_Owner->OwnerObject()->ToggleItem(&hardpointID, mode != 0, -1);
    }

    return true;
}

// m_GunCount is compared unsigned and re-read after every call.
// Retail: 0x062e9ae0
bool SystemManagerGunGroupManager::Retarget(IObjRW* newTarget)
{
    if (newTarget == nullptr)
        return false;

    if (newTarget == CurrentTarget())
        return true;

    m_TargetWatcher.Set(newTarget);

    // GetType is asked on a live watch and the result discarded.
    if (IsWatcherLive(m_TargetWatcher))
    {
        unsigned scratch = 0;
        (void)CurrentTarget()->GetType(scratch);
    }

    m_Owner->OwnerObject()->SetTarget(CurrentTarget(), SUBOBJ_ID_NONE, -1);

    // A player ship stops here.
    if (m_Owner->OwnerObject()->IsPlayer())
        return true;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, newTarget, SUBOBJ_ID_NONE, -1);
    return true;
}

// m_GunCount is compared unsigned and re-read after every call.
// Retail: 0x062e9c00
void SystemManagerGunGroupManager::ClearGunTargets()
{
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, nullptr, SUBOBJ_ID_NONE, -1);
}

// Each turret selects the closest hostile it can point at. For non-ship owners, even
// hostiles outside firing range count towards the combat state.
// Retail: 0x062e9c50
void SystemManagerGunGroupManager::ScanAutoTurretTargets(float dt)
{
    // The stored timer is rounded, but the compare uses the unrounded sum; the scan runs only
    // when it strictly exceeds the period.
    double const sumD = (double)dt + (double)m_ScanTimer;
    float const newTimer = (float)sumD;
    m_ScanTimer = newTimer;
    if (!(sumD > (double)m_ScanPeriod))
        return;

    // fmod of the stored (rounded) sum.
    m_ScanTimer = (float)std::fmod((double)newTimer, (double)m_ScanPeriod);

    // Rounded to float once.
    double const range = (double)m_GunRange * AUTO_TURRET_RANGE_SCALE;
    float const rangeSq = (float)(range * range);

    SystemManager* const sys = m_Owner;
    IObjInspect const* const ownIface = sys->SelfTarget.Iface;

    // When our ship is the player, remember its own target and subtarget.
    unsigned short playerSubTarget = SUBOBJ_ID_NONE;
    IObjRW* playerTarget = nullptr;
    if (ownIface->IsPlayer())
    {
        IObjRW* queried = nullptr;
        ownIface->GetTarget(queried);
        playerTarget = queried;
        if (queried != nullptr)
        {
            // The out value starts as the low word of the target pointer, which is what stays
            // if GetSubtarget writes nothing.
            unsigned short queriedSub = (unsigned short)(std::uintptr_t)queried;
            ownIface->GetSubtarget(queriedSub);
            playerSubTarget = queriedSub;
        }
    }

    // The self record's lazily cached type flags.
    AITarget* const selfRecord = &sys->SelfTarget;
    bool const selfMayEngage = (selfRecord->GetFlags() & (OBJ_DOCKING_RING | OBJ_TRADELANE_RING)) == 0;
    bool anyHostile = false;

    // Unsigned index, m_GunCount re-read on every pass.
    for (unsigned slotIndex = 0; slotIndex < (unsigned)m_GunCount; ++slotIndex)
    {
        GunGroupSlot& slot = m_Guns[slotIndex];

        if (slot.AutoTurret == 0)
            continue;

        float bestDistSq = FLT_MAX;
        IObjInspect* bestIface = nullptr;

        AITargetVector* const list = GetAITargetList(sys)->BuildAITargetList();
        for (AITarget* elem = list->Begin; elem != list->End; ++elem)
        {
            // The candidate must match the job attack order.
            if (!sys->Targeting.MatchesAttackOrder(elem))
                continue;

            CObject const* const ownerCObj = m_Owner->OwnerObject()->Cobject();
            CEqObj* const ownerEq = ObjectCast<CEqObj>(const_cast<CObject*>(ownerCObj), CObject::CLASS_EQ_OBJ);
            CELauncher* const launcher = CELauncher::Cast(ownerEq->GetEquipManager().FindByID(slot.HardpointID));
            if (launcher == nullptr)
                continue;

            // Squared distance from barrel 0, rounded to float once.
            Vector const barrelPos = launcher->GetBarrelPosWS(0);
            Vector const& elemPos = elem->Iface->GetPosition();
            double const dx = (double)elemPos.x - (double)barrelPos.x;
            double const dy = (double)elemPos.y - (double)barrelPos.y;
            double const dz = (double)elemPos.z - (double)barrelPos.z;
            float const distSq = (float)((dz * dz + dy * dy) + dx * dx);

            // A ship-class candidate whose behavior manager was created with
            // CContentCallback::CREATION_MISSION is skipped unless selfMayEngage.
            CObject const* const elemCObj = elem->Iface->Cobject();
            if (elemCObj != nullptr && IsObjectClass(elemCObj, CObject::CLASS_SHIP))
            {
                IBehaviorManager* const elemMgr = ((CEqObj*)elemCObj)->GetBehaviorInterface();
                if (elemMgr != nullptr && elemMgr->GetContentCbCreationType() == pub::AI::CContentCallback::CREATION_MISSION && !selfMayEngage)
                    continue;
            }

            // Only an ordered attitude <= HOSTILE_ATTITUDE counts as hostile.
            float attitude = 0.0f;
            float reverse = 0.0f;
            elem->GetCachedAttitudes(&attitude, &reverse);
            if (!(attitude <= HOSTILE_ATTITUDE))
                continue;

            // Any hostile counts, in range or not; unordered stays in range.
            anyHostile = true;
            if (distSq > rangeSq)
                continue;

            bool canPoint = false;
            m_Owner->OwnerObject()->CanPointAt(canPoint, slot.HardpointID, elem->Iface->GetPosition(),
                                            AUTO_TURRET_JOINT_MARGIN);

            // Strictly nearer, ordered.
            if (canPoint && distSq < bestDistSq)
            {
                bestDistSq = distSq;
                bestIface = elem->Iface;
            }
        }

        // The player's own subtarget carries over only when the pick is the player's target.
        unsigned short const subTarget = (static_cast<void*>(bestIface) == static_cast<void*>(playerTarget))
            ? playerSubTarget
            : SUBOBJ_ID_NONE;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, static_cast<IObjRW*>(bestIface), subTarget, -1);
    }

    // ATTACK_STATE_ENGAGED when any hostile was seen this scan, ATTACK_STATE_COMBAT_OVER
    // otherwise.
    if ((selfRecord->GetFlags() & OBJ_SHIP_MASK) != 0)
        return;
    sys->Targeting.SetAttackState(anyHostile ? CTargetManager::ATTACK_STATE_ENGAGED : CTargetManager::ATTACK_STATE_COMBAT_OVER);
}

// Helpers local to this file.
namespace
{
    // UpdateTimers' per-slot phase step, shared by the gun and mine-dropper loops, which are
    // identical apart from the array and the count.
    void StepGunGroupPhase(GunGroupSlot& slot, float dt)
    {
        float const phase = slot.Phase;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
        {
            slot.FireTick = 1;
            slot.Phase = dt + phase;
            return;
        }

        float const period = slot.FireInterval;
        if (!(period > 0.0f))
        {
            slot.FireTick = 1;
        }
        else
        {
            // The flag is set on the tick the phase wraps past a period boundary.
            double const a = std::fmod((double)dt + (double)phase, (double)period);
            double const b = std::fmod((double)phase, (double)period);
            slot.FireTick = (b > a) ? 1 : 0;
        }

        // The unrounded sum is compared; past burstTime the phase restarts at -noBurstTime.
        double const newPhase = (double)dt + (double)phase;
        slot.Phase = (float)newPhase;
        if (newPhase > (double)slot.BurstTime)
            slot.Phase = -slot.NoBurstTime;
    }
} // namespace

// Age cached line-of-fire checks and advance each slot independently of target selection.
// Retail: 0x062ea220
void SystemManagerGunGroupManager::UpdateTimers(float dt)
{
    m_AimRefreshTimer = m_AimRefreshTimer - dt;

    // The sixteen line-of-fire cache records (the layout IsLineOfFireBlocked uses).
    for (int slotIndex = 0; slotIndex < LINE_OF_FIRE_CACHE_CAPACITY; ++slotIndex)
    {
        LauncherFireCacheSlot& slot = m_LineOfFireCache[slotIndex];
        if (slot.InUse == 0)
            continue;

        float const age = dt + slot.Age;
        slot.Age = age;

        if (slot.NeedsRefresh == 0)
        {
            // Below LINE_OF_FIRE_REFRESH_AGE (or unordered) keeps counting.
            double const refreshAge = (double)dt + (double)slot.RefreshTimer;
            slot.RefreshTimer = (float)refreshAge;
            if (refreshAge >= LINE_OF_FIRE_REFRESH_AGE)
            {
                slot.RefreshTimer = 0.0f;
                slot.NeedsRefresh = 1;
            }
        }

        // A record older than LINE_OF_FIRE_MAX_AGE is evicted.
        if (!(age > LINE_OF_FIRE_MAX_AGE))
            continue;

        slot.InUse = 0;
        slot.TargetID = 0;
        slot.HardpointID = SUBOBJ_ID_NONE;
        slot.NeedsRefresh = 1;
        slot.Age = 0.0f;
        slot.RefreshTimer = 0.0f;
        slot.Blocked = 0;
    }

    // How long the target has been in cruise.
    if (IsWatcherLive(m_TargetWatcher))
    {
        bool cruise = false;
        (void)CurrentTarget()->IsCruiseActive(cruise);
        if (cruise)
            m_CruiseHeldTime = dt + m_CruiseHeldTime;
        else
            m_CruiseHeldTime = 0.0f;
    }
    else
    {
        m_CruiseHeldTime = 0.0f;
    }

    // The counts are re-read every iteration.
    for (int index = 0; index < m_GunCount; ++index)
        StepGunGroupPhase(m_Guns[index], dt);

    for (int index = 0; index < m_MineDropperCount; ++index)
        StepGunGroupPhase(m_MineDroppers[index], dt);
}
