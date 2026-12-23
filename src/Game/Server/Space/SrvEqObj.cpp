// CSrvEqObj, the base of ships and solars: firing, tractor beams, equipment, docking, fuses,
// destruction and loot. SrvEqObjDamage.cpp has the damage.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/GroupChat.h"
#include "Common/Timing.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Common/ELauncher.h"
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/PlayerData.h"
#include "Server/IServerTypes.h"
#include "RPC/IClientArgs.h"
#include <map>
#include <cstring>
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include <cstdlib>
#include <vector>
#include <list>
#include "../ServerInternal.h"
#include "../ServerPluginEvents.h"
#include "Common/DecompExtended.h"

// Constants local to this file.
namespace
{
    constexpr float CARGO_DECAY_INTERVAL_SECONDS = 1.0f;
    constexpr int LOOT_DROP_LIMIT = 6;
    constexpr float LOOT_KICK_SCALE = 15.0f;
    constexpr double EQUIP_SPIN_MIN = 2.0;
    constexpr double EQUIP_SPIN_RANGE = 3.0;
} // namespace

// Retail: 0x06ce6620
CSrvEqObj::CSrvEqObj()
    : m_CargoDecayTimer(0.0f)
    , m_DeathFuseLit(false)
{
}

// Retail: 0x06ce6710
CSrvEqObj::~CSrvEqObj()
{
    m_DockQueue.clear();
    ClearServerEquip();
}

// null for an object without equipment.
// Retail: 0x06ce6870
CEqObj* CSrvGameObject::Ceqobj() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    return static_cast<CEqObj*>(obj);
}

// The player when this is his present ship, otherwise null.
PlayerData* CSrvEqObj::PlayerOfShip() const
{
    unsigned int const id = GetID();
    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (!g_Players.IsValid(owner))
        return nullptr;
    PlayerData& data = g_Players[owner];
    if (data.ShipObjectID != id)
        return nullptr;
    return &data;
}

// null for an object that is no solar.
CSolar* CSrvEqObj::AsSolar() const
{
    CObject* const raw = Cobj();
    if (raw == nullptr)
        return nullptr;
    if (!IsObjectClass(raw, CObject::CLASS_SOLAR))
        return nullptr;
    return static_cast<CSolar*>(raw);
}

// Helpers local to this file.
namespace
{
    // [Damage] weapons_offline_recovery_time of decomp_extended.ini, in seconds
    double s_WeaponsOfflineRecoveryTime = 60.0;

    // [Equipment] heal_item_round_up_fraction: another item is used when the part still needed is
    // larger.
    float s_HealItemRoundUpFraction = 0.05f;

    const DecompExtended::Key DAMAGE_KEYS[] = {
        DecompExtended::Double("Damage", "weapons_offline_recovery_time",
                             &s_WeaponsOfflineRecoveryTime, 60.0, DecompExtended::SIDE_SERVER, "s",
                             "Time after its last damage that a hull at zero health or a disabled "
                             "launcher of an object with its weapons offline is repaired to full.")
            .AtLeast(0.0),
        DecompExtended::Float("Equipment", "heal_item_round_up_fraction",
                            &s_HealItemRoundUpFraction, 0.05f, DecompExtended::SIDE_SERVER,
                            "fraction of one item",
                            "After applying whole nanobots or shield batteries, use "
                            "one more if the remaining damage exceeds this fraction of "
                            "one item's capacity. Set to 0 to repair any remainder.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_DamageKeysRegistration(DAMAGE_KEYS);

    CServerEquip* EqObj_FindServerEquip(std::list<CServerEquip*> const& serverEquips, CEquip const* equip)
    {
        for (CServerEquip* listener : serverEquips)
        {
            if (listener->GetEquip() == equip)
                return listener;
        }
        return nullptr;
    }
} // namespace

// sourceClient is the client that has fired, or NO_SOURCE_CLIENT for an AI. The other clients are
// told about the unguided shots.
// Retail: 0x06ce68a0
int CSrvEqObj::FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    std::vector<unsigned short> fired;
    int result = 0;
    CSimple* lockTarget = nullptr;
    unsigned short lockSubID = SUBOBJ_ID_NONE;

    for (unsigned index = 0; index < count; ++index)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(equipIDs[index]);

        CServerEquip* const listener = EqObj_FindServerEquip(m_ServerEquips, equip);
        if (listener == nullptr)
        {
            result = OBJ_RESULT_NOT_FOUND;
            continue;
        }

        if (equip == nullptr)
            continue;
        // Freelancer 1.1 crashes when a client fires an item that is no launcher.
        CELauncher* const cast = CELauncher::Cast(equip);
        if (cast == nullptr)
        {
            result = OBJ_RESULT_NOT_FOUND;
            continue;
        }

        CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(listener);
        bool firedFlag;
        if (sourceClient != NO_SOURCE_CLIENT && sourceClient != 0)
        {
            // The client has tested the shot.
            firedFlag = launcher->FireUnchecked(*targetPos);
        }
        else
        {
            // Weapons with force_gun_ori ignore the aim.
            if (targetPos != nullptr && !cast->ProjectileArch()->ForceGunOri)
            {
                firedFlag = launcher->Fire(*targetPos);
            }
            else
            {
                launcher->FireForward(sourceClient);
                continue;
            }
        }

        if (!firedFlag)
            continue;
        CEGun* const gun = CEGun::Cast(equip);
        if (gun == nullptr)
            continue;
        if (gun->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
            continue;

        fired.push_back(gun->GetID());

        if (lockTarget == nullptr)
            gun->GetTarget(lockTarget, lockSubID);
    }

    if (fired.empty())
        return result;

    Vector aim = *targetPos;

    // In multiplayer the clients get the aim relative to the target.
    if (!SinglePlayer() && lockTarget != nullptr)
    {
        Transform const targetXform = lockTarget->GetTransform();
        aim = InverseTransformPoint(targetXform, *targetPos);
    }

    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifyFireWeapon(objID, fired, aim, sourceClient);

    return result;
}

// Helpers local to this file.
namespace
{
    // null for an object that is no loot.
    CLoot* EqObj_LootOf(IObjRW* obj)
    {
        CObject const* const raw = obj->Cobject();
        if (raw == nullptr)
            return nullptr;
        if (!IsObjectClass(raw, CObject::CLASS_LOOT))
            return nullptr;
        return const_cast<CLoot*>(static_cast<CLoot const*>(raw));
    }
} // namespace

// -4 without a target. A request by a client is sent on even when it is refused.
// Retail: 0x06ce6ba0
int CSrvEqObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    if (target == nullptr)
        return -4;

    int result = 0;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = 0;

    // In single player the client has done it already.
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
        if (found == nullptr)
        {
            result = OBJ_RESULT_NOT_FOUND;
        }
        else
        {
            // Does not test whether the item is a tractor.
            if (static_cast<CETractor*>(found)->AddTarget(EqObj_LootOf(target)) != TRACTOR_OK)
                result = OBJ_RESULT_REFUSED;
        }

        if (sourceClient == 0 && result != 0)
            return result;
    }

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    info.TargetIDs.push_back(target->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);

    return result;
}

// -4 when no target is accepted. A request by a client is sent on even when it is refused.
// Retail: 0x06ce6d80
int CSrvEqObj::TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    int result = 0;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = 0;

    if (!SinglePlayer() || sourceClient == 0)
    {
        CETractor* const tractor = CETractor::Cast(Ceqobj()->GetEquipManager().FindByID(*equipID));
        if (tractor == nullptr)
        {
            result = OBJ_RESULT_NOT_FOUND;
        }
        else
        {
            int took = 0;
            for (IObjRW* target : targets)
            {
                if (target == nullptr)
                    continue;
                if (tractor->AddTarget(EqObj_LootOf(target)) == TRACTOR_OK)
                    ++took;
            }
            if (took == 0)
                result = -4;
        }

        if (sourceClient == 0 && result != 0)
            return result;
    }

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    for (IObjRW* target : targets)
        info.TargetIDs.push_back(target->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);

    return result;
}

// -4 for an item that is no gun. A request by a client is sent on in any case.
// Retail: 0x06ce6f60
int CSrvEqObj::SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    int result = 0;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
        if (found == nullptr || found->IsDestroyed())
        {
            result = OBJ_RESULT_NOT_FOUND;
        }
        else
        {
            CEGun* const gun = CEGun::Cast(found);
            if (gun == nullptr)
            {
                result = -4;
            }
            else
            {
                CSimple* const simple =
                    (target != nullptr)
                        ? const_cast<CSimple*>(
                              ObjectCast<CSimple>(target->Cobject(), CObject::CLASS_SIMPLE))
                        : nullptr;
                changed = gun->SetTarget(simple, subTarget);
            }
        }

        if (sourceClient == 0 && (!changed || result != 0))
            return result;
    }

    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifySetTarget(objID, *equipID, target, subTarget, sourceClient);
    return result;
}

// A request by a client is sent on even when it is refused.
// Retail: 0x06ce70b0
int CSrvEqObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    int result = 0;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
        if (found == nullptr || found->IsDestroyed())
        {
            result = OBJ_RESULT_NOT_FOUND;
        }
        else
        {
            bool refused = false;
            // The engine stays on while the ship strafes or uses its thruster.
            if (!activate && found->GetType() == EQUIP_TYPE_ENGINE)
            {
                CObject* const raw = Cobj();
                CShip* ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
                if (ship->GetStrafeDir() != STRAFE_NONE || ship->AnyThrustersOn())
                {
                    result = OBJ_RESULT_REFUSED;
                    refused = true;
                }
            }

            if (!refused && found->IsActive() != activate)
            {
                found->Activate(activate);
                changed = true;
            }
        }

        if (sourceClient == 0 && (!changed || result != 0))
            return result;
    }

    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifyActivateEquip(objID, *equipID, activate, sourceClient);
    return result;
}

// Uses repair kits or shield batteries, at most count and only as many as needed.
// Retail: 0x06ce7210
int CSrvEqObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    (void)sourceClient;

    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    int result = OBJ_RESULT_REFUSED;

    CECargo* const cargo = CECargo::Cast(Ceqobj()->GetEquipManager().FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__, "EqObj::use_item() couldn't find target item on Client request.");
        return OBJ_RESULT_NOT_FOUND;
    }

    unsigned used = count;
    if (cargo->GetCount() < used)
        used = cargo->GetCount();

    Archetype::AClassType const classType = cargo->EquipArch()->GetClassType();
    int taken;
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        taken = UseRepairKits(static_cast<Archetype::CRepairKitArchetype const*>(cargo->EquipArch()),
                              (int)used);
    }
    else if (classType == Archetype::A_CLASS_SHIELD_BATTERY)
    {
        taken = UseShieldBatteries(
            static_cast<Archetype::CShieldBatteryArchetype const*>(cargo->EquipArch()), (int)used);
    }
    else
    {
        return result;
    }
    result = taken > 0 ? 0 : OBJ_RESULT_REFUSED;
    if (result != 0)
        return result;

    cargo->RemoveFromStack((unsigned)taken);
    GetOwnerSystem()->UseItem(this, equipID, taken);
    return result;
}

// Returns the number of kits used.
// Retail: 0x06ce7350
int CSrvEqObj::UseRepairKits(Archetype::CRepairKitArchetype const* kit, int count)
{
    if (!(Ceqobj()->GetRelativeHealth() < 1.0f))
        return 0;

    DamageList damage;
    damage.Cause = DamageCause::REPAIR_KIT;
    damage.InflictorID = GetID();
    damage.InflictorOwner = Csimple()->GetOwnerPlayer();

    float const hitPts = Ceqobj()->GetHitPts();
    float const maxHitPts = Ceqobj()->GetMaxHitPts();

    double const needed = ((double)maxHitPts - hitPts) / kit->HitPts;
    int taken = (int)needed;
    if (needed - (double)taken > s_HealItemRoundUpFraction)
        ++taken;

    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    double const mended = (double)taken * kit->HitPts + hitPts;
    float newHitPts;
    if (mended < (double)maxHitPts)
        newHitPts = (float)mended;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(SUBOBJ_ID_ROOT, newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// Charges only the weakest shield. Returns the number of batteries used.
// Retail: 0x06ce7630
int CSrvEqObj::UseShieldBatteries(Archetype::CShieldBatteryArchetype const* battery, int count)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    float lowest = 1.0f;
    CEquip* weakest = nullptr;
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        double const relativeExact = equip->GetRelativeHealth();
        float const relative = (float)relativeExact;
        if (!(relativeExact < lowest))
            continue;
        if (!(equip->GetMaxHitPoints() > 0.0f))
            continue;
        lowest = relative;
        weakest = equip;
    }

    if (weakest == nullptr)
        return 0;

    DamageList damage;
    damage.Cause = DamageCause::SHIELD_BATTERY;
    damage.InflictorID = GetID();
    damage.InflictorOwner = Csimple()->GetOwnerPlayer();

    float const hitPts = weakest->GetHitPoints();
    float const maxHitPts = weakest->GetMaxHitPoints();

    double const needed = ((double)maxHitPts - hitPts) / battery->HitPts;
    int taken = (int)needed;
    if (needed - (double)taken > s_HealItemRoundUpFraction)
        ++taken;

    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    double const charged = (double)taken * battery->HitPts + hitPts;
    float newHitPts;
    if (charged < (double)maxHitPts)
        newHitPts = (float)charged;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(weakest->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// Retail: 0x06ce7850
ObjActivateResult CSrvEqObj::Activate(bool on, unsigned int dockIndex)
{
    return Ceqobj()->Activate(on, dockIndex);
}

// The system counts the requests of a solar.
// Retail: 0x06ce7880
void CSrvEqObj::QueueDockRequest(int port, unsigned int shipID)
{
    DockRequest request;
    request.Port = port;
    request.ShipID = shipID;
    m_DockQueue.push_back(request);

    GetOwnerSystem()->AddDockingSolar(this);
}

// A negative port means any port.
// Retail: 0x06ce78d0
bool CSrvEqObj::DequeueDockRequest(int port, unsigned int shipID)
{
    for (std::list<DockRequest>::iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
    {
        if (it->ShipID != shipID)
            continue;
        if (port >= 0 && it->Port != port)
            continue;

        m_DockQueue.erase(it);

        GetOwnerSystem()->RemoveDockingSolar(this);
        return true;
    }

    return false;
}

// Ships that have reached their docking sphere dock; the others wait.
// Retail: 0x06ce7930
void CSrvEqObj::ProcessDockQueue()
{
    CEqObj* const ce = Ceqobj();

    std::list<DockRequest>::iterator it = m_DockQueue.begin();
    while (it != m_DockQueue.end())
    {
        CSrvGameObject* const shipObj = GetOwnerSystem()->FindObject(it->ShipID, OBJ_SHIP_MASK);
        if (shipObj == nullptr)
        {
            it = m_DockQueue.erase(it);
            GetOwnerSystem()->RemoveDockingSolar(this);
            continue;
        }

        int const port = it->Port;
        Archetype::CEqObjArchetype::DockingSphere const& sphere = ce->Eqobjarch()->DockingSpheres[port];
        if (!InDockingSphere(shipObj, port))
        {
            ++it;
            continue;
        }

        unsigned int const bits = GetTypeBits();
        if (bits == (bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE)))
        {
            GetOwnerSystem()->CompleteDock(shipObj, this);
        }
        else if ((bits & OBJ_JUMP_HOLE) != 0)
        {
            GetOwnerSystem()->CompleteDock(shipObj, this);
        }
        else
        {
            // Mooring is no landing.
            bool land = true;
            if (sphere.Type == TERM_MOOR_SMALL || sphere.Type == TERM_MOOR_MEDIUM || sphere.Type == TERM_MOOR_LARGE)
                land = false;
            CEqObj* const bay = Ceqobj();
            GetOwnerSystem()->QueueDock(shipObj, this, &bay->GetDockTarget(), &land);
        }

        it = m_DockQueue.erase(it);
        GetOwnerSystem()->RemoveDockingSolar(this);
    }
}

// Whether the hardpoint HpMount of the ship is inside.
bool CSrvEqObj::InDockingSphere(CSrvGameObject const* shipObj, int port) const
{
    CEqObj* const ce = Ceqobj();
    Archetype::CEqObjArchetype::DockingSphere const& sphere = ce->Eqobjarch()->DockingSpheres[port];

    Vector launchPos;
    Matrix launchOrient;
    ce->LaunchPos(launchPos, launchOrient, port);

    long hpHandle = 0;
    HardpointInfo hp;
    FindHardpointOS(shipObj->GetIndex(), "hpmount", hpHandle, hp);
    Transform hpXform;
    hpXform.rotation = hp.Orient;
    hpXform.translation = hp.Position;

    Transform const* const shipXform = DALib::g_Engine->GetInstanceTransform(shipObj->GetIndex());

    Transform const mounted = MultiplyTransforms(*shipXform, hpXform);

    Vector const delta = { mounted.translation.x - launchPos.x,
                           mounted.translation.y - launchPos.y,
                           mounted.translation.z - launchPos.z };

    double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                          (double)delta.x * delta.x;
    return (double)sphere.Radius * sphere.Radius > distSq;
}

// false for mooring.
bool CSrvEqObj::IsShipReadyToLand(unsigned int shipID) const
{
    CEqObj* const ce = Ceqobj();
    if (ce == nullptr)
        return false;
    CSrvGameObject* const shipObj = GetOwnerSystem()->FindObject(shipID, OBJ_SHIP_MASK);
    if (shipObj == nullptr)
        return false;
    for (DockRequest const& request : m_DockQueue)
    {
        if (request.ShipID != shipID)
            continue;
        int const type = ce->Eqobjarch()->DockingSpheres[request.Port].Type;
        if (type == TERM_MOOR_SMALL || type == TERM_MOOR_MEDIUM || type == TERM_MOOR_LARGE)
            continue;
        if (InDockingSphere(shipObj, request.Port))
            return true;
    }
    return false;
}

// Retail: 0x06ce7c50
bool CSrvEqObj::IsShipQueued(unsigned int shipID) const
{
    for (DockRequest const& request : m_DockQueue)
    {
        if (request.ShipID == shipID)
            return true;
    }
    return false;
}

// Retail: 0x06ce7c80
void CSrvEqObj::DestroyNotify()
{
    // one for each request
    for (DockRequest const& request : m_DockQueue)
        GetOwnerSystem()->RemoveDockingSolar(this);

    // In single player the ship of the player stays connected.
    if (!(SinglePlayer() && Csimple()->GetOwnerPlayer() != 0))
        Ceqobj()->Disconnect(static_cast<IObjRW*>(this));

    CSrvGameObject::DestroyNotify();
}

// Creates the server equipment and lights the fuses for the present damage.
// Retail: 0x06ce7d00
void CSrvEqObj::CheckFuses()
{
    RebuildServerEquip();

    CEqObj* const ce = Ceqobj();
    for (Archetype::GroupFuse const& fuse : ce->Eqobjarch()->Fuses)
    {
        if (ce->GetHitPts() > fuse.HitPointThreshold)
            continue;
        LightFuse(0, fuse.Fuse, SUBOBJ_ID_ROOT, fuse.StartOffset, FUSE_KEEP_LIFETIME);
    }

    ArchGrpTraverser walk;
    ArchGroupManager& groups = ce->GetArchGroups();
    for (ArchGroup* group = groups.Traverse(walk); group != nullptr; group = groups.Traverse(walk))
    {
        for (Archetype::GroupFuse const& fuse : group->FuseIgnitions())
        {
            if (group->GetHitPoints() > fuse.HitPointThreshold)
                continue;
            LightFuse(0, fuse.Fuse, group->GetID(), fuse.StartOffset, FUSE_KEEP_LIFETIME);
        }
    }
}

// false when the object is destroyed.
// Retail: 0x06ce7e20
bool CSrvEqObj::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    if (Ceqobj()->GetWeaponsOffline())
    {
        double const now = Timing::Read();
        DamageList repair;
        repair.Cause = DamageCause::WEAPON_RECOVERY;

        // The hull is repaired some time after the last damage.
        if (!(Ceqobj()->GetRelativeHealth() > 0.0) &&
            (now - m_LastDamageTime) > s_WeaponsOfflineRecoveryTime)
        {
            repair.AddDamageEntry(SUBOBJ_ID_ROOT, Ceqobj()->GetMaxHitPts(),
                                    DamageEntry::SubObjFate::NONE);
        }

        // So is every disabled launcher.
        for (CServerEquip* serverEquip : m_ServerEquips)
        {
            CEquip* const equip = serverEquip->GetEquip();
            if (CELauncher::Cast(equip) == nullptr)
                continue;
            if (!equip->IsDisabled())
                continue;
            double const since = now - static_cast<CSrvLauncher*>(serverEquip)->LastDamageTime;
            if (!(since > s_WeaponsOfflineRecoveryTime))
                continue;
            repair.AddDamageEntry(equip->GetID(), equip->GetMaxHitPoints(), DamageEntry::SubObjFate::NONE);
        }

        if (repair.Count != 0)
            ApplyDamageList(repair);
    }

    ProcessDockQueue();

    for (CServerEquip* serverEquip : m_ServerEquips)
        serverEquip->Update(dt);

    m_CargoDecayTimer = dt + m_CargoDecayTimer;
    if (m_CargoDecayTimer > CARGO_DECAY_INTERVAL_SECONDS)
    {
        DecayCargo(m_CargoDecayTimer);
        m_CargoDecayTimer = 0.0f;
    }

    for (CServerFuse& fuse : m_Fuses)
        fuse.Burn(dt);

    return !IsDestroyed();
}

// An AI can first burn a death fuse, so that it can still speak. Then the result is false, and
// the fuse destroys the object later.
// Retail: 0x06ce8080
bool CSrvEqObj::Destroy(DestroyType kind, unsigned int objID)
{
    bool const hideDeathMessage = ServerPluginsShipDestroyed(*this, kind, objID);

    if (!m_DeathFuseLit)
    {
        m_DeathFuseLit = true;

        if (Csimple()->GetOwnerPlayer() == 0)
        {
            // The controllers set how long the fuse burns.
            if (kind == DESTROY_FUSE)
            {
                DeathFuseLitMessage ev;
                ev.ObjType = 0;
                ev.Lifetime = 0.0f;
                ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                ev.ObjID = GetID();
                GetType(ev.ObjType);
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                if (ev.Lifetime > 0.0f && LightFuse(objID, g_DeathCommFuse, SUBOBJ_ID_NONE, 0.0f, ev.Lifetime))
                {
                    IBehaviorManager* const behavior = Ceqobj()->GetBehaviorInterface();
                    if (behavior != nullptr)
                    {
                        unsigned int selfID = GetID();
                        BehaviorManagerEvent event;
                        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
                        event.Data = &selfID;
                        behavior->OnEvent(&event);
                    }

                    for (DockRequest const& request : m_DockQueue)
                        GetOwnerSystem()->RemoveDockingSolar(this);

                    Ceqobj()->Disconnect(static_cast<IObjRW*>(this));
                    return false;
                }
            }
        }
        else if (!SinglePlayer() && kind == DESTROY_FUSE && IsPlayer())
        {
            // All players are told.
            if (!hideDeathMessage)
                Server_BroadcastGroupControl(BaseGroupMessage::PLAYER_DIED, OwnerPlayer());
            ++g_ServerStats.PlayerDeathCount;
        }
    }

    Csimple()->SetHitPts(0.0f);

    ObjectDestroyedMessage ev;
    ev.ObjID = GetID();
    ev.KillerID = objID;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.OwnerPlayer = Csimple()->GetOwnerPlayer();
    ev.Kind = kind;
    ev.Position = GetPosition();
    if (kind == DESTROY_FUSE)
        CollectDroppableEquip(ev.DroppedEquip);
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &ev);

    GetOwnerSystem()->OnObjectDestroyed(this, kind);
    DestroyNotify();

    if (kind == DESTROY_FUSE)
    {
        Explode();
        if (SinglePlayer() || Csimple()->GetOwnerPlayer() == 0)
            DropLoot(ev.DroppedEquip);
    }
    return true;
}

// Retail: 0x06ce83c0
unsigned int CSrvEqObj::OwnerPlayer() const
{
    return Csimple()->GetOwnerPlayer();
}

// The collision group of the object itself takes no damage.
// Retail: 0x06ce8400
void CSrvEqObj::Explode()
{
    IDString const& explosionArch = Ceqobj()->GetArchetype()->ExplosionArch;
    if (explosionArch.IsEmpty())
        return;

    Archetype::Explosion const* const blast = Archetype::GetExplosion(explosionArch);
    if (blast == nullptr)
        return;

    // An explosion needs a radius and an effect.
    if (!((double)blast->Radius > EXPLOSION_THRESHOLD))
        return;
    if (!((double)blast->Impulse > EXPLOSION_THRESHOLD) &&
        !((double)blast->HullDamage > EXPLOSION_THRESHOLD) &&
        !((double)blast->EnergyDamage > EXPLOSION_THRESHOLD))
        return;

    ExplosionDamageEvent event;
    event.ExplodingObjID = GetID();
    event.InflictorID = GetID();
    event.Cause = DamageCause::EXPLOSION;
    event.Position = GetPosition();
    event.ExplosionArch = blast;
    event.SkipCollisionGroup = PhySys::GetCollisionGroup(m_Object);

    GetOwnerSystem()->Explode(event);
}

// Intact equipment that is lootable. Cargo pods are left out.
// Retail: 0x06ce8510
void CSrvEqObj::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    EquipDesc desc;
    EquipTraverser walk;
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        if (equip->IsDestroyed())
            continue;
        if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
            continue;
        if (!equip->IsLootable())
            continue;
        if (!equip->GetEquipDesc(desc))
            continue;
        out.push_back(desc);
    }
}

// About LOOT_DROP_LIMIT objects; the last item can add more.
// Retail: 0x06ce8760
void CSrvEqObj::DropLoot(std::vector<EquipDesc> const& descs)
{
    std::vector<FLootRecord> loot;
    if (!descs.empty())
        loot.reserve(descs.size());

    int total = 0;
    for (EquipDesc const& desc : descs)
    {
        if (total >= LOOT_DROP_LIMIT)
            break;
        total += BuildLoot(desc, loot);
    }

    if (!loot.empty())
        GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, loot.data(), (int)loot.size());
}

// Retail: 0x06ce88d0
void CSrvEqObj::RebuildServerEquip()
{
    ClearServerEquip();
    EquipTraverser walk;
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CreateServerEquip(equip->GetID());
    }
}

// Retail: 0x06ce8930
void CSrvEqObj::ClearServerEquip()
{
    for (CServerEquip* serverEquip : m_ServerEquips)
        delete serverEquip;
    m_ServerEquips.clear();
}

// Only some types act on the server.
// Retail: 0x06ce8990
void CSrvEqObj::CreateServerEquip(unsigned short equipID)
{
    CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(equipID);

    switch (equip->GetType())
    {
    case EQUIP_TYPE_GUN:
        m_ServerEquips.push_back(new CSrvGun(equip, this));
        break;
    case EQUIP_TYPE_CM_DROPPER:
        m_ServerEquips.push_back(new CSrvCounterMeasureDropper(equip, this));
        break;
    case EQUIP_TYPE_MINE_DROPPER:
        m_ServerEquips.push_back(new CSrvMineDropper(equip, this));
        break;
    case EQUIP_TYPE_THRUSTER:
        m_ServerEquips.push_back(new CSrvThruster(equip, this));
        break;
    case EQUIP_TYPE_REPAIR_DROID:
        m_ServerEquips.push_back(new CSrvRepairDroid(equip, this));
        break;
    case EQUIP_TYPE_TRACTOR:
        m_ServerEquips.push_back(new CSrvTractor(equip, this));
        break;
    default:
        break;
    }
}

// Returns the number of loot objects.
// Retail: 0x06cebe80
int CSrvEqObj::BuildLoot(EquipDesc const& desc, std::vector<FLootRecord>& out)
{
    int built = 0;

    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
        return 0;

    FLootRecord record;
    record.MarkForPlayer = 0;
    record.NameID = 0;
    record.CanAITractor = true;
    record.ContentsArch = arch;
    record.ContentsHitPts = desc.Health * arch->HitPts;
    Archetype::CEquipmentArchetype* const appearance = arch->GetLootAppearance();
    record.Arch = appearance;
    record.HitPts = appearance->HitPts;
    record.Mission = desc.Mission;

    record.Orientation = GetTransform().rotation;
    record.Position = GetPosition();

    // Mounted equipment starts at its own place, cargo at its pod.
    if (!desc.IsInternal())
    {
        bool placed = false;
        CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(desc.ID);
        if (equip != nullptr)
        {
            CExternalEquip const* mounted = nullptr;
            if (equip->GetType() == EQUIP_TYPE_CARGO)
                mounted = static_cast<CExternalEquip const*>(static_cast<CECargo*>(equip)->GetContainer());
            else
                mounted = CExternalEquip::Cast(equip);
            if (mounted != nullptr)
            {
                mounted->GetCenterOfMass(record.Position);
                placed = true;
            }
        }
        if (!placed)
            HardpointPosition(GetIndex(), desc.Hardpoint.Value, &record.Position, nullptr);
    }

    FLIDMaker* const maker = FLIDMaker::GetInstance();
    int remaining = desc.Count;
    int const perContainer = arch->UnitsPerContainer;
    if (remaining <= 0)
        return built;

    do
    {
        // Mission cargo is never lost.
        if (!desc.Mission && built > LOOT_DROP_LIMIT - 1)
            return built;

        // remaining and perContainer are compared as unsigned values.
        record.ID = maker->AllocateObjectID();
        record.Count = ((unsigned)remaining > (unsigned)perContainer)
                           ? perContainer
                           : remaining;

        record.Velocity = GetVelocity();

        // Pushes it in a random direction.
        double const scale = (double)rand() * RAND_SCALE_DOUBLE;
        Vector const direction = RandomOnUnitSphere();
        Vector const push = { (float)((scale + scale) * direction.x),
                              (float)((scale + scale) * direction.y),
                              (float)((scale + scale) * direction.z) };
        Vector const kick = { push.x * LOOT_KICK_SCALE, push.y * LOOT_KICK_SCALE,
                              push.z * LOOT_KICK_SCALE };
        record.Velocity.x = kick.x + record.Velocity.x;
        record.Velocity.y = record.Velocity.y + kick.y;
        record.Velocity.z = record.Velocity.z + kick.z;

        // Spins it around the X and Z axes.
        float const spinA =
            (float)((double)rand() * RAND_SCALE_DOUBLE * LOOT_SPIN_RANGE - LOOT_SPIN_OFFSET);
        float const col0X = record.Orientation.e[0][0] * spinA;
        float const col0Y = record.Orientation.e[1][0] * spinA;
        float const col0Z = record.Orientation.e[2][0] * spinA;
        float const spinB =
            (float)((double)rand() * RAND_SCALE_DOUBLE * LOOT_SPIN_RANGE - LOOT_SPIN_OFFSET);
        float const col2Z = record.Orientation.e[2][2] * spinB;
        record.AngularVelocity.x =
            (float)((double)record.Orientation.e[0][2] * spinB + col0X);
        record.AngularVelocity.y =
            (float)((double)record.Orientation.e[1][2] * spinB + col0Y);
        record.AngularVelocity.z = col2Z + col0Z;

        out.push_back(record);

        ++built;
        remaining -= record.Count;
    } while (remaining > 0);

    return built;
}

// For a cargo pod the contents are its cargo.
// Retail: 0x06cec260
bool CSrvEqObj::BuildEquipLoot(CAttachedEquip const* equip, FLootRecord& out)
{
    out.ID = FLIDMaker::GetInstance()->AllocateObjectID();
    out.Arch = equip->EquipArch();
    float const hitPts = equip->GetHitPoints();
    out.HitPts = hitPts;

    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        CECargo* const cargo = CECargoPod::Cast(equip)->GetCargo();
        out.ContentsArch = cargo->EquipArch();
        out.ContentsHitPts = cargo->GetHitPoints();
        out.Count = (int)cargo->GetCount();
    }
    else
    {
        out.ContentsHitPts = hitPts;
        out.ContentsArch = out.Arch;
        out.Count = 1;
    }

    equip->GetCenterOfMass(out.Position);

    long const instance = equip->GetRootIndex();
    Vector const* const position = DALib::g_Engine->GetInstancePosition(instance);
    out.Position = *position;
    Matrix const* const orientation = DALib::g_Engine->GetInstanceOrientation(instance);
    out.Orientation = *orientation;

    Vector unused1;
    Vector impulse;
    Vector unused2;
    ComputeExplosiveImpulses(instance, unused1, impulse, unused2);

    Archetype::CAttachedEquipmentArchetype const* const arch = equip->AttachedEquipArch();
    double const impulseScale = (double)arch->ChildImpulse / equip->AttachedEquipArch()->Mass;
    impulse.x = (float)(impulse.x * impulseScale);
    impulse.y = (float)(impulse.y * impulseScale);
    impulse.z = (float)(impulse.z * impulseScale);

    // 0.75 to 1.25
    double const jitter = (double)rand() * RAND_SCALE_DOUBLE * LOOT_JITTER_RANGE + LOOT_JITTER_MIN;
    impulse.x = (float)(jitter * impulse.x);
    impulse.y = (float)(jitter * impulse.y);
    impulse.z = (float)(jitter * impulse.z);

    equip->GetVelocity(out.Velocity);
    out.Velocity.x = impulse.x + out.Velocity.x;
    out.Velocity.y = impulse.y + out.Velocity.y;
    out.Velocity.z = impulse.z + out.Velocity.z;

    float const spinY = (float)rand() * RAND_SCALE_FLOAT;
    float const spinX = (float)rand() * RAND_SCALE_FLOAT;
    float const spinZ = (float)rand() * RAND_SCALE_FLOAT;
    out.AngularVelocity = {spinX, spinY, spinZ};

    double const spin = (double)rand() * RAND_SCALE_DOUBLE * EQUIP_SPIN_RANGE + EQUIP_SPIN_MIN;
    double const length = sqrt((double)spinX * spinX +
                               (double)spinY * spinY +
                               (double)spinZ * spinZ);
    float const factor = (float)(spin / length);
    out.AngularVelocity.x = factor * out.AngularVelocity.x;
    out.AngularVelocity.y = factor * out.AngularVelocity.y;
    out.AngularVelocity.z = factor * out.AngularVelocity.z;

    out.Mission = equip->IsTemporary();
    return true;
}

// false for an unknown fuse. A fuse that burns already keeps its lifetime.
// Retail: 0x06cec4d0
bool CSrvEqObj::LightFuse(unsigned int sourceID, IDString const& fuseID, unsigned short subObjID,
                       float atT, float lifetime)
{
    bool foundFlag = false;
    bool ignited = false;

    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !foundFlag; ++it)
    {
        if (it->Name().ID != fuseID.ID)
            continue;
        foundFlag = true;
        ignited = it->IgniteAt(sourceID, subObjID, atT);
        lifetime = FUSE_KEEP_LIFETIME;
    }

    if (!foundFlag)
    {
        std::map<unsigned, CServerFuse*>& db = ServerFuseDB::Get();
        std::map<unsigned, CServerFuse*>::iterator found = db.find(fuseID.ID);
        CServerFuse* const proto = (found != db.end()) ? found->second : nullptr;
        if (proto == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
                  __FILE__, __LINE__, fuseID.GetLogString());
        }
        else
        {
            foundFlag = true;
            ignited = true;

            {
                CServerFuse copy(*proto);
                m_Fuses.push_back(copy);
            }
            CServerFuse& lit = m_Fuses.back();

            lit.SetOwner(this);
            lit.RandomizeActions();

            if (!m_DeathFuseLit && lit.HasDestroyRoot())
            {
                // The first fuse that destroys the object. The controllers can make it burn
                // longer.
                m_DeathFuseLit = true;
                DeathFuseLitMessage ev;
                ev.ObjType = 0;
                ev.Lifetime = 0.0f;
                ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                ev.ObjID = GetID();
                GetType(ev.ObjType);
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                if (lit.Lifetime() < ev.Lifetime)
                {
                    lifetime = ev.Lifetime;
                    lit.OverrideLifetime(ev.Lifetime);
                }
            }
            else if (lifetime != FUSE_KEEP_LIFETIME)
            {
                lit.OverrideLifetime(lifetime);
            }

            lit.IgniteAt(sourceID, subObjID, atT);
        }
    }

    if (GetOwnerSystem() != nullptr && ignited)
    {
        ServerBurnFuseInfo info;
        info.SourceID = sourceID;
        info.ObjectID = GetID();
        info.FuseID = fuseID.ID;
        info.SubObjID = subObjID;
        info.AtT = atT;
        info.Lifetime = lifetime;
        info.Lit = 1;
        GetOwnerSystem()->BroadcastFuse(info);
    }
    return foundFlag;
}

// Whether the fuse burns on this object.
// Retail: 0x06cec7f0
bool CSrvEqObj::UnlightFuse(IDString const& fuseID, unsigned short subObjID, float atT)
{
    bool found = false;
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !found; ++it)
    {
        if (it->Name().ID != fuseID.ID)
            continue;
        found = true;
        if (!it->UnBurn(subObjID, atT))
            continue;
        if (GetOwnerSystem() == nullptr)
            continue;

        ServerBurnFuseInfo info;
        info.SourceID = 0;
        info.ObjectID = GetID();
        info.FuseID = fuseID.ID;
        info.SubObjID = subObjID;
        info.AtT = atT;
        info.Lifetime = FUSE_KEEP_LIFETIME;
        info.Lit = 0;
        GetOwnerSystem()->BroadcastFuse(info);
    }
    return found;
}

// Retail: 0x06ce6890
bool CSrvEqObj::IsDying() const
{
    return const_cast<CSrvEqObj*>(this)->IsDeathFuseBurning();
}

// Not for solars, and not during a trade.
// Retail: 0x06cec910
void CSrvEqObj::DecayCargo(float elapsed)
{
    DamageList decay;
    decay.Cause = DamageCause::LOOT_DECAY;

    CEqObj* const ce = Ceqobj();
    bool decayFlag = true;
    if (ce != nullptr && IsObjectClass(ce, CObject::CLASS_SOLAR))
        decayFlag = false;
    if (!(ce->GetEquipManager().GetDecayingCargoCount() > 0))
        decayFlag = false;

    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (g_Players.IsValid(owner) && g_Players[owner].TradeOffer != nullptr)
        return;
    if (!decayFlag)
        return;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip* equip = ce->GetEquipManager().Traverse(walk); equip != nullptr; equip = ce->GetEquipManager().Traverse(walk))
    {
        CECargo* const cargo = static_cast<CECargo*>(equip);
        if (cargo->GetCount() == 0)
            continue;

        float const amount = cargo->GetDecayDamagePerSecond() * elapsed;
        if (!(amount > 0.0f))
            continue;

        float newHitPts = 0.0f;
        if (cargo->GetHitPoints() - amount > 0.0f)
        {
            newHitPts = cargo->GetHitPoints() - amount;
            if (newHitPts != 0.0f)
            {
                decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
                continue;
            }
        }

        // A single item is destroyed. A stack stays with 0 hit points.
        if (cargo->GetCount() == 1)
            decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::DESTROYED);
        else
            decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
    }

    if (decay.Count != 0)
        ApplyDamageList(decay);
}
