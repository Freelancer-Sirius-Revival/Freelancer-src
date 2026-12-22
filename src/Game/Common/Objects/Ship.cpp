// CShip: the ship game object, with AnimScriptRef and the helpers only ships use.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Solar.h"
#include "ObjectInternal.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"

#include "Common/IObjDB.h"
#include "Common/Constants.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/AnimDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <climits>
#include <cmath>
#include <cstdint>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "LaneAction.h"
#include "LaunchAction.h"

using CmnCobject::GetObjectDBSystemID;

bool CmnCobject::g_ExternalEquipmentUsesHold = false;

// Helpers local to this file.
namespace
{
    // All internal equipment.
    const int INTERNAL_EQUIP_MASK = EQUIP_TYPE_CARGO | EQUIP_TYPE_ENGINE | EQUIP_TYPE_POWER |
                                   EQUIP_TYPE_SCANNER | EQUIP_TYPE_TRACTOR | EQUIP_TYPE_REPAIR_DROID |
                                   EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE | EQUIP_TYPE_ARMOR;

    // All mounted equipment.
    const int HOLD_ALL_EQUIP_MASK = INTERNAL_EQUIP_MASK | EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX |
                                    EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                    EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER |
                                    EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;

    float s_HostileAttitude = -0.6f;

    // Metres per ring.
    float s_FollowRingRadius = 50.0f;
    const float FOLLOW_RING_DEPTH = 20.0f;

    bool s_CruiseCompensatesZoneDrag = true;

    const DecompExtended::Key SHIP_KEYS[] = {
        DecompExtended::Float("Targeting", "hostile_attitude", &s_HostileAttitude, -0.6f,
                            DecompExtended::SIDE_CLIENT, "attitude (-1 to 1)",
                            "Attitude towards the player at or below which an object counts as "
                            "an enemy for the closest, next and previous enemy target keys. "
                            "In multiplayer this gives the player enemy target keys that also pick "
                            "less hostile objects; servers that forbid it need their own check.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Follow", "ring_radius", &s_FollowRingRadius, 50.0f,
                            DecompExtended::SIDE_BOTH, "m per ring",
                            "Radial spacing between rings of followers around "
                            "the leader's axis. Each ring holds four ships. "
                            "Ring n has a radius of n times this value.")
            .AtLeast(0.0),
        DecompExtended::Bool("Cruise", "compensates_zone_drag", &s_CruiseCompensatesZoneDrag, true,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: the cruise force grows with a zone's drag_modifier, so cruise "
                           "speed is the same in every zone. Off: cruise is slower in zones of "
                           "higher drag."),
        DecompExtended::Bool("Cargo", "external_equipment_uses_hold",
                           &CmnCobject::g_ExternalEquipmentUsesHold, false,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: mounted external equipment (guns, shields, thrusters, lights, "
                           "...) takes its volume from the cargo hold. Loadouts that already "
                           "fill the hold can then exceed it."),
    };

    DecompExtended::Registration s_ShipKeysRegistration(SHIP_KEYS);

    int HoldWalkMask()
    {
        return CmnCobject::g_ExternalEquipmentUsesHold ? HOLD_ALL_EQUIP_MASK : INTERNAL_EQUIP_MASK;
    }

    // Metres around the ship in which a solar with an atmosphere is found.
    const float ATMOSPHERE_QUERY_RADIUS = 14000.0f;
} // namespace

// Constants local to this file.
namespace
{
    constexpr unsigned WATCHER_LIST_RESERVE = 16;

    constexpr int FOLLOWERS_PER_RING = 4;

    // For CSteering::GetAxisSteeringTorque.
    constexpr unsigned PITCH_AXIS = 0;
    constexpr unsigned YAW_AXIS = 1;
    constexpr unsigned ROLL_AXIS = 2;

    // Limits of the motion estimates. A target speed is at most TERMINAL_SPEED_CAP of the terminal
    // speed, and MIN_TARGET_SPEED if that is not positive.
    constexpr float TERMINAL_SPEED_CAP = 0.99f;
    constexpr double MIN_TARGET_SPEED = 0.01;
    constexpr float MAX_ESTIMATE_SECONDS = 1000.0f;
    constexpr float MIN_ESTIMATE_DRAG = 0.01f;
    constexpr double MIN_ESTIMATE_MASS = 0.01;
    constexpr float MIN_TERMINAL_SPEED_DRAG = 0.001f;
    constexpr float MIN_PROJECTION_DIVISOR = 0.01f;

    constexpr float NO_FOLLOWER_FORMATION_SPEED = 1.0e8f;

    constexpr float ENEMY_SEARCH_FAR = 1.0e9f;
    constexpr float ENEMY_SEARCH_NEAR = -1.0f;
} // namespace

// Retail: 0x062b0670
CShip::CShip()
    : CEqObj(CLASS_SHIP)
    , PhySys::CController()
{
    GroupID = 0;
    m_FormationSpeed = 0.0f;
    m_JumpedOut = 0;
    m_AtmosphereSolar = nullptr;
    m_GroupNameID = 0;
    m_SubTargetIndex = SUBOBJ_ID_NONE;
    FormationOffset = {0.0f, 0.0f, 0.0f};
    m_FollowOffset = {0.0f, 0.0f, 0.0f};
    m_Steering.SetOwner(this);
    m_NudgeEngine.SetOwner(this);
    m_StrafeEngine.SetOwner(this);
    m_Throttle = 0.0f;
    m_ThrustPower = 0.0f;
    m_MaxThrustPower = 0.0f;
    m_BayDoorCounter = 0;
    m_BayState = BAY_CLOSED;
    m_TradelaneSpeed = 0.0f;
    m_UsingTradelane = 0;
    m_IsPlayer = 0;
    m_AngularDragFactor = 1.0f;
    m_GunStatsDirty = 1;

    m_FormationFollowers.reserve(WATCHER_LIST_RESERVE);
    m_FollowFollowers.reserve(WATCHER_LIST_RESERVE);
    m_Targeters.reserve(WATCHER_LIST_RESERVE);
}

// Retail: 0x0629abd0
AnimScriptRef::~AnimScriptRef()
{
    Release();
}

void AnimScriptRef::Release()
{
    if (Index != NO_ANIM_SCRIPT)
    {
        DALib::g_Anim->StopPlayback(Index);
        DALib::g_Anim->DestroyScript(Index);
        Index = NO_ANIM_SCRIPT;
    }
}

// The actions end before the animations.
// Retail: 0x062b09b0
CShip::~CShip()
{
    m_Actions.Free();
    FlushAnimations();
}

// Collisions are off at first.
// Retail: 0x062b2850
void CShip::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    PhySys::CreateParms phy;
    _itoa((int)GetID(), phy.Name, PhySys::COLLISION_GROUP_NAME_RADIX);
    phy.Mass = GetArchetype()->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    phy.EnableCollisions = 0;
    if (GetArchetype()->HasRotationInertia)
    {
        phy.HasInertia = 1;
        phy.Inertia.x = GetArchetype()->RotationInertiaX;
        phy.Inertia.y = GetArchetype()->RotationInertiaY;
        phy.Inertia.z = GetArchetype()->RotationInertiaZ;
    }

    PhySys::BuildIVPReal(this, phy);

    if (BodyPtr == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CShip::init_physics(): Failed to create ivp_real for %s. Expect a crash.",
              __FILE__, __LINE__, GetArchetype()->DAArchetype.Value);
        return;
    }

    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, InverseRotateVector(m_Transform.rotation, angularVelocity));
}

// Retail: 0x062b2690
void CShip::Init(CreateParms const& parms)
{
    CEqObj::Init(parms);

    m_GroupNameID = parms.GroupNameID;
    m_UsingTradelane = parms.UsingTradelane;

    // The ship still has its old base id here.
    Universe::IBase* const base = Universe::GetBase(m_DockingBaseID);
    if (base != nullptr)
    {
        Universe::ISystem const* const system = GetObjectDatabase()->GetZoneDB();
        base->SetSystem(system->GetID());
    }

    EnableControllers();

    Archetype::CShipArchetype const* const shipArch = Shiparch();
    if (shipArch->BayDoorAnim.Value[0] != '\0')
    {
        unsigned long const playID = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->AnimIndex),
                                                             m_EngineInstanceID,
                                                             shipArch->BayDoorAnim.Value,
                                                             nullptr, nullptr);
        m_BayAnim.Index = (int)playID;
    }

    // A gun without ammunition is always active.
    EquipTraverser gunWalk(EQUIP_TYPE_GUN);
    for (CEGun* gun = CEGun::Cast(GetEquipManager().Traverse(gunWalk)); gun != nullptr;
         gun = CEGun::Cast(GetEquipManager().Traverse(gunWalk)))
    {
        Archetype::CProjectileArchetype const* const proj =
            gun->ProjectileArch();
        if (!proj->RequiresAmmo)
            gun->Activate(true);
    }

    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    for (CEquip* power = GetEquipManager().Traverse(powerWalk); power != nullptr;
         power = GetEquipManager().Traverse(powerWalk))
    {
        float const capacity = power->IsDestroyed()
            ? 0.0f : static_cast<Archetype::CPowerArchetype const*>(power->EquipArch())->ThrustCapacity;
        m_MaxThrustPower = (float)((double)capacity + m_MaxThrustPower);
    }
    m_ThrustPower = m_MaxThrustPower;

    m_Steering.Activate(true);
    m_NudgeEngine.Activate(true);

    m_DockingBaseID = parms.DockingBaseID;
    InitDockingPoints(parms.DockingBaseID);

    Reputation::Vibe::SetRank(GetVibe(), parms.Rank);

    m_IsPlayer = (GetOwnerPlayer() != 0) ? 1 : 0;
}

// Retail: 0x062b0c40
CEquip* CShip::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                           bool missionFlag)
{
    int const classType = (int)arch->GetClassType();
    if (classType == Archetype::A_CLASS_ENGINE)
        return new CEEngine(this, equipID, static_cast<Archetype::CEngineArchetype const*>(arch), missionFlag);
    if (classType == Archetype::A_CLASS_THRUSTER)
        return new CEThruster(this, equipID, static_cast<Archetype::CThrusterArchetype const*>(arch), missionFlag);
    if (classType == Archetype::A_CLASS_TRACTOR)
        return new CETractor(this, equipID, static_cast<Archetype::CTractorArchetype const*>(arch), missionFlag);
    return CEqObj::AllocEquip(equipID, arch, missionFlag);
}

// Also true while the engine charges.
// Retail: 0x062b1760
bool CShip::IsCruiseActive() const
{
    CEquip* equip = const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    CEEngine* engine = CEEngine::Cast(equip);
    if (engine == nullptr)
        return false;
    return engine->IsCruiseEngaged();
}

// Retail: 0x062b1790
bool CShip::IsUsingTradelane() const
{
    return m_UsingTradelane != 0;
}

// Retail: 0x062b5f70
unsigned CShip::GetName() const
{
    return (unsigned)GetArchetype()->IDsName;
}

// Retail: 0x062b1660
bool CShip::AnyThrustersOn() const
{
    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    CEquip const* equip = GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->IsActive())
            return true;
        equip = GetEquipManager().Traverse(walk);
    }
    return false;
}

// Retail: 0x062b1480
bool CShip::GetTgtLeadFirePos(Vector& outPos) const
{
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr)
    {
        IObjInspect const* const targetInspect = targetObj;
        return GetTgtLeadFirePos(targetInspect, outPos);
    }
    return GetTgtLeadFirePos(nullptr, outPos);
}

// Retail: 0x062b2300
unsigned short CShip::GetSubTarget() const
{
    return m_SubTargetIndex;
}

// Retail: 0x062b23c0
IObjRW* CShip::GetTarget() const
{
    return m_Target.Get();
}

// A ship keeps a list of the ships that target it.
// Retail: 0x062b23e0
void CShip::SetTarget(IObjRW* newTarget)
{
    if (m_Target.Get() == newTarget)
        return;

    IObjRW* const oldTarget = m_Target.Get();
    if (oldTarget != nullptr)
    {
        CObject* const oldObj = const_cast<CObject*>(oldTarget->Cobject());
        if (oldObj != nullptr && IsObjectClass(oldObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(oldObj)->NotifySetTarget(this, false);
    }

    if (newTarget != nullptr)
    {
        CObject* const newObj = const_cast<CObject*>(newTarget->Cobject());
        if (newObj != nullptr && IsObjectClass(newObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(newObj)->NotifySetTarget(this, true);
    }

    m_Target.Watch(newTarget);
}

// Retail: 0x062b1700
Vector CShip::GetNudgeVec() const
{
    return m_NudgeEngine.GetNudgeVec();
}

// Retail: 0x062b1740
StrafeDir CShip::GetStrafeDir() const
{
    return (StrafeDir)m_StrafeEngine.GetStrafe();
}

// Without the automatic turrets of an AI ship.
// Retail: 0x062b14f0
ShipGunStats const& CShip::GetGunStats() const
{
    if (m_GunStatsDirty == 0)
        return m_GunStats;

    m_GunStatsDirty = 0;
    m_GunStats.ActiveGunCount = 0;
    m_GunStats.AvgMuzzleVelocity = 0.0f;
    m_GunStats.MaxMunitionRange = 0.0f;
    m_GunStats.ActiveMissileCount = 0;
    m_GunStats.MaxActiveMissileRange = 0.0f;

    bool const playerShip = m_IsPlayer != 0;
    EquipTraverser walk(EQUIP_TYPE_GUN);
    for (CEquip const* equip = GetEquipManager().Traverse(walk);
         equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        if (!equip->IsFunctioning())
            continue;

        Archetype::CGunArchetype const* gunArch = static_cast<Archetype::CGunArchetype const*>(equip->EquipArch());
        if (!playerShip && gunArch->AutoTurret)
            continue;

        CEGun const* const gun = static_cast<CEGun const*>(equip);
        if (gun->MunitionArch()->Seeker == 0)
        {
            ++m_GunStats.ActiveGunCount;
            float const range = gun->GetMunitionRange();
            if (m_GunStats.MaxMunitionRange < range)
                m_GunStats.MaxMunitionRange = range;
            m_GunStats.AvgMuzzleVelocity += gunArch->MuzzleVelocity;
        }
        else
        {
            ++m_GunStats.ActiveMissileCount;
            float const range = gun->GetMunitionRange();
            if (m_GunStats.MaxActiveMissileRange < range)
                m_GunStats.MaxActiveMissileRange = range;
        }
    }

    if (m_GunStats.ActiveGunCount != 0)
        m_GunStats.AvgMuzzleVelocity /= (float)m_GunStats.ActiveGunCount;
    else
        m_GunStats.AvgMuzzleVelocity = 0.0f;

    return m_GunStats;
}

// Missiles count only if no gun is active.
// Retail: 0x062b14b0
bool CShip::GetFarthestActiveGunRange(float& outRange) const
{
    ShipGunStats const& stats = GetGunStats();
    if (stats.ActiveGunCount != 0)
    {
        outRange = stats.MaxMunitionRange;
        return true;
    }
    if (stats.ActiveMissileCount != 0)
    {
        outRange = stats.MaxActiveMissileRange;
        return true;
    }
    outRange = 0.0f;
    return false;
}

// Retail: 0x062b3040
double CShip::GetCargoHoldRemaining() const
{
    float used = 0.0f;
    EquipTraverser walk(HoldWalkMask());
    for (CEquip const* equip = GetEquipManager().Traverse(walk); equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        if (equip->GetType() == EQUIP_TYPE_CARGO)
            used = (float)((double)(static_cast<CECargo const*>(equip)->GetCount()) *
                                      equip->EquipArch()->Volume + used);
        else
            used = (float)((double)used + equip->EquipArch()->Volume);
    }

    float const hold = Shiparch()->HoldSize;
    if (used <= hold)
        return (double)hold - used;
    return 0.0f;
}

// Only the first stack counts. CARGO_LIMIT_UNLIMITED means no limit.
// Retail: 0x062b30f0
int CShip::GetRepairKitCapacityRemaining() const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->NanobotLimit;
    if (limit == Archetype::CARGO_LIMIT_UNLIMITED)
        return limit;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip const* equip = GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->GetClassType() == Archetype::A_CLASS_REPAIR_KIT)
        {
            int const count = (int)(static_cast<CECargo const*>(equip))->GetCount();
            if (count > limit)
                return 0;
            return limit - count;
        }
        equip = GetEquipManager().Traverse(walk);
    }
    return limit;
}

// Only the first stack counts.
// Retail: 0x062b3180
int CShip::GetShieldBatteryCapacityRemaining() const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->ShieldBatteryLimit;
    if (limit == Archetype::CARGO_LIMIT_UNLIMITED)
        return limit;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip const* equip = GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->GetClassType() == Archetype::A_CLASS_SHIELD_BATTERY)
        {
            int const count = (int)(static_cast<CECargo const*>(equip))->GetCount();
            if (count > limit)
                return 0;
            return limit - count;
        }
        equip = GetEquipManager().Traverse(walk);
    }
    return limit;
}

// Retail: 0x062b3210
int CShip::GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const
{
    return GetAmmoCapacityRemaining(arch->GetID());
}

// Only the first stack counts. -1 if the item is no ammunition.
// Retail: 0x062b3220
int CShip::GetAmmoCapacityRemaining(unsigned equipArchID) const
{
    int const limit = g_MaxPlayerAmmo;
    if (equipArchID == 0)
        return -1;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip const* equip = GetEquipManager().Traverse(walk); equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        if (equip->EquipArch()->Nickname.ID != equipArchID)
            continue;

        Archetype::AClassType const classType = equip->EquipArch()->GetClassType();
        if (classType != Archetype::A_CLASS_MUNITION &&
            classType != Archetype::A_CLASS_MINE &&
            classType != Archetype::A_CLASS_COUNTER_MEASURE)
            return -1;

        int const count = (int)(static_cast<CECargo const*>(equip))->GetCount();
        if (count > limit)
            return 0;
        return limit - count;
    }
    return limit;
}

// The space in the hold or the limit of the class, whichever is smaller.
// Retail: 0x062b32e0
int CShip::GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const
{
    // An item without volume takes no space.
    int spaceForType = INT_MAX;
    float const itemVolume = cargoArch->Volume;
    if (itemVolume > 0.0f)
    {
        float used = 0.0f;
        EquipTraverser walk(HoldWalkMask());
        for (CEquip const* equip = GetEquipManager().Traverse(walk); equip != nullptr;
             equip = GetEquipManager().Traverse(walk))
        {
            if (equip->GetType() == EQUIP_TYPE_CARGO)
                used = (float)((double)(static_cast<CECargo const*>(equip)->GetCount()) *
                                          equip->EquipArch()->Volume + used);
            else
                used = (float)((double)used + equip->EquipArch()->Volume);
        }

        double const hold = Shiparch()->HoldSize;
        double const remaining = (used <= hold) ? (hold - used) : 0.0;
        spaceForType = (int)std::floor(remaining / itemVolume);
    }

    switch (cargoArch->GetClassType())
    {
    case Archetype::A_CLASS_REPAIR_KIT:
    {
        int const kitRemaining = GetRepairKitCapacityRemaining();
        if (spaceForType < kitRemaining)
            return spaceForType;
        return kitRemaining;
    }
    case Archetype::A_CLASS_SHIELD_BATTERY:
    {
        int const batteryRemaining = GetShieldBatteryCapacityRemaining();
        if (spaceForType < batteryRemaining)
            return spaceForType;
        return batteryRemaining;
    }
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
    case Archetype::A_CLASS_COUNTER_MEASURE:
    {
        int const ammoRemaining = GetAmmoCapacityRemaining(cargoArch->Nickname.ID);
        if (spaceForType >= ammoRemaining)
            spaceForType = ammoRemaining;
        return spaceForType;
    }
    default:
        return spaceForType;
    }
}

// Retail: 0x062b3630
wchar_t const* CShip::GetPilotName() const
{
    wchar_t const* wideName = nullptr;
    FmtStr fmt1;
    FmtStr fmt2;
    Reputation::Vibe::GetName(this->GetVibe(), fmt1, fmt2, wideName);
    return wideName;
}

// Retail: 0x062b1a00
bool CShip::IsLaunching() const
{
    return m_Actions.Find("Launch") != nullptr;
}

// Retail: 0x062b1a20
bool CShip::IsJumping() const
{
    return m_Actions.Find("JumpIn") != nullptr;
}

// The attitude of the other object counts.
// Retail: 0x062b1b70
bool CShip::IsEnemy(IObjInspect* otherInspect)
{
    CObject const* const delegate = otherInspect->Cobject();
    if (delegate == nullptr)
        return false;
    if (!IsObjectClass(delegate, CObject::CLASS_EQ_OBJ))
        return false;

    int const thisVibeID = GetVibe();
    int const otherVibeID = static_cast<CEqObj const*>(delegate)->GetVibe();
    float attitude;
    VibeResult const result = Reputation::Vibe::AttitudeTowards(otherVibeID, thisVibeID, attitude);
    if (result != VIBE_RESULT_OK)
        return false;

    return attitude <= s_HostileAttitude;
}

// Without a group name the name of the affiliation.
// Retail: 0x062b2640
unsigned CShip::GetGroupName() const
{
    if (m_GroupNameID != 0)
        return m_GroupNameID;
    unsigned affiliation = 0;
    VibeResult const result = Reputation::Vibe::GetAffiliation(GetVibe(), affiliation, false);
    if (result == VIBE_RESULT_OK)
        return Reputation::GetName(affiliation);
    return 0;
}

// All ships in the list count, hostile or not.
// Retail: 0x062b24a0
int CShip::GetTargetedEnemyCount()
{
    int count = 0;
    for (SimpleWatcher const& watcher : m_Targeters)
    {
        if (watcher.Get() != nullptr)
            ++count;
    }
    return count;
}

// Retail: 0x062b4ee0
IObjRW* CShip::GetFollowLeader()
{
    return m_FollowLeader.Get();
}

// Retail: 0x062b4a90
int CShip::GetFormationFollowerCount()
{
    int count = 0;
    for (ObjRWWatcher const& watcher : m_FormationFollowers)
    {
        if (watcher.Get() != nullptr)
            ++count;
    }
    return count;
}

// Retail: 0x062b4ac0
int CShip::GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount)
{
    unsigned count = 0;
    for (ObjRWWatcher const& watcher : m_FormationFollowers)
    {
        IObjRW* const follower = watcher.Get();
        if (follower != nullptr)
        {
            if (count < maxCount)
                outFollowers[count] = follower;
            ++count;
        }
    }
    return (int)count;
}

// Retail: 0x062b4810
FormationRtype CShip::AddFormationFollower(IObjRW* follower)
{
    // Only a leader accepts followers.
    IObjRW* const leader = m_FormationLeader.Get();
    if (leader == nullptr)
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }
    if (leader->GetID() != GetID())
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }

    // An empty place is used first.
    bool placed = false;
    if (follower != nullptr)
    {
        for (ObjRWWatcher& watcher : m_FormationFollowers)
        {
            IObjRW* const existing = watcher.Get();
            if (existing == nullptr)
            {
                watcher.Watch(follower);
                placed = true;
                break;
            }
            if (existing->GetID() == follower->GetID())
            {
                placed = true;
                break;
            }
        }
    }

    if (!placed)
    {
        ObjRWWatcher const temp(follower);
        m_FormationFollowers.push_back(temp);
    }

    RecalculateFormationSpeed();
    return FORMATION_RTYPE_OK;
}

// Retail: 0x062b4d10
FormationRtype CShip::AddFollowFollower(IObjRW* follower)
{
    if (follower->GetID() == GetID())
        return FORMATION_RTYPE_SELF;

    for (ObjRWWatcher& watcher : m_FollowFollowers)
    {
        IObjRW* const existing = watcher.Get();
        if (existing == nullptr)
        {
            watcher.Watch(follower);
            return FORMATION_RTYPE_OK;
        }
        if (existing->GetID() == follower->GetID())
            return FORMATION_RTYPE_OK;
    }

    ObjRWWatcher const temp(follower);
    m_FollowFollowers.push_back(temp);
    return FORMATION_RTYPE_OK;
}

// A place in a ring of four behind this ship. An empty place keeps its number.
// Retail: 0x062b4f10
bool CShip::GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const
{
    if (inspect == nullptr)
        return false;

    int index = 1;
    std::vector<ObjRWWatcher>::const_iterator it = m_FollowFollowers.begin();
    for (; it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == inspect->GetID())
            break;
        ++index;
    }
    if (it == m_FollowFollowers.end())
        return false;

    int const slot = index - 1;
    int const ring = slot / FOLLOWERS_PER_RING + 1;
    int const quad = slot % FOLLOWERS_PER_RING;

    Vector offset;
    offset.x = (float)((double)s_FollowRingRadius * ring);
    offset.y = (float)((double)(0.0f) * ring);
    offset.z = (float)(ring * (double)FOLLOW_RING_DEPTH);

    double const angle = (double)quad * (double)PI_FLOAT * 0.5;
    float const angleRounded = (float)angle;
    float const cos = X87CosF(angle);
    float const sin = X87SinF((double)angleRounded);
    Matrix spin;
    spin.e[0][0] = cos;
    spin.e[0][1] = -sin;
    spin.e[0][2] = 0.0f;
    spin.e[1][0] = sin;
    spin.e[1][1] = cos;
    spin.e[1][2] = 0.0f;
    spin.e[2][0] = 0.0f;
    spin.e[2][1] = 0.0f;
    spin.e[2][2] = 1.0f;

    Vector rotated = RotateVector(spin, offset);
    outOffset.translation = rotated;

    Vector center;
    (void)GetPhysicalRadiusR(center);

    Matrix const orient = m_Transform.rotation;
    rotated = RotateVector(orient, outOffset.translation);

    outOffset.translation.x = (float)((double)rotated.x + center.x);
    outOffset.translation.y = (float)((double)rotated.y + center.y);
    outOffset.translation.z = (float)((double)rotated.z + center.z);
    outOffset.rotation = orient;
    return true;
}

// Retail: 0x062b1810
unsigned CShip::GetTradelaneEntranceRing()
{
    IAction* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return 0;
    CLaneAction const* const lane = static_cast<CLaneAction const*>(action);
    if (lane->GetEntranceRing() == nullptr)
        return 0;
    return lane->GetEntranceRing()->GetID();
}

// Retail: 0x062b1840
unsigned CShip::GetTradelaneExitRing()
{
    IAction* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return 0;
    CLaneAction const* const lane = static_cast<CLaneAction const*>(action);
    if (lane->GetLegStartXform().Ring == nullptr)
        return 0;
    return lane->GetLegStartXform().Ring->GetID();
}

// Retail: 0x062b17c0
float CShip::GetTradelaneSpeed()
{
    if (m_UsingTradelane != 0)
        return m_TradelaneSpeed;
    return 0.0f;
}

// Retail: 0x062b1960
int CShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                        IObjRW* tradelaneObj, bool midLane, float spawnOffset)
{
    // The ship is already at its start position, so spawnOffset must not move it again.
    (void)spawnOffset;
    m_UsingTradelane = 1;
    m_Actions.Add(new CLaneAction(entranceRing, secondRing, tradelaneObj, midLane));
    return 0;
}

// At full throttle.
// Retail: 0x062b2ff0
void CShip::AirlockIn(Vector const& pos, Matrix const& orient)
{
    // Moves the attached objects, too.
    m_Throttle = 1.0f;
    CEquip* engineEquip = const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr)
    {
        if (!engineEquip->IsActive())
        {
            engineEquip->Activate(true);
        }
    }
    BeamObject(pos, orient, false);
}

// Only the last request closes the bay and raises the shields.
// Retail: 0x062b2c10
float CShip::CloseBay()
{
    m_BayDoorCounter -= 1;
    if (m_BayDoorCounter != 0)
    {
        return DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
    }

    if (m_BayState != BAY_OPENING && m_BayState != BAY_OPEN)
        return 0.0f;
    if (m_BayAnim.Index == NO_ANIM_SCRIPT)
    {
        m_BayState = BAY_CLOSED;
        return 0.0f;
    }

    m_BayState = BAY_CLOSING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.Index, PLAY_FLAG_REVERSE, CHANNEL_TIME_RESUME, 1.0f,
                               0.0f, 1.0f, 1.0f, nullptr);
    AnimDB::Add(m_BayAnim.Index);
    float const result = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 0;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (CEquip* equip = GetEquipManager().Traverse(walk); equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        equip->Activate(true);
    }
    return result;
}

// Retail: 0x062b2d40
void CShip::JumpIn(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
{
    m_Actions.Add(new CJumpInAction(jumpObj, pos, orient, duration));

}

// The immersion scales the drag of the zone.
// Retail: 0x062b4540
void CShip::CollectForceComponents(float throttleVal, ThrustEquipType thrustType,
                                     float& outThrust, float& outLinearDrag) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    outThrust = 0.0f;
    outLinearDrag = 0.0f;

    if (thrustType == THRUST_EQUIP_ENGINE)
    {
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outThrust = (float)((double)(engine->GetThrust(throttleVal)) + outThrust);
            outLinearDrag = (float)((double)(engine->GetLinearDrag()) + outLinearDrag);
        }
    }
    else if (thrustType == THRUST_EQUIP_THRUSTER)
    {
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outThrust = (float)((double)(engine->GetThrust(throttleVal)) + outThrust);
            outLinearDrag = (float)((double)(engine->GetLinearDrag()) + outLinearDrag);
        }

        EquipTraverser trav(EQUIP_TYPE_THRUSTER);
        for (CEThruster const* thruster = CEThruster::Cast(GetEquipManager().Traverse(trav));
             thruster != nullptr;
             thruster = CEThruster::Cast(GetEquipManager().Traverse(trav)))
        {
            outThrust = (float)((double)(thruster->GetThrust()) + outThrust);
        }
    }
    else if (thrustType == THRUST_EQUIP_CRUISE)
    {
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outThrust = (float)((double)(engine->GetCruiseThrust(throttleVal)) + outThrust);
            outLinearDrag = (float)((double)(engine->GetCruiseDrag()) + outLinearDrag);
        }
    }
    else if (thrustType == THRUST_EQUIP_TRADELANE)
    {
        outThrust = (float)((double)throttleVal * shipArch->NudgeForce + outThrust);
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
            outLinearDrag = (float)((double)(engine->GetLinearDrag()) + outLinearDrag);
    }

    outLinearDrag = (float)((double)shipArch->LinearDrag + outLinearDrag);
    float const baseDrag = outLinearDrag;
    if (GetCurrentZone() != nullptr)
        outLinearDrag = (float)((double)(GetCurrentZone()->GetDragModifier()) * GetZoneImmersion() * baseDrag +
                                       outLinearDrag);
}

// Retail: 0x062b4700
void CShip::CollectAngularForceComponents(unsigned axis, float throttleVal,
                                             float& outTorque, float& outAngularDrag) const
{
    outTorque = m_Steering.GetAxisSteeringTorque(axis, throttleVal);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    if (axis == PITCH_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragX;
    else if (axis == YAW_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragY;
    else if (axis == ROLL_AXIS)
        outAngularDrag = m_AngularDragFactor * shipArch->AngularDragZ;
}

// With the full drag of the zone, whatever the immersion is.
// Retail: 0x062b3730
double CShip::GetLinearDrag() const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float totalDrag = shipArch->LinearDrag;

    CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
    if (engine != nullptr && engine->IsActive())
    {
        if (engine->IsCruiseEngaged())
            totalDrag = (float)((double)(engine->GetCruiseDrag()) + totalDrag);
        else
            totalDrag = (float)((double)(engine->GetLinearDrag()) + totalDrag);
    }

    if (s_CruiseCompensatesZoneDrag && GetCurrentZone() != nullptr)
        return (double)GetCurrentZone()->GetDragModifier() * totalDrag;

    return totalDrag;
}

// Retail: 0x062b37b0
Vector CShip::GetAngularDrag() const
{
    Vector outDrag;
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    outDrag.x = m_AngularDragFactor * shipArch->AngularDragX;
    outDrag.y = m_AngularDragFactor * shipArch->AngularDragY;
    outDrag.z = m_AngularDragFactor * shipArch->AngularDragZ;
    return outDrag;
}

// Under constant force and linear drag.
// Retail: 0x062b42f0
float CShip::GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float toSpeed) const
{
    if ((double)fromSpeed * toSpeed < 0.0)
        return 0.0f;
    if (fromSpeed < 0.0f)
        return 0.0f;
    if (toSpeed < 0.0f)
        return 0.0f;

    float const force = forceOverMass * mass;

    if (drag == 0.0f)
        return (float)(((double)toSpeed - fromSpeed) * ((double)mass / force));

    double const terminal = (double)force / drag;
    float const terminalF = (float)terminal;
    if (terminal > 0.0)
    {
        double const cap = (double)terminalF * TERMINAL_SPEED_CAP;
        if (toSpeed > cap)
            toSpeed = (float)cap;
    }
    else if (terminalF <= 0.0f)
    {
        if (toSpeed < MIN_TARGET_SPEED)
            toSpeed = (float)MIN_TARGET_SPEED;
    }

    double const gap = (double)fromSpeed - terminalF;
    if (gap == 0.0)
        return 0.0f;
    float const gapF = (float)gap;

    double const ratio = ((double)toSpeed - terminalF) / gapF;
    if (!(ratio > 0.0))
        return 0.0f;
    return (float)(-(std::log(ratio) * mass / drag));
}

// At most MAX_ESTIMATE_SECONDS.
// Retail: 0x062b4440
float CShip::GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float time) const
{
    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (time > MAX_ESTIMATE_SECONDS)
        time = MAX_ESTIMATE_SECONDS;

    double const terminal = (double)mass / drag * forceOverMass;
    double const decay = std::exp(-1.0 / mass * drag * time);
    return (float)(terminal * time + ((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag);
}

// Retail: 0x062b44f0
float CShip::GetInitialSpeedToCoastDistance(float speed, float mass, float drag) const
{
    if (speed <= 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    if (mass < 0.0f)
        return 0.0f;
    return (float)((double)speed / mass * drag);
}

// Retail: 0x0628f050
void CShip::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)eventSim;
    (void)coreList;
}

// Helpers local to this file.
namespace
{
// 0 without a body.
Vector ShipMomentOfInertia(CShip const* ship)
{
    if (ship->BodyPtr != nullptr)
        return PhySys::GetMomentOfInertia(ship);
    Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}
} // namespace

// Retail: 0x062b37f0
float CShip::GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                    ThrustEquipType thrustType) const
{
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (!(mass > MIN_ESTIMATE_MASS))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);
    return GetTimeToAccelerate(force / mass, mass, drag, fromSpeed, toSpeed);
}

// The yaw drag counts for both axes.
// Retail: 0x062b3ce0
float CShip::GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                              float fromAngVel, float toAngVel) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    float const yawAccel = m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;

    float const combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));
    float const combinedAccel = (float)(
        std::sqrt((double)yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    return GetTimeToAccelerate(combinedAccel, combinedInertia, drag, fromAngVel, toAngVel);
}

// Retail: 0x062b3db0
float CShip::GetTimeToAccelerateAngularly(float throttle, float fromAngVel, float toAngVel) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
    return GetTimeToAccelerate(rollAccel, inertia.z, drag, fromAngVel, toAngVel);
}

// At most MAX_ESTIMATE_SECONDS.
// Retail: 0x062b3900
float CShip::GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                    ThrustEquipType thrustType) const
{
    if (time < 0.0f)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    float const mass = GetMass();
    if (!(mass > MIN_ESTIMATE_MASS))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);

    // Rounds differently from the private overload.
    float const accel = force / mass;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)mass / drag * accel;
    double const decay = std::exp(-1.0 / mass * t * drag);
    return (float)(((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag + terminal * t);
}

// Retail: 0x062b3aa0
float CShip::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    // Rounds differently from the private overload.
    if (speed <= 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (!(mass > MIN_ESTIMATE_MASS))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(0.0f, stop ? THRUST_EQUIP_ENGINE : THRUST_EQUIP_NORMAL, force, drag);

    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    return (float)((double)drag / mass * speed);
}

// Retail: 0x062b3c30
float CShip::GetSpeed(float throttleVal, ThrustEquipType thrustType) const
{
    if (throttleVal > 1.0f)
        throttleVal = 1.0f;
    else if (throttleVal < -1.0f)
        throttleVal = -1.0f;

    if (!(GetMass() > MIN_ESTIMATE_MASS))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttleVal, thrustType, force, drag);
    if (!(drag > MIN_TERMINAL_SPEED_DRAG))
        return 0.0f;
    return force / drag;
}

// Can be below -1 but not above 1.
// Retail: 0x062b3b70
float CShip::GetProjectedThrottle(float speed, ThrustEquipType thrustType) const
{
    float direction = 1.0f;
    if (!(speed > 0.0f))
        direction = -1.0f;
    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(direction, thrustType, force, drag);

    if (!(drag >= 0.0f))
        return 0.0f;
    if (!(std::fabs((double)force) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    double const result = std::fabs((double)speed) * drag / force;
    if (!(result > 1.0))
        return (float)result;
    return 1.0f;
}

// Retail: 0x062b40e0
float CShip::GetProjectedAxisThrottleXY(float speed) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, 1.0f) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, 1.0f)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;
    double const combined = std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel);
    if (!(std::fabs(combined) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / (combined * inertia.y));
}

// Retail: 0x062b41b0
float CShip::GetProjectedAxisThrottleZ(float speed) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    double const rollAccel = (double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, 1.0f)) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
    if (!(std::fabs(rollAccel) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / ((double)inertia.z * rollAccel));
}

// Retail: 0x062b4250
float CShip::GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchSpeed = (float)((double)(m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle)) /
                                                ((double)m_AngularDragFactor * shipArch->AngularDragX));
    double const yawSpeed = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) /
                            ((double)m_AngularDragFactor * shipArch->AngularDragY);
    return (float)(std::sqrt(yawSpeed * yawSpeed + (double)pitchSpeed * pitchSpeed));
}

// Retail: 0x062b42c0
float CShip::GetAngularSpeedZ(float rollThrottle) const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    return (float)((double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, rollThrottle)) /
                              ((double)m_AngularDragFactor * shipArch->AngularDragZ));
}

// The yaw drag counts for both axes.
// Retail: 0x062b3e40
float CShip::GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                            float fromAngVel, float time) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->AngularDragY;
    float const combinedAccel = (float)(
        std::sqrt(yawAccel * yawAccel + (double)pitchAccel * pitchAccel));
    float const combinedInertia = (float)(
        std::sqrt((double)inertia.y * inertia.y + (double)inertia.x * inertia.x));

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)combinedAccel / drag * combinedInertia;
    double const decay = std::exp(-1.0 / combinedInertia * t * drag);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * combinedInertia)) / drag);
}

// Retail: 0x062b3fb0
float CShip::GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;

    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)fromAngVel;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)rollAccel / drag * inertia.z;
    double const decay = std::exp(-1.0 / inertia.z * drag * t);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * inertia.z)) / drag);
}

// Retail: 0x06287ba0
float CShip::GetMaxBankAngle() const
{
    return Shiparch()->MaxBankAngle;
}

// Retail: 0x06288270
float CShip::GetThrustPowerRatio() const
{
    if (m_MaxThrustPower <= 0.0f)
        return 0.0f;
    return m_ThrustPower / m_MaxThrustPower;
}

// The subtarget must still be a part of the target.
// Retail: 0x062b1190
void CShip::VerifyTarget()
{
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj == nullptr)
    {
        m_SubTargetIndex = SUBOBJ_ID_NONE;
        return;
    }
    if (m_SubTargetIndex == SUBOBJ_ID_NONE)
        return;

    long subInst = INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        subInst = static_cast<CEqObj const*>(obj)->SubObjIDToInst(m_SubTargetIndex);

    if (!IsDescendant(targetObj->GetIndex(), subInst))
        m_SubTargetIndex = SUBOBJ_ID_NONE;
}

// Without a solution the position of the target. True if the point is in range.
// Retail: 0x062b1290
bool CShip::GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const
{
    if (targetInspect == nullptr)
        return false;

    bool lead = false;
    ShipGunStats const& stats = GetGunStats();
    float rangeSq = 0.0f;

    if (stats.ActiveGunCount > 0)
    {
        Vector const targetVelocity = targetInspect->GetVelocity();
        Vector targetPos;
        if (targetInspect->GetSubObjCenterOfMass(m_SubTargetIndex, targetPos) != 0)
            targetPos = targetInspect->GetCenterOfMass();

        Vector relPos;
        relPos.x = (float)((double)targetPos.x - m_Transform.translation.x);
        relPos.y = (float)((double)targetPos.y - m_Transform.translation.y);
        relPos.z = (float)((double)targetPos.z - m_Transform.translation.z);
        Vector const shipVelocity = GetVelocity();
        Vector relVel;
        relVel.x = (float)((double)targetVelocity.x - shipVelocity.x);
        relVel.y = (float)((double)targetVelocity.y - shipVelocity.y);
        relVel.z = (float)((double)targetVelocity.z - shipVelocity.z);
        float time = 0.0f;

        if (CEGun::ComputeTimeToTgt(relPos, relVel, stats.AvgMuzzleVelocity, time))
        {
            float const leadZ = (float)((double)relVel.z * time);
            outPos.x = (float)((double)relVel.x * time + targetPos.x);
            outPos.y = (float)((double)relVel.y * time + targetPos.y);
            outPos.z = (float)((double)leadZ + targetPos.z);
            lead = true;
        }

        rangeSq = (float)((double)stats.MaxMunitionRange * stats.MaxMunitionRange);
    }
    else if (stats.ActiveMissileCount > 0)
    {
        rangeSq = (float)((double)stats.MaxActiveMissileRange * stats.MaxActiveMissileRange);
    }

    if (!lead)
        outPos = targetInspect->GetPosition();

    double const dx = (double)outPos.x - m_Transform.translation.x;
    double const dy = (double)outPos.y - m_Transform.translation.y;
    double const dz = (double)outPos.z - m_Transform.translation.z;
    double const distSq = dz * dz + dy * dy + dx * dx;
    return distSq < rangeSq;
}

// False if a follower is farther than maxDistance from its place.
// Retail: 0x062b4bf0
bool CShip::CheckFormationFollowerStatus(float maxDistance)
{
    for (ObjRWWatcher const& watcher : m_FormationFollowers)
    {
        IObjRW* const follower = watcher.Get();
        if (follower == nullptr)
            continue;

        Vector offset = {0.0f, 0.0f, 0.0f};
        follower->GetFormationOffset(offset);

        Vector const slot = TransformPoint(GetTransform(), offset);

        Vector const& followerPos = follower->GetPosition();
        double const dx = (double)followerPos.x - slot.x;
        double const dy = (double)followerPos.y - slot.y;
        double const dz = (double)followerPos.z - slot.z;
        double const s = dz * dz + dy * dy + dx * dx;

        // The distance comes from the fast inverse square root.
        float const sRounded = (float)s;
        int bits = BitCast<int>(sRounded);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        float const y = BitCast<float>(bits);
        double dist = (double)y * y;
        dist *= s;
        dist *= (double)(0.5f);
        dist = (double)(1.5f) - dist;
        dist *= y;
        dist *= s;

        if (dist > maxDistance)
            return false;
    }
    return true;
}

// Retail: 0x062b0dd0
void CShip::FlushAnimations()
{
    AnimDB::Rem(m_BayAnim.Index);
    if (m_BayAnim.Index != NO_ANIM_SCRIPT)
    {
        DALib::g_Anim->StopPlayback(m_BayAnim.Index);
        DALib::g_Anim->DestroyScript(m_BayAnim.Index);
        m_BayAnim.Index = NO_ANIM_SCRIPT;
    }

    CEqObj::FlushAnimations();
}

// Retail: 0x062b0d30
void CShip::DisableControllers()
{
    CEqObj::DisableControllers();
    m_Steering.DisableController();
    m_NudgeEngine.DisableController();
    m_StrafeEngine.DisableController();
    PhySys::CController::UnRegister(this);
}

// Retail: 0x062b0d80
void CShip::EnableControllers()
{
    CEqObj::EnableControllers();
    m_Steering.EnableController();
    m_NudgeEngine.EnableController();
    m_StrafeEngine.EnableController();
    PhySys::CController::Register(this, this);
}

// Helpers local to this file.
namespace
{
    CSolar* FindAtmosphereSolar(IObjDB* db, Vector const& position)
    {
        ISpatialPartition* const bucket = db->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket == nullptr)
            return nullptr;

        Geometry::Sphere query;
        query.center = position;
        query.radius = ATMOSPHERE_QUERY_RADIUS;
        SpatialQueryResult found;
        found.Capacity = sizeof(found.Items) / sizeof(found.Items[0]);
        found.Count = 0;
        if ((unsigned)bucket->QuerySphere(&query, &found) == 0)
            return nullptr;

        for (unsigned i = 0; i < found.Count; ++i)
        {
            IObjRW* const candidate = static_cast<IObjRW*>(found.Items[i]);
            CObject const* const obj = candidate->Cobject();
            CSolar* const solar = ObjectCast<CSolar>(const_cast<CObject*>(obj), CObject::CLASS_SOLAR);
            // An object of another class can have an archetype with a solar type.
            if (solar == nullptr)
                continue;
            if (solar->GetAtmosphereImmersion(position) > 0.0f)
                return solar;
        }
        return nullptr;
    }
} // namespace

// Retail: 0x062b0e30
int CShip::Update(float dt, unsigned flags)
{
    if ((flags & CObject::NO_ACTIONS) == 0)
        m_Actions.Update(dt);
    CSimple::UpdateZones();
    CEqObj::Update(dt, flags);

    if ((flags & CObject::NO_DYNAMICS) == 0)
    {
        PhySys::Wakeup(this);

        Archetype::CShipArchetype const* const shipArch = Shiparch();
        float drag = shipArch->LinearDrag;

        CEEngine* const engine =
            CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr && engine->IsActive())
        {
            double const engineDrag = engine->IsCruiseEngaged() ? engine->GetCruiseDrag()
                                                                 : engine->GetLinearDrag();
            drag = (float)(engineDrag + drag);
        }

        if (GetCurrentZone() != nullptr)
            drag = (float)((double)(GetCurrentZone()->GetDragModifier()) * drag);

        float const linearDamping = (float)((double)drag / GetMass());

        Vector angularDrag;
        angularDrag.x = (float)((double)m_AngularDragFactor * shipArch->AngularDragX);
        angularDrag.y = (float)((double)m_AngularDragFactor * shipArch->AngularDragY);
        angularDrag.z = (float)((double)m_AngularDragFactor * shipArch->AngularDragZ);

        Vector const momentOfInertia = PhySys::GetMomentOfInertia(this);
        Vector angularDamping;
        angularDamping.x = (float)((double)angularDrag.x / momentOfInertia.x);
        angularDamping.y = (float)((double)angularDrag.y / momentOfInertia.y);
        angularDamping.z = (float)((double)angularDrag.z / momentOfInertia.z);
        PhySys::SetDamping(this, linearDamping, angularDamping);
    }

    if (m_BayState == BAY_OPENING)
    {
        float const scriptDuration =
            DALib::g_Anim->GetScriptDuration(m_BayAnim.Index);
        float const storedDuration = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
        if (storedDuration >= scriptDuration)
            m_BayState = BAY_OPEN;
    }
    else if (m_BayState == BAY_CLOSING)
    {
        float const storedDuration = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
        if (storedDuration <= 0.0f)
            m_BayState = BAY_CLOSED;
    }

    m_AtmosphereSolar = nullptr;

    if (GetObjectDatabase() != nullptr && PhySys::GetCollisionState(this))
        m_AtmosphereSolar = FindAtmosphereSolar(GetObjectDatabase(), m_Transform.translation);

    if (m_Target.Get() == nullptr || m_Target.Get()->IsTargetable())
        return 0;

    CObject* const targetObj = const_cast<CObject*>(m_Target.Get()->Cobject());
    if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_SHIP))
        static_cast<CShip*>(targetObj)->NotifySetTarget(this, false);
    m_Target.Set(nullptr);
    m_SubTargetIndex = SUBOBJ_ID_NONE;

    return 0;
}

// Each call needs a CloseBay. The shields are down while the bay is open.
// Retail: 0x062b2aa0
double CShip::OpenBay()
{
    int const oldCounter = m_BayDoorCounter;
    m_BayDoorCounter = oldCounter + 1;
    if (oldCounter != 0)
    {
        float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
        float const script = DALib::g_Anim->GetScriptDuration(m_BayAnim.Index);
        return (double)script - stored;
    }

    if (m_BayState != BAY_CLOSING && m_BayState != BAY_CLOSED)
        return 0.0f;
    if (m_BayAnim.Index == NO_ANIM_SCRIPT)
    {
        m_BayState = BAY_OPEN;
        return 0.0f;
    }

    m_BayState = BAY_OPENING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.Index, 0, CHANNEL_TIME_RESUME, 1.0f,
                               0.0f, 1.0f, 1.0f, nullptr);
    AnimDB::Add(m_BayAnim.Index);
    float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
    float const script = DALib::g_Anim->GetScriptDuration(m_BayAnim.Index);
    float const result = (float)((double)script - stored);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 1;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (CEquip* equip = GetEquipManager().Traverse(walk); equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        equip->Activate(false);
    }
    return result;
}

// Only fighters and freighters count.
// Retail: 0x062b24d0
void CShip::NotifySetTarget(CShip* targetShip, bool isTarget)
{
    // targetShip is the ship that has or had this one as its target.
    if ((targetShip->m_TypeBits & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return;
    unsigned const targeterID = targetShip->GetID();

    if (isTarget)
    {
        for (SimpleWatcher& watcher : m_Targeters)
        {
            if (watcher.Get() == nullptr)
            {
                watcher.Watch(targetShip);
                return;
            }
        }
        SimpleWatcher const temp(targetShip);
        m_Targeters.push_back(temp);
        return;
    }

    for (SimpleWatcher& watcher : m_Targeters)
    {
        CSimple* const existing = watcher.Get();
        if (existing != nullptr && existing->GetID() == targeterID)
            watcher.Set(nullptr);
    }
}

// A manual launch can end in Start, so the action must be in the list before.
// Retail: 0x062b2a20
void CShip::Launch(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex)
{
    CLaunchAction* action = new CLaunchAction(dockObj, baseObj, dockPortIndex);
    m_Actions.Add(action);
    action->Start();
}

// Also switches the engine on, even for 0.
// Retail: 0x062b16c0
void CShip::SetThrottle(float throttleValue)
{
    m_Throttle = throttleValue;

    CEquip* engineEquip = const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr && !engineEquip->IsActive())
    {
        engineEquip->Activate(true);
    }
}

// Retail: 0x062b1730
void CShip::SetNudgeVec(Vector const& nudgeValue)
{
    m_NudgeEngine.SetNudgeVec(nudgeValue);
}

// Retail: 0x062b1750
void CShip::SetStrafeDir(StrafeDir strafeDirValue)
{
    m_StrafeEngine.SetStrafe((StrafeDir)strafeDirValue);
}

// Retail: 0x062b22f0
void CShip::SetSubTarget(unsigned short subTargetID)
{
    m_SubTargetIndex = subTargetID;
}

// Retail: 0x062b17a0
void CShip::UseTradelane(bool useTradelane)
{
    m_UsingTradelane = useTradelane ? 1 : 0;
}

// Retail: 0x062b17e0
void CShip::StopTradelane()
{
    IAction* lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;

    CLaneAction* laneAct = static_cast<CLaneAction*>(lane);
    m_UsingTradelane = 0;
    laneAct->Stop(true);
}

// The ships that follow this one get an exit event.
// Retail: 0x062b1870
void CShip::RequestExitTradelane()
{
    IAction* const lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;
    static_cast<CLaneAction*>(lane)->RequestExit();

    for (ObjRWWatcher const& watcher : m_FollowFollowers)
    {
        IObjRW* const followerRW = watcher.Get();
        if (followerRW == nullptr)
            continue;
        IBehaviorManager* const behMgr = GetBehaviorManager(followerRW);
        if (behMgr == nullptr)
            continue;

        BehaviorTradelaneEvent payload;
        payload.EnteringLane = 0;
        payload.ExitRequested = 1;
        payload.MidLane = 0;
        payload.SpawnOffset = 0.0f;
        payload.Field_0x08 = 0;
        payload.ShipID = GetID();
        payload.EntranceID = 0;
        payload.ExitID = 0;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "request_exit_tradelane");

        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
        event.Data = &payload;
        behMgr->OnEvent(&event);
    }
}

// Retail: 0x062b17b0
void CShip::SetTradelaneSpeed(float speed)
{
    m_TradelaneSpeed = speed;
}

// Retail: 0x062b4f00
Vector const& CShip::GetFollowOffset()
{
    return m_FollowOffset;
}

// Retail: 0x062b4ec0
void CShip::SetFollowOffset(Vector const& offset)
{
    m_FollowOffset.x = offset.x;
    m_FollowOffset.y = offset.y;
    m_FollowOffset.z = offset.z;
}

// Retail: 0x062b4e90
void CShip::SetFollowLeader(IObjRW* leader)
{
    m_FollowLeader.Watch(leader);
}

// The empty place keeps the numbers of the others.
// Retail: 0x062b4e20
FormationRtype CShip::RemoveFollowFollower(IObjRW* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (ObjRWWatcher& watcher : m_FollowFollowers)
    {
        IObjRW* const existing = watcher.Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            watcher.Set(nullptr);
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

// Retail: 0x062b49b0
FormationRtype CShip::RemoveFormationFollower(IObjRW* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (ObjRWWatcher& watcher : m_FormationFollowers)
    {
        IObjRW* const existing = watcher.Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            watcher.Set(nullptr);
            RecalculateFormationSpeed();
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

// The speed of the slowest follower.
// Retail: 0x062b4790
void CShip::RecalculateFormationSpeed()
{
    float minSpeed = NO_FOLLOWER_FORMATION_SPEED;
    for (ObjRWWatcher const& watcher : m_FormationFollowers)
    {
        IObjRW* const follower = watcher.Get();
        if (follower != nullptr)
        {
            float const speed = follower->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
            if (!(minSpeed < speed))
                minSpeed = speed;
        }
    }
    m_FormationSpeed = minSpeed;
}

// Helpers local to this file.
namespace
{
    bool IsHostileEqObj(IObjRW* object, int myVibe)
    {
        CObject const* const obj = object->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return false;
        int const theirVibe = static_cast<CEqObj const*>(obj)->GetVibe();
        int const ownVibe = myVibe;
        float attitude = 0.0f;
        if (Reputation::Vibe::AttitudeTowards(theirVibe, ownVibe, attitude) != VIBE_RESULT_OK)
            return false;
        return attitude <= s_HostileAttitude;
    }

    double RoundedDistance(Vector const& to, Vector const& from)
    {
        float const x = (float)((double)to.x - from.x);
        float const y = (float)((double)to.y - from.y);
        float const z = (float)((double)to.z - from.z);
        double const sum = (double)y * y + (double)z * z + (double)x * x;
        return sqrt(sum);
    }

    double UnroundedDistance(Vector const& to, Vector const& from)
    {
        double const dx = (double)to.x - from.x;
        double const dy = (double)to.y - from.y;
        double const dz = (double)to.z - from.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }
} // namespace

IObjRW* CShip::HostileScanCandidate(BaseWatcher const& entry)
{
    IObjRW* const candidate = WatchedObject(entry);
    if (candidate == nullptr || !IsHostileEqObj(candidate, GetVibe()) || candidate->IsDying())
        return nullptr;
    return candidate;
}

// After the farthest enemy comes the nearest.
// Retail: 0x062b1bf0
IObjRW* CShip::NextEnemy()
{
    IObjRW* best = nullptr;
    float minAbove = ENEMY_SEARCH_FAR;
    float currentDist = ENEMY_SEARCH_NEAR;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, GetVibe()))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_Transform.translation));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_Transform.translation);
            if (dist < minAbove && dist > currentDist)
            {
                minAbove = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    if (scanner == nullptr)
        return nullptr;
    float nearest = ENEMY_SEARCH_FAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_Transform.translation);
        if (dist < nearest)
        {
            nearest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// After the nearest enemy comes the farthest.
// Retail: 0x062b1f70
IObjRW* CShip::PreviousEnemy()
{
    IObjRW* best = nullptr;
    float maxBelow = ENEMY_SEARCH_NEAR;
    float currentDist = ENEMY_SEARCH_FAR;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, GetVibe()))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_Transform.translation));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_Transform.translation);
            if (dist > maxBelow && dist < currentDist)
            {
                maxBelow = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    if (scanner == nullptr)
        return nullptr;
    float farthest = ENEMY_SEARCH_NEAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_Transform.translation);
        if (dist > farthest)
        {
            farthest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// Retail: 0x062b1a40
IObjRW* CShip::NextTarget(bool reverse)
{
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nullptr;
    int const count = scanner->Scans.GetCount();
    if (count < 1)
        return nullptr;

    int current = -1;
    if (m_Target.Get() != nullptr)
    {
        for (int i = 0; i < count; ++i)
        {
            if (m_Target.Get() == WatchedObject(scanner->Scans.GetEntries()[i]))
            {
                current = i;
                break;
            }
        }
    }

    int const step = reverse ? -1 : 1;
    int index = current;
    for (int steps = 0; steps < count; ++steps)
    {
        index += step;
        if (index < 0)
            index = count - 1;
        else if (index >= count)
            index = 0;
        if (index < 0 || index >= count || index == current)
            continue;

        IObjRW* const candidate = WatchedObject(scanner->Scans.GetEntries()[index]);
        if (candidate == nullptr)
            continue;
        // A dynamic asteroid or an equipment object has no type.
        CObject const* const obj = candidate->Cobject();
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
        if (simple == nullptr)
            continue;
        if (simple->GetType() == 0 || simple->GetType() == OBJ_ASTEROID)
            continue;
        return WatchedObject(scanner->Scans.GetEntries()[index]);
    }
    return nullptr;
}

// The formation speed stays as it is.
// Retail: 0x062b4b10
bool CShip::LeavingSystemUpdate(unsigned& leavingObjID)
{

    bool found = false;

    for (ObjRWWatcher& watcher : m_FormationFollowers)
    {
        IObjRW* const follower = watcher.Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            found = true;
            watcher.Set(nullptr);
        }
    }

    for (ObjRWWatcher& watcher : m_FollowFollowers)
    {
        IObjRW* const follower = watcher.Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            watcher.Set(nullptr);
            found = true;
        }
    }

    for (SimpleWatcher& watcher : m_Targeters)
    {
        CSimple* const targeter = watcher.Get();
        if (targeter != nullptr && targeter->GetID() == leavingObjID)
        {
            watcher.Set(nullptr);
            found = true;
        }
    }

    return found;
}

// Retail: 0x06262d50
Archetype::CShipArchetype const* CShip::Shiparch() const
{
    return static_cast<Archetype::CShipArchetype const*>(GetArchetype());
}

float const CShip::JETTISON_CLEARANCE_TIME = 4.0f;

// Retail: 0x062b2310
long CShip::GetRenderableSubtarget() const
{
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj == nullptr || m_SubTargetIndex == SUBOBJ_ID_NONE)
        return INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return INVALID_INSTANCE_INDEX;
    return static_cast<CEqObj const*>(obj)->SubObjIDToInst(m_SubTargetIndex);
}
