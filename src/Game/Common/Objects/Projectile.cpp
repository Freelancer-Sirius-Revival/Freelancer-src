// The projectile objects: CProjectile, CMunition, CGuided (guided missiles) and CBeam.
//
// Retail: Common.dll, Common\CGuided.cpp and Common\CBeam.cpp.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h"

#include "Common/PhySys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;

// Helpers local to this file.
namespace
{
    void SetInstanceUserData(long instance, CBeam* beam)
    {
        DALib::g_Engine->SetInstanceUserData(instance, beam);
    }

    bool s_SeekerFovCheck = true;

    const DecompExtended::Key GUIDED_KEYS[] = {
        DecompExtended::Bool("Missiles", "seeker_fov_check", &s_SeekerFovCheck, true,
                           DecompExtended::SIDE_SERVER,
                           "On: a guided missile keeps its target only while the target is "
                           "inside its seeker cone (seeker_fov_deg) and range. Off: the range "
                           "alone counts, so a missile turns back for a target behind it."),
    };

    DecompExtended::Registration s_GuidedKeysRegistration(GUIDED_KEYS);
} // namespace

// Retail: 0x062afa90
CProjectile::CProjectile(Class objectClass)
    : CSimple(objectClass)
{
    m_OwnerID = 0;
    m_OwnerSafeTime = 0.0f;
}

CProjectile::~CProjectile()
{
}

// InitPhysics needs the owner.
// Retail: 0x062afac0
void CProjectile::Init(const CreateParms& parms)
{
    m_OwnerID = parms.OwnerID;
    CSimple::Init(parms);
    const Archetype::CProjectileArchetype* const proj = Projarch();
    m_Lifetime = proj->Lifetime;
    m_OwnerSafeTime = proj->OwnerSafeTime;
}

// Retail: 0x062afb00
int CProjectile::Update(float dt, unsigned flags)
{
    CObject::Update(dt, flags);
    m_Lifetime -= dt;
    if (m_OwnerSafeTime <= 0.0f)
        return 0;

    m_OwnerSafeTime -= dt;
    if (m_OwnerSafeTime <= 0.0f)
    {
        m_OwnerSafeTime = 0.0f;
        ExpireSafeTime();
    }
    return 0;
}

// Retail: 0x06262d50
const Archetype::CProjectileArchetype* CProjectile::Projarch() const
{
    return static_cast<const Archetype::CProjectileArchetype*>(GetArchetype());
}

// Retail: 0x06286090
void CProjectile::SetDead()
{
    m_Lifetime = -1.0f;
}

// Retail: 0x062860a0
const unsigned int& CProjectile::GetOwner() const
{
    return m_OwnerID;
}

// Retail: 0x06286070
bool CProjectile::IsAlive() const
{
    return m_Lifetime >= 0.0f;
}

// A negative safe time does not end.
// Retail: 0x062afb70
bool CProjectile::IsOwnerSafe() const
{
    return m_OwnerSafeTime < 0.0f || m_OwnerSafeTime > 0.0f;
}

// Retail: 0x06286380
CMunition::CMunition(Class objectClass)
    : CProjectile(objectClass)
{
}

// Retail: 0x06286c80
CMunition::~CMunition()
{
}

// Retail: 0x06262d50
const Archetype::CMunitionArchetype* CBeam::Munitionarch() const
{
    return static_cast<const Archetype::CMunitionArchetype*>(GetArchetype());
}

// Retail: 0x06262d50
const Archetype::CMunitionArchetype* CMunition::Munitionarch() const
{
    return static_cast<const Archetype::CMunitionArchetype*>(GetArchetype());
}

// Retail: 0x062acbd0
CGuided::CGuided(Class objectClass)
    : CMunition(objectClass)
{
    m_SubTarget = SUBOBJ_ID_NONE;
    m_MotorArch = nullptr;
}

// Retail: 0x062acc40
CGuided::~CGuided()
{
}

// Retail: 0x062accb0
void CGuided::Init(const CreateParms& parms)
{
    CProjectile::Init(parms);
    const CWatchable* newTarget = parms.Target;
    m_TargetWatch.Set(newTarget);
    m_SubTarget = parms.SubTarget;
    m_SeekerElapsed = 0.0f;
    const Archetype::CMunitionArchetype* const mun = Munitionarch();
    if (mun->Motor.IsEmpty())
        m_MotorArch = nullptr;
    else
        m_MotorArch = Archetype::GetMotor(mun->Motor.ID);
}

// Retail: 0x062acd40
int CGuided::Update(float dt, unsigned flags)
{
    m_SeekerElapsed += dt;
    return CProjectile::Update(dt, flags);
}

// True inside the cone and the range.
// Retail: 0x062acd60
bool __cdecl CGuided::SeekerCanSee(const Vector& from, const Vector& target, const Vector& forward,
                                     const Archetype::CMunitionArchetype* arch)
{
    const float dx = target.x - from.x;
    const float dy = target.y - from.y;
    const float dz = target.z - from.z;
    const double distSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
    const double range = arch->SeekerRange;
    if (range * range <= distSq)
        return false;
    const double invDist = 1.0 / sqrt(distSq);
    const double dot = (dz * invDist * forward.z + dy * invDist * forward.y) + dx * invDist * forward.x;
    return dot >= arch->SeekerFovCos;
}

// Retail: 0x062ace20
bool CGuided::SeekerCanSee(const Vector& pos) const
{
    // Rounds differently from the static function.
    const float forwardX = -m_Transform.rotation.e[0][2];
    const float forwardY = -m_Transform.rotation.e[1][2];
    const float forwardZ = -m_Transform.rotation.e[2][2];
    const float dx = pos.x - m_Transform.translation.x;
    const float dy = pos.y - m_Transform.translation.y;
    const double dzWide = (double)pos.z - m_Transform.translation.z;
    const float dz = (float)dzWide;
    const double distSq = (dzWide * dz + (double)dy * dy) + (double)dx * dx;

    const Archetype::CMunitionArchetype* const mun = Munitionarch();
    const double range = mun->SeekerRange;
    if (distSq >= range * range)
        return false;

    if (!s_SeekerFovCheck)
        return true;

    const double invDist = 1.0 / sqrt(distSq);
    const double dot = (dz * invDist * forwardZ + dy * invDist * forwardY) + dx * invDist * forwardX;
    return dot >= mun->SeekerFovCos;
}

// A missile has no damping.
// Retail: 0x062acf00
void CGuided::InitPhysics(const Vector& velocity, const Vector& angularVelocity)
{
    PhySys::CreateParms phy;
    phy.LinearDamping = 0.0f;
    phy.AngularDamping = {0.0f, 0.0f, 0.0f};
    _itoa((int)GetOwner(), phy.Name, PhySys::COLLISION_GROUP_NAME_RADIX);
    phy.Mass = GetArchetype()->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, InverseRotateVector(m_Transform.rotation, angularVelocity));
}

// The missile can hit its owner from now on.
// Retail: 0x062aca10
void CGuided::ExpireSafeTime()
{
    PhySys::SetCollisionGroup(this, "");
}

// Retail: 0x06286890
IObjRW* CGuided::GetTarget() const
{
    return WatchedObject(m_TargetWatch);
}

// Retail: 0x062868c0
void CGuided::SetTarget(const IObjRW* target)
{
    if (!Munitionarch()->IsGuided())
        return;
    const CWatchable* newTarget = target;
    m_TargetWatch.Set(newTarget);
}

// Retail: 0x062868b0
unsigned short CGuided::GetSubTarget() const
{
    return m_SubTarget;
}

// Retail: 0x06286900
void CGuided::SetSubTarget(unsigned short subTargetID)
{
    if (Munitionarch()->IsGuided())
        m_SubTarget = subTargetID;
}

// Retail: 0x06286920
bool CGuided::MotorOn() const
{
    if (m_MotorArch == nullptr)
        return false;
    if (m_SeekerElapsed < m_MotorArch->Delay)
        return false;
    if ((double)m_MotorArch->Lifetime + m_MotorArch->Delay < m_SeekerElapsed)
        return false;
    return true;
}

// Retail: 0x06286960
const Archetype::MotorData* CGuided::GetMotorArch() const
{
    return m_MotorArch;
}

CBeam::CBeam(Class objectClass)
    : CMunition(objectClass)
{
    m_Moved = 0;
}

CBeam::~CBeam()
{
}

// A beam has no body.
// Retail: 0x062ad190
void CBeam::InitPhysics(const Vector& velocity, const Vector& angularVelocity)
{
    (void)angularVelocity;
    SetInstanceUserData(m_EngineInstanceID, this);
    _itoa((int)GetOwner(), m_CollisionGroup, PhySys::COLLISION_GROUP_NAME_RADIX);
    this->m_Velocity = velocity;
}

// Retail: 0x062ad1e0
void CBeam::ExpireSafeTime()
{
    m_CollisionGroup[0] = '\0';
}

// Retail: 0x062ad150
Vector CBeam::GetVelocity() const
{
    return m_Velocity;
}

// Retail: 0x062ad180
float CBeam::GetMass() const
{
    return 0.0f;
}

// Retail: 0x062ad090
void CBeam::Move(float dt)
{
    if (GetLifetime() < 0.0f)
        return;
    if (m_Moved == 0)
    {
        m_LastPos = m_Transform.translation;
        m_Moved = 1;
    }
    m_LastPos = m_Transform.translation;
    // The path of the beam depends on this rounding.
    const float stepZ = dt * m_Velocity.z;
    m_Transform.translation.x = (float)((double)dt * m_Velocity.x + m_Transform.translation.x);
    m_Transform.translation.y = (float)((double)dt * m_Velocity.y + m_Transform.translation.y);
    m_Transform.translation.z = stepZ + m_Transform.translation.z;
}

// Retail: 0x06286990
void CBeam::SetVelocity(const Vector& vel)
{
    m_Velocity = vel;
}

// Retail: 0x06286970
const Vector& CBeam::GetLastPos() const
{
    if (m_Moved != 0)
        return m_LastPos;
    return m_Transform.translation;
}

// Retail: 0x062869b0
const char* CBeam::GetCollisionGroup() const
{
    return m_CollisionGroup;
}
