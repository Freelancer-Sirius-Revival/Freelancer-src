// CAsteroid, an asteroid of a field, and CDynamicAsteroid.
//
// Retail: Common.dll, classes CAsteroid and CDynamicAsteroid.

#pragma once

#include "Common/AsteroidArchetype.h"
#include "Common/Simple.h"

namespace CmnAsteroid
{
    class AsteroidField;
}

// An asteroid that a cube of an AsteroidField creates.
struct COMMON_API CAsteroid : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned long AsteroidID = 0;
        unsigned CubeID = 0;            // CmnAsteroid::NO_CUBE_ID
        bool Mine = false;
        bool InstantKill = false;
        CmnAsteroid::AsteroidField const* OwnerField = nullptr;
    };

    CAsteroid();
    virtual ~CAsteroid();

    CAsteroid& operator=(CAsteroid const&) = delete;

    // Hides CSimple::Init.
    void Init(CreateParms const& parms);  // retail: init

protected:
    // The velocities are ignored: asteroids do not move.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Always 0.
    virtual Vector GetVelocity() const;  // retail: get_velocity

    Archetype::CAsteroidArchetype const* Asteroidarch() const;  // retail: asteroidarch
    unsigned long GetAsteroidID() const;  // retail: get_asteroid_id
    bool IsMine() const;  // retail: is_mine
    bool IsInstantKill() const;  // retail: is_instant_kill
    CmnAsteroid::AsteroidField const* GetOwnerField() const;  // retail: get_owner_field
    void SetSystem(StarSystemID systemID);    // retail: set_system

private:
    unsigned long m_AsteroidID;
    unsigned m_CubeID;
    bool m_Mine;
    bool m_InstantKill;
    // The star system. SetSystem must come before Init.
    StarSystemID m_SystemID;
    CmnAsteroid::AsteroidField const* m_OwnerField;
};

// An asteroid that the client moves.
struct COMMON_API CDynamicAsteroid : public CObject
{
public:
    struct CreateParms
    {
        StarSystemID SystemID;
        Vector Velocity;

        Vector AngularVelocity;
    };

    CDynamicAsteroid();
    virtual ~CDynamicAsteroid();

    CDynamicAsteroid& operator=(CDynamicAsteroid const&) = delete;

    // retail: dynamicAsteroidArch
    Archetype::CDynamicAsteroidArchetype const* DynamicAsteroidArch() const;

    void Init(CreateParms const& parms);  // retail: init
    // The velocities are ignored.
protected:
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity, StarSystemID systemID);

public:
    virtual int Update(float dt, unsigned flags);  // retail: update
};
