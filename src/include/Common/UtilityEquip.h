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
    CEThruster(CEqObj* ownerObj, unsigned short equipID, const Archetype::CThrusterArchetype* arch,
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

    static CEThruster* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CEThruster* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CThrusterArchetype* ThrusterArch() const;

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
    CETractor(CShip* ownerShip, unsigned short equipID, const Archetype::CTractorArchetype* arch,
              bool missionFlag);
    virtual ~CETractor();

    virtual bool Update(float dt, unsigned flags) override;

    float GetRange() const;
    int CountActiveArms() const;
    TractorFailureCode AddTarget(CLoot* target);
    void RemoveTarget(unsigned targetID);
    TractorFailureCode VerifyTarget(const CLoot* target) const;
    // In world space.
    Vector GetSourcePos() const;
    // Null if no arm has this target.
    const TractorArm* GetTractorArm(unsigned targetID) const;
    static CETractor* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CETractor* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CTractorArchetype* TractorArch() const;
    const std::vector<TractorArm>& GetTractorArms() const { return m_Arms; }

protected:
    // Only tests the range.
    bool CanSeeTarget(const CLoot* target) const;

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
    void SetTarget(const CLoot* target);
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
    static const float ACQUIRE_DELAY;
    static const float GRAB_TOLERANCE_SQUARED;
};

struct IObjDB;

// The objects in range of a scanner, up to 256.
struct COMMON_API ScanList
{
    // AddObj returns true for an object that enters the list.
    struct CFilter  // retail: Filter
    {
        virtual bool AddObj(const IObjRW* obj) = 0;
    };

    ScanList();

    bool Add(const IObjRW* obj);  // retail: add
    void Remove(const IObjRW* obj);  // retail: remove
    void Reset();  // retail: reset
    // retail: add_in_range
    int AddInRange(const Vector& pos, float range, IObjDB* db, unsigned typeMask, CFilter* filt);

    const BaseWatcher* GetEntries() const { return m_Entries; }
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
    CEScanner(CEqObj* ownerObj, unsigned short equipID, const Archetype::CScannerArchetype* arch,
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
    ScanResult ScanCargo(const CEqObj* target);

    const Archetype::CScannerArchetype* ScannerArch() const;
    static CEScanner* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CEScanner* __cdecl Cast(const CEquip* equip);  // retail: cast

protected:
    virtual bool AddObj(const IObjRW* obj) override;  // retail: add_obj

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
    CEArmor(CEqObj* ownerObj, unsigned short equipID, const Archetype::CArmorArchetype* arch,
            bool missionFlag);
    virtual ~CEArmor();
    const Archetype::CArmorArchetype* ArmorArch() const;
    static CEArmor* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CEArmor* __cdecl Cast(const CEquip* equip);  // retail: cast
};

class COMMON_API CECargoPod : public CAttachedEquip
{
public:
    CECargoPod(CEqObj* ownerObj, unsigned short equipID, const Archetype::CCargoPodArchetype* arch,
               bool missionFlag);
    virtual ~CECargoPod();

    void FillPod(CECargo* cargo);
    void EmptyPod();

    // True if the pod holds cargo.
    virtual bool IsLootable() const override;
    const CECargo* GetContents() const;

    static CECargoPod* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CECargoPod* __cdecl Cast(const CEquip* equip);  // retail: cast

    CECargo* GetCargo() const { return m_Cargo; }

private:
    CECargo* m_Cargo;
};

class COMMON_API CELightEquip : public CExternalEquip
{
public:
    CELightEquip(CEqObj* ownerObj, unsigned short equipID, const Archetype::CLightArchetype* arch,
                 bool missionFlag);
    virtual ~CELightEquip();

    static CELightEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CELightEquip* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CLightArchetype* LightArch() const;
    // Disconnects the light if it was on the destroyed group.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

class COMMON_API CEAttachedFX : public CExternalEquip
{
public:
    CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                 const Archetype::CAttachedFXEquipArchetype* arch, bool missionFlag);
    virtual ~CEAttachedFX();

    static CEAttachedFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CEAttachedFX* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CAttachedFXEquipArchetype* FXArch() const;
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

// An effect inside a ship, an animation of the ship's mesh.
class COMMON_API CEInternalFX : public CInternalEquip
{
public:
    CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                 const Archetype::CInternalFXEquipArchetype* arch, bool missionFlag);
    virtual ~CEInternalFX();
    virtual void Destroy();

    static CEInternalFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CEInternalFX* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CInternalFXEquipArchetype* InternalFXArch() const;

private:
    AnimScriptRef m_Anim;
};

// The trade lane equipment of a ship.
class COMMON_API CETradeLaneEquip : public CInternalEquip
{
public:
    CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                     const Archetype::CTradeLaneEquipArchetype* arch, bool missionFlag);
    virtual ~CETradeLaneEquip();

    static CETradeLaneEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CETradeLaneEquip* __cdecl Cast(const CEquip* equip);  // retail: cast

    const Archetype::CTradeLaneEquipArchetype* TradeLaneArch() const;
};

class COMMON_API CERepairDroid : public CInternalEquip
{
public:
    CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                  const Archetype::CRepairDroidArchetype* arch, bool missionFlag);
    virtual ~CERepairDroid();
    virtual float GetHitPoints() const;
    // At 0 or less the droid is switched off.
    virtual void SetHitPoints(float hit);

    static CERepairDroid* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CERepairDroid* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CRepairDroidArchetype* RepairDroidArch() const;

private:
    float m_HitPts;
};

class COMMON_API CECloakingDevice : public CAttachedEquip
{
public:
    CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                     const Archetype::CCloakingDeviceArchetype* arch, bool missionFlag);
    virtual ~CECloakingDevice();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Activate(bool active) override;
    // 0 to 1; 1 is fully cloaked.
    double CloakPercent() const;  // retail: cloak_percent
    static CECloakingDevice* __cdecl Cast(CEquip* equip);  // retail: cast
    static const CECloakingDevice* __cdecl Cast(const CEquip* equip);  // retail: cast
    const Archetype::CCloakingDeviceArchetype* CloakArch() const;

private:
    // The fade between visible (0) and cloaked (1). It runs while m_FadeTarget and m_BaselineState
    // differ, for the archetype's CloakOutTime towards 1 and CloakInTime towards 0.
    float m_CloakTimer;                 // seconds since the start of the fade
    unsigned char m_FadeTarget;
    unsigned char m_BaselineState;      // the state before the fade
};
