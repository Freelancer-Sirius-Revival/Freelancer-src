// The launchers: guns, mine droppers and counter-measure droppers.
//
// Retail: Common.dll, classes CELauncher, CEGun, CEMineDropper and CECounterMeasureDropper.

#pragma once

#include "Common/AnimDB.h"
#include "Common/Equip.h"
#include "Common/Watchable.h"

enum FireResult
{
    FIRE_DESTROYED = 0,
    FIRE_DISABLED = 1,
    FIRE_REFIRE_DELAY = 2,
    FIRE_NO_AMMO = 3,
    FIRE_NO_POWER = 4,
    FIRE_MUZZLE_CONE = 5,
    FIRE_CRUISE = 6,
    FIRE_TRADELANE = 7,
    FIRE_CLOAK_ACTIVE = 8,
    FIRE_OK = 9
};

// The start of one projectile. A missile that has a lock also gets its target.
struct ProjLaunchInfo
{
    Vector Pos;
    Matrix Orient;
    Vector Velocity;
    CSimple* LockTarget;
    unsigned short LockSubID;         // the locked part of the target, or SUBOBJ_ID_NONE
};

int const LAUNCHER_BARREL_COUNT = 8;
// A target this far ahead makes a launcher fire along its barrels.
constexpr double BARREL_AIM_DISTANCE = 1.0e10;

// A launcher with up to eight barrels, one for each of the hardpoints HPFire01 to HPFire08.
class COMMON_API CELauncher : public CAttachedEquip
{
public:
    virtual ~CELauncher();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool IsDisabled() const override;
    virtual bool Connect(char const* hpName) override;
    virtual void GetStatus(EquipStatus& outStatus) const override;
    // Restarts the refire timer, unless the result is FIRE_REFIRE_DELAY.
    virtual FireResult Fire(Vector const& target);
    // Takes the ammunition and the power of one shot from every barrel. Fire does not do this.
    virtual void ConsumeFireResources();
    // Appends one record for each barrel.
    virtual void ComputeLaunchInfo(std::vector<ProjLaunchInfo>& out, Vector const& target) const;
    virtual double GetPowerDrawPerFire() const;
    virtual int GetAmmoCount() const;
    virtual bool AmmoNeedsMet() const;

    // retail: ComputeProjectilePosAndVelocity_OneBarrel
    void ComputeProjectilePosAndVelocityOneBarrel(Vector& pos, Vector& vel, int barrel,
                                                   Vector const& target) const;
    unsigned GetProjectilesPerFire() const;
    // The hardpoint of a barrel in the space of its engine instance.
    struct Barrel
    {
        int EngineIndex;
        Matrix Orient;
        Vector Position;

        Transform GetTransform() const { return {Orient, Position}; }
    };

    Barrel const* GetBarrelInfo(unsigned index) const;
    Vector GetBarrelPosWS(unsigned barrel) const;
    Vector GetBarrelDirWS(unsigned barrel) const;
    Vector GetAvgBarrelPosWS() const;
    Vector GetAvgBarrelDirWS() const;
    static CELauncher* Cast(CEquip* equip)
    {
        return EquipCast<CELauncher>(equip, EQUIP_TYPE_GUN | EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER);
    }
    static CELauncher const* Cast(CEquip const* equip)
    {
        return EquipCast<CELauncher>(equip, EQUIP_TYPE_GUN | EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER);
    }
    Archetype::CLauncherArchetype const* LauncherArch() const;
    Archetype::CProjectileArchetype const* ProjectileArch() const;

protected:
    CELauncher(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
               Archetype::CLauncherArchetype const* arch, bool missionFlag);

    virtual void Disconnect() override;
    // retail: ComputeLaunchInfo_OneBarrel
    virtual void ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                             Vector const& target) const;
    virtual FireResult CanFire(Vector const& target) const;
    virtual bool PowerNeedsMet() const;
    virtual void DrawPower(int barrelCount);
    virtual void DrawAmmoFromCargo(int barrelCount);
    virtual bool RefireDelayElapsed() const;

public:
    Archetype::CEquipmentArchetype* GetProjectile() const { return m_Projectile; }
    Barrel const* GetBarrels() const { return m_Barrels; }
    // In seconds. The timer stops at 10000.
    float GetRefireElapsed() const { return m_RefireElapsed; }

private:
    // The owner's ammunition for this launcher. Null without any.
    CECargo* FindAmmo() const;

    Archetype::CEquipmentArchetype* m_Projectile;
    float m_RefireElapsed;
    Barrel m_Barrels[LAUNCHER_BARREL_COUNT];
};

// A gun or a missile launcher. A turret has a yaw and a pitch joint. A missile launcher locks its
// target after the munition's TimeToLock.
class COMMON_API CEGun : public CELauncher
{
public:
    // One joint of a turret.
    struct CJointChannel : public AnimDB::CVChannel  // retail: JointChannel
    {
        CJointChannel();

        // Turns the joint towards the desired angle with the gun's TurnRate.
        virtual void Tick(float dt) override;
        virtual int GetID() const override;

        // Connects the channel to a joint of the engine.
        void Bind(CEGun* newOwner, long instance);
        void Reset();

        // The angle to the desired one, in radians. For an unlimited joint the shorter way around.
        double AbsDelta() const;
        // Always true without a joint.
        bool IsWithin(float threshold) const;

        bool HasJoint() const { return m_EngineIndex != INVALID_INSTANCE_INDEX; }
        int GetEngineIndex() const { return m_EngineIndex; }
        // Sets the desired angle, in radians. The joint starts to turn if the angle is far enough from
        // the current one. True if it starts.
        bool AimAt(float angle);
        bool IsSettled() const { return m_Settled; }
        // For a frame without a Tick.
        void SetSettled() { m_Settled = true; }

    private:
        CEGun* m_Owner;
        int m_EngineIndex;
        // False for a joint that can turn all around.
        bool m_Limited;
        float m_Desired;                    // radians
        float m_Current;                    // radians
        // True if the joint did not move in the last frame.
        bool m_Settled;
    };

    CEGun(CEqObj* ownerObj, unsigned short equipID, Archetype::CGunArchetype const* arch,
          bool missionFlag);
    virtual ~CEGun();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Connect(char const* hpName) override;
    virtual void ConsumeFireResources() override;
    // A change makes the ship calculate its gun statistics again.
    virtual bool Activate(bool on) override;
    bool IsGuided() const;  // retail: is_guided
    bool SetTarget(CSimple const* target, unsigned short subID);
    void GetTarget(CSimple*& outTarget, unsigned short& outSubID) const;
    void SetTargetPoint(Vector const& point);
    bool ComputeTgtLeadPosition(Vector& out) const;
    // angle is the largest difference to the barrel's direction, in radians.
    bool CanSeeTargetPoint(Vector const& point, float angle) const;
    bool CanSeeTargetObject(float angle) const;
    bool CanPointAt(Vector const& point, float angle) const;
    Vector GetTurretOrigin() const;
    // True while the yaw or the pitch joint turns.
    bool IsJointInMotion() const;
    float GetMunitionRange() const;
    float GetSecondsTillLock() const;
    // The earliest time at which a projectile of this speed can hit. False if it cannot.
    static bool __cdecl ComputeTimeToTgt(Vector const& relPos, Vector const& relVel, float speed,
                                         float& outTime);
    static CEGun* Cast(CEquip* equip) { return EquipCast<CEGun>(equip, EQUIP_TYPE_GUN); }
    static CEGun const* Cast(CEquip const* equip) { return EquipCast<CEGun>(equip, EQUIP_TYPE_GUN); }
    Archetype::CGunArchetype const* GunArch() const;
    Archetype::CMunitionArchetype const* MunitionArch() const;

protected:
    virtual void Disconnect() override;
    // retail: ComputeLaunchInfo_OneBarrel
    virtual void ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                             Vector const& target) const override;
    virtual FireResult CanFire(Vector const& target) const override;

    bool GetTargetObjectPos(Vector& out) const;
    void LoseJoints();
    bool IsMovable() const;
    // Finds the joints again.
    void LocateJoints();
    void ComputeTurretFrame();
    // The angles of a world direction in the space of the turret, in radians.
    void DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const;
    // The angles that the joints need to point the barrel in a world direction, in radians.
    void ComputeAimAngles(Vector const& dir, float& outYaw, float& outPitch) const;
    Vector GetTgtLeadDirection() const;

private:
    // The root is the yaw joint, its last revolute child the pitch joint.
    void BindTurretJoints(long root);

public:
    Matrix const& GetTurretFrame() const { return m_TurretFrame; }

private:
    CJointChannel m_Yaw;
    CJointChannel m_Pitch;
    // The turret's axes in the space of the connector.
    Matrix m_TurretFrame;
    // Watches the target and is empty after its destruction.
    BaseWatcher m_LockWatcher;
    unsigned short m_LockSubID;
    Vector m_TargetPoint;                  // relative to GetTurretOrigin()
    float m_TargetPointAge;                 // seconds since SetTargetPoint
    float m_LockElapsed;                    // seconds

protected:
    // After this time in seconds the gun aims at its target object again.
    static float const TARGET_POINT_VALID_TIME;
};

class COMMON_API CEMineDropper : public CELauncher
{
public:
    CEMineDropper(CEqObj* ownerObj, unsigned short equipID, Archetype::CMineDropperArchetype const* arch,
                  bool missionFlag);
    virtual ~CEMineDropper();
    static CEMineDropper* Cast(CEquip* equip)
    {
        return EquipCast<CEMineDropper>(equip, EQUIP_TYPE_MINE_DROPPER);
    }
    static CEMineDropper const* Cast(CEquip const* equip)
    {
        return EquipCast<CEMineDropper>(equip, EQUIP_TYPE_MINE_DROPPER);
    }
    Archetype::CMineDropperArchetype const* MineDropperArch() const;
    Archetype::CMineArchetype const* MineArch() const;

protected:
    virtual FireResult CanFire(Vector const& target) const override;
};

class COMMON_API CECounterMeasureDropper : public CELauncher
{
public:
    CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                            Archetype::CCounterMeasureDropperArchetype const* arch, bool missionFlag);
    virtual ~CECounterMeasureDropper();

    // Sends INCOMING_MISSILE_DETECTED if a missile in the AI range has the owner as its target.
    // CObject::NO_COUNTERMEASURE_AI in flags prevents it.
    virtual bool Update(float dt, unsigned flags) override;

    static CECounterMeasureDropper* Cast(CEquip* equip)
    {
        return EquipCast<CECounterMeasureDropper>(equip, EQUIP_TYPE_CM_DROPPER);
    }
    static CECounterMeasureDropper const* Cast(CEquip const* equip)
    {
        return EquipCast<CECounterMeasureDropper>(equip, EQUIP_TYPE_CM_DROPPER);
    }
    Archetype::CCounterMeasureDropperArchetype const* CounterMeasureDropperArch() const;
    Archetype::CCounterMeasureArchetype const* CounterMeasureArch() const;
};
