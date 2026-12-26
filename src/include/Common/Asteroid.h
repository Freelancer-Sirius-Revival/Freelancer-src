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
        unsigned long AsteroidID;
        unsigned CubeID;
        bool Mine;
        bool InstantKill;
        const CmnAsteroid::AsteroidField* OwnerField;
    };

    CAsteroid();
    virtual ~CAsteroid();

    CAsteroid& operator=(const CAsteroid&) = delete;

    // Hides CSimple::Init.
    void Init(const CreateParms& parms);  // retail: init

protected:
    // The velocities are ignored: asteroids do not move.
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);

public:
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Always 0.
    virtual Vector GetVelocity() const;  // retail: get_velocity

    const Archetype::CAsteroidArchetype* Asteroidarch() const;  // retail: asteroidarch
    unsigned long GetAsteroidID() const;  // retail: get_asteroid_id
    bool IsMine() const;  // retail: is_mine
    bool IsInstantKill() const;  // retail: is_instant_kill
    const CmnAsteroid::AsteroidField* GetOwnerField() const;  // retail: get_owner_field
    void SetSystem(unsigned int systemID);    // retail: set_system

private:
    unsigned long m_AsteroidID;
    unsigned m_CubeID;
    bool m_Mine;
    bool m_InstantKill;
    // The star system. SetSystem must come before Init.
    unsigned m_SystemID;
    const CmnAsteroid::AsteroidField* m_OwnerField;
};

// An asteroid that the client moves.
struct COMMON_API CDynamicAsteroid : public CObject
{
public:
    struct CreateParms
    {
        unsigned SystemID;
        Vector Velocity;

        Vector AngularVelocity;
    };

    CDynamicAsteroid();
    virtual ~CDynamicAsteroid();

    CDynamicAsteroid& operator=(const CDynamicAsteroid&) = delete;

    // retail: dynamicAsteroidArch
    const Archetype::CDynamicAsteroidArchetype* DynamicAsteroidArch() const;

    void Init(const CreateParms& parms);  // retail: init
    // The velocities are ignored.
protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity, unsigned systemID);

public:
    virtual int Update(float dt, unsigned flags);  // retail: update
};
