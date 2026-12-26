// The projectiles: beams, missiles, mines and counter-measures.
//
// Retail: Common.dll, classes CProjectile, CMunition, CGuided, CBeam, CMine and
// CCounterMeasure.

#pragma once

#include "Common/CmnMisc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/Explosion.h"
#include "Common/Simple.h"

// A projectile. It ends after its lifetime. For the owner-safe time it cannot hit its owner.
struct COMMON_API CProjectile : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        WorldObjectID OwnerID = NO_OBJECT_ID;
    };

    explicit CProjectile(Class objectClass);
    virtual ~CProjectile();

    CProjectile& operator=(const CProjectile&) = delete;

    virtual void Init(const CreateParms& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetDead();  // retail: set_dead
    virtual void ExpireSafeTime() = 0;

    const Archetype::CProjectileArchetype* Projarch() const;  // retail: projarch
    const WorldObjectID& GetOwner() const;  // retail: get_owner
    bool IsAlive() const;  // retail: is_alive
    // A negative time protects the owner for ever.
    bool IsOwnerSafe() const;  // retail: is_owner_safe
    float GetLifetime() const { return m_Lifetime; }

private:
    WorldObjectID m_OwnerID = NO_OBJECT_ID;
    float m_Lifetime = 0.0f;       // seconds
    float m_OwnerSafeTime = 0.0f;  // seconds
};

// The base of missiles and beams.
struct COMMON_API CMunition : public CProjectile
{
public:
    explicit CMunition(Class objectClass);
    virtual ~CMunition();

    CMunition& operator=(const CMunition&) = delete;

    const Archetype::CMunitionArchetype* Munitionarch() const;  // retail: munitionarch
    };

// A missile or torpedo.
struct COMMON_API CGuided : public CMunition
{
public:
    struct COMMON_API CreateParms : CProjectile::CreateParms
    {
        IObjRW* Target = nullptr;
        unsigned short SubTarget = 0;
    };

    explicit CGuided(Class objectClass = CLASS_GUIDED);
    virtual ~CGuided();

    CGuided& operator=(const CGuided&) = delete;

    void Init(const CreateParms& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    IObjRW* GetTarget() const;  // retail: get_target
    void SetTarget(const IObjRW* target);  // retail: set_target
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target
    // From the start to the end of the burn, both included.
    bool MotorOn() const;  // retail: motor_on
    const Archetype::MotorData* GetMotorArch() const;  // retail: get_motor_arch
    bool SeekerCanSee(const Vector& pos) const;  // retail: seeker_can_see
    // True if target is in the range and the cone of the seeker.
    // retail: seeker_can_see
    static bool __cdecl SeekerCanSee(const Vector& from, const Vector& target, const Vector& forward,
                                       const Archetype::CMunitionArchetype* arch);

    const BaseWatcher& GetTargetWatch() const { return m_TargetWatch; }
    // Without the check that SetTarget makes.
    void WatchTarget(const CWatchable* target) { m_TargetWatch.Set(target); }
    // Without the check that SetSubTarget makes.
    void StoreSubTarget(unsigned short subTargetID) { m_SubTarget = subTargetID; }
    float GetSeekerElapsed() const { return m_SeekerElapsed; }

private:
    BaseWatcher m_TargetWatch;
    unsigned short m_SubTarget = SUBOBJ_ID_NONE;
    const Archetype::MotorData* m_MotorArch = nullptr;
    float m_SeekerElapsed = 0.0f;
};

// A bullet. It has no physics body.
struct COMMON_API CBeam : public CMunition
{
public:
    explicit CBeam(Class objectClass = CLASS_BEAM);
    virtual ~CBeam();

    CBeam& operator=(const CBeam&) = delete;

    // The same as in CMunition.
    const Archetype::CMunitionArchetype* Munitionarch() const;  // retail: munitionarch

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    virtual Vector GetVelocity() const;  // retail: get_velocity
    virtual float GetMass() const;  // retail: get_mass

    void Move(float dt);  // retail: move
    void SetVelocity(const Vector& vel);  // retail: set_velocity
    const Vector& GetLastPos() const;  // retail: get_last_pos
    const char* GetCollisionGroup() const;  // retail: get_collision_group
    const Vector& GetStoredLastPos() const { return m_LastPos; }
    unsigned char GetMoved() const { return m_Moved; }

private:
    char m_CollisionGroup[8] = {};       // the owner's id in base 24
    Vector m_Velocity{0.0f, 0.0f, 0.0f};
    Vector m_LastPos{0.0f, 0.0f, 0.0f};  // valid after the first Move
    unsigned char m_Moved = 0;
};

struct COMMON_API CMine : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
    };

    explicit CMine(Class objectClass = CLASS_MINE);
    virtual ~CMine();

    CMine& operator=(const CMine&) = delete;

    const Archetype::CMineArchetype* Minearch();  // retail: minearch

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

struct COMMON_API CCounterMeasure : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
    };

    explicit CCounterMeasure(Class objectClass = CLASS_COUNTER_MEASURE);
    virtual ~CCounterMeasure();

    CCounterMeasure& operator=(const CCounterMeasure&) = delete;

    const Archetype::CCounterMeasureArchetype* CountermeasureArch();  // retail: countermeasure_arch

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};
