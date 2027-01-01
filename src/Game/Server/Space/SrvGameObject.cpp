// CSrvGameObject, the base of the server objects: destruction, changing the system, collisions
// and damage. Most IObjAffect functions are only refused here.
//
// Retail: Server.dll, Server\space\Gameobj.cpp, class GameObject.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "Common/PhySys.h"
#include <cmath>
#include <windows.h>
#include "RPC/IClient.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"
#include "Decomp/TextBuffer.h"

// Retail: 0x06cee360
CSrvGameObject::CSrvGameObject()
    : m_LastDamageTime(0.0)
    , m_Invincible(false)
    , m_InvincibleToPlayers(false)
    , m_MaxHPLoss(1.0f)
    , m_Destroyed(false)
    , m_InDamageCallback(false)
    , m_OwnerSystem(nullptr)
{
    m_PendingDamage.Cause = DamageCause::PENDING;
}

// The wrapper owns one reference.
// Retail: 0x06cee4a0
CSrvGameObject::~CSrvGameObject()
{
    m_Object->Release();
}

// Retail: 0x06cee630
bool CSrvGameObject::Destroy(DestroyType kind, WorldObjectID objID)
{
    Csimple()->SetHitPts(0.0f);

    m_OwnerSystem->OnObjectDestroyed(this, kind);
    (void)objID;

    DestroyNotify();
    return true;
}

// In single player the ship of the player stays connected.
// Retail: 0x06cee670
void CSrvGameObject::DestroyNotify()
{
    m_Destroyed = true;

    if (SinglePlayer())
    {
        if (OwnerPlayer() != NO_CLIENT_ID)
            return;
    }

    Csimple()->Disconnect(m_OwnerSystem);
}

// Retail: 0x06cee6d0
bool CSrvGameObject::IsDestroyed() const
{
    return m_Destroyed;
}

// parms is the physics state from LeaveSystem, or null. In multiplayer the client of a player
// controls his objects.
// Retail: 0x06cee6e0
void CSrvGameObject::EnterSystem(CStarSystem* sys, const PhySys::CreateParms* parms)
{
    m_OwnerSystem = sys;

    if (parms != nullptr)
        m_Object->RemakePhysical(*parms, 0.0f);

    if (!SinglePlayer() && OwnerPlayer() != NO_CLIENT_ID)
    {
        const Quaternion orientation = MatrixToQuaternion(m_Object->GetOrientation());

        CSimple* const simple = Csimple();
        const Vector angularVelocity = m_Object->GetAngularVelocity();
        const Vector velocity = m_Object->GetVelocity();
        PhySys::RCBegin(simple, m_Object->GetPosition(), velocity, orientation, angularVelocity);
    }

    if (SinglePlayer() && OwnerPlayer() != NO_CLIENT_ID)
        return;
    Csimple()->Connect(sys);
}

// outParms (can be null) receives the physics state for EnterSystem.
// Retail: 0x06cee810
void CSrvGameObject::LeaveSystem(PhySys::CreateParms* outParms)
{
    CObject* const raw = m_Object;

    m_OwnerSystem->NotifyObjectLeft(Csimple()->GetID());

    if (!SinglePlayer() && OwnerPlayer() != NO_CLIENT_ID)
        PhySys::RCEnd(Csimple());

    if (outParms != nullptr)
    {
        // The hull alone: CShip::GetMass adds the equipment to the mass of the new body again.
        outParms->Mass = raw->CObject::GetMass();
        outParms->InertiaSet = 1;
        Vector inertia;
        if (raw->BodyPtr != nullptr)
            inertia = PhySys::GetMomentOfInertia(raw);
        else
        {
            inertia = {0.0f, 0.0f, 0.0f};
        }
        outParms->Inertia = inertia;
        outParms->EnableCollisions = PhySys::GetCollisionState(raw) ? 1 : 0;
        PhySys::GetDamping(raw, outParms->LinearDamping,
                           outParms->AngularDamping);
        CopyToBuffer(outParms->Name, PhySys::GetCollisionGroup(raw));
    }

    raw->UnmakePhysical();

    if (!(SinglePlayer() && OwnerPlayer() != NO_CLIENT_ID))
        Csimple()->Disconnect(m_OwnerSystem);
    m_OwnerSystem = nullptr;
}

// Retail: 0x06cee980
void CSrvGameObject::OnObjectLeftSystem(WorldObjectID objID)
{
    BehaviorLeftSystemEvent event;
    event.GateID = NO_OBJECT_ID;
    event.GateType = 0;
    event.ShipID = objID;
    SendBehaviorEvent(m_Object, BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM, &event);
}

// Retail: 0x06cee9e0
bool CSrvGameObject::Update(float dt)
{
    (void)dt;
    return !IsDestroyed();
}

// Damages the other object, unless it belongs to a player: his client reports that.
// Retail: 0x06cee9f0
void CSrvGameObject::OnCollision(const CollisionEvent& hit)
{
    if (hit.Other->GetID() == NO_OBJECT_ID)
        return;
    if (hit.Other->OwnerPlayer() != NO_CLIENT_ID)
        return;

    const Vector otherVelocity = hit.Other->GetVelocity();
    const Vector ownVelocity = GetVelocity();
    const float rx = ownVelocity.x - otherVelocity.x;
    const float ry = ownVelocity.y - otherVelocity.y;
    const float rz = ownVelocity.z - otherVelocity.z;

    const float ownMass = GetMass();
    const float otherMass = hit.Other->GetMass();
    const float speed = (float)sqrt(((double)rx * rx
                                                 + (double)rz * rz)
                                                + (double)ry * ry);
    const float amount = Collision::CalcCollisionDamage(speed, otherMass, ownMass);

    CollisionDamageInfo record;
    record.SourceID = GetID();
    record.TargetSubObjID = hit.OtherSubObjID;
    record.Damage = amount;
    m_OwnerSystem->CollisionDamage(record, hit.Other);
}

// Retail: 0x06ceeb00
void CSrvGameObject::DamageSubObj(const SubObjDamage& hit, DamageList& damage)
{
    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.Damage, damage);
}

// Retail: 0x06ceeb40
void CSrvGameObject::MunitionHit(const MunitionImpact& hit, DamageList& damage)
{
    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.Munition->HullDamage, damage);
}

int GetExplosionBandAt(const ExplosionDamageEvent& blast, double distance)
{
    const float outer = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    const float middle = outer * EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE;
    const float inner = outer * EXPLOSION_INNER_RADIUS_SQUARED_SCALE;

    if (distance <= 0.0)
        distance = 0.0;
    if (distance < inner)
        return EXPLOSION_FULL_DAMAGE_BAND;
    if (distance < middle)
        return 2;
    if (distance < outer)
        return 1;
    return 0;
}

void SendBehaviorEvent(CObject* object, BehaviorManagerEvent::Type type, const void* data)
{
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* const behavior = static_cast<CEqObj*>(object)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;
    BehaviorManagerEvent event;
    event.EventType = type;
    event.Data = const_cast<void*>(data);
    behavior->OnEvent(&event);
}

int GetExplosionBand(const ExplosionDamageEvent& blast, const Vector& center, float radius)
{
    const double dx = (double)blast.Position.x - center.x;
    const double dy = (double)blast.Position.y - center.y;
    const double dz = (double)blast.Position.z - center.z;
    return GetExplosionBandAt(blast, ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius);
}

// Negative hull damage, which repairs, counts by its size.
void CSrvGameObject::SetOffExplosion(const Archetype::Explosion* explosion, DamageCause cause,
                                     WorldObjectID inflictorID, const char* skipCollisionGroup)
{
    constexpr double THRESHOLD = 0.0001;
    if (explosion == nullptr || explosion->Radius <= THRESHOLD)
        return;
    if (explosion->Impulse <= THRESHOLD && std::fabs(explosion->HullDamage) <= THRESHOLD &&
        explosion->EnergyDamage <= THRESHOLD)
        return;

    ExplosionDamageEvent blast;
    blast.ExplodingObjID = GetID();
    blast.InflictorID = inflictorID;
    blast.Cause = cause;
    blast.Position = GetPosition();
    blast.ExplosionArch = explosion;
    blast.SkipCollisionGroup = skipCollisionGroup;
    GetOwnerSystem()->Explode(blast);
}

void CSrvGameObject::SetOffArchExplosion(DamageCause cause, WorldObjectID inflictorID,
                                         const char* skipCollisionGroup)
{
    const IDString& explosionID = m_Object->GetArchetype()->ExplosionArch;
    if (!explosionID.IsEmpty())
        SetOffExplosion(Archetype::GetExplosion(explosionID), cause, inflictorID, skipCollisionGroup);
}

// Full damage within a third of the radius, 2/3 within two thirds, 1/3 up to the radius.
// Retail: 0x06ceeb80
void CSrvGameObject::ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage)
{
    Vector center;
    const float objRadius = m_Object->GetPhysicalRadiusR(center);
    const int band = GetExplosionBand(blast, center, objRadius);
    if (band == 0)
        return;

    const float resistance = m_Object->GetArchetype()->ExplosionResistance;
    const float amount = (float)(
        (((double)band * EXPLOSION_DAMAGE_PER_BAND) * blast.ExplosionArch->HullDamage) * resistance);
    DamageHull(amount, damage);
}

float CSrvGameObject::RepairedHitPts(float current, double damage, float maximum)
{
    const float repaired = (float)(current - damage);
    const float capped = (repaired < maximum) ? repaired : maximum;
    return (capped > current) ? capped : current;
}

// true when this entry destroys the hull. In the original, a negative amount destroys the hull;
// here it repairs.
// Retail: 0x06ceec90
bool CSrvGameObject::DamageHull(float amount, DamageList& damage)
{
    if (amount == 0.0f)
        return false;

    const float current = GetPendingHitPoints(damage, SUBOBJ_ID_ROOT, Csimple()->GetHitPts());
    float newHitPts = current;
    if (amount > 0.0f)
    {
        const float left = current - amount;
        newHitPts = (left > 0.0f) ? left : 0.0f;
    }
    else if (amount < 0.0f)
    {
        newHitPts = RepairedHitPts(current, amount, Csimple()->GetMaxHitPts());
    }

    // A protected object keeps at least (1 - GetMaxHPLoss()) of the hull.
    if (IsDamageBlocked(damage))
    {
        const float maxHitPts = Csimple()->GetMaxHitPts();
        const float floor = 1.0f - GetMaxHPLoss();
        const double invMax = 1.0 / (double)maxHitPts;
        if (current * invMax < floor)
            newHitPts = current;
        else if (newHitPts * invMax < floor)
            newHitPts = floor * maxHitPts;
    }

    if (newHitPts == current)
        return false;

    if (newHitPts > current)
        damage.AddRepairEntry(SUBOBJ_ID_ROOT, newHitPts);
    else
        damage.AddDamageEntry(SUBOBJ_ID_ROOT, newHitPts, DamageEntry::SubObjFate::NONE);
    if (newHitPts <= 0.0f)
    {
        damage.Destroyed = true;
        return true;
    }
    return false;
}

CSimple* CSrvGameObject::Csimple() const
{
    return static_cast<CSimple*>(Cobj());
}

// Retail: 0x06ce83c0
GameClientID CSrvGameObject::OwnerPlayer() const
{
    return Csimple()->GetOwnerPlayer();
}

float GetPendingHitPoints(const DamageList& damage, unsigned short subObjID, float present)
{
    const float pending = damage.GetHitPtsLeft(subObjID);
    return pending < 0.0f ? present : pending;
}

// Retail: 0x06ce61a0
bool CSrvGameObject::IsInvincibleToPlayers() const
{
    return m_InvincibleToPlayers;
}

// Retail: 0x06ce61b0
bool CSrvGameObject::IsInvincible() const
{
    return m_Invincible;
}

// Retail: 0x06ce61c0
float CSrvGameObject::GetMaxHPLoss() const
{
    return m_MaxHPLoss;
}

// Lists the parts whose relative health is below statusCeiling. 2.0 lists everything.
// Retail: 0x06ceee20
void CSrvGameObject::GetDamageList(DamageList& out, float statusCeiling) const
{
    const CSimple* const simple = Csimple();
    if (simple == nullptr)
        return;
    // The client would destroy an object whose list has a hull of 0.
    if (simple->GetMaxHitPts() == 0.0f)
        return;
    if (simple->GetRelativeHealth() >= statusCeiling)
        return;
    out.AddDamageEntry(SUBOBJ_ID_ROOT, simple->GetHitPts(),
                         DamageEntry::SubObjFate::NONE);
}

// A call inside a damage callback works, but writes an error. The clients are told before the
// object is destroyed.
// Retail: 0x06ceee70
void CSrvGameObject::ApplyDamageList(DamageList& damage)
{
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              __FILE__, __LINE__,
              (unsigned int)GetID(), m_Object->GetArchetype()->Nickname.GetLogString(),
              DamageList::DmgCauseToString(damage.Cause));
    }

    SetInDamageCallback(true);

    if (damage.Count != 0)
    {
        for (const DamageEntry& entry : damage.Entries)
        {
            if (entry.SubObjID == SUBOBJ_ID_ROOT)
                ApplyRootDamage(entry);
        }
        m_OwnerSystem->DamageObject(this, &damage);
    }

    if (damage.Destroyed && !IsDestroyed() && !IsDamageBlocked(damage))
        Destroy(DESTROY_FUSE, damage.InflictorID);

    SetInDamageCallback(false);
}

// Retail: 0x06ceef70
void CSrvGameObject::ApplyRootDamage(const DamageEntry& entry)
{
    Csimple()->SetHitPts(entry.HitPts);
}

// Retail: 0x06ce6190
bool CSrvGameObject::IsInDamageCallback() const
{
    return m_InDamageCallback;
}

// pending is emptied before its entries are applied, so that new ones can arrive.
void CSrvGameObject::FlushPendingDamage()
{
    DamageList local;
    local.Entries.insert(local.Entries.begin(), m_PendingDamage.Entries.begin(), m_PendingDamage.Entries.end());
    local.Count = m_PendingDamage.Count;
    local.Destroyed = m_PendingDamage.Destroyed;
    local.Cause = m_PendingDamage.Cause;
    local.InflictorID = m_PendingDamage.InflictorID;
    local.InflictorOwner = m_PendingDamage.InflictorOwner;
    m_PendingDamage.Entries.clear();
    m_PendingDamage.Count = 0;
    m_PendingDamage.Destroyed = false;
    ApplyDamageList(local);
}

// false applies the damage that was queued inside the callback.
// Retail: 0x06ceefa0
void CSrvGameObject::SetInDamageCallback(bool in)
{
    m_InDamageCallback = in;
    if (in || m_PendingDamage.Count == 0)
        return;
    FlushPendingDamage();
}

// Causes from DAMAGE_CAUSE_WORLD_END up are never blocked.
// Retail: 0x06cef0b0
bool CSrvGameObject::IsDamageBlocked(const DamageList& damage) const
{
    if ((int)damage.Cause >= DAMAGE_CAUSE_WORLD_END)
        return false;
    if (damage.InflictorOwner != NO_CLIENT_ID)
        return IsInvincibleToPlayers();
    return IsInvincible();
}

// Replaces the command of the same type. One command is enough for protection; the smallest
// MaxHPLoss counts.
// Retail: 0x06cef0f0
void CSrvGameObject::SetInvincible(const Invincibility& cmd)
{
    m_Invincible = cmd.Protect;
    m_InvincibleToPlayers = cmd.FromPlayers;
    m_MaxHPLoss = cmd.MaxHPLoss;

    bool newFlag = true;
    for (Invincibility& known : m_Invincibilities)
    {
        if (known.Type == cmd.Type)
        {
            known = cmd;
            newFlag = false;
            continue;
        }
        if (!m_Invincible)
            m_Invincible = known.Protect;
        if (!m_InvincibleToPlayers)
            m_InvincibleToPlayers = known.FromPlayers;
        const float current = m_MaxHPLoss;
        const float node = known.MaxHPLoss;
        m_MaxHPLoss = (node > current) ? current : node;
    }

    if (newFlag)
        m_Invincibilities.push_back(cmd);
}

void CSrvGameObject::ProtectFully(InvincibilityReason reason)
{
    Invincibility cmd;
    cmd.Type = reason;
    cmd.Protect = true;
    cmd.FromPlayers = true;
    cmd.MaxHPLoss = 0.0f;
    SetInvincible(cmd);
}

void CSrvGameObject::EndProtection(InvincibilityReason reason)
{
    Invincibility cmd;
    cmd.Type = reason;
    SetInvincible(cmd);
}

CObject* CSrvGameObject::Cobj() const
{
    return ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE);
}

// Retail: 0x06cef1c0
unsigned int CSrvGameObject::GetTypeBits() const
{
    return Csimple()->GetType();
}

// Inside a damage callback the change waits for its end. With 0 hit points in the archetype only a
// relative health of 0 changes the object, because any other would destroy it as well.
// Retail: 0x06cef1e0
void CSrvGameObject::SetRelativeHealth(float relative)
{
    if (Csimple()->GetMaxHitPts() == 0.0f && relative > 0.0f)
        return;
    m_PendingDamage.AddDamageEntry(SUBOBJ_ID_ROOT, Csimple()->GetMaxHitPts() * relative,
                                   DamageEntry::SubObjFate::NONE);
    if (relative <= 0.0f)
        m_PendingDamage.Destroyed = true;
    if (IsInDamageCallback())
        return;
    FlushPendingDamage();
}

// Retail: 0x06cef340
FormationRtype CSrvGameObject::SetFormationLeader(const IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::SetFormationOffset(const Vector&) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::AddFormationFollower(IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::RemoveFormationFollower(const IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::SetFollowLeader(IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::SetFollowOffset(const Vector&) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::AddFollowFollower(IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06cef340
FormationRtype CSrvGameObject::RemoveFollowFollower(const IObjRW*) { return FORMATION_RTYPE_REFUSED; }

// Retail: 0x06d567c0
int CSrvGameObject::GetFormationFollowerCount() const { return 0; }

// Retail: 0x06cef350
int CSrvGameObject::ToggleThrusters(bool, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef350
int CSrvGameObject::PlayShipVoice(ShipVoiceNotice) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef360
int CSrvGameObject::RequestEvent(RequestEventType, const WorldObjectID*, const WorldObjectID*, bool, CRequestCB*)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef370
int CSrvGameObject::JettisonCargo(unsigned short, int, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef370
int CSrvGameObject::TractorAll(const unsigned short*, const std::vector<IObjRW*>&, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef370
int CSrvGameObject::TractorSingle(const unsigned short*, const IObjRW*, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef370
int CSrvGameObject::SetTarget(IObjRW*, unsigned short, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef370
int CSrvGameObject::ToggleItem(const unsigned short*, bool, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef370
int CSrvGameObject::ToggleCruise(bool, bool, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef370
int CSrvGameObject::UseItem(unsigned short, unsigned, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef370
int CSrvGameObject::RequestCancel(RequestEventType, const WorldObjectID*, int) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef380
int CSrvGameObject::FireWeapons(const unsigned short*, unsigned, const Vector*, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef380
int CSrvGameObject::SetGunTarget(const unsigned short*, IObjRW*, unsigned short, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef380
int CSrvGameObject::GoTradelane(const IObjInspect*, const IObjInspect*, bool, float)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}

// Retail: 0x06cef390
int CSrvGameObject::StopTradelane() { return OBJ_RESULT_NOT_SUPPORTED; }

// Creates the engine instance before Open.
bool CSrvGameObject::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(objectClass);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    m_Object->Open(arch);

    return m_Object != nullptr;
}

bool CSrvGameObject::FindOfClass(CObject::Class objectClass, const WorldObjectID& id)
{
    m_Object = CObject::Find(id, objectClass);
    return m_Object != nullptr;
}

// Not supported by the base class. CSrvEqObj and CSrvShip override most of these.
// Retail: 0x06cef3a0
int CSrvGameObject::SetThrottle(float) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetAxisThrottle(const Vector&) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetNudgeVec(const Vector&) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetStrafeDir(StrafeDir) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3a0
int CSrvGameObject::LaunchComplete(WorldObjectID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3a0
int CSrvGameObject::JumpInComplete(StarSystemID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x06cef3b0
void CSrvGameObject::MarkForPlayer(GameClientID playerID, MarkObjMode markType)
{
    std::list<GameClientID>::iterator it = m_MarkedByPlayers.begin();
    while (it != m_MarkedByPlayers.end() && *it != playerID)
        ++it;

    if (markType == MARK_OBJ_MARK)
    {
        if (it == m_MarkedByPlayers.end())
            m_MarkedByPlayers.push_back(playerID);
        return;
    }
    if (markType == MARK_OBJ_UNMARK)
    {
        if (it != m_MarkedByPlayers.end())
            m_MarkedByPlayers.erase(it);
    }
}

// Retail: 0x06cef450
bool CSrvGameObject::IsMarkedBy(GameClientID playerID) const
{
    for (GameClientID markedBy : m_MarkedByPlayers)
    {
        if (markedBy == playerID)
            return true;
    }
    return false;
}
