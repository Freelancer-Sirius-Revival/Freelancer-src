// CSrvShip: ships on the server.
//
// Retail: Server.dll, Server\space\ship.cpp, class Ship.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "Server/Controller.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include <cmath>
#include <windows.h>
#include <cstdlib>
#include "RPC/IClient.h"
#include "Common/INIReader.h"
#include "Common/Solar.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"
#include "Common/DecompExtended.h"

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Constants local to this file.
namespace
{
    constexpr float ZONE_DAMAGE_DELAY_SECONDS = 1.0f;
    constexpr float ZONE_DAMAGE_MIN_RATIO = 0.01f;
    // The time a multiplayer client has to report the end of a launch or of an arrival. The client
    // itself waits at most 60 seconds for the server.
    constexpr float COMPLETION_REPORT_SECONDS = 120.0f;
} // namespace

namespace
{
    // [Damage] armor_reduces_zone_damage
    bool s_ArmorReducesZoneDamage = true;

    const DecompExtended::Key SHIP_KEYS[] = {
        DecompExtended::Bool("Damage", "armor_reduces_zone_damage", &s_ArmorReducesZoneDamage,
                           true, DecompExtended::SIDE_SERVER,
                           "Armour upgrades reduce the hull damage of damaging zones (radiation, "
                           "nebula clouds) as they reduce every other hull damage. Off: zone "
                           "damage ignores armour."),
    };

    DecompExtended::Registration s_ShipKeysRegistration(SHIP_KEYS);
} // namespace

// Retail: 0x06d00e80
CSrvShip::CSrvShip()
{
    DockedObjID = NO_OBJECT_ID;
    m_DockExitTimer = 0.0f;
    m_DockInUse = false;
    m_PendingRequest = nullptr;
    m_JettisonTimer = 0.0f;
    m_PendingBayCloses = 0;
    m_EquipStateData = nullptr;
    m_LaunchInvincible = false;
    m_LaunchObjID = NO_OBJECT_ID;
    m_JumpingIn = false;
    m_ReportTimeout = 0.0f;
    m_AccumulatedDamage = 0.0f;
    m_AccumulatedDamageTime = 0.0f;
}

// Retail: 0x06d00f70
CSrvShip::~CSrvShip()
{
    ShipForgetDockExited(this);

    DestroyNotify();
}

// Retail: 0x06d01040
bool CSrvShip::Create(Archetype::CRootArchetype* arch)
{
    return CreateOfClass(CObject::CLASS_SHIP, arch);
}

// Retail: 0x06d010a0
bool CSrvShip::Find(WorldObjectID const& id)
{
    return FindOfClass(CObject::CLASS_SHIP, id);
}

CShip* CSrvShip::Cship() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SHIP))
        return nullptr;
    return static_cast<CShip*>(obj);
}

// Retail: 0x06d010e0
void CSrvShip::SetEquipState(EquipState const& state)
{
    CSrvEqObj::CheckFuses();
    m_EquipIDs = state.EquipIDs;
    m_EquipStateData = state.Data;
}

// Further calls do nothing until LaunchComplete.
// Retail: 0x06d01110
void CSrvShip::ApplyLaunchInvincibility(WorldObjectID launchObjID)
{
    if (m_LaunchInvincible)
        return;
    m_LaunchInvincible = true;
    m_LaunchObjID = launchObjID;
    m_ReportTimeout = COMPLETION_REPORT_SECONDS;
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_LAUNCH;
    cmd.Protect = true;
    cmd.FromPlayers = true;
    cmd.MaxHPLoss = 0.0f;
    SetInvincible(cmd);
}

// The time of a report that is still missing goes on.
void CSrvShip::BeginJumpIn()
{
    if (!m_LaunchInvincible && !m_JumpingIn)
        m_ReportTimeout = COMPLETION_REPORT_SECONDS;
    m_JumpingIn = true;
}

void CSrvShip::TickReportTimeout(float dt)
{
    if (!m_LaunchInvincible && !m_JumpingIn)
        return;
    m_ReportTimeout -= dt;
    if (m_ReportTimeout > 0.0f)
        return;
    if (m_LaunchInvincible)
        LaunchComplete(m_LaunchObjID);
    if (m_JumpingIn)
        JumpInComplete(GetOwnerSystem()->GetSystemInfo()->NicknameID);
}

// Applies the damage of the zone when it is more than 1% of all hit points, but not in the first
// second. The time is never reset.
// Retail: 0x06d01150
void CSrvShip::TickZoneDamage(float dt)
{
    CObject* const raw = m_Object;
    CSimple const* const simple = static_cast<CSimple*>(raw);

    if (IsInvincible())
        return;

    Universe::IZone const* const zone = simple->GetCurrentZone();
    if (zone != nullptr)
    {
        float const rate = zone->GetDamage();
        if (rate > 0.0f)
        {
            m_AccumulatedDamage = rate * simple->GetZoneImmersion() * dt + m_AccumulatedDamage;
        }
    }

    m_AccumulatedDamageTime = dt + m_AccumulatedDamageTime;

    if (m_AccumulatedDamage == 0.0f)
        return;
    if (m_AccumulatedDamageTime <= ZONE_DAMAGE_DELAY_SECONDS)
        return;

    float const ratio = m_AccumulatedDamage / static_cast<CEqObj*>(raw)->GetTotalMaxHitPts();
    if (ratio <= ZONE_DAMAGE_MIN_RATIO)
        return;

    DamageList damage;
    damage.Cause = DamageCause::ZONE_DAMAGE;

    ApplyDamageRatio(ratio, damage);
    ApplyDamageList(damage);
    m_AccumulatedDamage = 0.0f;
}

// ratio is the part of its hit points that each part of the ship loses. true when something is
// destroyed.
// Retail: 0x06d012e0
bool CSrvShip::ApplyDamageRatio(float ratio, DamageList& damage)
{
    CObject* const raw = m_Object;

    if (ratio > 1.0f)
    {
        DamageHull(Ceqobj()->GetHitPts(), damage);
        damage.Destroyed = true;
        return true;
    }

    bool anyDestroyed = false;

    if (DamageHullScaled(static_cast<CSimple*>(raw)->GetMaxHitPts() * ratio,
                         s_ArmorReducesZoneDamage, damage))
        anyDestroyed = true;

    if (!damage.Destroyed)
    {
        EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
        EquipManager& equipment = static_cast<CEqObj*>(raw)->GetEquipManager();
        while (CEquip* equip = equipment.Traverse(walk))
        {
            if (DamageEquip(equip, equip->GetMaxHitPoints() * ratio, damage))
                anyDestroyed = true;
        }
    }

    if (!damage.Destroyed)
    {
        ArchGrpTraverser walk;
        ArchGroupManager const& groups = static_cast<CEqObj*>(raw)->GetArchGroups();
        while (ArchGroup const* group = groups.Traverse(walk))
        {
            if (DamageGroup(group, (float)(group->GetMaxHitPoints() * ratio), damage))
                anyDestroyed = true;
        }
    }

    return anyDestroyed;
}

// A ship that leaves through a dock object only waits until it is gone.
// Retail: 0x06d01450
bool CSrvShip::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))
        return false;

    if (DockedObjID == NO_OBJECT_ID)
    {
        CObject* const raw = m_Object;
        CSimple const* simple = ObjectCast<CSimple>(raw, CObject::CLASS_SIMPLE);

        if (simple->GetOwnerPlayer() == NO_CLIENT_ID)
        {
            raw->Update(dt, CObject::NO_SCANNER);
        }
        else if (!SinglePlayer())
        {
            m_Object->Update(dt, CObject::UPDATE_DUMB);
            TickReportTimeout(dt);
        }
        // In single player the client updates the ship of the player.

        TickJettison(dt);
        TickZoneDamage(dt);
        return true;
    }

    CObject* const dockedObj = m_Object;
    if (SinglePlayer())
    {
        if (!static_cast<CShip*>(dockedObj)->HasJumpedOut())
            return true;
        ShipQueueDockExited(this);
        DockedObjID = NO_OBJECT_ID;
        return true;
    }

    if (static_cast<CShip*>(dockedObj)->IsPlayer())
        return true;

    m_DockExitTimer -= dt;
    if (m_DockExitTimer > 0.0f)
        return true;

    dockedObj->EnableCollisionsR(true);
    ShipQueueDockExited(this);
    m_DockExitTimer = 0.0f;
    DockedObjID = NO_OBJECT_ID;
    return true;
}

// Drops one item after the other. The bay closes some time after the last one.
// Retail: 0x06d01550
void CSrvShip::TickJettison(float dt)
{
    if (m_Jettison.Count() == 0)
    {
        if (m_JettisonTimer == 0.0f)
            return;
        m_JettisonTimer = m_JettisonTimer - dt;
        if (m_JettisonTimer > 0.0f)
            return;
        while (m_PendingBayCloses > 0)
        {
            static_cast<CShip*>(m_Object)->CloseBay();
            --m_PendingBayCloses;
        }
        m_JettisonTimer = 0.0f;
        return;
    }

    if (m_JettisonTimer != 0.0f)
    {
        m_JettisonTimer = m_JettisonTimer - dt;
        if (m_JettisonTimer <= 0.0f)
            m_JettisonTimer = 0.0f;
    }
    if (m_JettisonTimer != 0.0f)
        return;
    if (static_cast<CShip*>(m_Object)->GetBayState() != BAY_OPEN)
        return;

    EquipDesc& desc = m_Jettison.Front();

    FLootRecord record;
    record.ID = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc.ArchID);
    record.ContentsArch = contents;
    record.ContentsHitPts = desc.Health * contents->HitPts;
    Archetype::CEquipmentArchetype const* const lootArch = contents->GetLootAppearance();
    record.Arch = lootArch;
    if (lootArch->Nickname.ID == contents->Nickname.ID)
        record.HitPts = record.ContentsHitPts;
    else
        record.HitPts = lootArch->HitPts;

    int const count = desc.Count;
    record.Count = count;

    ComputeJettisonLaunch(&record.Position, &record.Orientation, &record.Velocity);

    // Spins it around the X and Z axes.
    Matrix const& m = record.Orientation;
    float const a = (float)(
        (double)((float)rand() * RAND_SCALE_FLOAT) *
        LOOT_SPIN_RANGE - LOOT_SPIN_OFFSET);
    float const ax = m.e[0][0] * a;
    float const ay = m.e[1][0] * a;
    float const az = m.e[2][0] * a;
    float const b = (float)(
        (double)((float)rand() * RAND_SCALE_FLOAT) *
        LOOT_SPIN_RANGE - LOOT_SPIN_OFFSET);
    record.AngularVelocity = {m.e[0][2] * b + ax, m.e[1][2] * b + ay, m.e[2][2] * b + az};

    GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_JETTISONED, &record, 1);

    desc.SetCount(count - record.Count);

    if (desc.Count == 0)
    {
        ++m_PendingBayCloses;
        m_Jettison.Erase(m_Jettison.begin());
    }

    m_JettisonTimer = CShip::JETTISON_CLEARANCE_TIME;
}

// From the bay, or below the ship when the model has no bay hardpoints.
// Retail: 0x06d01860
void CSrvShip::ComputeJettisonLaunch(Vector* outPos, Matrix* outOrient, Vector* outVel)
{
    Archetype::CShipArchetype const* const arch =
        static_cast<Archetype::CShipArchetype const*>(m_Object->GetArchetype());

    long surface = 0;
    long external = 0;
    Vector dir;
    if (FindHardpoint(GetIndex(), arch->HPBaySurface.Value, surface) &&
        FindHardpoint(GetIndex(), arch->HPBayExternal.Value, external))
    {
        HardpointPosition(surface, arch->HPBaySurface.Value, outPos, outOrient);
        Vector externalPos;
        HardpointPosition(external, arch->HPBayExternal.Value, &externalPos, nullptr);
        dir = externalPos - *outPos;
    }
    else
    {
        *outPos = m_Object->GetPosition();
        *outOrient = m_Object->GetOrientation();
        dir = {-outOrient->e[0][1], -outOrient->e[1][1], -outOrient->e[2][1]};
    }

    *outVel = dir;

    // 0.75 to 1.25
    double const speed =
        ((double)((float)rand() * RAND_SCALE_FLOAT) * LOOT_JITTER_RANGE + LOOT_JITTER_MIN) *
        (double)g_GameConsts.JettisonedCargoVelocity;
    double const length = sqrt(
        ((double)outVel->x * outVel->x + (double)outVel->y * outVel->y) +
        (double)outVel->z * outVel->z);
    float const scale = (float)(speed / length);
    *outVel *= scale;

    Vector const velocity = GetVelocity();
    *outVel += velocity;
}

// Only for ships without a player: his ids come from PlayerData.
// Retail: 0x06d01c30
unsigned short CSrvShip::AllocateEquipID()
{
    if (Csimple()->GetOwnerPlayer() != NO_CLIENT_ID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Ship::allocate_equip_id (): Player tried to allocate id!");
        return SUBOBJ_ID_NONE;
    }
    return m_EquipIDs.CreateEquipID();
}

// Retail: 0x06d01a60
void CSrvShip::EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms)
{
    CSrvGameObject::EnterSystem(sys, parms);
    DockedObjID = NO_OBJECT_ID;
}

// A cruise disruptor takes an AI ship out of cruise.
// Retail: 0x06d01a10
void CSrvShip::ApplyDamageList(DamageList& damage)
{
    if (damage.Cause == DamageCause::CRUISE_DISRUPTER && Csimple()->GetOwnerPlayer() == NO_CLIENT_ID)
        ToggleCruise(false, true, NO_CLIENT_ID);
    CSrvEqObj::ApplyDamageList(damage);
}

// The AI followers hear that the death fuse of their leader burns.
// Retail: 0x06d01a90
bool CSrvShip::LightFuse(WorldObjectID sourceID, IDString const& fuseID,
                      unsigned short subObjID, float atT, float lifetime)
{
    bool const lit = CSrvEqObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID.ID != DEATH_COMM_FUSE.ID)
        return lit;

    CShip const* const raw = static_cast<CShip*>(m_Object);

    auto notifyFollower = [this](ObjRWWatcher const& entry)
    {
        IObjRW const* const follower = entry.Get();
        if (follower == nullptr)
            return;
        if (follower->IsPlayer())
            return;
        WorldObjectID const leaderID = GetID();
        SendBehaviorEvent(const_cast<CObject*>(follower->Cobject()), BehaviorManagerEvent::EVENT_OBJECT_DYING,
                          &leaderID);
    };

    for (ObjRWWatcher const& entry : raw->GetFormationFollowerSlots())
        notifyFollower(entry);
    for (ObjRWWatcher const& entry : raw->GetFollowFollowerSlots())
        notifyFollower(entry);
    return lit;
}

// Also the cargo that waits for the bay.
// Retail: 0x06d01c90
void CSrvShip::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    CSrvEqObj::CollectDroppableEquip(out);
    for (EquipDesc const& item : m_Jettison)
        out.push_back(item);
}

// The request ends when the callback returns false. Without a callback the client gets the
// answer, and only a busy dock keeps the request open.
// Retail: 0x06d01e80
void CSrvShip::RequestReturned(RequestEventType requestType, int response, int extra)
{
    if (m_PendingRequest != nullptr)
    {
        if (!m_PendingRequest->OnResult(requestType, response, extra))
        {
            m_PendingRequest = nullptr;
            m_DockInUse = false;
        }
        return;
    }
    GameClientID ownerPlayer = Csimple()->GetOwnerPlayer();
    WorldObjectID const id = GetID();
    g_ClientInterface->SendServerRequestReturned(ownerPlayer, id, requestType, response, extra);
    m_DockInUse = requestType == REQUEST_EVENT_DOCK && response == DOCK_HOST_RESPONSE_BUSY;
}

// Retail: 0x06d01f30
int CSrvShip::SetThrottle(float throttle)
{
    static_cast<CShip*>(m_Object)->SetThrottle(throttle);
    return 0;
}

// Retail: 0x06d01f50
int CSrvShip::SetAxisThrottle(Vector const& axisThrottle)
{
    static_cast<CShip*>(m_Object)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x06d01f70
int CSrvShip::SetNudgeVec(Vector const& nudgeVec)
{
    static_cast<CShip*>(m_Object)->SetNudgeVec(nudgeVec);
    return 0;
}

// Switches the engine on first.
// Retail: 0x06d01f90
int CSrvShip::SetStrafeDir(StrafeDir dir)
{
    CShip const* const raw = static_cast<CShip*>(m_Object);
    if (raw->GetStrafeDir() == dir)
        return 0;
    CEquip const* const engine = raw->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    // Freelancer 1.1 crashes without an engine.
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short const engineID = engine->GetID();
        ToggleItem(&engineID, true, NO_CLIENT_ID);
    }
    static_cast<CShip*>(m_Object)->SetStrafeDir(dir);
    return 0;
}

// Ends the protection of ApplyLaunchInvincibility.
// Retail: 0x06d02000
int CSrvShip::LaunchComplete(WorldObjectID baseObjID)
{
    if (!m_LaunchInvincible)
        return 0;

    m_LaunchInvincible = false;
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_LAUNCH;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    pub::Controller::LaunchCompleteMessage msg;
    msg.BaseObjID = baseObjID;
    msg.ShipID = GetID();
    SendToAll<Message::LAUNCH_COMPLETE>(msg);
    return 0;
}

// Also ends the protection of the jump.
// Retail: 0x06d02070
int CSrvShip::JumpInComplete(StarSystemID systemID)
{
    m_JumpingIn = false;
    pub::Controller::JumpInCompleteMessage msg;
    msg.SystemID = systemID;
    msg.ShipID = GetID();
    SendToAll<Message::JUMP_IN_COMPLETE>(msg);
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_DOCKING;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// Cargo in a pod goes with its pod; other cargo leaves through the bay.
// Retail: 0x06d020d0
int CSrvShip::JettisonCargo(unsigned short equipID, int count, GameClientID sourceClient)
{
    (void)sourceClient;
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;

    CECargo* const cargo =
        CECargo::Cast(static_cast<CEqObj*>(m_Object)->GetEquipManager().FindByID(equipID));
    if (cargo == nullptr)
        return OBJ_RESULT_NOT_FOUND;

    unsigned int amount = (unsigned int)count;
    if (amount >= cargo->GetCount())
        amount = cargo->GetCount();

    pub::Controller::CargoJettisonedMessage msg;
    msg.ShipID = GetID();
    msg.EquipID = equipID;
    msg.GoodID = Arch2Good(cargo->EquipArch()->GetID());
    msg.Count = amount;
    SendToAll<Message::CARGO_JETTISONED>(msg);

    CEquip* const pod = cargo->GetCargoPod();
    if (pod != nullptr)
    {
        DamageList damage;
        damage.Cause = DamageCause::CARGO_POD_JETTISON;
        damage.InflictorID = GetID();
        damage.InflictorOwner = Csimple()->GetOwnerPlayer();
        DestroyEquip(pod, DamageEntry::SubObjFate::LOOT, damage);
        ApplyDamageList(damage);
        return 0;
    }

    EquipDesc desc;
    if (!cargo->GetEquipDesc(desc))
        return OBJ_RESULT_REFUSED;
    desc.SetCount((int)amount);

    m_Jettison.Add(desc);

    static_cast<CShip*>(m_Object)->OpenBay();
    if (!SinglePlayer())
        cargo->RemoveFromStack(amount);
    GetOwnerSystem()->NotifyJettison(this, equipID, (int)amount);
    return 0;
}

// In single player the client has done it already. The server does not announce the same target
// again.
// Retail: 0x06d02340
int CSrvShip::SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = NO_CLIENT_ID;

    if (!(SinglePlayer() && sourceClient != NO_CLIENT_ID))
    {
        bool changed = false;
        CShip* const raw = static_cast<CShip*>(m_Object);
        if (raw->GetTarget() != target || raw->GetSubTarget() != subTarget)
        {
            changed = true;
            raw->SetTarget(target);
            raw->SetSubTarget(subTarget);
        }
        if (sourceClient == NO_CLIENT_ID && !changed)
            return 0;
    }

    WorldObjectID const id = GetID();
    GetOwnerSystem()->NotifySetTarget(id, SUBOBJ_ID_NONE, target, subTarget, sourceClient);
    return 0;
}

// When the server starts cruise, the thrusters go off.
// Retail: 0x06d02410
int CSrvShip::ToggleCruise(bool engage, bool instant, GameClientID sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = NO_CLIENT_ID;

    if (!(SinglePlayer() && sourceClient != NO_CLIENT_ID))
    {
        bool changed = false;
        CEEngine* const engine =
            CEEngine::Cast(static_cast<CEqObj*>(m_Object)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        // Freelancer 1.1 crashes without an engine.
        if (engine == nullptr)
            return OBJ_RESULT_REFUSED;
        if (engine->IsCruiseEngaged() != engage)
        {
            changed = true;
            if (engage && sourceClient == NO_CLIENT_ID)
                ToggleThrusters(false, NO_CLIENT_ID);
            engine->EngageCruise(engage, instant);
        }
        if (sourceClient == NO_CLIENT_ID && !changed)
            return 0;
    }

    WorldObjectID const id = GetID();
    GetOwnerSystem()->NotifyCruise(id, engage, instant, sourceClient);
    return 0;
}

// The server cannot use the thrusters during cruise. It switches the engine on first.
// Retail: 0x06d02500
int CSrvShip::ToggleThrusters(bool activate, GameClientID sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return OBJ_RESULT_REFUSED;
    if (IsDestroyed())
        return OBJ_RESULT_REFUSED;
    int const result = 0;
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = NO_CLIENT_ID;

    if (!(SinglePlayer() && sourceClient != NO_CLIENT_ID))
    {
        bool changed = false;
        CEqObj* const raw = static_cast<CEqObj*>(m_Object);
        CEquip* const engine = raw->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
        // Freelancer 1.1 crashes without an engine.
        if (engine == nullptr)
            return OBJ_RESULT_REFUSED;
        bool const cruiseActive = static_cast<CEEngine*>(engine)->IsCruiseEngaged();
        bool const engineActive = engine->IsActive();
        if (sourceClient == NO_CLIENT_ID && activate)
        {
            if (cruiseActive)
                return OBJ_RESULT_REFUSED;
            if (!engineActive)
            {
                unsigned short const engineID = engine->GetID();
                ToggleItem(&engineID, true, NO_CLIENT_ID);
            }
        }

        EquipTraverser walk(EQUIP_TYPE_THRUSTER);
        while (CEquip* thruster = raw->GetEquipManager().Traverse(walk))
        {
            if (thruster->IsActive() != activate)
            {
                changed = true;
                thruster->Activate(activate);
            }
        }
        if (sourceClient == NO_CLIENT_ID && !changed)
            return result;
    }

    WorldObjectID const id = GetID();
    GetOwnerSystem()->NotifyThrusters(id, activate, sourceClient);
    return result;
}

// Helpers local to this file.
namespace
{
    // Whether targetID is a gate to a system that does not exist.
    bool LeadsNowhere(CStarSystem* system, WorldObjectID targetID)
    {
        constexpr unsigned int GATE_TYPES = OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE;
        CSrvGameObject const* const gate = system->FindObject(targetID, GATE_TYPES);
        if (gate == nullptr || (gate->GetTypeBits() & GATE_TYPES) == 0)
            return false;
        CSolar const* const solar = ObjectCast<CSolar>(gate->Cobj(), CObject::CLASS_SOLAR);
        return solar != nullptr && SysDB_LookupSystem(solar->GetDestSystem()) == nullptr;
    }
} // namespace

// Ignored while another request is open. callback is kept until the request ends. A gate to a system
// that does not exist refuses a player, whose ship would never leave the tunnel.
// Retail: 0x06d02670
int CSrvShip::RequestEvent(RequestEventType requestType, WorldObjectID const* targetID, WorldObjectID const* secondID,
                  bool noTimeout, CRequestCB* callback)
{
    if (m_DockInUse)
        return 0;
    m_PendingRequest = callback;
    m_DockInUse = true;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        if (Csimple()->GetOwnerPlayer() != NO_CLIENT_ID && LeadsNowhere(GetOwnerSystem(), *targetID))
        {
            RequestReturned(requestType, DOCK_HOST_RESPONSE_NO_TERMINAL, pub::AI::NO_DOCK_PORT);
            return 0;
        }
        // the padding must be 0, too
        pub::Controller::DockRequestMessage msg = pub::Controller::DockRequestMessage();
        msg.ShipID = GetID();
        msg.DockTargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        msg.NoTimeout = noTimeout;
        SendToAll<Message::DOCK_REQUEST>(msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_FORMATION)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        SendToAll<Message::FORMATION_REQUEST>(msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_TRADELANE)
    {
        pub::Controller::TradelaneRequestMessage msg;
        msg.ShipID = GetID();
        msg.RingID = *targetID;
        msg.EndRingID = *secondID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        SendToAll<Message::TRADELANE_REQUEST>(msg);
        return 0;
    }
    m_DockInUse = false;
    return 0;
}

// Also ends the protection of the jump.
// Retail: 0x06d027a0
int CSrvShip::RequestCancel(RequestEventType requestType, WorldObjectID const* targetID, int /*unusedValue*/)
{
    m_PendingRequest = nullptr;
    m_DockInUse = false;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        pub::Controller::DockCancelMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        SendToAll<Message::DOCK_CANCEL>(msg);
    }
    else if (requestType == REQUEST_EVENT_FORMATION)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        SendToAll<Message::FORMATION_LEAVE>(msg);
    }
    else if (requestType == REQUEST_EVENT_TRADELANE)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        SendToAll<Message::TRADELANE_RELEASE>(msg);
    }

    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_DOCKING;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// Retail: 0x06d028c0
int CSrvShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                       bool midLane, float spawnOffset)
{
    if (static_cast<CShip*>(m_Object)->GoTradelane(entranceRing, secondRing, this, midLane, spawnOffset) != 0)
        return OBJ_RESULT_REFUSED;
    WorldObjectID const secondRingID = (secondRing != nullptr) ? secondRing->GetID() : NO_OBJECT_ID;
    WorldObjectID const entranceID = entranceRing->GetID();
    WorldObjectID const shipID = GetID();
    GetOwnerSystem()->NotifyGoTradelane(shipID, entranceID, secondRingID, midLane, spawnOffset);
    return 0;
}

// Retail: 0x06d02880
int CSrvShip::StopTradelane()
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->StopTradelane();
    WorldObjectID const exitID = raw->GetTradelaneExitRing();
    WorldObjectID const entranceID = static_cast<CShip*>(m_Object)->GetTradelaneEntranceRing();
    WorldObjectID const shipID = GetID();
    GetOwnerSystem()->NotifyStopTradelane(shipID, entranceID, exitID);
    return 0;
}

// The client of a player is told.
// Retail: 0x06d02940
FormationRtype CSrvShip::SetFormationOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->FormationOffset = offset;
    GameClientID const owner = Csimple()->GetOwnerPlayer();
    if (owner == NO_CLIENT_ID)
        return FORMATION_RTYPE_OK;

    IObjRW* leader = nullptr;
    GetFormationLeader(leader);
    WorldObjectID const leaderID = (leader != nullptr) ? leader->GetID() : NO_OBJECT_ID;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return FORMATION_RTYPE_OK;
}

// The client of a player is told.
// Retail: 0x06d029c0
FormationRtype CSrvShip::SetFormationLeader(IObjRW const* leader)
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->SetFormationLeader(leader);

    GameClientID const owner = Csimple()->GetOwnerPlayer();
    if (owner == NO_CLIENT_ID)
        return FORMATION_RTYPE_OK;

    Vector offset;
    GetFormationOffset(offset);
    WorldObjectID const leaderID = (leader != nullptr) ? leader->GetID() : NO_OBJECT_ID;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x06d02a50
FormationRtype CSrvShip::AddFormationFollower(IObjRW* follower)
{
    return static_cast<CShip*>(m_Object)->AddFormationFollower(follower);
}

// Retail: 0x06d02a80
FormationRtype CSrvShip::SetFollowOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->SetFollowOffset(offset);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x06d02a60
FormationRtype CSrvShip::RemoveFormationFollower(IObjRW const* follower)
{
    return static_cast<CShip*>(m_Object)->RemoveFormationFollower(follower);
}

// Retail: 0x06d02a70
int CSrvShip::GetFormationFollowerCount() const
{
    return static_cast<CShip*>(m_Object)->GetFormationFollowerCount();
}

// Retail: 0x06d02ac0
FormationRtype CSrvShip::AddFollowFollower(IObjRW* follower)
{
    return static_cast<CShip*>(m_Object)->AddFollowFollower(follower);
}

// Retail: 0x06d02ad0
FormationRtype CSrvShip::RemoveFollowFollower(IObjRW const* follower)
{
    return static_cast<CShip*>(m_Object)->RemoveFollowFollower(follower);
}

// Retail: 0x06d02aa0
FormationRtype CSrvShip::SetFollowLeader(IObjRW* leader)
{
    static_cast<CShip*>(m_Object)->SetFollowLeader(leader);
    return FORMATION_RTYPE_OK;
}

// Retail: 0x06d02ae0
int CSrvShip::GetData(void const*& outData) const
{
    outData = m_EquipStateData;
    return 0;
}
