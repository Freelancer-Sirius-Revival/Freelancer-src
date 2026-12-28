// CShip: the ship game object, with AnimScriptRef and the helpers only ships use.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "Common/Geometry.h"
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

    // Metres per ring.
    float s_FollowRingRadius = 50.0f;
    const float FOLLOW_RING_DEPTH = 20.0f;

    const DecompExtended::Key SHIP_KEYS[] = {
        DecompExtended::Float("Follow", "ring_radius", &s_FollowRingRadius, 50.0f,
                            DecompExtended::SIDE_BOTH, "m per ring",
                            "Radial spacing between rings of followers around "
                            "the leader's axis. Each ring holds four ships. "
                            "Ring n has a radius of n times this value.")
            .AtLeast(0.0),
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

    constexpr float NO_FOLLOWER_FORMATION_SPEED = 1.0e8f;
} // namespace

// Retail: 0x062b0670
CShip::CShip()
    : CEqObj(CLASS_SHIP)
    , PhySys::CController()
{
    GroupID = NO_PLAYER_GROUP_ID;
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

bool AnimScriptRef::Open(CObject const& object, char const* animName)
{
    Index = DALib::g_Anim->CreatePlayback(AsOpaqueDword(object.GetArchetype()->GetScriptIndex()), object.GetIndex(),
                                          animName, nullptr, nullptr);
    return Index != NO_ANIM_SCRIPT;
}

void AnimScriptRef::Play(unsigned flags) const
{
    DALib::g_Anim->StartPlayback(Index, flags, CHANNEL_TIME_RESUME, 1.0f, 0.0f, 1.0f, 1.0f, nullptr);
    AnimDB::Add(Index);
}

void AnimScriptRef::Stop()
{
    if (Index != NO_ANIM_SCRIPT)
        AnimDB::Rem(Index);
    Release();
}

void AnimScriptRef::Release()
{
    if (Index != NO_ANIM_SCRIPT)
    {
        DALib::g_Anim->StopPlayback(Index);
        DALib::g_Anim->DestroyPlayback(Index);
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
    if (GetArchetype()->RotationInertiaSet)
    {
        phy.InertiaSet = 1;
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
        m_BayAnim.Open(*this, shipArch->BayDoorAnim.Value);

    // A gun without ammunition is always active.
    EquipTraverser gunWalk(EQUIP_TYPE_GUN);
    while (CEGun* gun = CEGun::Cast(GetEquipManager().Traverse(gunWalk)))
    {
        Archetype::CProjectileArchetype const* const proj =
            gun->ProjectileArch();
        if (!proj->RequiresAmmo)
            gun->Activate(true);
    }

    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    while (CEquip const* power = GetEquipManager().Traverse(powerWalk))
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

    m_IsPlayer = (GetOwnerPlayer() != NO_CLIENT_ID) ? 1 : 0;
}

// Retail: 0x062b0c40
CEquip* CShip::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype const* arch,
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

CEEngine* CShip::GetEngine() const
{
    return CEEngine::Cast(const_cast<CEquip*>(GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)));
}

// Also true while the engine charges.
// Retail: 0x062b1760
bool CShip::IsCruiseActive() const
{
    CEEngine const* const engine = GetEngine();
    return engine != nullptr && engine->IsCruiseEngaged();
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
    while (CEquip const* equip = GetEquipManager().Traverse(walk))
    {
        if (equip->IsActive())
            return true;
    }
    return false;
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
    while (CEquip const* equip = GetEquipManager().Traverse(walk))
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
    while (CEquip const* equip = GetEquipManager().Traverse(walk))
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

// Helpers local to this file.
namespace
{
    // How many more items of the class the limit allows. Only the first stack counts.
    int ItemCapacityRemaining(EquipManager const& equipment, Archetype::AClassType itemClass, int limit)
    {
        if (limit == Archetype::CARGO_LIMIT_UNLIMITED)
            return limit;

        EquipTraverser walk(EQUIP_TYPE_CARGO);
        while (CEquip const* const equip = equipment.Traverse(walk))
        {
            if (equip->EquipArch()->GetClassType() != itemClass)
                continue;
            int const count = (int)static_cast<CECargo const*>(equip)->GetCount();
            return (count > limit) ? 0 : limit - count;
        }
        return limit;
    }
} // namespace

// Retail: 0x062b30f0
int CShip::GetRepairKitCapacityRemaining() const
{
    return ItemCapacityRemaining(GetEquipManager(), Archetype::A_CLASS_REPAIR_KIT, Shiparch()->NanobotLimit);
}

// Retail: 0x062b3180
int CShip::GetShieldBatteryCapacityRemaining() const
{
    return ItemCapacityRemaining(GetEquipManager(), Archetype::A_CLASS_SHIELD_BATTERY, Shiparch()->ShieldBatteryLimit);
}

// Retail: 0x062b3210
int CShip::GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const
{
    return GetAmmoCapacityRemaining(arch->GetID());
}

// Only the first stack counts. -1 if the item is no ammunition.
// Retail: 0x062b3220
int CShip::GetAmmoCapacityRemaining(GameArchetypeID equipArchID) const
{
    int const limit = g_GameConsts.MaxPlayerAmmo;
    if (equipArchID == NO_ARCHETYPE_ID)
        return -1;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    while (CEquip const* equip = GetEquipManager().Traverse(walk))
    {
        if (equip->EquipArch()->GetID() != equipArchID)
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
        spaceForType = (int)std::floor(GetCargoHoldRemaining() / itemVolume);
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
        int const ammoRemaining = GetAmmoCapacityRemaining(cargoArch->GetID());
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

// Without a group name the name of the affiliation.
// Retail: 0x062b2640
unsigned CShip::GetGroupName() const
{
    if (m_GroupNameID != 0)
        return m_GroupNameID;
    ReputationGroupID affiliation = NO_AFFILIATION;
    VibeResult const result = Reputation::Vibe::GetAffiliation(GetVibe(), affiliation, false);
    if (result == VIBE_RESULT_OK)
        return Reputation::GetName(affiliation);
    return 0;
}

// Retail: 0x062b4ee0
IObjRW* CShip::GetFollowLeader() const
{
    return m_FollowLeader.Get();
}

// Retail: 0x062b4a90
int CShip::GetFormationFollowerCount() const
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
    IObjRW const* const leader = m_FormationLeader.Get();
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
            IObjRW const* const existing = watcher.Get();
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
        IObjRW const* const existing = watcher.Get();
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
        IObjRW const* const existing = it->Get();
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
WorldObjectID CShip::GetTradelaneEntranceRing() const
{
    IAction const* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return NO_OBJECT_ID;
    return static_cast<CLaneAction const*>(action)->GetEntranceRingID();
}

// Retail: 0x062b1840
WorldObjectID CShip::GetTradelaneExitRing() const
{
    IAction const* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return NO_OBJECT_ID;
    return static_cast<CLaneAction const*>(action)->GetLegStartRingID();
}

// Retail: 0x062b17c0
float CShip::GetTradelaneSpeed() const
{
    if (m_UsingTradelane != 0)
        return m_TradelaneSpeed;
    return 0.0f;
}

// Retail: 0x062b1960
int CShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                        IObjRW const* tradelaneObj, bool midLane, float spawnOffset)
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
    CEEngine* const engine = GetEngine();
    if (engine != nullptr && !engine->IsActive())
        engine->Activate(true);
    BeamObject(pos, orient, false);
}

// Only the last request closes the bay and raises the shields.
// Retail: 0x062b2c10
float CShip::CloseBay()
{
    m_BayDoorCounter -= 1;
    if (m_BayDoorCounter != 0)
    {
        return DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);
    }

    if (m_BayState != BAY_OPENING && m_BayState != BAY_OPEN)
        return 0.0f;
    if (m_BayAnim.Index == NO_ANIM_SCRIPT)
    {
        m_BayState = BAY_CLOSED;
        return 0.0f;
    }

    m_BayState = BAY_CLOSING;
    m_BayAnim.Play(PLAY_FLAG_REVERSE);
    float const result = DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 0;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    while (CEquip* equip = GetEquipManager().Traverse(walk))
    {
        equip->Activate(true);
    }
    return result;
}

// Retail: 0x062b2d40
void CShip::JumpIn(IObjRW const* jumpObj, Vector const& pos, Matrix const& orient, float duration)
{
    m_Actions.Add(new CJumpInAction(jumpObj, pos, orient, duration));

}

// Retail: 0x0628f050
void CShip::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)eventSim;
    (void)coreList;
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

// False if a follower is farther than maxDistance from its place.
// Retail: 0x062b4bf0
bool CShip::CheckFormationFollowerStatus(float maxDistance)
{
    for (ObjRWWatcher const& watcher : m_FormationFollowers)
    {
        IObjRW const* const follower = watcher.Get();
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
    m_BayAnim.Stop();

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
    CSolar* FindAtmosphereSolar(IObjDB const* db, Vector const& position)
    {
        ISpatialPartition* const bucket = db->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket == nullptr)
            return nullptr;

        Geometry::Sphere query;
        query.center = position;
        query.radius = ATMOSPHERE_QUERY_RADIUS;
        SpatialQueryResult found;
        if ((unsigned)bucket->QuerySphere(&query, &found) == 0)
            return nullptr;

        for (unsigned i = 0; i < found.Count; ++i)
        {
            IObjRW const* const candidate = static_cast<IObjRW*>(found.Items[i]);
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

        CEEngine const* const engine = GetEngine();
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
            DALib::g_Anim->GetPlaybackDuration(m_BayAnim.Index);
        float const storedDuration = DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);
        if (storedDuration >= scriptDuration)
            m_BayState = BAY_OPEN;
    }
    else if (m_BayState == BAY_CLOSING)
    {
        float const storedDuration = DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);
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
        float const stored = DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);
        float const script = DALib::g_Anim->GetPlaybackDuration(m_BayAnim.Index);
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
    m_BayAnim.Play(0);
    float const stored = DALib::g_Anim->GetPlaybackTime(m_BayAnim.Index);
    float const script = DALib::g_Anim->GetPlaybackDuration(m_BayAnim.Index);
    float const result = (float)((double)script - stored);

    if (GetNotify() != nullptr)
    {
        unsigned char open = 1;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    while (CEquip* equip = GetEquipManager().Traverse(walk))
    {
        equip->Activate(false);
    }
    return result;
}

// A manual launch can end in Start, so the action must be in the list before.
// Retail: 0x062b2a20
void CShip::Launch(IObjRW const* dockObj, CEqObj const* baseObj, int dockPortIndex)
{
    CLaunchAction* action = new CLaunchAction(dockObj, baseObj, dockPortIndex);
    m_Actions.Add(action);
    action->Start(*baseObj);
}

// Also switches the engine on, even for 0.
// Retail: 0x062b16c0
void CShip::SetThrottle(float throttleValue)
{
    m_Throttle = throttleValue;

    CEEngine* const engine = GetEngine();
    if (engine != nullptr && !engine->IsActive())
        engine->Activate(true);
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
        payload.ShipID = GetID();
        payload.EntranceID = NO_OBJECT_ID;
        payload.ExitID = NO_OBJECT_ID;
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
Vector const& CShip::GetFollowOffset() const
{
    return m_FollowOffset;
}

// Retail: 0x062b4ec0
void CShip::SetFollowOffset(Vector const& offset)
{
    m_FollowOffset = offset;
}

// Retail: 0x062b4e90
void CShip::SetFollowLeader(IObjRW* leader)
{
    m_FollowLeader.Watch(leader);
}

// The empty place keeps the numbers of the others.
// Retail: 0x062b4e20
FormationRtype CShip::RemoveFollowFollower(IObjRW const* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (ObjRWWatcher& watcher : m_FollowFollowers)
    {
        IObjRW const* const existing = watcher.Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            watcher.Set(nullptr);
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

// Retail: 0x062b49b0
FormationRtype CShip::RemoveFormationFollower(IObjRW const* follower)
{
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (ObjRWWatcher& watcher : m_FormationFollowers)
    {
        IObjRW const* const existing = watcher.Get();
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
        IObjRW const* const follower = watcher.Get();
        if (follower != nullptr)
        {
            float const speed = follower->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
            if (minSpeed >= speed)
                minSpeed = speed;
        }
    }
    m_FormationSpeed = minSpeed;
}

// The formation speed stays as it is.
// Retail: 0x062b4b10
bool CShip::LeavingSystemUpdate(WorldObjectID const& leavingObjID)
{

    bool found = false;

    for (ObjRWWatcher& watcher : m_FormationFollowers)
    {
        IObjRW const* const follower = watcher.Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            found = true;
            watcher.Set(nullptr);
        }
    }

    for (ObjRWWatcher& watcher : m_FollowFollowers)
    {
        IObjRW const* const follower = watcher.Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            watcher.Set(nullptr);
            found = true;
        }
    }

    for (SimpleWatcher& watcher : m_Targeters)
    {
        CSimple const* const targeter = watcher.Get();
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
