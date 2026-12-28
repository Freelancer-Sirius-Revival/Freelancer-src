// The other equipment: thruster, tractor, scanner, armor, cargo pod, lights and effects, trade lane
// equipment, repair droid and cloaking device.
//
// Retail: Common.dll, classes CEThruster .. CECloakingDevice.

#pragma once

#include "Common/EngineEquip.h"
#include "Common/Watchable.h"

// A thruster. It pushes the ship forward with the ship's thrust power.
class COMMON_API CEThruster : public CAttachedEquip, public CPhysControllerEquip
{
public:
    CEThruster(CEqObj* ownerObj, unsigned short equipID, Archetype::CThrusterArchetype const* arch,
               bool missionFlag);
    virtual ~CEThruster();

    float GetThrust() const;
    float GetPowerDraw() const;
    // False if the last physics step gave no thrust.
    bool CouldThrust() const;

    virtual bool Activate(bool on) override;

    virtual bool EnableController() override;
    virtual bool DisableController() override;

    virtual bool IsControllerEnabled() const override;

protected:
    // One physics step: takes the thrust power and pushes. Without enough power it sends
    // NOT_ENOUGH_POWER.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:

    static CEThruster* Cast(CEquip* equip) { return EquipCast<CEThruster>(equip, EQUIP_TYPE_THRUSTER); }
    static CEThruster const* Cast(CEquip const* equip)
    {
        return EquipCast<CEThruster>(equip, EQUIP_TYPE_THRUSTER);
    }
    Archetype::CThrusterArchetype const* ThrusterArch() const;

private:
    bool m_CouldThrust;
};

// Why a tractor beam cannot take a target.
enum TractorFailureCode
{
    TRACTOR_OK                = 0,
    TRACTOR_NO_CONTENTS        = 1,  // no target, or the loot is empty
    TRACTOR_OUT_OF_RANGE        = 2,
    TRACTOR_CARGO_FULL         = 3,
    TRACTOR_SHIELD_BATT_FULL    = 4,
    TRACTOR_REPAIR_KIT_FULL     = 5,
    TRACTOR_AMMO_FULL          = 6,
};

struct CLoot;
class TractorArm;

// A tractor beam with an arm for each loot that it pulls.
class COMMON_API CETractor : public CInternalEquip
{
public:
    CETractor(CShip* ownerShip, unsigned short equipID, Archetype::CTractorArchetype const* arch,
              bool missionFlag);
    virtual ~CETractor();

    virtual bool Update(float dt, unsigned flags) override;

    float GetRange() const;
    int CountActiveArms() const;
    TractorFailureCode AddTarget(CLoot* target);
    void RemoveTarget(WorldObjectID targetID);
    TractorFailureCode VerifyTarget(CLoot const* target) const;
    // In world space.
    Vector GetSourcePos() const;
    // Null if no arm has this target.
    TractorArm const* GetTractorArm(WorldObjectID targetID) const;
    static CETractor* Cast(CEquip* equip) { return EquipCast<CETractor>(equip, EQUIP_TYPE_TRACTOR); }
    static CETractor const* Cast(CEquip const* equip)
    {
        return EquipCast<CETractor>(equip, EQUIP_TYPE_TRACTOR);
    }
    Archetype::CTractorArchetype const* TractorArch() const;
    std::vector<TractorArm> const& GetTractorArms() const { return m_Arms; }

protected:
    // Only tests the range.
    bool CanSeeTarget(CLoot const* target) const;

    Transform m_HPXform;               // the source of the beam in the space of the ship
    std::vector<TractorArm> m_Arms;
};

// One arm of a tractor beam, for one loot.
class COMMON_API TractorArm
{
public:
    enum Mode { MODE_OFF = 0, MODE_REACHING = 1, MODE_HOLDING = 2 };

    explicit TractorArm(CETractor* ownerTractor);
    ~TractorArm();

    Mode GetMode() const { return (Mode)State; }
    bool IsOn() const { return State != MODE_OFF; }
    TractorFailureCode GetErrorCode() const { return ErrorCode; }
    CLoot* GetTarget() const;
    void SetTarget(CLoot const* target);
    void TurnOff();
    void Update(float dt);
    Vector GetTipPos() const;

    CETractor* Owner;
    unsigned State;               // a Mode
    BaseWatcher TargetWatch;
    Vector PullOffset;            // from the source to the tip, while the arm reaches out
    float Timer;                  // seconds until the loot is taken in
    TractorFailureCode ErrorCode;

protected:
    // ACQUIRE_DELAY: seconds from the contact to TRACTOR_ARM_ACQUIRE_TIME_UP.
    // GRAB_TOLERANCE_SQUARED is not used.
    static float const ACQUIRE_DELAY;
    static float const GRAB_TOLERANCE_SQUARED;
};

struct IObjDB;

// The objects in range of a scanner, up to 256.
struct COMMON_API ScanList
{
    // AddObj returns true for an object that enters the list.
    struct CFilter  // retail: Filter
    {
        virtual bool AddObj(IObjRW const* obj) = 0;
    };

    ScanList();

    bool Add(IObjRW const* obj);  // retail: add
    void Remove(IObjRW const* obj);  // retail: remove
    void Reset();  // retail: reset
    // retail: add_in_range
    int AddInRange(Vector const& pos, float range, IObjDB* db, unsigned typeMask, CFilter* filt);

    BaseWatcher const* GetEntries() const { return m_Entries; }
    int GetCount() const { return m_Count; }

private:
    static const int ENTRY_CAPACITY = 256;
    BaseWatcher m_Entries[ENTRY_CAPACITY];
    int m_Count;
    int m_Capacity;
};

// A scanner. It keeps the objects in range and the result of the last cargo scan.
class COMMON_API CEScanner : public CInternalEquip, public ScanList::CFilter
{
public:
    CEScanner(CEqObj* ownerObj, unsigned short equipID, Archetype::CScannerArchetype const* arch,
              bool missionFlag);
    virtual ~CEScanner();

    virtual bool Update(float dt, unsigned flags) override;

    // Adds the objects of the types that this tick's list does not have yet.
    void ScanForTypes(unsigned typeMask);  // retail: scan_for_types
    void ClearCache();  // retail: clear_cache
    float GetRadarRange() const;
    float GetCargoScanRange() const;

    enum ScanResult
    {
        SCAN_TOO_FAR = 0,
        SCAN_NOT_ENOUGH_POWER = 1,
        SCAN_COMPLETE = 2,
        SCAN_NO_TARGET = 4
    };
    // Takes the power of a scan. The old result is lost also if the scan fails.
    ScanResult ScanCargo(CEqObj const* target);

    Archetype::CScannerArchetype const* ScannerArch() const;
    static CEScanner* Cast(CEquip* equip) { return EquipCast<CEScanner>(equip, EQUIP_TYPE_SCANNER); }
    static CEScanner const* Cast(CEquip const* equip)
    {
        return EquipCast<CEScanner>(equip, EQUIP_TYPE_SCANNER);
    }

protected:
    virtual bool AddObj(IObjRW const* obj) override;  // retail: add_obj

public:
    void EmptyResults()
    {
        Scans.Reset();
        ScannedCargo.Clear();
    }

    ScanList Scans;
    EquipDescVector ScannedCargo;
    unsigned CachedTypeMask;
};

class COMMON_API CEArmor : public CInternalEquip
{
public:
    CEArmor(CEqObj* ownerObj, unsigned short equipID, Archetype::CArmorArchetype const* arch,
            bool missionFlag);
    virtual ~CEArmor();
    Archetype::CArmorArchetype const* ArmorArch() const;
    static CEArmor* Cast(CEquip* equip) { return EquipCast<CEArmor>(equip, EQUIP_TYPE_ARMOR); }
    static CEArmor const* Cast(CEquip const* equip) { return EquipCast<CEArmor>(equip, EQUIP_TYPE_ARMOR); }
};

class COMMON_API CECargoPod : public CAttachedEquip
{
public:
    CECargoPod(CEqObj* ownerObj, unsigned short equipID, Archetype::CCargoPodArchetype const* arch,
               bool missionFlag);
    virtual ~CECargoPod();

    void FillPod(CECargo* cargo);
    void EmptyPod();

    // True if the pod holds cargo.
    virtual bool IsLootable() const override;
    CECargo const* GetContents() const;

    static CECargoPod* Cast(CEquip* equip) { return EquipCast<CECargoPod>(equip, EQUIP_TYPE_CARGO_POD); }
    static CECargoPod const* Cast(CEquip const* equip)
    {
        return EquipCast<CECargoPod>(equip, EQUIP_TYPE_CARGO_POD);
    }

    CECargo* GetCargo() const { return m_Cargo; }

private:
    CECargo* m_Cargo;
};

class COMMON_API CELightEquip : public CExternalEquip
{
public:
    CELightEquip(CEqObj* ownerObj, unsigned short equipID, Archetype::CLightArchetype const* arch,
                 bool missionFlag);
    virtual ~CELightEquip();

    static CELightEquip* Cast(CEquip* equip) { return EquipCast<CELightEquip>(equip, EQUIP_TYPE_LIGHT); }
    static CELightEquip const* Cast(CEquip const* equip)
    {
        return EquipCast<CELightEquip>(equip, EQUIP_TYPE_LIGHT);
    }
    Archetype::CLightArchetype const* LightArch() const;
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

class COMMON_API CEAttachedFX : public CExternalEquip
{
public:
    CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CAttachedFXEquipArchetype const* arch, bool missionFlag);
    virtual ~CEAttachedFX();

    static CEAttachedFX* Cast(CEquip* equip)
    {
        return EquipCast<CEAttachedFX>(equip, EQUIP_TYPE_ATTACHED_FX);
    }
    static CEAttachedFX const* Cast(CEquip const* equip)
    {
        return EquipCast<CEAttachedFX>(equip, EQUIP_TYPE_ATTACHED_FX);
    }
    Archetype::CAttachedFXEquipArchetype const* FXArch() const;
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

// An effect inside a ship, an animation of the ship's mesh.
class COMMON_API CEInternalFX : public CInternalEquip
{
public:
    CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CInternalFXEquipArchetype const* arch, bool missionFlag);
    virtual ~CEInternalFX();
    virtual void Destroy();

    static CEInternalFX* Cast(CEquip* equip)
    {
        return EquipCast<CEInternalFX>(equip, EQUIP_TYPE_INTERNAL_FX);
    }
    static CEInternalFX const* Cast(CEquip const* equip)
    {
        return EquipCast<CEInternalFX>(equip, EQUIP_TYPE_INTERNAL_FX);
    }
    Archetype::CInternalFXEquipArchetype const* InternalFXArch() const;

private:
    AnimScriptRef m_Anim;
};

// The trade lane equipment of a ship.
class COMMON_API CETradeLaneEquip : public CInternalEquip
{
public:
    CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CTradeLaneEquipArchetype const* arch, bool missionFlag);
    virtual ~CETradeLaneEquip();

    static CETradeLaneEquip* Cast(CEquip* equip)
    {
        return EquipCast<CETradeLaneEquip>(equip, EQUIP_TYPE_TRADE_LANE);
    }
    static CETradeLaneEquip const* Cast(CEquip const* equip)
    {
        return EquipCast<CETradeLaneEquip>(equip, EQUIP_TYPE_TRADE_LANE);
    }

    Archetype::CTradeLaneEquipArchetype const* TradeLaneArch() const;
};

class COMMON_API CERepairDroid : public CInternalEquip
{
public:
    CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                  Archetype::CRepairDroidArchetype const* arch, bool missionFlag);
    virtual ~CERepairDroid();
    virtual float GetHitPoints() const;
    // At 0 or less the droid is switched off.
    virtual void SetHitPoints(float hit);

    static CERepairDroid* Cast(CEquip* equip)
    {
        return EquipCast<CERepairDroid>(equip, EQUIP_TYPE_REPAIR_DROID);
    }
    static CERepairDroid const* Cast(CEquip const* equip)
    {
        return EquipCast<CERepairDroid>(equip, EQUIP_TYPE_REPAIR_DROID);
    }
    Archetype::CRepairDroidArchetype const* RepairDroidArch() const;

private:
    float m_HitPts;
};

class COMMON_API CECloakingDevice : public CAttachedEquip
{
public:
    CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CCloakingDeviceArchetype const* arch, bool missionFlag);
    virtual ~CECloakingDevice();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Activate(bool active) override;
    // 0 to 1; 1 is fully cloaked.
    double CloakPercent() const;  // retail: cloak_percent
    static CECloakingDevice* Cast(CEquip* equip)
    {
        return EquipCast<CECloakingDevice>(equip, EQUIP_TYPE_CLOAK);
    }
    static CECloakingDevice const* Cast(CEquip const* equip)
    {
        return EquipCast<CECloakingDevice>(equip, EQUIP_TYPE_CLOAK);
    }
    Archetype::CCloakingDeviceArchetype const* CloakArch() const;

private:
    // The fade between visible and cloaked. It runs while m_Cloaking and m_WasCloaked differ, for
    // the archetype's CloakOutTime towards cloaked and CloakInTime towards visible.
    float m_CloakTimer;                 // seconds since the start of the fade
    bool m_Cloaking;                    // the state at the end of the fade
    bool m_WasCloaked;                  // the state before the fade
};
