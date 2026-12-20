// CShip: the ship game object, with AnimScriptRef and the helpers only ships use.
//
// Init builds the ship from its archetype; Update runs targeting and following, and Launch
// starts a ship from a dock.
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
#include "Math/X87Trig.h"   // x87 sin / cos (CShip::GenerateFollowOffset)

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
using CmnCobject::RotateWorldToObjectSpace;

bool CmnCobject::g_ExternalEquipmentUsesHold = false;

// Helpers local to this file.
namespace
{
    // CInternalEquip's family (EQUIP_TYPE_CARGO..EQUIP_TYPE_ARMOR).
    const int INTERNAL_EQUIP_MASK = EQUIP_TYPE_CARGO | EQUIP_TYPE_ENGINE | EQUIP_TYPE_POWER |
                                   EQUIP_TYPE_SCANNER | EQUIP_TYPE_TRACTOR | EQUIP_TYPE_REPAIR_DROID |
                                   EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE | EQUIP_TYPE_ARMOR;
    static_assert(INTERNAL_EQUIP_MASK == 0x1ff0000, "the 0x1ff0000 traverser mask");

    // INTERNAL_EQUIP_MASK and the external classes: every mounted item, the hold walk with
    // g_ExternalEquipmentUsesHold set.
    const int HOLD_ALL_EQUIP_MASK = INTERNAL_EQUIP_MASK | EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX |
                                    EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                    EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER |
                                    EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;
    static_assert(HOLD_ALL_EQUIP_MASK == 0x1ff1fe3, "the widened hold traverser mask");

    // An attitude at or below this makes the other object an enemy.
    float s_HostileAttitude = -0.6f;

    // A follower's place per formation ring: this far out from the leader's axis and this far
    // behind it, times the ring number.
    float s_FollowRingRadius = 50.0f;
    const float FOLLOW_RING_DEPTH = 20.0f;

    // The cruise force compensates the zone's drag modifier (CShip::GetLinearDrag).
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

    // The traverser mask of the hold sums.
    int HoldWalkMask()
    {
        return CmnCobject::g_ExternalEquipmentUsesHold ? HOLD_ALL_EQUIP_MASK : INTERNAL_EQUIP_MASK;
    }

    // The radius around the ship searched for a solar whose atmosphere holds it.
    const float ATMOSPHERE_QUERY_RADIUS = 14000.0f;
} // namespace

// Constants local to this file.
namespace
{
    // The capacity the follower and targeter lists reserve at construction.
    constexpr unsigned WATCHER_LIST_RESERVE = 16;

    // The ships one follow ring holds.
    constexpr int FOLLOWERS_PER_RING = 4;

    // The CSteering::GetAxisSteeringTorque axes.
    constexpr unsigned PITCH_AXIS = 0;
    constexpr unsigned YAW_AXIS = 1;
    constexpr unsigned ROLL_AXIS = 2;

    // The motion estimates: the share of terminal speed a target speed is capped at, the
    // target speed a non-positive terminal speed raises it to, the longest time integrated,
    // the drag and mass below which nothing is estimated, the drag GetSpeed needs, and the
    // force or acceleration the projected throttles need.
    constexpr float TERMINAL_SPEED_CAP = 0.99f;
    constexpr double MIN_TARGET_SPEED = 0.01;
    constexpr float MAX_ESTIMATE_SECONDS = 1000.0f;
    constexpr float MIN_ESTIMATE_DRAG = 0.01f;
    constexpr double MIN_ESTIMATE_MASS = 0.01;
    constexpr float MIN_TERMINAL_SPEED_DRAG = 0.001f;
    constexpr float MIN_PROJECTION_DIVISOR = 0.01f;

    // The formation speed with no live follower.
    constexpr float NO_FOLLOWER_FORMATION_SPEED = 1.0e8f;

    // The enemy searches start beyond every scanned distance and below every one.
    constexpr float ENEMY_SEARCH_FAR = 1.0e9f;
    constexpr float ENEMY_SEARCH_NEAR = -1.0f;
} // namespace


// Retail: 0x062b0670
CShip::CShip()
    : CEqObj(CLASS_SHIP)
    , PhySys::CController()
{
    // m_FormationLeader, m_FollowLeader and m_Target default-construct to zero.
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
    // m_GunStats is zeroed by its own member constructor.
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

// Stop playback before destroying the script and invalidate the handle for repeated calls.
void AnimScriptRef::Release()
{
    if (Index != -1)
    {
        DALib::g_Anim->StopPlayback(Index);
        DALib::g_Anim->DestroyScript(Index);
        Index = -1;
    }
}

// The base copy constructors run first, then the CShip fields are copied. The watcher vectors
// are copied exact-size with the watcher copy constructor, as std::vector does.
// Retail: 0x06287bb0
CShip::CShip(CShip const& other)
    : CEqObj(other)
    , PhySys::CController(other)
    // The CSteering / CNudgeEngine / CStrafeEngine copy constructors do not retarget
    // m_OwnerShip to this. ActionDB's implicit copy is a two-dword copy. m_FormationLeader
    // re-watches the other ship's leader.
    , m_FormationLeader(other.m_FormationLeader)
    , m_FormationFollowers(other.m_FormationFollowers)
    , m_FollowLeader(other.m_FollowLeader)
    , m_FollowFollowers(other.m_FollowFollowers)
    , m_Targeters(other.m_Targeters)
    , m_Target(other.m_Target)
    , m_BayAnim(other.m_BayAnim)
    , m_Steering(other.m_Steering)
    , m_NudgeEngine(other.m_NudgeEngine)
    , m_StrafeEngine(other.m_StrafeEngine)
    , m_Actions(other.m_Actions)
{
    GroupID = other.GroupID;
    FormationOffset = other.FormationOffset;
    m_FormationSpeed = other.m_FormationSpeed;
    m_FollowOffset = other.m_FollowOffset;
    m_JumpedOut = other.m_JumpedOut;
    m_AtmosphereSolar = other.m_AtmosphereSolar;
    m_GroupNameID = other.m_GroupNameID;
    m_SubTargetIndex = other.m_SubTargetIndex;

    m_Throttle = other.m_Throttle;
    m_ThrustPower = other.m_ThrustPower;
    m_MaxThrustPower = other.m_MaxThrustPower;
    m_BayDoorCounter = other.m_BayDoorCounter;
    m_BayState = other.m_BayState;
    m_TradelaneSpeed = other.m_TradelaneSpeed;
    m_UsingTradelane = other.m_UsingTradelane;
    m_IsPlayer = other.m_IsPlayer;
    m_AngularDragFactor = other.m_AngularDragFactor;
    m_GunStatsDirty = other.m_GunStatsDirty;
    m_GunStats = other.m_GunStats;
}

// Release active actions before stopping the bay and docking animations.
// Retail: 0x062b09b0
CShip::~CShip()
{
    // FlushAnimations is called by name, without virtual dispatch; the rest is member
    // destruction in reverse declaration order.
    m_Actions.Free();
    FlushAnimations();
}

// Build the ship with collisions disabled and convert the initial spin to object space.
// Retail: 0x062b2850
void CShip::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // Default dampings kept (unlike CGuided); collisions off; Name = _itoa(id, radix 24).
    PhySys::CreateParms phy;
    _itoa((int)GetID(), phy.Name, 0x18);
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
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

// After loading equipment, enable controllers, activate ammo-free guns and fill thrust power.
// Retail: 0x062b2690
void CShip::Init(CreateParms const& parms)
{
    CEqObj::Init(parms);

    m_GroupNameID = parms.GroupNameID;
    m_UsingTradelane = parms.UsingTradelane;

    // The lookup uses the existing base ID. The new ID is assigned after the equipment walks.
    Universe::IBase* const base = Universe::GetBase(m_DockingBaseID);
    if (base != nullptr)
    {
        Universe::ISystem const* const system = GetObjectDatabase()->GetZoneDB();
        base->SetSystem(system->GetID());
    }

    EnableControllers();

    // Bay door animation (only its first byte is tested).
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    if (shipArch->BayDoorAnim.Value[0] != '\0')
    {
        unsigned long const playID = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->AnimIndex),
                                                             m_EngineInstanceID,
                                                             shipArch->BayDoorAnim.Value,
                                                             nullptr, nullptr);
        m_BayAnim.Index = (int)playID;
    }

    // Guns that need no ammo start active. The walk ends at the first entry CEGun::Cast
    // rejects.
    EquipTraverser gunWalk(EQUIP_TYPE_GUN);
    for (CEGun* gun = CEGun::Cast(GetEquipManager().Traverse(gunWalk)); gun != nullptr;
         gun = CEGun::Cast(GetEquipManager().Traverse(gunWalk)))
    {
        Archetype::CProjectileArchetype const* const proj =
            gun->ProjectileArch();
        if (!proj->RequiresAmmo)
            gun->Activate(true);
    }

    // m_MaxThrustPower is not reset here; one float rounding per add.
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

// Use the first engine and count the charge phase as engaged.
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

// Notify the previous and new target ships before moving the watcher.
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

// Cache separate gun and missile statistics, omitting automatic turrets on AI ships.
// Retail: 0x062b14f0
ShipGunStats const& CShip::GetGunStats() const
{
    // Rebuilds the cache when m_GunStatsDirty is set.
    if (m_GunStatsDirty != 0)
    {
        m_GunStatsDirty = 0;
        m_GunStats.ActiveGunCount = 0;
        m_GunStats.AvgMuzzleVelocity = 0.0f;
        m_GunStats.MaxMunitionRange = 0.0f;
        m_GunStats.ActiveMissileCount = 0;
        m_GunStats.MaxActiveMissileRange = 0.0f;

        bool const playerShip = m_IsPlayer != 0;
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEquip const* equip = GetEquipManager().Traverse(walk);
        while (equip != nullptr)
        {
            // AI ships skip their auto-turret guns.
            if (equip->IsFunctioning())
            {
                Archetype::CGunArchetype const* gunArch = static_cast<Archetype::CGunArchetype const*>(equip->EquipArch());
                if (playerShip || !gunArch->AutoTurret)
                {
                    CEGun const* const gun = static_cast<CEGun const*>(equip);
                    // The munition's Seeker tells missiles from guns.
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
            }
            equip = GetEquipManager().Traverse(walk);
        }

        if (m_GunStats.ActiveGunCount != 0)
            m_GunStats.AvgMuzzleVelocity /= (float)m_GunStats.ActiveGunCount;
        else
            m_GunStats.AvgMuzzleVelocity = 0.0f;
    }

    return m_GunStats;
}

// Use missile range only when there are no active guns.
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

// Subtract stack volumes and the volume of each item counted by the hold settings.
// Retail: 0x062b3040
double CShip::GetCargoHoldRemaining() const
{
    // Cargo counts are widened as unsigned; one float rounding per add. HoldSize (no null
    // test); over-full or unordered gives 0, otherwise the remainder unrounded.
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

// Count only the first repair kit stack. A limit of -1 means unlimited.
// Retail: 0x062b30f0
int CShip::GetRepairKitCapacityRemaining() const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->NanobotLimit;
    if (limit == -1)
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

// Apply the shield battery limit to the first matching stack only.
// Retail: 0x062b3180
int CShip::GetShieldBatteryCapacityRemaining() const
{
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->ShieldBatteryLimit;
    if (limit == -1)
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

// Check the first matching stack. An absent nonzero ID leaves the full ammo limit available.
// Retail: 0x062b3220
int CShip::GetAmmoCapacityRemaining(unsigned equipArchID) const
{
    // The limit is g_MaxPlayerAmmo, read from the constants INI.
    // Only the first cargo stack with that id counts; a non-ammo class gives -1.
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

// Apply the cargo class limit even when item volume skips the hold calculation.
// Retail: 0x062b32e0
int CShip::GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const
{
    // A non-positive or unordered volume skips the hold step; the class limits still apply.
    int spaceForType = INT_MAX;
    float const itemVolume = cargoArch->Volume;
    if (itemVolume > 0.0f)
    {
        // Same sum as GetCargoHoldRemaining.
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

    // The smaller of the hold space and the class limit; the limit is computed again for the
    // return.
    switch (cargoArch->GetClassType())
    {
    case Archetype::A_CLASS_REPAIR_KIT:
    {
        int const kitRemaining = GetRepairKitCapacityRemaining();
        if (spaceForType < kitRemaining)
            return spaceForType;
        return GetRepairKitCapacityRemaining();
    }
    case Archetype::A_CLASS_SHIELD_BATTERY:
    {
        int const batteryRemaining = GetShieldBatteryCapacityRemaining();
        if (spaceForType < batteryRemaining)
            return spaceForType;
        return GetShieldBatteryCapacityRemaining();
    }
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
    case Archetype::A_CLASS_COUNTER_MEASURE:
        if (spaceForType >= GetAmmoCapacityRemaining(cargoArch->Nickname.ID))
            spaceForType = GetAmmoCapacityRemaining(cargoArch->Nickname.ID);
        return spaceForType;
    default:
        return spaceForType;
    }
}

// Retail: 0x062b3630
wchar_t const* CShip::GetPilotName() const
{
    // GetName's result is ignored; null when the lookup fails.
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

// Test the other object's attitude towards this ship.
// Retail: 0x062b1b70
bool CShip::IsEnemy(IObjInspect* otherInspect)
{
    // otherInspect is not null-tested (the client filters nulls).
    CObject const* const delegate = otherInspect->Cobject();
    if (delegate == nullptr)
        return false;
    if (!IsObjectClass(delegate, CObject::CLASS_EQ_OBJ))
        return false;

    int const thisVibeID = GetVibe();
    int const otherVibeID = static_cast<CEqObj const*>(delegate)->GetVibe();
    float attitude;
    int const result = Reputation::Vibe::AttitudeTowards(otherVibeID, thisVibeID, attitude);
    if (result != 0)
        return false;

    // Unordered is not an enemy.
    return attitude <= s_HostileAttitude;
}

// Use the affiliation name when the ship has no explicit group name.
// Retail: 0x062b2640
unsigned CShip::GetGroupName() const
{
    if (m_GroupNameID != 0)
        return m_GroupNameID;
    unsigned affiliation = 0;
    int result = Reputation::Vibe::GetAffiliation(GetVibe(), affiliation, false);
    if (result == 0)
        return Reputation::GetName(affiliation);
    return 0;
}

// Count live targeter slots, including duplicates, without checking hostility.
// Retail: 0x062b24a0
int CShip::GetTargetedEnemyCount()
{
    int count = 0;
    for (std::vector<SimpleWatcher>::const_iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        if (it->Get() != nullptr)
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
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        if (it->Get() != nullptr)
            ++count;
    }
    return count;
}

// Return the total live follower count even if the buffer holds only part of the list.
// Retail: 0x062b4ac0
int CShip::GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount)
{
    unsigned count = 0;
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr)
        {
            if (count < maxCount)
                outFollowers[count] = follower;
            ++count;
        }
    }
    return (int)count;
}

// Only the leader accepts followers. Refresh formation speed even for an existing follower.
// Retail: 0x062b4810
FormationRtype CShip::AddFormationFollower(IObjRW* follower)
{
    // Only a ship that is its own formation leader (compared by GetID) accepts followers.
    IObjRW* const leader = m_FormationLeader.Get();
    if (leader == nullptr)
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }
    if (leader->GetID() != GetID())
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }

    // The first cleared slot takes the follower; a live slot with the same GetID() means it
    // is already there. A null follower skips the walk and is appended as an empty watcher.
    bool placed = false;
    if (follower != nullptr)
    {
        for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
             it != m_FormationFollowers.end(); ++it)
        {
            IObjRW* const existing = it->Get();
            if (existing == nullptr)
            {
                it->Watch(follower);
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

// Reject self-following and use the first empty or matching slot.
// Retail: 0x062b4d10
FormationRtype CShip::AddFollowFollower(IObjRW* follower)
{
    // Same slot reuse as AddFormationFollower.
    if (follower->GetID() == GetID())
        return FORMATION_RTYPE_SELF;

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing == nullptr)
        {
            it->Watch(follower);
            return FORMATION_RTYPE_OK;
        }
        if (existing->GetID() == follower->GetID())
            return FORMATION_RTYPE_OK;
    }

    ObjRWWatcher const temp(follower);
    m_FollowFollowers.push_back(temp);
    return FORMATION_RTYPE_OK;
}

// Return the world pose for a slot in a four-ship ring. Vacancies count towards slot numbers.
// Retail: 0x062b4f10
bool CShip::GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const
{
    if (inspect == nullptr)
        return false;

    // GetID() is called once up front and the result dropped.
    (void)inspect->GetID();

    // Index counts every slot, cleared ones included, from 1.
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

    // Signed C division.
    int const slot = index - 1;
    int const ring = slot / FOLLOWERS_PER_RING + 1;
    int const quad = slot % FOLLOWERS_PER_RING;

    // Each product rounded once.
    Vector offset;
    offset.x = (float)((double)s_FollowRingRadius * ring);
    offset.y = (float)((double)(0.0f) * ring);
    offset.z = (float)(ring * (double)FOLLOW_RING_DEPTH);

    // angle = quad * pi (float) * 0.5 (double). The cosine takes the unrounded angle and the
    // sine the rounded one.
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

    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, spin, offset);
    outOffset.translation = rotated;

    // Only the centre is used.
    Vector center;
    (void)GetPhysicalRadiusR(center);

    Matrix const orient = m_Orientation;
    Acquire3DMathEngine()->TransformMatrix(rotated, orient, outOffset.translation);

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

// Report the last ring passed, starting with the entrance before the first hop.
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

// Mark the ship as travelling before the action takes control.
// Retail: 0x062b1960
int CShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                        IObjRW* tradelaneObj, bool midLane, float spawnOffset)
{
    // Spawn placement already applied the offset. The controller starts
    // from the ship's actual position, so applying it again would move it twice.
    (void)spawnOffset;
    m_UsingTradelane = 1;
    m_Actions.Add(new CLaneAction(entranceRing, secondRing, tradelaneObj, midLane));
    return 0;
}

// Restore full throttle before moving the ship and its attachments into the airlock pose.
// Retail: 0x062b2ff0
void CShip::AirlockIn(Vector const& pos, Matrix const& orient)
{
    // The last call, BeamObject (PhySys::BeamR), also moves every attached child.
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

// Only the last outstanding request can start the closing animation and reactivate shields.
// Retail: 0x062b2c10
float CShip::CloseBay()
{
    m_BayDoorCounter -= 1;
    if (m_BayDoorCounter != 0)
    {
        // Other open requests remain: the stored duration, unrounded. No test on the animation
        // or the handle.
        return DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
    }

    if (m_BayState != BAY_OPENING && m_BayState != BAY_OPEN)
        return 0.0f;
    if (m_BayAnim.Index == -1)
    {
        m_BayState = BAY_CLOSED;
        return 0.0f;
    }

    m_BayState = BAY_CLOSING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.Index, PLAY_FLAG_REVERSE, CHANNEL_TIME_RESUME, 1.0f,
                               nullptr, AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
    AnimDB::Add(m_BayAnim.Index);
    float const result = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 0;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    // Shields come back on when the bay closes.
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

// Return thrust and linear drag separately, applying zone immersion to the combined drag.
// Retail: 0x062b4540
void CShip::CollectForceComponents(float throttleVal, ThrustEquipType thrustType,
                                     float& outThrust, float& outLinearDrag) const
{
    // Every accumulation is rounded to float.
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
        // The thruster walk stops at the first entry CEThruster::Cast rejects.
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

    // The archetype's LinearDrag, then the zone's drag modifier times m_ZoneImmersion.
    outLinearDrag = (float)((double)shipArch->LinearDrag + outLinearDrag);
    float const baseDrag = outLinearDrag;
    if (GetCurrentZone() != nullptr)
        outLinearDrag = (float)((double)(GetCurrentZone()->GetDragModifier()) * GetZoneImmersion() * baseDrag +
                                       outLinearDrag);
}

// Return steering torque and angular drag for a single axis.
// Retail: 0x062b4700
void CShip::CollectAngularForceComponents(unsigned axis, float throttleVal,
                                             float& outTorque, float& outAngularDrag) const
{
    // Any other axis leaves outAngularDrag untouched.
    outTorque = m_Steering.GetAxisSteeringTorque(axis, throttleVal);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const dragX = m_AngularDragFactor * shipArch->AngularDragX;
    float const dragY = m_AngularDragFactor * shipArch->AngularDragY;
    float const dragZ = m_AngularDragFactor * shipArch->AngularDragZ;
    if (axis == PITCH_AXIS)
        outAngularDrag = dragX;
    else if (axis == YAW_AXIS)
        outAngularDrag = dragY;
    else if (axis == ROLL_AXIS)
        outAngularDrag = dragZ;
}

// Combine hull and active engine drag, optionally applying the full zone modifier.
// Retail: 0x062b3730
double CShip::GetLinearDrag() const
{
    // Returns double: the zone-scaled drag is left unrounded.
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

// Solve for elapsed time under constant force and linear drag, limiting the target speed.
// Retail: 0x062b42f0
float CShip::GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float toSpeed) const
{
    // double stands for the unrounded x87 value. Only an ordered "less than" returns 0; NaN
    // goes on.
    if ((double)fromSpeed * toSpeed < 0.0)
        return 0.0f;
    if (fromSpeed < 0.0f)
        return 0.0f;
    if (toSpeed < 0.0f)
        return 0.0f;

    float const force = forceOverMass * mass;

    // No zero test on force.
    if (drag == 0.0f)
        return (float)(((double)toSpeed - fromSpeed) * ((double)mass / force));

    // toSpeed is capped at TERMINAL_SPEED_CAP of terminal speed; with a non-positive terminal it
    // is raised to MIN_TARGET_SPEED.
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

    // The gap is tested unrounded and used rounded.
    double const gap = (double)fromSpeed - terminalF;
    if (gap == 0.0)
        return 0.0f;
    float const gapF = (float)gap;

    double const ratio = ((double)toSpeed - terminalF) / gapF;
    if (!(ratio > 0.0))
        return 0.0f;
    return (float)(-(std::log(ratio) * mass / drag));
}

// Integrate speed under linear drag for at most MAX_ESTIMATE_SECONDS.
// Retail: 0x062b4440
float CShip::GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float time) const
{
    // NaN passes every test. All on the x87 stack.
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

// Convert coasting distance to initial speed, dividing by mass before multiplying by drag.
// Retail: 0x062b44f0
float CShip::GetInitialSpeedToCoastDistance(float speed, float mass, float drag) const
{
    // NaN passes.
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
// CObject::GetMomentOfInertia, at the head of every CShip angular query.
Vector ShipMomentOfInertia(CShip const* ship)
{
    if (ship->BodyPtr != nullptr)
        return PhySys::GetMomentOfInertia(ship);
    Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}
} // namespace

// Clamp the throttle and speeds before solving with the selected propulsion and zone drag.
// Retail: 0x062b37f0
float CShip::GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                    ThrustEquipType thrustType) const
{
    // NaN passes the clamps.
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

// Combine pitch and yaw accelerations and inertia, using yaw drag for the time estimate.
// Retail: 0x062b3ce0
float CShip::GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                              float fromAngVel, float toAngVel) const
{
    // No archetype test, no zero-inertia guard. Pitch and yaw accelerations are
    // rounded to float; the combined sums and roots stay on the x87 stack until stored.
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

// The single throttle overload estimates roll time.
// Retail: 0x062b3db0
float CShip::GetTimeToAccelerateAngularly(float throttle, float fromAngVel, float toAngVel) const
{
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(ROLL_AXIS, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
    return GetTimeToAccelerate(rollAccel, inertia.z, drag, fromAngVel, toAngVel);
}

// Estimate travel at fixed throttle over at most MAX_ESTIMATE_SECONDS.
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

    // The private GetDistanceTravelled's steps, but the decay exponent's factor order and the
    // final sum order differ.
    float const accel = force / mass;
    if (time < 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    float const startSpeed = (fromSpeed < 0.0f) ? 0.0f : fromSpeed;
    double const t = (time > MAX_ESTIMATE_SECONDS) ? (double)MAX_ESTIMATE_SECONDS : (double)time;

    double const terminal = (double)mass / drag * accel;
    double const decay = std::exp(-1.0 / mass * t * drag);
    return (float)(((1.0 - decay) * ((startSpeed - terminal) * mass)) / drag + terminal * t);
}

// The stop flag includes engine drag in the coasting calculation.
// Retail: 0x062b3aa0
float CShip::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    // Not the private overload: here it is (drag / mass) * speed. NaN passes.
    if (speed <= 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (!(mass > MIN_ESTIMATE_MASS))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(0.0f, stop ? THRUST_EQUIP_ENGINE : THRUST_EQUIP_NORMAL, force, drag);

    if (speed <= 0.0f)
        return 0.0f;
    if (drag < MIN_ESTIMATE_DRAG)
        return 0.0f;
    if (mass < 0.0f)
        return 0.0f;
    return (float)((double)drag / mass * speed);
}

// Estimate terminal speed at the requested throttle from thrust and drag.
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

// Choose forward or reverse thrust from the requested speed. Cap only the upper bound at one.
// Retail: 0x062b3b70
float CShip::GetProjectedThrottle(float speed, ThrustEquipType thrustType) const
{
    // NaN returns 0 or the computed ratio.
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

// Use combined pitch and yaw acceleration with yaw inertia and drag.
// Retail: 0x062b40e0
float CShip::GetProjectedAxisThrottleXY(float speed) const
{
    // No archetype test, no zero-inertia guard. Pitch is rounded to float, yaw
    // is not.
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

// Estimate the roll throttle needed to maintain the requested angular speed.
// Retail: 0x062b41b0
float CShip::GetProjectedAxisThrottleZ(float speed) const
{
    // No archetype test, no zero-inertia guard; roll stays unrounded.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    double const rollAccel = (double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, 1.0f)) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->AngularDragZ;
    if (!(std::fabs(rollAccel) > (double)MIN_PROJECTION_DIVISOR))
        return 0.0f;
    return (float)((double)drag * speed / ((double)inertia.z * rollAccel));
}

// Combine pitch and yaw rates from the X and Y steering factors, respectively.
// Retail: 0x062b4250
float CShip::GetAngularSpeedXY(float pitchThrottle, float yawThrottle) const
{
    // No archetype test. Pitch is rounded to float, yaw is not.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchSpeed = (float)((double)(m_Steering.GetAxisSteeringTorque(PITCH_AXIS, pitchThrottle)) /
                                                ((double)m_AngularDragFactor * shipArch->AngularDragX));
    double const yawSpeed = (double)(m_Steering.GetAxisSteeringTorque(YAW_AXIS, yawThrottle)) /
                            ((double)m_AngularDragFactor * shipArch->AngularDragY);
    return (float)(std::sqrt(yawSpeed * yawSpeed + (double)pitchSpeed * pitchSpeed));
}

// Use the supplied factor on the roll axis.
// Retail: 0x062b42c0
float CShip::GetAngularSpeedZ(float rollThrottle) const
{
    // No archetype test.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    return (float)((double)(m_Steering.GetAxisSteeringTorque(ROLL_AXIS, rollThrottle)) /
                              ((double)m_AngularDragFactor * shipArch->AngularDragZ));
}

// Estimate combined pitch and yaw travel with yaw drag.
// Retail: 0x062b3e40
float CShip::GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                            float fromAngVel, float time) const
{
    // No archetype test, no zero-inertia guard. Pitch is rounded to float, yaw
    // is not; NaN passes the tests.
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

// The single throttle overload integrates roll about the Z axis.
// Retail: 0x062b3fb0
float CShip::GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const
{
    // No archetype test, no zero-inertia guard.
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

    // The decay exponent's factor order differs from the 4-parameter overload.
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

// Clear a subtarget when its instance leaves the watched target hierarchy.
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

    // Cobject() is fetched twice.
    long subInst = INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        CObject const* const eqObj = m_Target.Get()->Cobject();
        CEqObj const* const eq = ObjectCast<CEqObj>(eqObj, CObject::CLASS_EQ_OBJ);
        subInst = eq->SubObjIDToInst(m_SubTargetIndex);
    }

    if (!IsDescendant(m_Target.Get()->GetIndex(), subInst))
        m_SubTargetIndex = SUBOBJ_ID_NONE;
}

// Fall back to the target position without a lead. Return whether the aim point is in range.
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
        // Aim at the sub-target's centre of mass when GetSubObjCenterOfMass answers 0, else
        // the object's.
        Vector const targetVelocity = targetInspect->GetVelocity();
        Vector targetPos;
        if (targetInspect->GetSubObjCenterOfMass(m_SubTargetIndex, targetPos) != 0)
            targetPos = targetInspect->GetCenterOfMass();

        Vector relPos;
        relPos.x = (float)((double)targetPos.x - m_WorldPosition.x);
        relPos.y = (float)((double)targetPos.y - m_WorldPosition.y);
        relPos.z = (float)((double)targetPos.z - m_WorldPosition.z);
        Vector const shipVelocity = GetVelocity();
        Vector relVel;
        relVel.x = (float)((double)targetVelocity.x - shipVelocity.x);
        relVel.y = (float)((double)targetVelocity.y - shipVelocity.y);
        relVel.z = (float)((double)targetVelocity.z - shipVelocity.z);
        float time = 0.0f;

        // x87: x and y round once, z rounds the product first.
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

    // In range only when strictly below (sum order dz, dy, dx).
    double const dx = (double)outPos.x - m_WorldPosition.x;
    double const dy = (double)outPos.y - m_WorldPosition.y;
    double const dz = (double)outPos.z - m_WorldPosition.z;
    double const distSq = dz * dz + dy * dy + dx * dx;
    return distSq < rangeSq;
}

// Check each live follower against its own formation slot in world space.
// Retail: 0x062b4bf0
bool CShip::CheckFormationFollowerStatus(float maxDistance)
{
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr)
            continue;

        Vector offset = {0.0f, 0.0f, 0.0f};
        follower->GetFormationOffset(offset);

        // The orientation and position read as one Transform.
        Vector slot;
        Acquire3DMathEngine()->TransformXform(slot, GetTransform(), offset);

        Vector const& followerPos = follower->GetPosition();
        double const dx = (double)followerPos.x - slot.x;
        double const dy = (double)followerPos.y - slot.y;
        double const dz = (double)followerPos.z - slot.z;
        double const s = dz * dz + dy * dy + dx * dx;

        // Approximate distance: the fast inverse square root of s rounded to float, one Newton
        // step against the unrounded s, times s.
        float const sRounded = (float)s;
        int bits = BitCast<int>(sRounded);
        bits = 0x5f3759df - (bits >> 1);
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

// Remove the bay playback before releasing the docking scripts.
// Retail: 0x062b0dd0
void CShip::FlushAnimations()
{
    // AnimDB::Rem runs even for a -1 handle.
    AnimDB::Rem(m_BayAnim.Index);
    if (m_BayAnim.Index != -1)
    {
        DALib::g_Anim->StopPlayback(m_BayAnim.Index);
        DALib::g_Anim->DestroyScript(m_BayAnim.Index);
        m_BayAnim.Index = -1;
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

// ============================================================================
// CShip::Update
// ============================================================================

// Run actions and zone checks before equipment, then update damping, bay state and targeting.
// Retail: 0x062b0e30
int CShip::Update(float dt, unsigned flags)
{
    // Always returns 0; CEqObj::Update's result is dropped.
    if ((flags & CObject::NO_ACTIONS) == 0)
        m_Actions.Update(dt);
    CSimple::UpdateZones(dt, flags);
    CEqObj::Update(dt, flags);

    if ((flags & CObject::NO_DYNAMICS) == 0)
    {
        PhySys::Wakeup(this);

        Archetype::CShipArchetype const* const shipArch = Shiparch();
        float drag = shipArch->LinearDrag;

        // GetCruiseDrag leaves its sum unrounded on the x87 stack, so the engine drag is double.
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

        // No zero test on the mass.
        float const linearDamping = (float)((double)drag / GetMass());

        Vector angularDrag;
        angularDrag.x = (float)((double)m_AngularDragFactor * shipArch->AngularDragX);
        angularDrag.y = (float)((double)m_AngularDragFactor * shipArch->AngularDragY);
        angularDrag.z = (float)((double)m_AngularDragFactor * shipArch->AngularDragZ);

        // No zero test on the inertia.
        Vector const momentOfInertia = PhySys::GetMomentOfInertia(this);
        Vector angularDamping;
        angularDamping.x = (float)((double)angularDrag.x / momentOfInertia.x);
        angularDamping.y = (float)((double)angularDrag.y / momentOfInertia.y);
        angularDamping.z = (float)((double)angularDrag.z / momentOfInertia.z);
        PhySys::SetDamping(this, linearDamping, angularDamping);
    }

    // Bay door animation: opening becomes open when the stored duration reaches the script's
    // (unordered keeps opening); closing becomes closed at <= 0.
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

    // The atmosphere the ship is inside: the solar bucket, QuerySphere with
    // ATMOSPHERE_QUERY_RADIUS.
    m_AtmosphereSolar = nullptr;

    if (GetObjectDatabase() != nullptr && PhySys::GetCollisionState(this))
    {
        ISpatialPartition* const bucket = GetObjectDatabase()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere query;
            query.center = m_WorldPosition;
            query.radius = ATMOSPHERE_QUERY_RADIUS;
            SpatialQueryResult found;
            found.Capacity = sizeof(found.Items) / sizeof(found.Items[0]);
            found.Count = 0;
            if ((unsigned)bucket->QuerySphere(&query, &found) != 0)
            {
                for (unsigned i = 0; i < found.Count; ++i)
                {
                    IObjRW* const candidate = static_cast<IObjRW*>(found.Items[i]);
                    CObject const* const obj = candidate->Cobject();
                    CSolar* const solar = ObjectCast<CSolar>(const_cast<CObject*>(obj), CObject::CLASS_SOLAR);
                    // The bucket goes by type bits; an object of another class whose archetype
                    // has a solar type has no atmosphere.
                    if (solar == nullptr)
                        continue;
                    if (solar->GetAtmosphereImmersion(m_WorldPosition) > 0.0f)
                    {
                        m_AtmosphereSolar = solar;
                        break;
                    }
                }
            }
        }
    }

    // A target that is no longer targetable is dropped.
    if (m_Target.Get() == nullptr || m_Target.Get()->IsTargetable())
        return 0;

    if (m_Target.Get() != nullptr)
    {
        CObject* const targetObj = const_cast<CObject*>(m_Target.Get()->Cobject());
        if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(targetObj)->NotifySetTarget(this, false);
        m_Target.Set(nullptr);
    }
    m_SubTargetIndex = SUBOBJ_ID_NONE;

    return 0;
}

// ============================================================================
// CShip::OpenBay
// ============================================================================

// Count open requests and return seconds until fully open. Animated opening lowers shields.
// Retail: 0x062b2aa0
double CShip::OpenBay()
{
    int const oldCounter = m_BayDoorCounter;
    m_BayDoorCounter = oldCounter + 1;
    if (oldCounter != 0)
    {
        // Already requested: script - stored (stored fetched first), returned unrounded. No
        // test on the animation or the handle.
        float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
        float const script = DALib::g_Anim->GetScriptDuration(m_BayAnim.Index);
        return (double)script - stored;
    }

    if (m_BayState != BAY_CLOSING && m_BayState != BAY_CLOSED)
        return 0.0f;
    if (m_BayAnim.Index == -1)
    {
        m_BayState = BAY_OPEN;
        return 0.0f;
    }

    m_BayState = BAY_OPENING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.Index, 0, CHANNEL_TIME_RESUME, 1.0f,
                               nullptr, AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
    AnimDB::Add(m_BayAnim.Index);
    float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.Index);
    float const script = DALib::g_Anim->GetScriptDuration(m_BayAnim.Index);
    float const result = (float)((double)script - stored);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 1;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    // Shields go down while the bay is open.
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (CEquip* equip = GetEquipManager().Traverse(walk); equip != nullptr;
         equip = GetEquipManager().Traverse(walk))
    {
        equip->Activate(false);
    }
    return result;
}

// ============================================================================
// CShip::NotifySetTarget
// ============================================================================

// Track fighters and freighters targeting this ship. Removal clears all matching slots.
// Retail: 0x062b24d0
void CShip::NotifySetTarget(CShip* targetShip, bool isTarget)
{
    // targetShip is the ship that started or stopped targeting this one.
    if ((targetShip->m_TypeBits & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return;
    unsigned const targeterID = targetShip->GetID();

    if (isTarget)
    {
        // The first cleared slot takes the targeter. No duplicate check.
        for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
        {
            if (it->Get() == nullptr)
            {
                it->Watch(targetShip);
                return;
            }
        }
        SimpleWatcher const temp(targetShip);
        m_Targeters.push_back(temp);
        return;
    }

    // Every slot with the targeter's id is cleared.
    for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        CSimple* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == targeterID)
            it->Set(nullptr);
    }
}

// ============================================================================
// CShip::Launch
// ============================================================================

// Register the action before starting it. A manual launch can finish during Start.
// Retail: 0x062b2a20
void CShip::Launch(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex)
{
    // The bay fields are not touched here.
    CLaunchAction* action = new CLaunchAction(dockObj, baseObj, dockPortIndex);
    m_Actions.Add(action);
    // Called unconditionally.
    action->Start();
}

// Always 0.
// Retail: 0x0632ed40
int CShip::GetStatus(char* param1, int param2) const
{
    (void)param1;
    (void)param2;
    return 0;
}

// ============================================================================
// CShip setters
// ============================================================================

// Setting any throttle, including zero, also activates an inactive engine.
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


// ============================================================================
// CShip tradelane methods
// ============================================================================

// Retail: 0x062b17a0
void CShip::UseTradelane(bool useTradelane)
{
    m_UsingTradelane = useTradelane ? 1 : 0;
}

// Stop the lane controller without dispatching a second stop request.
// Retail: 0x062b17e0
void CShip::StopTradelane()
{
    // No lane action, nothing to stop.
    IAction* lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;

    // IAction is CLaneAction's second base, after PhySys::CController.
    CLaneAction* laneAct = static_cast<CLaneAction*>(lane);
    m_UsingTradelane = 0;
    laneAct->Stop(true);
}

// Ask the controller to leave the lane and send an exit event to each following ship.
// Retail: 0x062b1870
void CShip::RequestExitTradelane()
{
    // No lane action, no exit request.
    IAction* const lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;
    static_cast<CLaneAction*>(lane)->RequestExit();

    for (std::vector<ObjRWWatcher>::const_iterator it = m_FollowFollowers.begin(); it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const followerRW = it->Get();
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

// ============================================================================
// CShip formation methods
// ============================================================================

// Retail: 0x062b4e90
void CShip::SetFollowLeader(IObjRW* leader)
{
    m_FollowLeader.Watch(leader);
}

// Clear the matching watcher while preserving slot numbers for the remaining followers.
// Retail: 0x062b4e20
FormationRtype CShip::RemoveFollowFollower(IObjRW* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            it->Set(nullptr);
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

// Recalculate formation speed after clearing the first matching slot.
// Retail: 0x062b49b0
FormationRtype CShip::RemoveFormationFollower(IObjRW* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            it->Set(nullptr);
            RecalculateFormationSpeed();
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

// Limit the formation to the slowest live follower at full engine throttle.
// Retail: 0x062b4790
void CShip::RecalculateFormationSpeed()
{
    // The slowest follower's GetSpeed (any class); an unordered speed replaces the minimum.
    float minSpeed = NO_FOLLOWER_FORMATION_SPEED;
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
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
    // The candidate test NextEnemy / PreviousEnemy inline: a CEqObj whose attitude towards the
    // ship is <= s_HostileAttitude (unordered fails).
    bool IsHostileEqObj(IObjRW* object, int myVibe)
    {
        CObject const* const obj = object->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return false;
        int const theirVibe = static_cast<CEqObj const*>(obj)->GetVibe();
        int const ownVibe = myVibe;
        float attitude = 0.0f;
        if (Reputation::Vibe::AttitudeTowards(theirVibe, ownVibe, attitude) != 0)
            return false;
        return attitude <= s_HostileAttitude;
    }

    // Each difference rounded to float, then the root of (y, z, x) unrounded.
    double RoundedDistance(Vector const& to, Vector const& from)
    {
        float const x = (float)((double)to.x - from.x);
        float const y = (float)((double)to.y - from.y);
        float const z = (float)((double)to.z - from.z);
        double const sum = (double)y * y + (double)z * z + (double)x * x;
        return sqrt(sum);
    }

    // The second passes keep the differences unrounded; sum order (x, z, y).
    double UnroundedDistance(Vector const& to, Vector const& from)
    {
        double const dx = (double)to.x - from.x;
        double const dy = (double)to.y - from.y;
        double const dz = (double)to.z - from.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }
} // namespace

// The candidate test of NextEnemy and PreviousEnemy: the object the scanner slot watches,
// when it is a CEqObj hostile to the ship (IsHostileEqObj) and not dying.
IObjRW* CShip::HostileScanCandidate(BaseWatcher const& entry)
{
    IObjRW* const candidate = WatchedObject(entry);
    if (candidate == nullptr || !IsHostileEqObj(candidate, GetVibe()) || candidate->IsDying())
        return nullptr;
    return candidate;
}

// Select the next more distant hostile contact, wrapping to the nearest.
// Retail: 0x062b1bf0
IObjRW* CShip::NextEnemy()
{
    IObjRW* best = nullptr;
    float minAbove = ENEMY_SEARCH_FAR;
    float currentDist = ENEMY_SEARCH_NEAR;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, GetVibe()))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_WorldPosition));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_WorldPosition);
            if (dist < minAbove && dist > currentDist)
            {
                minAbove = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    // A ship without a scanner has scanned nothing.
    if (scanner == nullptr)
        return nullptr;
    float nearest = ENEMY_SEARCH_FAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_WorldPosition);
        if (dist < nearest)
        {
            nearest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// Select the next closer hostile contact, wrapping to the farthest.
// Retail: 0x062b1f70
IObjRW* CShip::PreviousEnemy()
{
    IObjRW* best = nullptr;
    float maxBelow = ENEMY_SEARCH_NEAR;
    float currentDist = ENEMY_SEARCH_FAR;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, GetVibe()))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_WorldPosition));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
            if (candidate == nullptr)
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_WorldPosition);
            if (dist > maxBelow && dist < currentDist)
            {
                maxBelow = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    // A ship without a scanner has scanned nothing.
    if (scanner == nullptr)
        return nullptr;
    float farthest = ENEMY_SEARCH_NEAR;
    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        IObjRW* const candidate = HostileScanCandidate(scanner->Scans.GetEntries()[i]);
        if (candidate == nullptr)
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_WorldPosition);
        if (dist > farthest)
        {
            farthest = (float)dist;
            best = candidate;
        }
    }
    return best;
}

// Cycle through scanner order in either direction, skipping the current slot and asteroids.
// Retail: 0x062b1a40
IObjRW* CShip::NextTarget(bool reverse)
{
    // The FindFirst result is used as a CEScanner without a cast check.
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

    // count wrapping steps; skips the current slot, empty slots and objects with m_TypeBits 0
    // or OBJ_ASTEROID.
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
        // An object that is no CSimple (a dynamic asteroid or equipment object) has no type
        // bits and is skipped.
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

// Clear every matching follower and targeter slot without recalculating formation speed.
// Retail: 0x062b4b10
bool CShip::LeavingSystemUpdate(unsigned& leavingObjID)
{

    bool found = false;

    for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            found = true;
            it->Set(nullptr);
        }
    }

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            it->Set(nullptr);
            found = true;
        }
    }

    // Targeters by CSimple id.
    for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        CSimple* const targeter = it->Get();
        if (targeter != nullptr && targeter->GetID() == leavingObjID)
        {
            it->Set(nullptr);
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

// ============================================================================
// CShip::GetRenderableSubtarget
// ============================================================================

// Resolve the selected subtarget to an engine instance, INVALID_INSTANCE_INDEX if unavailable.
// Retail: 0x062b2310
long CShip::GetRenderableSubtarget() const
{
    // Cobject() is fetched twice.
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj == nullptr || m_SubTargetIndex == SUBOBJ_ID_NONE)
        return INVALID_INSTANCE_INDEX;
    CObject const* const obj = targetObj->Cobject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return INVALID_INSTANCE_INDEX;
    CObject const* const eqObj = m_Target.Get()->Cobject();
    CEqObj const* const eq = ObjectCast<CEqObj>(eqObj, CObject::CLASS_EQ_OBJ);
    return eq->SubObjIDToInst(m_SubTargetIndex);
}
