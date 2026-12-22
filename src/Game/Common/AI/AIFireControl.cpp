// When an AI ship fires its guns, missiles and mines, and when its countermeasures run.
//
// Declared in SystemManager.h.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "Common/ELauncher.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/SystemManager.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "AITargetList.h"
#include "Math/X87Trig.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

typedef pub::AI::Personality::JobStruct JobStruct;

// Variables local to this file.
namespace
{
    constexpr float GUN_FIRE_CONE_DEGREES = 3.0f;

    bool s_GunBurstPauses = true;
    // Half of the angle of the cone, as in the file and in radians.
    float s_GunFireConeDegrees = GUN_FIRE_CONE_DEGREES;
    float s_GunFireConeRadians = (float)(GUN_FIRE_CONE_DEGREES * (PI_DOUBLE / 180.0));

    void UpdateGunFireCone()
    {
        s_GunFireConeRadians = (float)(s_GunFireConeDegrees * (PI_DOUBLE / 180.0));
    }

    const DecompExtended::Key FIRE_CONTROL_KEYS[] = {
        DecompExtended::Bool("NPC", "gun_burst_pauses", &s_GunBurstPauses, true,
                           DecompExtended::SIDE_SERVER,
                           "NPC guns rest between bursts for the pilot's "
                           "gun_fire_no_burst_interval_time; false lets them fire on every "
                           "refire tick."),
        DecompExtended::Float("NPC", "gun_fire_cone_angle", &s_GunFireConeDegrees,
                            GUN_FIRE_CONE_DEGREES, DecompExtended::SIDE_SERVER, "degrees",
                            "Half-angle of the cone around a gun's direction in which an NPC "
                            "gun or auto turret counts as pointing at its target and fires.")
            .Range(0.001, 180.0),
    };

    DecompExtended::Registration s_FireControlKeysRegistration(FIRE_CONTROL_KEYS,
                                                              UpdateGunFireCone);
} // namespace

// Constants local to this file.
namespace
{
    constexpr int NO_CACHE_SLOT = -1;
    // In metres along the barrel.
    constexpr float LINE_OF_FIRE_RAY_START = 20.0f;
    constexpr float LINE_OF_FIRE_RAY_END = 2000.0f;
    // In (m/s) squared. Guns aim at a slower player without spread.
    constexpr double SLOW_PLAYER_TARGET_SPEED_SQUARED = 10.0;
    // In radians. A smaller spread counts as none.
    constexpr float MIN_AIM_SPREAD_ANGLE = 0.01f;
    constexpr double MINE_DROP_MIN_SPEED = 20.0;
} // namespace

// Once active, the timer runs to its end, even if the level falls.
// Retail: 0x062e6a20
bool SustainedThresholdTimer::Update(float deltaTime, float level)
{
    if (level > 0.0f && level > TriggerThreshold)
    {
        Active = 1;
    }
    else if (!Active)
    {
        return false;
    }

    double const sum = (double)deltaTime + Accumulator;
    Accumulator = (float)sum;
    if (sum > Duration)
    {
        Accumulator = 0.0f;
        Active = 0;
        return false;
    }
    return true;
}

IObjRW* SystemManagerGunGroupManager::CurrentTarget() const
{
    return WatchedObject(m_TargetWatcher);
}

// Each turret has its own target. After damage the pauses of a burst do not count.
// Retail: 0x062ea050
bool SystemManagerGunGroupManager::FireAutoTurrets()
{
    if (m_Enabled == 0)
        return false;
    SystemManager* const sys = m_Owner;
    if (sys->Targeting.GetAttackState() != CTargetManager::ATTACK_STATE_ENGAGED)
        return false;

    // A player's turrets have no spread.
    float spreadAngle = m_GunFireAccuracyConeAngle;
    if (sys->SelfTarget.Iface->IsPlayer())
        spreadAngle = 0.0f;

    unsigned char const forceAll = sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_FIRE_GUNS_DAMAGE].Active;
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        bool eligible = slot.Phase >= 0.0f && slot.FireTick != 0;
        if (!eligible && forceAll == 0)
            continue;
        if (slot.AutoTurret == 0)
            continue;

        EquipmentVal val{};
        int const status = m_Owner->OwnerObject()->GetEquipmentVal(val, slot.HardpointID, EQUIP_VAL_TARGET_ID, 0.0f);
        if (status != 0)
            continue;
        unsigned targetID = (unsigned)val.IntValue;
        if (!IsSetID(targetID))
            continue;

        IObjRW* const target = sys->ObjectDB->FindByID(&targetID);
        if (target == nullptr)
            continue;

        if (CanFireLauncherAtTarget(slot.HardpointID, target, m_GunRange) != LAUNCHER_CAN_FIRE)
            continue;

        bool pointing = false;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, s_GunFireConeRadians);
        if (!pointing)
            continue;

        Vector firePos;
        ComputeLeadFirePosition(&firePos, target, 1, spreadAngle, slot.HardpointID);

        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, &firePos, NO_SOURCE_CLIENT);

        // A missile starts a new interval.
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }
    return true;
}

// 0: the gun is off or missing. 2: no target, or the gun cannot fire. 3: the gun has power, but
// cannot fire.
// Retail: 0x062ea770
int SystemManagerGunGroupManager::CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target,
                                                          float rangeThreshold)
{
    if (target == nullptr)
        return 2;
    if (!IsWatcherLive(m_Owner->Watcher))
        return 2;

    EquipStatus status{};
    int const callResult = m_Owner->OwnerObject()->GetEquipmentStatus(status, hardpointID);
    unsigned char const flags = status.Flags;
    unsigned char const equipFlags = (unsigned char)status.EquipFlags;

    int result = 2;
    if (callResult == 0 && (flags & EQUIP_STATUS_FLAG_ACTIVE) != 0 && (flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0 && (equipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != 0)
    {
        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, target);

        CObject* obj = (CObject*)m_Owner->OwnerObject()->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            obj = nullptr;
        CEqObj* const eqObj = static_cast<CEqObj*>(obj);
        CELauncher* const launcher = CELauncher::Cast(eqObj->GetEquipManager().FindByID(hardpointID));
        if (launcher == nullptr)
            return 0;

        Vector const barrelPos = launcher->GetBarrelPosWS(0);
        double const dx = (double)targetPos.x - barrelPos.x;
        double const dy = (double)targetPos.y - barrelPos.y;
        double const dz = (double)targetPos.z - barrelPos.z;
        double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);
        if (!(dist < (double)rangeThreshold))
            return LAUNCHER_OUT_OF_RANGE;
        result = LAUNCHER_CAN_FIRE;
    }
    else
    {
        if ((flags & EQUIP_STATUS_FLAG_ACTIVE) == 0)
            result = 0;
        if ((equipFlags & LAUNCHER_STATUS_INSUFFICIENT_AMMO) != 0)
            result = LAUNCHER_NO_AMMO;
        if ((equipFlags & LAUNCHER_STATUS_POWER_NEEDS_MET) != 0)
            return 3;
        if (result != LAUNCHER_CAN_FIRE)
            return result;
    }

    if (IsLineOfFireBlocked(target, hardpointID))
        result = LAUNCHER_LINE_OF_FIRE_BLOCKED;
    return result;
}

// A new pair of target and gun counts as clear until the next query.
// Retail: 0x062ea450
bool SystemManagerGunGroupManager::IsLineOfFireBlocked(IObjRW* target, unsigned short hardpointID)
{
    SystemManager* const sys = m_Owner;

    unsigned const targetID = target->GetID();

    CObject const* const targetObj = ObjectCast<CObject>(target->Cobject(), CObject::CLASS_OBJECT);

    LauncherFireCacheSlot* const slots = m_LineOfFireCache;
    int freeIndex = NO_CACHE_SLOT;
    int matchIndex = NO_CACHE_SLOT;
    for (int i = 0; i < LINE_OF_FIRE_CACHE_CAPACITY; ++i)
    {
        if (!slots[i].InUse)
        {
            if (freeIndex == NO_CACHE_SLOT)
                freeIndex = i;
            continue;
        }
        if (slots[i].TargetID == targetID && slots[i].HardpointID == hardpointID)
        {
            matchIndex = i;
            break;
        }
    }

    // A full cache answers "clear", too.
    if (matchIndex == NO_CACHE_SLOT)
    {
        if (freeIndex == NO_CACHE_SLOT)
            return false;

        LauncherFireCacheSlot& newSlot = slots[freeIndex];
        newSlot.NeedsRefresh = 1;
        newSlot.Age = 0.0f;
        newSlot.RefreshTimer = 0.0f;
        newSlot.Blocked = 0;
        newSlot.InUse = 1;
        newSlot.TargetID = targetID;
        newSlot.HardpointID = hardpointID;
        return false;
    }

    LauncherFireCacheSlot& slot = slots[matchIndex];
    if (slot.NeedsRefresh == 0)
        return slot.Blocked != 0;

    slot.NeedsRefresh = 0;
    slot.Blocked = 0;
    slot.Age = 0.0f;

    CObject* own = (CObject*)m_Owner->OwnerObject()->Cobject();
    if (own == nullptr || !IsObjectClass(own, CObject::CLASS_EQ_OBJ))
        own = nullptr;
    CELauncher* const launcher = CELauncher::Cast(static_cast<CEqObj*>(own)->GetEquipManager().FindByID(hardpointID));
    if (launcher == nullptr)
        return slot.Blocked != 0;

    if (launcher->IsDestroyed())
        return slot.Blocked != 0;
    if (launcher->IsDisabled())
        return slot.Blocked != 0;

    Vector const barrelPos = launcher->GetBarrelPosWS(0);
    Vector const barrelDir = launcher->GetBarrelDirWS(0);

    Universe::ISystem const* const system = sys->ObjectDB->GetZoneDB();
    unsigned const systemID = system->GetID();
    Vector const targetPos = target->GetPosition();

    Vector rayEnd;
    rayEnd.x = (float)((double)barrelDir.x * LINE_OF_FIRE_RAY_END + barrelPos.x);
    rayEnd.y = (float)((double)barrelPos.y + (double)barrelDir.y * LINE_OF_FIRE_RAY_END);
    float const farDz = (float)((double)barrelDir.z * LINE_OF_FIRE_RAY_END);
    rayEnd.z = (float)((double)barrelPos.z + farDz);
    Vector rayStart;
    rayStart.x = (float)((double)barrelDir.x * LINE_OF_FIRE_RAY_START + barrelPos.x);
    rayStart.y = (float)((double)barrelDir.y * LINE_OF_FIRE_RAY_START + barrelPos.y);
    float const nearDz = (float)((double)barrelDir.z * LINE_OF_FIRE_RAY_START);
    rayStart.z = (float)((double)nearDz + barrelPos.z);

    int const MAX_RAY_HITS = 8;
    PhySys::RayHit hits[MAX_RAY_HITS];
    int const hitCount = PhySys::FindRayCollisions(systemID, rayStart, rayEnd, hits, MAX_RAY_HITS);
    for (int i = 0; i < hitCount; ++i)
    {
        // Only ships and solars block, and not the target itself.
        CObject* const hitObj = hits[i].Object;
        if (hitObj == nullptr)
            continue;
        unsigned const hitClass = (unsigned)hitObj->ObjectClass;
        if ((hitClass & CObject::CLASS_EQ_OBJ) != CObject::CLASS_EQ_OBJ)
            continue;
        if (hitClass != CObject::CLASS_SOLAR && hitClass != CObject::CLASS_SHIP)
            continue;
        if (hitObj == targetObj)
            continue;

        // The first hit decides: it blocks if it is nearer than the target.
        double const hx = (double)hits[i].Point.x - barrelPos.x;
        double const hy = (double)hits[i].Point.y - barrelPos.y;
        double const hz = (double)hits[i].Point.z - barrelPos.z;
        double const tx = (double)targetPos.x - barrelPos.x;
        double const ty = (double)targetPos.y - barrelPos.y;
        float const tz = (float)((double)targetPos.z - barrelPos.z);
        double const hitSq = (hz * hz + hy * hy) + hx * hx;
        double const targetSq = ((double)tz * tz + ty * ty) + tx * tx;
        if (targetSq > hitSq)
            slot.Blocked = 1;
        return slot.Blocked != 0;
    }

    return slot.Blocked != 0;
}

// Adds a random error to the aim point, except for a slow player.
// Retail: 0x062ea960
void SystemManagerGunGroupManager::ComputeLeadFirePosition(Vector* outPos, IObjRW* target,
                                                           unsigned char useDirectAim, float spreadAngle,
                                                           unsigned short subtargetID)
{
    SystemManager* const sys = m_Owner;

    Transform targetXform = target->GetTransform();
    Vector& leadPos = targetXform.translation;

    if (useDirectAim != 0)
    {
        if (subtargetID != SUBOBJ_ID_NONE)
        {
            (void)m_Owner->OwnerObject()->GetTgtLeadFirePos(subtargetID, leadPos);
        }
        else
        {
            // Without a solution the gun aims at the target itself.
            CObject const* const obj = m_Owner->OwnerObject()->Cobject();
            bool got = false;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
                got = static_cast<CShip const*>(obj)->GetTgtLeadFirePos(leadPos);
            if (!got)
                leadPos = target->GetPosition();
        }
    }

    sys->SelfTarget.RefreshPos();

    Vector dirVec;
    Vec3Assign(&dirVec, leadPos.x - sys->SelfTarget.CachedPos.x, leadPos.y - sys->SelfTarget.CachedPos.y,
               leadPos.z - sys->SelfTarget.CachedPos.z);

    int const randBits = std::rand();
    float const randFrac = (float)((double)randBits * (double)RAND_UNIT_SCALE);

    // Players and NPCs have different keys for the exponent.
    float exponent;
    if (target->IsPlayer())
    {
        Vector const velocity = target->GetVelocity();
        double const speedSq = ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
                               (double)velocity.z * velocity.z;
        if (speedSq < SLOW_PLAYER_TARGET_SPEED_SQUARED)
        {
            *outPos = leadPos;
            return;
        }
        exponent = sys->PersonalityData.GunParams.GunFireAccuracyPower;
    }
    else
    {
        exponent = sys->PersonalityData.GunParams.GunFireAccuracyPowerNpc;
    }

    float const spread = (float)(std::pow((double)randFrac, (double)exponent) * (double)spreadAngle);

    // Always drawn, so that the sequence of random numbers stays the same.
    Vector const randVec = RandomVector(1.0f);

    if (!(spread > MIN_AIM_SPREAD_ANGLE))
    {
        *outPos = leadPos;
        return;
    }

    Vector cross;
    cross.x = (float)((double)dirVec.z * randVec.y - (double)randVec.z * dirVec.y);
    cross.y = (float)((double)randVec.z * dirVec.x - (double)dirVec.z * randVec.x);
    cross.z = (float)((double)dirVec.y * randVec.x - (double)randVec.y * dirVec.x);

    Vector normal;
    VecNormalize3(&cross, &normal);

    double const dirLength = std::sqrt(((double)dirVec.z * dirVec.z + (double)dirVec.y * dirVec.y) +
                                       (double)dirVec.x * dirVec.x);
    double const dist = dirLength * X87Tan((double)spread);

    float const offsetY = (float)((double)normal.y * dist);
    float const offsetZ = (float)((double)normal.z * dist);
    outPos->x = (float)((double)normal.x * dist + (double)leadPos.x);
    outPos->y = (float)((double)offsetY + (double)leadPos.y);
    outPos->z = (float)((double)offsetZ + (double)leadPos.z);
}

// All guns aim at the same point of the target, which stays the same for
// gun_target_point_switch_time seconds.
// Retail: 0x062eac70
int SystemManagerGunGroupManager::UpdateGunFireState()
{
    SystemManager* const sys = m_Owner;

    if ((sys->Targeting.GetAttackWeaponFlags() & JobStruct::ATTACK_WEAPON_GUNS) == 0)
        return 8;

    if (!IsWatcherLive(sys->Watcher))
        return 0;
    if (!IsWatcherLive(m_TargetWatcher))
        return 0;

    int count = 0;
    bool ignoreBurstTiming = false;
    float spreadAngle = m_GunFireAccuracyConeAngle;

    if ((m_TargetType & (OBJ_LOOT | OBJ_ASTEROID)) != 0)
    {
        ignoreBurstTiming = true;
        spreadAngle = 0.0f;
    }

    bool const forceAll = sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_FIRE_GUNS_DAMAGE].Active != 0;
    int result = 2;

    IObjRW* const target = CurrentTarget();
    Transform targetXform = target->GetTransform();

    if (m_AimRefreshTimer <= 0.0f)
    {
        Vector leadPos;
        ComputeLeadFirePosition(&leadPos, target, 0, spreadAngle, SUBOBJ_ID_NONE);
        m_AimOffset = InverseTransformPoint(targetXform, leadPos);
        m_AimRefreshTimer = sys->PersonalityData.GunParams.GunTargetPointSwitchTime;
    }

    unsigned short fireIDs[GUN_GROUP_CAPACITY];
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        bool const ready = (slot.Phase >= 0.0f || !s_GunBurstPauses) && slot.FireTick != 0;
        if (!ready && !ignoreBurstTiming && !forceAll)
            continue;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN || slot.AutoTurret != 0)
            continue;

        result = CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_GunRange);
        if (result != LAUNCHER_CAN_FIRE && !forceAll)
            continue;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, CurrentTarget(), SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);

        bool pointing = false;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, s_GunFireConeRadians);
        if (pointing || forceAll)
        {
            fireIDs[count] = slot.HardpointID;
            ++count;
        }

        // fire_style SINGLE: one gun at a time.
        if (m_FireAllGuns == 0)
            break;
    }

    if (count <= 0)
        return result;

    targetXform = CurrentTarget()->GetTransform();

    // Without a solution the guns aim at the target itself.
    IObjRW* const positionSource = CurrentTarget();
    Vector targetPos;
    CObject const* const obj = m_Owner->OwnerObject()->Cobject();
    bool got = false;
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
        got = static_cast<CShip const*>(obj)->GetTgtLeadFirePos(targetPos);
    if (!got)
        targetPos = positionSource->GetPosition();

    targetXform.translation = targetPos;

    Vector const firePos = TransformPoint(targetXform, m_AimOffset);

    m_Owner->OwnerObject()->FireWeapons(fireIDs, (unsigned)count, &firePos, NO_SOURCE_CLIENT);
    return result;
}

// Retail: 0x062eb070
int SystemManagerGunGroupManager::UpdateMissileFireState()
{
    int result = 0;

    if (!IsWatcherLive(m_TargetWatcher))
        return 0;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return 0;

    unsigned const weaponFlags = (unsigned)sys->Targeting.GetAttackWeaponFlags();
    if ((m_TargetType & (OBJ_LOOT | OBJ_ASTEROID)) != 0)
        return 2;

    bool const forceFire =
        sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_FIRE_MISSILES_DAMAGE].Active != 0;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        if (!(slot.Phase >= 0.0f))
            continue;
        if (slot.FireTick == 0)
            continue;

        int const kind = slot.MunitionKind;
        bool wide = false;
        if (kind == GunGroupSlot::KIND_SEEKER)
        {
            // Without a seeker the wide cone counts.
            if (slot.SeekerMunition != 0)
            {
                if ((weaponFlags & JobStruct::ATTACK_WEAPON_GUIDED) == 0)
                    continue;
            }
            else
            {
                wide = true;
                if ((weaponFlags & JobStruct::ATTACK_WEAPON_UNGUIDED) == 0)
                    continue;
            }
        }
        else if (kind == GunGroupSlot::KIND_TORPEDO)
        {
            wide = true;
            if ((weaponFlags & JobStruct::ATTACK_WEAPON_TORPEDO) == 0)
                continue;
        }
        else if (kind == GunGroupSlot::KIND_CRUISE_DISRUPTOR)
        {
            if (!(m_CruiseHeldTime > sys->PersonalityData.MissileParams.AntiCruiseMissilePreFireDelay))
                continue;

            sys->SelfTarget.RefreshPos();

            Vector const& targetPos = CurrentTarget()->GetPosition();
            double const dx = (double)targetPos.x - sys->SelfTarget.CachedPos.x;
            double const dy = (double)targetPos.y - sys->SelfTarget.CachedPos.y;
            double const dz = (double)targetPos.z - sys->SelfTarget.CachedPos.z;
            double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);

            if (!(dist > sys->PersonalityData.MissileParams.AntiCruiseMissileMinDistance))
                continue;
            if (!(dist < sys->PersonalityData.MissileParams.AntiCruiseMissileMaxDistance))
                continue;
        }
        else
        {
            continue;
        }

        result = CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_MissileLaunchRange);
        if (result != LAUNCHER_CAN_FIRE)
            continue;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, CurrentTarget(), SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);

        bool pointing = false;
        float const angle = wide ? m_WideConeAngle : m_MissileLaunchConeAngle;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, angle);
        if (!pointing && !forceFire)
            continue;

        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, nullptr, NO_SOURCE_CLIENT);
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }

    return result;
}

// After damage the ship drops mines even without an enemy behind it, but only if it is fast enough.
// Retail: 0x062eb390
unsigned SystemManagerGunGroupManager::UpdateMineDropState()
{
    unsigned result = 0;

    if (!IsWatcherLive(m_TargetWatcher))
        return 0;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return 0;

    if ((m_TargetType & (OBJ_LOOT | OBJ_ASTEROID)) != 0)
        return 2;

    bool const aggressive = sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_DROP_MINES_DAMAGE].Active != 0;
    Vector const velocity = sys->SelfTarget.Iface->GetVelocity();
    double const speed = std::sqrt(((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                                   (double)velocity.x * velocity.x);
    if (!(speed > MINE_DROP_MIN_SPEED))
        return result;

    if (!aggressive &&
        !sys->Timers.HasHostileInMineCone(m_MineLaunchConeAngle, sys->PersonalityData.MineParams.MineLaunchRange))
        return result;

    EquipStatus status{};
    if (m_MineDropperCount == 0)
        return result;

    for (unsigned index = 0; index < (unsigned)m_MineDropperCount; ++index)
    {
        GunGroupSlot& slot = m_MineDroppers[index];

        if (!aggressive)
        {
            if (!(slot.Phase >= 0.0f))
                continue;
            if (slot.FireTick == 0)
                continue;
        }

        m_Owner->OwnerObject()->GetEquipmentStatus(status, slot.HardpointID);
        if ((status.EquipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET))
            continue;

        result = 1;
        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, nullptr, NO_SOURCE_CLIENT);
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }

    return result;
}

// Retail: 0x062eb550
void SystemManagerGunGroupManager::DropAllMines()
{
    if (m_MineDropperCount == 0)
        return;

    unsigned index = 0;
    do
    {
        m_Owner->OwnerObject()->FireWeapons(&m_MineDroppers[index].HardpointID, 1, nullptr, NO_SOURCE_CLIENT);
        ++index;
    } while (index < (unsigned)m_MineDropperCount);
}

// Missile launchers do not count.
// Retail: 0x062eb5a0
bool SystemManagerGunGroupManager::ComputeGunRangeStats(float* outAverage, float* outMax)
{
    if (m_GunCount == 0)
        return false;

    int matchCount = 0;
    float maximum = 0.0f;
    float sum = 0.0f;
    EquipmentVal value{};

    unsigned index = 0;
    do
    {
        GunGroupSlot const& slot = m_Guns[index];
        if (slot.MunitionKind == GunGroupSlot::KIND_PLAIN &&
            m_Owner->OwnerObject()->GetEquipmentVal(value, slot.HardpointID, EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            ++matchCount;
            sum = (float)((double)value.Value + sum);
            if (value.Value > maximum)
                maximum = value.Value;
        }

        ++index;
    } while (index < (unsigned)m_GunCount);

    if (matchCount <= 0)
        return false;

    *outAverage = (float)((double)sum / (double)matchCount);
    *outMax = maximum;
    return true;
}

// Also chooses new random intervals for all guns.
// Retail: 0x062eb6c0
bool SystemManagerGunGroupManager::RefreshFromPersonality()
{
    SystemManager* const sys = m_Owner;
    if (sys == nullptr)
        return false;

    SystemManager* src = sys;

    if (!sys->SelfTarget.Iface->IsPlayer() && sys->PersonalityData.FormationParams.LeaderMakesMeTougher != 0)
    {
        IObjRW* const leader = sys->FormationLeaders.GetFormationLeader();
        if (leader != nullptr)
        {
            CObject const* const obj = leader->Cobject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            {
                IBehaviorManager* const iface = ((CEqObj*)obj)->GetBehaviorInterface();
                if (iface != nullptr)
                {
                    src = iface->GetSys();
                    sys->LeaderParamsBorrowed = 1;
                }
            }
        }
    }

    pub::AI::Personality::GunUseStruct const& gun = src->PersonalityData.GunParams;
    pub::AI::Personality::MineUseStruct const& mine = src->PersonalityData.MineParams;
    pub::AI::Personality::MissileUseStruct const& missile = src->PersonalityData.MissileParams;

    m_GunFireIntervalTime = gun.GunFireIntervalTime;
    m_GunFireIntervalVariance = gun.GunFireIntervalVariancePercent;
    m_AutoTurretIntervalTime = gun.AutoTurretIntervalTime;
    m_GunFireBurstIntervalTime = gun.GunFireBurstIntervalTime;
    m_GunFireBurstIntervalVariance = gun.GunFireBurstIntervalVariancePercent;
    m_AutoTurretBurstIntervalTime = gun.AutoTurretBurstIntervalTime;
    m_AutoTurretBurstIntervalVariance = gun.AutoTurretBurstIntervalVariancePercent;
    m_GunFireNoBurstIntervalTime = gun.GunFireNoBurstIntervalTime;
    m_AutoTurretNoBurstIntervalTime = gun.AutoTurretNoBurstIntervalTime;
    m_GunFireAccuracyConeAngle = gun.GunFireAccuracyConeAngle;

    // A random value within the variance, times gun_range_threshold.
    float const spreadRange = gun.GunRangeThresholdVariancePercent;
    float const negRange = -spreadRange;
    double const frac = (double)std::rand() * (double)RAND_UNIT_SCALE;
    float const spreadValue =
        (float)((((double)spreadRange - (double)negRange) * frac + (double)negRange + 1.0) * (double)gun.GunRangeThreshold);

    float statAvg = 0.0f, statMax = 0.0f;
    if (ComputeGunRangeStats(&statAvg, &statMax))
        m_GunRange = (float)((double)statMax * (double)spreadValue);

    m_MissileLaunchRange = missile.MissileLaunchRange;

    int const fireStyle = gun.GunFireStyle;
    if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_MULTIPLE)
        m_FireAllGuns = 1;
    else if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_SINGLE)
        m_FireAllGuns = 0;

    m_MissileLaunchIntervalTime = missile.MissileLaunchIntervalTime;
    m_MissileLaunchIntervalVariance = missile.MissileLaunchIntervalVariancePercent;
    m_MissileLaunchConeAngle = missile.MissileLaunchConeAngle;
    m_MineLaunchConeAngle = mine.MineLaunchConeAngle;

    if (m_GunCount > 0)
    {
        int index = 0;
        do
        {
            RandomizeSlotTiming(&m_Guns[index]);
            ++index;
        } while (index < m_GunCount);
    }

    if (m_MineDropperCount <= 0)
        return true;

    int index = 0;
    do
    {
        RandomizeSlotTiming(&m_MineDroppers[index]);
        ++index;
    } while (index < m_MineDropperCount);

    return true;
}

// Retail: 0x062eb910
bool SystemManagerGunGroupManager::HasReadyWeaponSlot()
{
    if (m_GunCount == 0)
        return false;

    unsigned index = 0;
    do
    {
        unsigned short const& slotID = m_Guns[index].HardpointID;

        EquipmentVal val{};
        int const callResult = m_Owner->OwnerObject()->GetEquipmentVal(val, slotID, EQUIP_VAL_MUNITION_KIND, 0.0f);

        if (callResult == 0 && val.IntValue >= MUNITION_KIND_PLAIN && val.IntValue <= MUNITION_KIND_TORPEDO)
        {
            EquipStatus status{};
            (void)m_Owner->OwnerObject()->GetEquipmentStatus(status, slotID);

            if ((status.Flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0)
                return true;
        }

        ++index;
    } while (index < (unsigned)m_GunCount);

    return false;
}

// Retail: 0x062eb670
bool SystemManagerGunGroupManager::RunFireControlTick(IObjRW* target)
{
    if (m_Enabled == 0)
        return false;

    if (!Retarget(target))
        return false;

    UpdateGunFireState();
    UpdateMissileFireState();
    UpdateMineDropState();
    return true;
}

// Retail: 0x062ebb10
void CmDropperWatcher::SetActive(unsigned char newState)
{
    if (Active == newState)
        return;

    EquipStatus status{};

    unsigned short* id = IDs;
    for (int index = 0; index < Count; ++index, ++id)
    {
        IObjRW* const obj = Owner->OwnerObject();
        if (obj->GetEquipmentStatus(status, *id) != 0)
            continue;

        if ((status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == newState)
            continue;

        IObjRW* const obj2 = Owner->OwnerObject();
        obj2->ToggleItem(id, newState != 0, NO_SOURCE_CLIENT);
    }

    Active = newState;
}

// Retail: 0x062eb9d0
bool CmDropperWatcher::Bind(SystemManager* newOwner)
{
    if (newOwner == nullptr)
        return false;
    if (!IsWatcherLive(newOwner->Watcher))
        return false;

    Owner = newOwner;

    if (newOwner->SelfTarget.Iface->IsPlayer())
        return true;

    Active = 0;
    Timer = 0.0f;
    Count = 0;

    // The first eight droppers are used. Freelancer 1.1 writes past the array if a ship has more.
    int const MAX_IDS = (int)(sizeof(IDs) / sizeof(IDs[0]));
    IObjRW* const obj = Owner->OwnerObject();
    int const result = obj->FindEquipment(IDs, (unsigned)MAX_IDS, EQUIP_TYPE_CM_DROPPER);

    if (result == 0)
    {
        int index = 0;
        unsigned short const* cursor = IDs;
        do
        {
            if (*cursor == SUBOBJ_ID_NONE)
                break;
            ++Count;
            ++index;
            ++cursor;
        } while (index < MAX_IDS);
    }

    SetActive(1);
    return true;
}

// On for CountermeasureActiveTime, then off until CountermeasureUnactiveTime.
// Retail: 0x062eba70
void CmDropperWatcher::Update(float dt)
{
    if (Owner->SelfTarget.Iface->IsPlayer())
        return;

    SystemManager* const sys = Owner;
    pub::AI::Personality::CountermeasureUseStruct const& cmParams = sys->PersonalityData.CMParams;

    double const sum = (double)dt + (double)Timer;
    Timer = (float)sum;
    if (sum >= (double)cmParams.CountermeasureUnactiveTime)
        Timer = 0.0f;

    if (Timer < cmParams.CountermeasureActiveTime)
    {
        SetActive(1);
        return;
    }

    if (!(Timer < cmParams.CountermeasureUnactiveTime))
        return;

    IObjRW* const obj = sys->OwnerObject();
    if (!obj->IsPlayer())
        SetActive(0);
}
