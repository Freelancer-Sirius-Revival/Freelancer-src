// The weapons of an AI ship: their hardpoints and timers, and the targets of its turrets.
//
// Declared in SystemManager.h. AIFireControl.cpp decides when they fire.
//
// Retail: Common.dll.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Common/CmnMisc.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "AISteerInternal.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>

// Constants local to this file.
namespace
{
    // An auto turret fires after 0.75 to 1.25 times AutoTurretIntervalTime.
    constexpr double AUTO_TURRET_INTERVAL_MIN_SCALE = 0.75;
    constexpr double AUTO_TURRET_INTERVAL_SCALE_SPREAD = 0.5;
    // Torpedoes and mines follow after 0.8 to 1.2 times MissileLaunchIntervalTime.
    constexpr float LAUNCH_INTERVAL_MIN_SCALE = 0.8f;
    constexpr float LAUNCH_INTERVAL_SCALE_SPREAD = 1.2f - 0.8f;
    // Turrets look for targets a little beyond the range of the guns.
    constexpr double AUTO_TURRET_RANGE_SCALE = 1.2;
    // In radians. A target can be this far outside of the limits of a joint.
    constexpr float AUTO_TURRET_JOINT_MARGIN = 0.3f;
    // In seconds.
    constexpr double LINE_OF_FIRE_REFRESH_AGE = 1.0;
    constexpr float LINE_OF_FIRE_MAX_AGE = 10.0f;
} // namespace

// Helpers local to this file.
namespace
{
    // A random value from scale * (1 - half) to scale * (1 + half).
    float JitterAround(float half, float scale)
    {
        float const neg = -half;
        double const unit = RandomUnit();
        return (float)((((double)half - neg) * unit + neg) * scale + scale);
    }
} // namespace

// The first shot comes at a random time within the interval.
// Retail: 0x062e9500
void GunGroupManager::RandomizeSlotTiming(GunGroupSlot* slot)
{
    bool applyJitter = true;
    float fireInterval = 0.0f;
    switch (slot->MunitionKind)
    {
    case GunGroupSlot::KIND_PLAIN:
        if (!slot->AutoTurret)
        {
            slot->BurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireNoBurstIntervalTime);
            fireInterval = JitterAround(m_GunFireIntervalVariance, m_GunFireIntervalTime);
        }
        else
        {
            slot->BurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretNoBurstIntervalTime);
            fireInterval = (float)((RandomUnit() * AUTO_TURRET_INTERVAL_SCALE_SPREAD + AUTO_TURRET_INTERVAL_MIN_SCALE) *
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
        fireInterval = (float)((RandomUnit() * (double)LAUNCH_INTERVAL_SCALE_SPREAD + (double)LAUNCH_INTERVAL_MIN_SCALE) *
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

    float const neg = -slot->FireInterval;
    double const unit = RandomUnit();
    slot->Phase = (float)(-(double)neg * unit + neg);
}

// Also switches the weapons of an NPC on.
// Retail: 0x062e9770
int GunGroupManager::PopulateSlots(unsigned short const* sourceIDs, int maxCount,
                                   GunGroupSlot* slots, bool mineDroppers)
{
    if (sourceIDs == nullptr || slots == nullptr)
        return 0;

    int count = 0;
    for (; count < maxCount && sourceIDs[count] != SUBOBJ_ID_NONE; ++count)
    {
        slots[count].HardpointID = sourceIDs[count];
        slots[count].AutoTurret = false;
        slots[count].MunitionKind = GunGroupSlot::KIND_UNCLASSIFIED;
    }

    EquipStatus status{};

    for (int index = 0; index < count; ++index)
    {
        GunGroupSlot* const slot = &slots[index];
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
                switch (val.IntValue)
                {
                case MUNITION_KIND_PLAIN: slot->MunitionKind = GunGroupSlot::KIND_PLAIN; break;
                case MUNITION_KIND_SEEKER: slot->MunitionKind = GunGroupSlot::KIND_SEEKER; break;
                case MUNITION_KIND_TORPEDO: slot->MunitionKind = GunGroupSlot::KIND_TORPEDO; break;
                case MUNITION_KIND_CRUISE_DISRUPTOR: slot->MunitionKind = GunGroupSlot::KIND_CRUISE_DISRUPTOR; break;
                default: break;
                }
            }
        }

        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_AUTO_TURRET, 0.0f);
            if (result == 0 && val.Flag != 0)
                slot->AutoTurret = true;
        }

        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_SEEKER, 0.0f);
            if (result == 0)
                slot->SeekerMunition = val.Flag != 0;
        }

        if (m_Owner->OwnerObject()->GetEquipmentStatus(status, slot->HardpointID) == 0 &&
            !m_Owner->OwnerObject()->IsPlayer() &&
            (status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == 0)
        {
            m_Owner->OwnerObject()->ToggleItem(&sourceIDs[index], true, NO_SOURCE_CLIENT);
        }
    }

    return count;
}

// False without a ship.
// Retail: 0x062e9990
bool GunGroupManager::ResolveHardpoints()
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

// True even without a shield.
// Retail: 0x062e9a60
bool GunGroupManager::SetShieldActive(bool active)
{
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    unsigned short hardpointID = SUBOBJ_ID_NONE;
    int const result = m_Owner->OwnerObject()->FindEquipment(&hardpointID, 1, EQUIP_TYPE_SHIELD);
    if (result == 0)
    {
        m_Owner->OwnerObject()->ToggleItem(&hardpointID, active, NO_SOURCE_CLIENT);
    }

    return true;
}

// Retail: 0x062e9ae0
bool GunGroupManager::Retarget(IObjRW* newTarget)
{
    if (newTarget == nullptr)
        return false;

    if (newTarget == CurrentTarget())
        return true;

    m_TargetWatcher.Set(newTarget);

    m_Owner->OwnerObject()->SetTarget(CurrentTarget(), SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);

    if (m_Owner->OwnerObject()->IsPlayer())
        return true;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, newTarget, SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);
    return true;
}

// Retail: 0x062e9c00
void GunGroupManager::ClearGunTargets()
{
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, nullptr, SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);
}

// The nearest hostile object that the turret can point at, or null. Sets outAnyHostile also for a
// hostile object out of range.
IObjInspect* GunGroupManager::FindAutoTurretTarget(unsigned short hardpointID, float rangeSq,
                                                   bool& outAnyHostile)
{
    bool const selfMayEngage =
        (m_Owner->SelfTarget.GetFlags() & (OBJ_DOCKING_RING | OBJ_TRADELANE_RING)) == 0;
    float bestDistSq = FLT_MAX;
    IObjInspect* bestIface = nullptr;

    std::vector<AITarget>& list = m_Owner->TargetList.Build();
    for (AITarget& target : list)
    {
        if (!m_Owner->Targeting.MatchesAttackOrder(&target))
            continue;

        CObject const* const ownerCObj = m_Owner->OwnerObject()->Cobject();
        CEqObj const* const ownerEq = ObjectCast<CEqObj>(const_cast<CObject*>(ownerCObj), CObject::CLASS_EQ_OBJ);
        CELauncher const* const launcher = CELauncher::Cast(ownerEq->GetEquipManager().FindByID(hardpointID));
        if (launcher == nullptr)
            continue;

        Vector const barrelPos = launcher->GetBarrelPosWS(0);
        Vector const& elemPos = target.Iface->GetPosition();
        float const distSq = (float)DistanceSquaredZyx(elemPos, barrelPos);

        // Docking rings and trade lane rings do not fire at ships of missions.
        CObject const* const elemCObj = target.Iface->Cobject();
        if (elemCObj != nullptr && IsObjectClass(elemCObj, CObject::CLASS_SHIP))
        {
            IBehaviorManager const* const elemMgr = ((CEqObj*)elemCObj)->GetBehaviorInterface();
            if (elemMgr != nullptr && elemMgr->GetContentCbCreationType() == pub::AI::CContentCallback::CREATION_MISSION && !selfMayEngage)
                continue;
        }

        float attitude = 0.0f;
        float reverse = 0.0f;
        target.GetCachedAttitudes(&attitude, &reverse);
        if (attitude > HOSTILE_ATTITUDE)
            continue;

        outAnyHostile = true;
        if (distSq > rangeSq)
            continue;

        bool canPoint = false;
        m_Owner->OwnerObject()->CanPointAt(canPoint, hardpointID, target.Iface->GetPosition(),
                                        AUTO_TURRET_JOINT_MARGIN);

        if (canPoint && distSq < bestDistSq)
        {
            bestDistSq = distSq;
            bestIface = target.Iface;
        }
    }

    return bestIface;
}

// Each turret gets the nearest hostile object that it can point at. If the owner is a solar, a
// hostile object out of range also counts as combat.
// Retail: 0x062e9c50
void GunGroupManager::ScanAutoTurretTargets(float dt)
{
    if (!AdvancePeriodicTimer(m_ScanTimer, dt, AUTO_TURRET_SCAN_PERIOD))
        return;

    double const range = (double)m_GunRange * AUTO_TURRET_RANGE_SCALE;
    float const rangeSq = (float)(range * range);

    SystemManager* const sys = m_Owner;
    IObjInspect const* const ownIface = sys->SelfTarget.Iface;

    unsigned short playerSubTarget = SUBOBJ_ID_NONE;
    IObjRW* playerTarget = nullptr;
    if (ownIface->IsPlayer())
    {
        IObjRW* queried = nullptr;
        ownIface->GetTarget(queried);
        playerTarget = queried;
        if (queried != nullptr)
        {
            ownIface->GetSubtarget(playerSubTarget);
        }
    }

    AITarget* const selfRecord = &sys->SelfTarget;
    bool anyHostile = false;

    for (unsigned slotIndex = 0; slotIndex < (unsigned)m_GunCount; ++slotIndex)
    {
        GunGroupSlot const& slot = m_Guns[slotIndex];

        if (!slot.AutoTurret)
            continue;

        IObjInspect* const bestIface = FindAutoTurretTarget(slot.HardpointID, rangeSq, anyHostile);

        unsigned short const subTarget = (static_cast<void*>(bestIface) == static_cast<void*>(playerTarget))
            ? playerSubTarget
            : SUBOBJ_ID_NONE;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, static_cast<IObjRW*>(bestIface), subTarget, NO_SOURCE_CLIENT);
    }

    if ((selfRecord->GetFlags() & OBJ_SHIP_MASK) != 0)
        return;
    sys->Targeting.SetAttackState(anyHostile ? TargetManager::ATTACK_STATE_ENGAGED : TargetManager::ATTACK_STATE_COMBAT_OVER);
}

// Helpers local to this file.
namespace
{
    void StepGunGroupPhase(GunGroupSlot& slot, float dt)
    {
        float const phase = slot.Phase;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
        {
            slot.FireTick = true;
            slot.Phase = dt + phase;
            return;
        }

        float const period = slot.FireInterval;
        if (period <= 0.0f)
        {
            slot.FireTick = true;
        }
        else
        {
            // A shot is due when phase enters a new period.
            double const a = std::fmod((double)dt + (double)phase, (double)period);
            double const b = std::fmod((double)phase, (double)period);
            slot.FireTick = b > a;
        }

        double const newPhase = (double)dt + (double)phase;
        slot.Phase = (float)newPhase;
        if (newPhase > (double)slot.BurstTime)
            slot.Phase = -slot.NoBurstTime;
    }
} // namespace

// Retail: 0x062ea220
void GunGroupManager::UpdateTimers(float dt)
{
    m_AimRefreshTimer = m_AimRefreshTimer - dt;

    for (int slotIndex = 0; slotIndex < LINE_OF_FIRE_CACHE_CAPACITY; ++slotIndex)
    {
        LauncherFireCacheSlot& slot = m_LineOfFireCache[slotIndex];
        if (!slot.InUse)
            continue;

        float const age = dt + slot.Age;
        slot.Age = age;

        if (!slot.NeedsRefresh)
        {
            double const refreshAge = (double)dt + (double)slot.RefreshTimer;
            slot.RefreshTimer = (float)refreshAge;
            if (refreshAge >= LINE_OF_FIRE_REFRESH_AGE)
            {
                slot.RefreshTimer = 0.0f;
                slot.NeedsRefresh = true;
            }
        }

        if (age <= LINE_OF_FIRE_MAX_AGE)
            continue;

        slot = LauncherFireCacheSlot();
    }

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

    for (int index = 0; index < m_GunCount; ++index)
        StepGunGroupPhase(m_Guns[index], dt);

    for (int index = 0; index < m_MineDropperCount; ++index)
        StepGunGroupPhase(m_MineDroppers[index], dt);
}
