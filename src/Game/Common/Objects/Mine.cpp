// CMine and CCounterMeasure: the mine and countermeasure game objects.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "Common/Projectile.h"
#include "ObjectInternal.h"

#include "Common/PhySys.h"
#include "Common/DecompExtended.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

// Helpers local to this file.
namespace
{
    // CMine::InitPhysics gives the mine the dropping ship's angular velocity.
    bool s_MineInheritsAngularVelocity = true;

    const DecompExtended::Key MINE_KEYS[] = {
        DecompExtended::Bool("Mine", "inherit_angular_velocity", &s_MineInheritsAngularVelocity,
                           true, DecompExtended::SIDE_MUST_MATCH,
                           "On: a dropped mine spins with the angular velocity of the ship that "
                           "dropped it. Off: it leaves without spin."),
    };

    DecompExtended::Registration s_MineKeysRegistration(MINE_KEYS);
} // namespace

// ============================================================================
// CMine implementation
// ============================================================================

CMine::CMine(Class objectClass)
    : CProjectile(objectClass)
{
}

CMine::~CMine()
{
}

// Share the owner collision group during safe time and optionally inherit the ship spin.
// Retail: 0x062aca30
void CMine::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // The name is _itoa(the owner, radix 24). No null test on the archetype and no zero test
    // on the mass.
    PhySys::CreateParms phy;
    _itoa((int)GetOwner(), phy.Name, 0x18);

    Archetype::CMineArchetype const* const arch = Minearch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    // World-space angularVelocity rotated into object space.
    if (s_MineInheritsAngularVelocity)
        PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

// Retail: 0x062aca00
int CMine::Update(float dt, unsigned flags)
{
    return CProjectile::Update(dt, flags);
}

// Leave the owner collision group when safe time expires.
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

// ============================================================================
// CCounterMeasure implementation
// ============================================================================

CCounterMeasure::CCounterMeasure(Class objectClass)
    : CProjectile(objectClass)
{
}

CCounterMeasure::~CCounterMeasure()
{
}

// Countermeasures always inherit spin, regardless of the mine setting.
// Retail: 0x062a85a0
void CCounterMeasure::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    PhySys::CreateParms phy;
    _itoa((int)GetOwner(), phy.Name, 0x18);

    Archetype::CCounterMeasureArchetype const* const arch = CountermeasureArch();
    phy.Mass = arch->Mass;
    phy.LinearDamping = arch->LinearDrag / arch->Mass;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());
    PhySys::BuildIVPReal(this, phy);
    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

int CCounterMeasure::Update(float dt, unsigned flags)
{
    return CProjectile::Update(dt, flags);
}

// One body with CMine::ExpireSafeTime in the original.
// Leave the owner collision group when safe time expires.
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
