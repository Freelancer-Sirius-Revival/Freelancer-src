// CMine and CCounterMeasure: the mine and countermeasure game objects.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h"

#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;

// Helpers local to this file.
namespace
{
    bool s_MineInheritsAngularVelocity = true;

    const DecompExtended::Key MINE_KEYS[] = {
        DecompExtended::Bool("Mine", "inherit_angular_velocity", &s_MineInheritsAngularVelocity,
                           true, DecompExtended::SIDE_MUST_MATCH,
                           "On: a dropped mine spins with the angular velocity of the ship that "
                           "dropped it. Off: it leaves without spin."),
    };

    DecompExtended::Registration s_MineKeysRegistration(MINE_KEYS);
} // namespace

CMine::CMine(Class objectClass)
    : CProjectile(objectClass)
{
}

CMine::~CMine()
{
}

// First in the collision group of the owner, so that the two do not hit each other.
// Retail: 0x062aca30
void CMine::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    PhySys::CreateParms phy;
    _itoa((int)GetOwner(), phy.Name, PhySys::COLLISION_GROUP_NAME_RADIX);

    Archetype::CMineArchetype const* const arch = Minearch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    if (s_MineInheritsAngularVelocity)
        PhySys::AddToAngularVelocityOS(this, InverseRotateVector(m_Transform.rotation, angularVelocity));
}

// The mine can hit its owner from now on.
// Retail: 0x062aca10
void CMine::ExpireSafeTime()
{
    PhySys::SetCollisionGroup(this, "");
}

// Retail: 0x06262d50
Archetype::CMineArchetype const* CMine::Minearch()
{
    return static_cast<Archetype::CMineArchetype const*>(GetArchetype());
}

CCounterMeasure::CCounterMeasure(Class objectClass)
    : CProjectile(objectClass)
{
}

CCounterMeasure::~CCounterMeasure()
{
}

// Always takes over the spin of the ship, unlike a mine.
// Retail: 0x062a85a0
void CCounterMeasure::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    PhySys::CreateParms phy;
    _itoa((int)GetOwner(), phy.Name, PhySys::COLLISION_GROUP_NAME_RADIX);

    Archetype::CCounterMeasureArchetype const* const arch = CountermeasureArch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, InverseRotateVector(m_Transform.rotation, angularVelocity));
}

// It can hit its owner from now on.
// Retail: 0x062aca10
void CCounterMeasure::ExpireSafeTime()
{
    PhySys::SetCollisionGroup(this, "");
}

// Retail: 0x06262d50
Archetype::CCounterMeasureArchetype const* CCounterMeasure::CountermeasureArch()
{
    return static_cast<Archetype::CCounterMeasureArchetype const*>(GetArchetype());
}
