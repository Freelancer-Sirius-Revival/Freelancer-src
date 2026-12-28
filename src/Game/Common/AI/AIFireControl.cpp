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
                           "NPC guns pause between bursts for the pilot's "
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

IObjRW* SystemManagerGunGroupManager::CurrentTarget() const
{
    return WatchedObject(m_TargetWatcher);
}

// Decomp-only.
bool SystemManagerGunGroupManager::IsTargetLootOrAsteroid() const
{
    return (GetObjectTypeOrZero(CurrentTarget()) & (OBJ_LOOT | OBJ_ASTEROID)) != 0;
}

// Each turret has its own target. After damage the pauses of a burst do not count.
// Retail: 0x062ea050
bool SystemManagerGunGroupManager::FireAutoTurrets()
{
    if (m_Enabled == 0)
        return false;
    SystemManager const* const sys = m_Owner;
    if (sys->Targeting.GetAttackState() != TargetManager::ATTACK_STATE_ENGAGED)
        return false;

    // A player's turrets have no spread.
    float spreadAngle = m_GunFireAccuracyConeAngle;
    if (sys->SelfTarget.Iface->IsPlayer())
        spreadAngle = 0.0f;

    bool const forceAll = sys->DamageReactions.IsActive(DAMAGE_FIRE_GUNS);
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
        WorldObjectID targetID = (WorldObjectID)val.IntValue;
        if (!IsSetID(targetID))
            continue;

        IObjRW const* const target = sys->ObjectDB->FindByID(&targetID);
        if (target == nullptr)
            continue;

        if (!CanFireLauncherAtTarget(slot.HardpointID, target, m_GunRange))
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

// Retail: 0x062ea770
bool SystemManagerGunGroupManager::CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW const* target,
                                                           float rangeThreshold)
{
    if (target == nullptr || !IsWatcherLive(m_Owner->Watcher))
        return false;

    EquipStatus status{};
    if (m_Owner->OwnerObject()->GetEquipmentStatus(status, hardpointID) != 0)
        return false;
    if ((status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == 0 ||
        (status.Flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) != 0 ||
        (status.EquipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) == 0)
        return false;

    Vector targetPos;
    GetIfacePositionOrZero(&targetPos, target);

    CObject* obj = (CObject*)m_Owner->OwnerObject()->Cobject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        obj = nullptr;
    CEqObj const* const eqObj = static_cast<CEqObj*>(obj);
    CELauncher const* const launcher = CELauncher::Cast(eqObj->GetEquipManager().FindByID(hardpointID));
    if (launcher == nullptr)
        return false;

    Vector const barrelPos = launcher->GetBarrelPosWS(0);
    double const dx = (double)targetPos.x - barrelPos.x;
    double const dy = (double)targetPos.y - barrelPos.y;
    double const dz = (double)targetPos.z - barrelPos.z;
    double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);
    return dist < (double)rangeThreshold && !IsLineOfFireBlocked(target, hardpointID);
}

// Whether a ship or a solar is in the line of fire, nearer than the target.
bool SystemManagerGunGroupManager::IsObjectBeforeTarget(CELauncher const* launcher, IObjRW const* target) const
{
    CObject const* const targetObj = ObjectCast<CObject>(target->Cobject(), CObject::CLASS_OBJECT);
    Vector const barrelPos = launcher->GetBarrelPosWS(0);
    Vector const barrelDir = launcher->GetBarrelDirWS(0);

    Universe::ISystem const* const system = m_Owner->ObjectDB->GetZoneDB();
    StarSystemID const systemID = system->GetID();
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
        CObject const* const hitObj = hits[i].Object;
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
        return targetSq > hitSq;
    }

    return false;
}

// A new pair of target and gun counts as clear until the next query.
// Retail: 0x062ea450
bool SystemManagerGunGroupManager::IsLineOfFireBlocked(IObjRW const* target, unsigned short hardpointID)
{
    WorldObjectID const targetID = target->GetID();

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
        newSlot = LauncherFireCacheSlot();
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
    CELauncher const* const launcher =
        CELauncher::Cast(static_cast<CEqObj*>(own)->GetEquipManager().FindByID(hardpointID));
    if (launcher == nullptr)
        return slot.Blocked != 0;

    if (launcher->IsDestroyed())
        return slot.Blocked != 0;
    if (launcher->IsDisabled())
        return slot.Blocked != 0;

    slot.Blocked = IsObjectBeforeTarget(launcher, target) ? 1 : 0;
    return slot.Blocked != 0;
}

// Adds a random error to the aim point, except for a slow player.
// Retail: 0x062ea960
void SystemManagerGunGroupManager::ComputeLeadFirePosition(Vector* outPos, IObjRW const* target,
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

    Vector const& ownPos = sys->SelfTarget.Position();
    Vector dirVec;
    Vec3Assign(&dirVec, leadPos.x - ownPos.x, leadPos.y - ownPos.y, leadPos.z - ownPos.z);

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

    // Also true for NaN, from a negative accuracy power and a cone angle of 0.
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
// gun_target_point_switch_time seconds. They fire at loot and asteroids without spread and pauses.
// Retail: 0x062eac70
void SystemManagerGunGroupManager::FireGuns()
{
    SystemManager const* const sys = m_Owner;

    if ((sys->Targeting.GetAttackWeaponFlags() & JobStruct::ATTACK_WEAPON_GUNS) == 0)
        return;

    if (!IsWatcherLive(sys->Watcher))
        return;
    if (!IsWatcherLive(m_TargetWatcher))
        return;

    int count = 0;
    bool const forceAll = sys->DamageReactions.IsActive(DAMAGE_FIRE_GUNS);
    bool const lootOrAsteroid = IsTargetLootOrAsteroid();
    float const spreadAngle = lootOrAsteroid ? 0.0f : m_GunFireAccuracyConeAngle;

    IObjRW const* const target = CurrentTarget();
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
        GunGroupSlot const& slot = m_Guns[index];

        bool const ready = (slot.Phase >= 0.0f || !s_GunBurstPauses) && slot.FireTick != 0;
        if (!ready && !lootOrAsteroid && !forceAll)
            continue;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN || slot.AutoTurret != 0)
            continue;

        if (!CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_GunRange) && !forceAll)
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
        return;

    targetXform = CurrentTarget()->GetTransform();

    // Without a solution the guns aim at the target itself.
    IObjRW const* const positionSource = CurrentTarget();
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
}

// Not at loot and asteroids.
// Retail: 0x062eb070
void SystemManagerGunGroupManager::FireMissiles()
{
    if (!IsWatcherLive(m_TargetWatcher))
        return;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return;
    if (IsTargetLootOrAsteroid())
        return;

    unsigned const weaponFlags = (unsigned)sys->Targeting.GetAttackWeaponFlags();
    bool const forceFire =
        sys->DamageReactions.IsActive(DAMAGE_FIRE_MISSILES);

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        if (slot.Phase < 0.0f)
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
            if (m_CruiseHeldTime <= sys->PersonalityData.MissileParams.AntiCruiseMissilePreFireDelay)
                continue;

            Vector const& targetPos = CurrentTarget()->GetPosition();
            Vector const& ownPos = sys->SelfTarget.Position();
            double const dx = (double)targetPos.x - ownPos.x;
            double const dy = (double)targetPos.y - ownPos.y;
            double const dz = (double)targetPos.z - ownPos.z;
            double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);

            if (dist <= sys->PersonalityData.MissileParams.AntiCruiseMissileMinDistance)
                continue;
            if (dist >= sys->PersonalityData.MissileParams.AntiCruiseMissileMaxDistance)
                continue;
        }
        else
        {
            continue;
        }

        if (!CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_MissileLaunchRange))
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
}

// After damage the ship drops mines even without an enemy behind it, but only if it is fast enough.
// It drops none while its target is loot or an asteroid.
// Retail: 0x062eb390
void SystemManagerGunGroupManager::DropMines()
{
    if (!IsWatcherLive(m_TargetWatcher))
        return;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return;
    if (IsTargetLootOrAsteroid())
        return;

    bool const aggressive = sys->DamageReactions.IsActive(DAMAGE_DROP_MINES);
    Vector const velocity = sys->SelfTarget.Iface->GetVelocity();
    double const speed = std::sqrt(((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                                   (double)velocity.x * velocity.x);
    if (speed <= MINE_DROP_MIN_SPEED)
        return;

    if (!aggressive &&
        !sys->TargetList.HasHostileInMineCone(m_MineLaunchConeAngle, sys->PersonalityData.MineParams.MineLaunchRange))
        return;

    EquipStatus status{};
    if (m_MineDropperCount == 0)
        return;

    for (unsigned index = 0; index < (unsigned)m_MineDropperCount; ++index)
    {
        GunGroupSlot& slot = m_MineDroppers[index];

        if (!aggressive)
        {
            if (slot.Phase < 0.0f)
                continue;
            if (slot.FireTick == 0)
                continue;
        }

        m_Owner->OwnerObject()->GetEquipmentStatus(status, slot.HardpointID);
        if ((status.EquipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET))
            continue;

        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, nullptr, NO_SOURCE_CLIENT);
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }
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

    SystemManager const* src = sys;

    if (!sys->SelfTarget.Iface->IsPlayer() && sys->PersonalityData.FormationParams.LeaderMakesMeTougher != 0)
    {
        IObjRW const* const leader = sys->FormationLeaders.GetFormationLeader();
        if (leader != nullptr)
        {
            CObject const* const obj = leader->Cobject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            {
                IBehaviorManager const* const iface = ((CEqObj*)obj)->GetBehaviorInterface();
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
bool SystemManagerGunGroupManager::HasReadyWeaponSlot() const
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

    FireGuns();
    FireMissiles();
    DropMines();
    return true;
}

// Retail: 0x062ebb10
void CmDropperWatcher::SetActive(unsigned char newState)
{
    if (Active == newState)
        return;

    EquipStatus status{};

    unsigned short const* id = IDs;
    for (int index = 0; index < Count; ++index, ++id)
    {
        IObjRW const* const obj = Owner->OwnerObject();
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
    IObjRW const* const obj = Owner->OwnerObject();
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

    SystemManager const* const sys = Owner;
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

    if (Timer >= cmParams.CountermeasureUnactiveTime)
        return;

    IObjRW const* const obj = sys->OwnerObject();
    if (!obj->IsPlayer())
        SetActive(0);
}
