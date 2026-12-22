// CServerEquip and its subclasses: the equipment on the server that acts on its own.
//
// Retail: Server.dll, class ServerEquip and subclasses.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/ELauncher.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/Loot.h"
#include "Common/DecompExtended.h"

// Constants local to this file.
namespace
{
    constexpr float REPAIR_INTERVAL_SECONDS = 2.0f;
} // namespace

// Keys local to this file.
namespace
{
    // [Fixes] ammo_per_barrel: UseAmmo takes one round for each projectile instead of one for
    // each shot.
    bool s_FixAmmoPerBarrel = true;

    const DecompExtended::Key AMMO_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "ammo_per_barrel", &s_FixAmmoPerBarrel, true,
                             DecompExtended::SIDE_SERVER,
                             "The original takes one round of ammunition from the player's "
                             "cargo per shot, however many barrels a launcher fires. On, one "
                             "round per projectile: multi-barrel launchers use up their "
                             "ammunition two or more times as fast."),
    };

    DecompExtended::Registration s_AmmoFixKeysRegistration(AMMO_FIX_KEYS);
} // namespace

// Retail: 0x06ced2d0
CServerEquip::CServerEquip(CEquip* equip, CSrvEqObj* owner)
    : m_Equip(equip)
    , m_Owner(owner)
{
    m_Equip->ConnectServerEquip(this);
}

// Retail: 0x06ced330
CServerEquip::~CServerEquip()
{
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
}

// The equipment goes away.
// Retail: 0x06ced360
void CServerEquip::Notify(Event code, void* param)
{
    (void)param;
    if (code != EQUIP_DESTROYING)
        return;
    m_Equip->NotifyDisconnecting(this);
    m_Equip = nullptr;
}

// false when the equipment is gone.
// Retail: 0x06ced350
bool CServerEquip::Update(float dt)
{
    (void)dt;
    return m_Equip != nullptr;
}

CSrvThruster::CSrvThruster(CEquip* equip, CSrvEqObj* owner)
    : CServerEquip(equip, owner)
{
}

// Without power an AI switches the thrusters off. A player does it himself.
// Retail: 0x06ced380
void CSrvThruster::Notify(Event code, void* param)
{
    (void)param;
    if (code == NOT_ENOUGH_POWER)
    {
        if (GetOwner()->Csimple()->GetOwnerPlayer() == 0)
            GetOwner()->ToggleThrusters(false, 0);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

CSrvTractor::CSrvTractor(CEquip* equip, CSrvEqObj* owner)
    : CServerEquip(equip, owner)
{
}

// The tractor beam has reached the loot. The ship takes as much as it can hold.
// Retail: 0x06d06a40
void CSrvTractor::Notify(Event code, void* param)
{
    // param is the TractorArm
    if (code == TRACTOR_ARM_ACQUIRE_TIME_UP)
    {
        CLoot* const target = static_cast<TractorArm*>(param)->GetTarget();
        if (target != nullptr)
        {
            CObject* const raw = (GetOwner() != nullptr) ? GetOwner()->GetCObject() : nullptr;
            CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

            int const space = shipCobj->GetSpaceForCargoType(target->ContentsArch());
            if (space != 0)
            {
                CSrvGameObject* const lootObj = GetOwner()->GetOwnerSystem()->FindObject(target->GetID(), OBJ_LOOT);
                if (lootObj != nullptr && !lootObj->IsDestroyed())
                {
                    GetOwner()->GetOwnerSystem()->TractorLoot(static_cast<CSrvLoot*>(lootObj), GetOwner(),
                                                     (unsigned int)space, m_Equip->GetID());
                }
            }
        }
    }

    CServerEquip::Notify(code, param);
}

CSrvRepairDroid::CSrvRepairDroid(CEquip* equip, CSrvEqObj* owner)
    : CServerEquip(equip, owner)
    , m_RepairTimer(0.0f)
    , m_TargetID(SUBOBJ_ID_NONE)
{
}

// Every two seconds the droid repairs one target and pays with its own hit points.
// Retail: 0x06ced3f0
bool CSrvRepairDroid::Update(float dt)
{
    CEquip* const droid = m_Equip;
    if (droid == nullptr)
        return false;

    if (!droid->IsActive())
        return true;

    if (m_TargetID == SUBOBJ_ID_NONE)
        m_TargetID = PickTarget();
    if (m_TargetID == SUBOBJ_ID_NONE)
        return true;

    m_RepairTimer = dt + m_RepairTimer;
    if (!(m_RepairTimer > REPAIR_INTERVAL_SECONDS))
        return true;

    // the target is gone or intact
    float relative = 0.0f;
    if (!droid->GetOwner()->GetSubObjRelativeHealth(m_TargetID, relative) || !(relative < 1.0f))
    {
        m_TargetID = SUBOBJ_ID_NONE;
        m_RepairTimer = 0.0f;
        return true;
    }

    DamageList repair;
    repair.Cause = DamageCause::REPAIR_DROID;
    repair.InflictorID = GetOwner()->GetID();
    repair.InflictorOwner = GetOwner()->Csimple()->GetOwnerPlayer();

    float current = 0.0f;
    if (droid->GetOwner()->GetSubObjHitPts(m_TargetID, current))
    {
        // The droid pays for the repair.
        float const amount = static_cast<CERepairDroid*>(droid)->RepairDroidArch()->RepairRate * m_RepairTimer;
        float droidHitPts = 0.0f;
        if (droid->GetHitPoints() - amount > 0.0f)
            droidHitPts = droid->GetHitPoints() - amount;
        repair.AddDamageEntry(droid->GetID(), droidHitPts, DamageEntry::SubObjFate::NONE);

        float maxHitPts = 0.0f;
        if (relative > 0.0f)
            maxHitPts = current / relative;
        else
            droid->GetOwner()->GetSubObjMaxHitPts(m_TargetID, maxHitPts);

        double const repaired = (double)amount + current;
        float newHitPts = maxHitPts;
        if (repaired < maxHitPts)
            newHitPts = (float)repaired;
        repair.AddDamageEntry(m_TargetID, newHitPts, DamageEntry::SubObjFate::NONE);

        GetOwner()->ApplyDamageList(repair);
    }
    else
    {
        m_TargetID = SUBOBJ_ID_NONE;
    }

    m_RepairTimer = 0.0f;
    return true;
}

// The equipment or collision group with the lowest relative health. Shields are left out.
// Retail: 0x06ced6a0
unsigned short CSrvRepairDroid::PickTarget() const
{
    float lowest = 1.0f;
    unsigned short best = SUBOBJ_ID_NONE;

    CEqObj* const ce = m_Equip->GetOwner();
    EquipTraverser walk;
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* item = equipment.Traverse(walk); item != nullptr; item = equipment.Traverse(walk))
    {
        if (CAttachedEquip::Cast(item) == nullptr)
            continue;
        if (item->GetType() == EQUIP_TYPE_SHIELD)
            continue;
        double const relative = item->GetRelativeHealth();
        if (relative < lowest)
        {
            lowest = (float)relative;
            best = item->GetID();
        }
    }

    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* group = groupManager.Traverse(groups); group != nullptr;
         group = groupManager.Traverse(groups))
    {
        double const relative = group->GetRelativeHealth();
        if (relative < lowest)
        {
            lowest = (float)relative;
            best = group->GetID();
        }
    }
    return best;
}

CSrvLauncher::CSrvLauncher(CEquip* equip, CSrvEqObj* owner)
    : CServerEquip(equip, owner)
    , LastDamageTime(0.0)
{
}

// Fires straight ahead: the aim is far away in the average direction of the barrels.
// Retail: 0x06ced7a0
bool CSrvLauncher::FireForward(int sourceClient)
{
    (void)sourceClient;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    Vector const position = launcher->GetAvgBarrelPosWS();
    Vector direction = launcher->GetAvgBarrelDirWS();

    double const scale = BARREL_AIM_DISTANCE /
        sqrt(((double)direction.y * direction.y + (double)direction.z * direction.z) +
             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);

    Vector const target = { position.x + direction.x, direction.y + position.y, direction.z + position.z };
    return Fire(target);
}

// Retail: 0x06ced840
bool CSrvLauncher::UseAmmo()
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;

    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);

    // In multiplayer the server checks the ammunition.
    if (!SinglePlayer())
    {
        if (!launcher->AmmoNeedsMet())
            return false;
        launcher->ConsumeFireResources();
    }

    // The ammunition of a player also leaves his cargo.
    unsigned int const ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    unsigned int const ownerID = GetOwner()->GetID();
    if (!g_Players.IsValid(ownerPlayer))
        return true;

    PlayerData& player = g_Players[ownerPlayer];
    if (player.ShipObjectID == ownerID)
    {
        Archetype::CProjectileArchetype const* const projectile = launcher->ProjectileArch();
        if (projectile->RequiresAmmo)
        {
            int const rounds = s_FixAmmoPerBarrel ? (int)launcher->GetProjectilesPerFire() : 1;
            player.RemoveCargo(projectile->Nickname.ID, rounds, 1.0f, false);
        }
    }
    return true;
}

CSrvMineDropper::CSrvMineDropper(CEquip* equip, CSrvEqObj* owner)
    : CSrvLauncher(equip, owner)
{
}

// Retail: 0x06ced940
bool CSrvMineDropper::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();
    Launch(target);
    return true;
}

// Retail: 0x06ced9a0
bool CSrvMineDropper::FireUnchecked(Vector const& target)
{
    if (!UseAmmo())
        return false;
    Launch(target);
    return true;
}

// Helpers local to this file.
namespace
{
    void SrvLauncherCopyLaunchInfo(ServerLaunchRecord& record, ProjLaunchInfo const& info)
    {
        record.Position = info.Pos;
        record.Orientation = info.Orient;
        record.Velocity = info.Velocity;
    }
} // namespace

// Retail: 0x06ced9d0
void CSrvMineDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEMineDropper*>(m_Equip)->MineArch();
    record.EquipID = m_Equip->GetID();

    for (ProjLaunchInfo const& shot : shots)
    {
        SrvLauncherCopyLaunchInfo(record, shot);
        GetOwner()->GetOwnerSystem()->CreateMine(record);
    }
}

CSrvCounterMeasureDropper::CSrvCounterMeasureDropper(CEquip* equip, CSrvEqObj* owner)
    : CSrvLauncher(equip, owner)
{
}

// An AI answers a missile with a countermeasure.
// Retail: 0x06cedb30
void CSrvCounterMeasureDropper::Notify(Event code, void* param)
{
    (void)param;
    if (code == INCOMING_MISSILE_DETECTED)
    {
        if (GetOwner()->Csimple()->GetOwnerPlayer() != 0)
            return;
        unsigned short const equipID = m_Equip->GetID();
        GetOwner()->FireWeapons(&equipID, 1, nullptr, NO_SOURCE_CLIENT);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// Retail: 0x06cedba0
bool CSrvCounterMeasureDropper::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();
    Launch(target);
    return true;
}

// Retail: 0x06cedc00
bool CSrvCounterMeasureDropper::FireUnchecked(Vector const& target)
{
    if (!UseAmmo())
        return false;
    Launch(target);
    return true;
}

// Retail: 0x06cedc30
void CSrvCounterMeasureDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CECounterMeasureDropper*>(m_Equip)->CounterMeasureArch();
    record.EquipID = m_Equip->GetID();

    for (ProjLaunchInfo const& shot : shots)
    {
        SrvLauncherCopyLaunchInfo(record, shot);
        GetOwner()->GetOwnerSystem()->CreateCounterMeasure(record);
    }
}

CSrvGun::CSrvGun(CEquip* equip, CSrvEqObj* owner)
    : CSrvLauncher(equip, owner)
{
}

// Guided munitions are created in both modes, bullets only in multiplayer.
// Retail: 0x06cedd90
bool CSrvGun::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();

    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        LaunchGuided(target);
        return true;
    }
    if (!SinglePlayer())
        LaunchBullets(target);
    return true;
}

// In multiplayer the clients get the aim relative to the target, if there is one.
// Retail: 0x06cede30
bool CSrvGun::FireForward(int sourceClient)
{
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    Vector const position = launcher->GetAvgBarrelPosWS();
    Vector direction = launcher->GetAvgBarrelDirWS();

    double const scale = BARREL_AIM_DISTANCE /
        sqrt(((double)direction.z * direction.z + (double)direction.y * direction.y) +
             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);
    Vector target = { position.x + direction.x, direction.y + position.y, direction.z + position.z };

    bool const fired = Fire(target);
    if (!fired)
        return false;

    CStarSystem* const system = GetOwner()->GetOwnerSystem();
    if (system == nullptr)
        return fired;

    if (!SinglePlayer())
    {
        CSimple* lockTarget = nullptr;
        unsigned short lockSubID = SUBOBJ_ID_NONE;
        static_cast<CEGun*>(m_Equip)->GetTarget(lockTarget, lockSubID);
        if (lockTarget != nullptr)
        {
            target = InverseTransformPoint(lockTarget->GetTransform(), target);
        }
    }

    std::vector<unsigned short> equipIDs;
    equipIDs.insert(equipIDs.begin(), 1, m_Equip->GetID());
    unsigned int const ownerID = GetOwner()->GetID();
    system->NotifyFireWeapon(ownerID, equipIDs, target, sourceClient);
    return fired;
}

// A shot reported by a client. Creates only guided munitions; the client creates its own bullets.
// Retail: 0x06cee000
bool CSrvGun::FireUnchecked(Vector const& target)
{
    if (!UseAmmo())
        return false;
    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
        LaunchGuided(target);
    return true;
}

// Retail: 0x06cee1f0
void CSrvGun::LaunchBullets(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);

    CStarSystem* const system = GetOwner()->GetOwnerSystem();
    ServerBulletRecord record = {};
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.EquipID = m_Equip->GetID();

    for (ProjLaunchInfo const& shot : shots)
    {
        record.Position = shot.Pos;
        record.Orientation = shot.Orient;
        record.Velocity = shot.Velocity;
        system->CreateBullet(record);
    }
}

// Retail: 0x06cee040
void CSrvGun::LaunchGuided(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.EquipID = m_Equip->GetID();

    for (ProjLaunchInfo const& shot : shots)
    {
        SrvLauncherCopyLaunchInfo(record, shot);
        record.TargetID = (shot.LockTarget != nullptr) ? shot.LockTarget->GetID() : 0;
        record.TargetSubID = shot.LockSubID;
        GetOwner()->GetOwnerSystem()->CreateGuided(record);
    }
}
