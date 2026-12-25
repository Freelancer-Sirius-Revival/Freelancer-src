// CAsteroid and CDynamicAsteroid.
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "Common/Asteroid.h"

#include "Common/PhySys.h"

#include <string.h>

// Retail: 0x062a2840
CAsteroid::CAsteroid()
    : CSimple(CLASS_ASTEROID)
{
    m_AsteroidID = 0;
    m_CubeID = 0;
    m_Mine = false;
    m_InstantKill = false;
    m_SystemID = 0;
    m_OwnerField = nullptr;
}

// Retail: 0x062a2880
CAsteroid::~CAsteroid()
{
    PhySys::SetCollisionState(this, false);
}

// Retail: 0x062a28f0
void CAsteroid::Init(const CreateParms& parms)
{
    CSimple::Init(parms);
    m_AsteroidID = parms.AsteroidID;
    m_CubeID = parms.CubeID;
    m_Mine = parms.Mine;
    m_InstantKill = parms.InstantKill;
    m_OwnerField = parms.OwnerField;
}

// Retail: 0x062a2930
void CAsteroid::InitPhysics(const Vector& velocity, const Vector& angularVelocity)
{
    PhySys::CreateParms phy;
    phy.Mass = 1000.0f;
    phy.LinearDamping = 1000000.0f;
    phy.AngularDamping = {1000000.0f, 1000000.0f, 1000000.0f};
    phy.SystemID = m_SystemID;
    phy.PhysicalUnmoveable = 1;
    // Name stays without a terminator here; the byte after it is 0.
    memcpy(phy.Name, "Asteroid", sizeof("Asteroid") - 1);
    PhySys::BuildIVPReal(this, phy);
}

// Retail: 0x062a28e0
int CAsteroid::Update(float dt, unsigned flags)
{
    return CObject::Update(dt, flags);
}

// Retail: 0x063623d0
Vector CAsteroid::GetVelocity() const
{
    Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}

// Retail: 0x06262d50
const Archetype::CAsteroidArchetype* CAsteroid::Asteroidarch() const
{
    return static_cast<const Archetype::CAsteroidArchetype*>(GetArchetype());
}

// Retail: 0x062a22b0
unsigned long CAsteroid::GetAsteroidID() const
{
    return m_AsteroidID;
}

// Retail: 0x062a22c0
bool CAsteroid::IsMine() const
{
    return m_Mine;
}

// Retail: 0x062a22d0
bool CAsteroid::IsInstantKill() const
{
    return m_InstantKill;
}

// Retail: 0x062a22e0
const CmnAsteroid::AsteroidField* CAsteroid::GetOwnerField() const
{
    return m_OwnerField;
}

// Retail: 0x0629d4d0
void CAsteroid::SetSystem(unsigned int systemID)
{
    m_SystemID = systemID;
}

// Retail: 0x062a29f0
CDynamicAsteroid::CDynamicAsteroid()
    : CObject(CLASS_DYNAMIC_ASTEROID)
{
}

// Retail: 0x062a2a10
CDynamicAsteroid::~CDynamicAsteroid()
{
    PhySys::SetCollisionState(this, false);
}

// Retail: 0x062a2a70
void CDynamicAsteroid::Init(const CreateParms& parms)
{
    InitPhysics(parms.Velocity, parms.AngularVelocity, parms.SystemID);
}

// The original always uses mass 1.
// Retail: 0x062a2a90
void CDynamicAsteroid::InitPhysics(const Vector& velocity, const Vector& angularVelocity, unsigned systemID)
{
    PhySys::CreateParms phy;
    phy.Mass = DynamicAsteroidArch()->Mass;
    phy.LinearDamping = 0.00001f;
    phy.AngularDamping = {0.0f, 0.0f, 0.0f};
    phy.SystemID = systemID;
    strcpy(phy.Name, "DynAst");
    PhySys::BuildIVPReal(this, phy);
}

// Retail: 0x062a28e0
int CDynamicAsteroid::Update(float dt, unsigned flags)
{
    return CObject::Update(dt, flags);
}

// Retail: 0x06262d50
const Archetype::CDynamicAsteroidArchetype* CDynamicAsteroid::DynamicAsteroidArch() const
{
    return static_cast<const Archetype::CDynamicAsteroidArchetype*>(GetArchetype());
}
