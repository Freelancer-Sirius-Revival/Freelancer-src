// CSrvGuided (missiles) and CSrvBullet (gun rounds). SrvMine.cpp has the damage functions that
// missiles share with mines.
//
// Retail: Server.dll, classes Guided and Bullet.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "IVP/ivp_controller.h"
#include "Common/Projectile.h"
#include "Server/IServerTypes.h"

#include <cmath>
#include <cstdio>

// Constants local to this file.
namespace
{
    constexpr float MIN_TURN_DISTANCE_SQUARED = 0.0001f;
    constexpr double NAVIGATION_GAIN = 3.0;
} // namespace

// Retail: 0x06cf3ce0
CSrvGuided::CSrvGuided()
    : m_Phantom(nullptr)
    , m_Triggered(false)
    , m_TriggerObjID(0)
    , m_LastSeekStep(0)
{
}

// Retail: 0x06cf3db0
CSrvGuided::~CSrvGuided()
{
    CSrvGameObject::DestroyNotify();

    PhySys::DestroyPhantom(m_Phantom);
}

// Retail: 0x06cf3d70
unsigned int CSrvGuided::GetTypeBits() const
{
    return OBJ_GUIDED;
}

CGuided* CSrvGuided::Cguided() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_GUIDED))
        return nullptr;
    return static_cast<CGuided*>(obj);
}

// Retail: 0x06cf3e50
bool CSrvGuided::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_GUIDED);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_GUIDED))
        narrowed = nullptr;
    narrowed->Open(arch);

    return GetIndex() != INVALID_INSTANCE_INDEX;
}

// Retail: 0x06cf3ed0
bool CSrvGuided::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    return m_Object != nullptr;
}

// Starts the motor, and adds the proximity phantom when the munition has a detonation distance.
// Retail: 0x06cf4310
void CSrvGuided::Arm()
{
    PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);

    // the first Update must steer
    unsigned int const systemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    m_LastSeekStep = PhySys::GetStepCount(systemID) - 1;

    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (!(arch->DetonationDistSq > 0.0f))
        return;

    PhySys::PhantomParms parms;
    parms.PhysicalUnmoveable = 0;
    MatrixSetIdentity(parms.Orientation);

    parms.SystemID = systemID;

    std::sprintf(parms.Name, PhySys::GetCollisionGroup(m_Object));

    parms.Position = GetPosition();
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);
    parms.ResolveCompoundMindists = 1;

    float const radius = (float)std::sqrt((double)arch->DetonationDistSq);
    PhySys::CreatePhantom(parms, radius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
}

// Destroys the missile at the end of its lifetime or when something was in the phantom. A missile
// that no longer sees its target loses it.
// Retail: 0x06cf3f10
bool CSrvGuided::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    CGuided* const cg = Cguided();
    cg->Update(dt, CObject::UPDATE_DEFAULT);

    // also NaN
    if (!(cg->GetLifetime() >= 0.0f))
    {
        Destroy(DESTROY_FUSE, 0);
        return !IsDestroyed();
    }

    // The phantom becomes active one update after the launch.
    if (!PhySys::GetCollisionStatePhantom(m_Phantom))
        PhySys::SetCollisionStatePhantom(m_Phantom, true);
    else if (m_Triggered)
        Destroy(DESTROY_FUSE, m_TriggerObjID);

    Wakeup();

    Archetype::CMunitionArchetype const* const arch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    if (arch->Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return !IsDestroyed();

    IObjRW* const posTarget = Cguided()->GetTarget();
    if (posTarget == nullptr)
        return !IsDestroyed();

    // The aim point is the center of mass of the subtarget, or else of the target.
    Vector targetPos = {0.0f, 0.0f, 0.0f};
    {
        bool havePos = false;
        CObject const* const targetObj = posTarget->Cobject();
        if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_EQ_OBJ))
        {
            unsigned short const subTarget = Cguided()->GetSubTarget();
            if (SUBOBJ_ID_ROOT != subTarget)
            {
                havePos = static_cast<CEqObj const*>(targetObj)->GetSubObjCenterOfMass(
                    subTarget, targetPos);
            }
        }
        if (!havePos)
            targetPos = posTarget->GetCenterOfMass();
    }

    if (Cguided()->SeekerCanSee(targetPos))
    {
        Vector targetVel = {0.0f, 0.0f, 0.0f};
        IObjRW* const velTarget = Cguided()->GetTarget();
        if (velTarget != nullptr)
        {
            bool haveVel = false;
            CObject const* const targetObj = velTarget->Cobject();
            if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_EQ_OBJ))
            {
                unsigned short const subTarget = Cguided()->GetSubTarget();
                if (SUBOBJ_ID_ROOT != subTarget)
                {
                    haveVel = static_cast<CEqObj const*>(targetObj)->GetSubObjVelocity(
                        subTarget, targetVel);
                }
            }
            if (!haveVel)
                targetVel = velTarget->GetVelocity();
        }

        // Seek changes the velocities at the next physics step but reads the present ones. A
        // multiplayer server has more ticks than physics steps, so Seek runs once for each step
        // there. In single player each tick has a step.
        unsigned int const stepCount = PhySys::GetStepCount(GetOwnerSystem()->GetSystemInfo()->NicknameID);
        if (SinglePlayer() || stepCount != m_LastSeekStep)
        {
            m_LastSeekStep = stepCount;
            Seek(targetPos, targetVel);
        }
    }
    else
    {
        SetTarget(nullptr, SUBOBJ_ID_ROOT, 0);
    }

    return !IsDestroyed();
}

// Proportional navigation: turns the missile and keeps its speed along the nose.
// The order of the sums and the rounding to float decide the course. Do not change them.
// Retail: 0x06cf45a0
void CSrvGuided::Seek(Vector const& targetPos, Vector const& targetVel)
{
    Vector const& myPos = GetPosition();
    Vector relPos;
    relPos.x = (float)((double)targetPos.x - (double)myPos.x);
    relPos.y = (float)((double)targetPos.y - (double)myPos.y);
    relPos.z = (float)((double)targetPos.z - (double)myPos.z);

    Vector const myVel = GetVelocity();
    Vector relVel;
    relVel.x = (float)((double)targetVel.x - (double)myVel.x);
    relVel.y = (float)((double)targetVel.y - (double)myVel.y);
    relVel.z = (float)((double)targetVel.z - (double)myVel.z);

    // Only while the target comes closer.
    double const closing =
        ((double)relVel.z * (double)relPos.z +
         (double)relVel.y * (double)relPos.y) +
        (double)relVel.x * (double)relPos.x;
    if (closing < 0.0)
    {
        Vector cross;
        cross.z = (float)((double)relVel.y * (double)relPos.x -
                                     (double)relPos.y * (double)relVel.x);
        cross.y = (float)((double)relPos.z * (double)relVel.x -
                                     (double)relVel.z * (double)relPos.x);
        cross.x = (float)((double)relVel.z * (double)relPos.y -
                                     (double)relPos.z * (double)relVel.y);

        // too close
        double const distSq =
            ((double)relPos.z * (double)relPos.z +
             (double)relPos.y * (double)relPos.y) +
            (double)relPos.x * (double)relPos.x;
        if (distSq >= (double)MIN_TURN_DISTANCE_SQUARED)
        {
            // Turn rate of the line of sight.
            float const invDistSq = (float)(1.0 / distSq);
            Vector omega;
            omega.x = (float)((double)invDistSq * (double)cross.x);
            omega.y = (float)((double)invDistSq * (double)cross.y);
            omega.z = (float)((double)invDistSq * (double)cross.z);

            Vector desired;
            desired.x = (float)(NAVIGATION_GAIN * (double)omega.x);
            desired.y = (float)(NAVIGATION_GAIN * (double)omega.y);
            desired.z = (float)(NAVIGATION_GAIN * (double)omega.z);

            // This order differs from the one below.
            float const magnitude = (float)std::sqrt(
                ((double)desired.y * (double)desired.y +
                 (double)desired.z * (double)desired.z) +
                (double)desired.x * (double)desired.x);

            Archetype::CMunitionArchetype const* const arch =
                static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
            if (magnitude > arch->MaxAngularVelocity)
            {
                double const length = std::sqrt(
                    ((double)desired.x * (double)desired.x +
                     (double)desired.y * (double)desired.y) +
                    (double)desired.z * (double)desired.z);
                double const inverse = 1.0 / length;
                desired.x = (float)((double)desired.x * inverse);
                desired.y = (float)((double)desired.y * inverse);
                desired.z = (float)((double)desired.z * inverse);

                double const maxRate = (double)arch->MaxAngularVelocity;
                desired.x = (float)(maxRate * (double)desired.x);
                desired.y = (float)(maxRate * (double)desired.y);
                desired.z = (float)(maxRate * (double)desired.z);
            }

            Vector const angularVelocity = PhySys::GetAngularVelocityOS(m_Object);
            Vector negAngular;
            negAngular.x = -angularVelocity.x;
            negAngular.y = -angularVelocity.y;
            negAngular.z = -angularVelocity.z;

            Matrix const& orientation = m_Object->GetOrientation();
            Matrix const transposed(orientation.e[0][0], orientation.e[1][0], orientation.e[2][0],
                                    orientation.e[0][1], orientation.e[1][1], orientation.e[2][1],
                                    orientation.e[0][2], orientation.e[1][2], orientation.e[2][2]);

            // in object space
            Vector const localRate = RotateVector(transposed, desired);

            // This sets the turn rate to localRate.
            Vector change;
            change.x = (float)((double)negAngular.x + (double)localRate.x);
            change.y = (float)((double)negAngular.y + (double)localRate.y);
            change.z = (float)((double)negAngular.z + (double)localRate.z);
            PhySys::AddToAngularVelocityOS(m_Object, change);
        }
    }

    // The nose points along -Z.
    Vector const velocity = GetVelocity();
    Transform const& xform = GetTransform();
    Vector nose;
    nose.z = -xform.rotation.e[2][2];
    nose.y = -xform.rotation.e[1][2];
    nose.x = -xform.rotation.e[0][2];

    // Only when it flies forward.
    double const along =
        ((double)nose.z * (double)velocity.z +
         (double)nose.y * (double)velocity.y) +
        (double)velocity.x * (double)nose.x;
    if (!(along > 0.0))
        return;

    float const speed = (float)std::sqrt(
        ((double)velocity.z * (double)velocity.z +
         (double)velocity.y * (double)velocity.y) +
        (double)velocity.x * (double)velocity.x);

    Transform const& xform2 = GetTransform();
    Vector forward = {-xform2.rotation.e[0][2], -xform2.rotation.e[1][2], -xform2.rotation.e[2][2]};

    Vector wanted;
    wanted.z = (float)((double)forward.z * (double)speed);
    wanted.y = (float)((double)forward.y * (double)speed);
    wanted.x = (float)((double)forward.x * (double)speed);

    Vector negVelocity;
    negVelocity.z = -velocity.z;
    negVelocity.y = -velocity.y;
    negVelocity.x = -velocity.x;

    Vector change;
    change.z = (float)((double)wanted.z + (double)negVelocity.z);
    change.y = (float)((double)wanted.y + (double)negVelocity.y);
    change.x = (float)((double)wanted.x + (double)negVelocity.x);
    PhySys::AddToVelocity(m_Object, change);
}

// Only DESTROY_FUSE sets off the explosion, and not when a countermeasure destroyed the missile.
// Retail: 0x06cf4450
bool CSrvGuided::Destroy(DestroyType kind, unsigned int objID)
{
    CSrvGameObject::Destroy(kind, objID);

    if (kind != DESTROY_FUSE)
        return true;
    if (GetOwnerSystem()->FindObject(objID, OBJ_COUNTERMEASURE) != nullptr)
        return true;

    // An explosion needs a radius and an effect.
    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    if (arch->ExplosionArch.IsEmpty())
        return true;
    Archetype::Explosion* const explosion = Archetype::GetExplosion(arch->ExplosionArch);
    if (explosion == nullptr)
        return true;
    if (!((double)explosion->Radius > EXPLOSION_THRESHOLD))
        return true;
    if (!((double)explosion->Impulse > EXPLOSION_THRESHOLD) &&
        !((double)explosion->HullDamage > EXPLOSION_THRESHOLD) &&
        !((double)explosion->EnergyDamage > EXPLOSION_THRESHOLD))
        return true;

    ExplosionDamageEvent blast;
    blast.ExplodingObjID = GetID();
    blast.InflictorID = Cguided()->GetOwner();
    Archetype::CMunitionArchetype const* const munitionArch =
        static_cast<Archetype::CMunitionArchetype const*>(m_Object->GetArchetype());
    blast.Cause = munitionArch->CruiseDisruptor ? DamageCause::CRUISE_DISRUPTER : DamageCause::MISSILE_TORPEDO;
    blast.Position = GetPosition();
    blast.ExplosionArch = explosion;
    blast.SkipCollisionGroup = nullptr;
    GetOwnerSystem()->Explode(blast);

    return true;
}

// Any hit destroys the missile.
// Retail: 0x06cf4230
void CSrvGuided::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Only seeking munitions destroy the missile.
// Retail: 0x06cf4240
void CSrvGuided::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.Munition->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        damage.Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}

// Only for hits on objects without a player. The client of a player reports the others.
// Retail: 0x06cf4270
void CSrvGuided::OnCollision(CollisionEvent const& hit)
{
    if (hit.Other->GetID() == 0)
        return;

    CGuided* const cg = Cguided();

    if (hit.Other->Csimple()->GetOwnerPlayer() != 0)
        return;

    SPMunitionCollisionInfo info = {};
    info.ProjectileArchID = m_Object->GetArchetype()->Nickname.ID;
    info.AttackerID = cg->GetOwner();
    info.ObjectID = hit.Other->GetID();
    info.SubObjID = hit.OtherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);
}

// Something entered the proximity phantom.
// Retail: 0x06cf4ae0
void CSrvGuided::Added(CObject* obj)
{
    CObject* const root = GetRoot(obj);
    unsigned int id = 0;
    if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
        id = static_cast<CSimple*>(root)->GetID();

    // The missile must first get away from its own ship.
    CGuided* const cg = Cguided();
    if (id != 0 && id == cg->GetOwner() && cg->IsOwnerSafe())
        return;

    m_Triggered = true;
    m_TriggerObjID = id;
}

// Retail: 0x06ce1050
void CSrvGuided::Deleted(CObject* obj)
{
    (void)obj;
}

// The thrust of the motor in each physics step.
// Retail: 0x06cf4b50
void CSrvGuided::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    // From Delay to Delay + Lifetime.
    CGuided* const cg = Cguided();
    Archetype::MotorData const* const motor = cg->GetMotorArch();
    if (motor == nullptr)
        return;
    if (!(cg->GetSeekerElapsed() >= motor->Delay))
        return;
    double const burnEnd = (double)motor->Lifetime + (double)motor->Delay;
    if (!(burnEnd >= (double)cg->GetSeekerElapsed()))
        return;

    Archetype::MotorData const* const motor2 = Cguided()->GetMotorArch();
    Transform const& xform = GetTransform();
    Vector axis;
    axis = {xform.rotation.e[0][2], xform.rotation.e[1][2], xform.rotation.e[2][2]};

    float const mass = GetMass();
    float const amount = (float)(
        -(((double)mass * (double)motor2->Accel) *
          (double)eventSim->delta_time));
    Push(axis, amount);
}

// A change by a client is sent to the others even when the target stays the same. In single
// player such a change is only sent on.
// Retail: 0x06cf4c10
int CSrvGuided::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    if (sourceClient == NO_SOURCE_CLIENT)
        sourceClient = 0;

    if (Cguided()->Munitionarch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        return OBJ_RESULT_NOT_SUPPORTED;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CGuided* const cg = Cguided();
        if (cg->GetTarget() != target || cg->GetSubTarget() != subTarget)
        {
            changed = true;
            cg->SetTarget(target);
            cg->SetSubTarget(subTarget);
        }

        if (sourceClient == 0 && !changed)
            return 0;
    }

    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifySetTarget(objID, SUBOBJ_ID_ROOT, target, subTarget, sourceClient);

    return 0;
}

// Retail: 0x06d09b90
unsigned int CSrvBullet::GetTypeBits() const
{
    return OBJ_BULLET;
}

CBeam* CSrvBullet::Cbeam() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_BEAM))
        return nullptr;
    return static_cast<CBeam*>(obj);
}

// Retail: 0x06cf4d40
bool CSrvBullet::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_BEAM);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_BEAM))
        narrowed = nullptr;
    narrowed->Open(arch);

    return GetIndex() != INVALID_INSTANCE_INDEX;
}

// Bullets cannot be found by id.
// Retail: 0x06d02cb0
bool CSrvBullet::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// Retail: 0x06cf4dc0
bool CSrvBullet::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    CBeam* const cb = Cbeam();
    cb->Update(dt, CObject::UPDATE_DEFAULT);

    // also NaN
    if (!(cb->GetLifetime() >= 0.0f))
        Destroy(DESTROY_VANISH, 0);

    return !IsDestroyed();
}

// Bullets take no damage.
// Retail: 0x06d28880
void CSrvBullet::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvBullet::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Retail: 0x06d28880
void CSrvBullet::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Reports the hit and removes the round.
// Retail: 0x06cf4e40
void CSrvBullet::OnCollision(CollisionEvent const& hit)
{
    CBeam* const cb = Cbeam();
    SPMunitionCollisionInfo info = {};
    info.ProjectileArchID = m_Object->GetArchetype()->Nickname.ID;
    info.AttackerID = cb->GetOwner();
    info.ObjectID = hit.Other->GetID();
    info.SubObjID = hit.OtherSubObjID;
    GetOwnerSystem()->MunitionCollision(info);

    Destroy(DESTROY_FUSE, hit.Other->GetID());
}
