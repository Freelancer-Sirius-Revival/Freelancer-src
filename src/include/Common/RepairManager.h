// CRepairManager: AI ships use repair kits and shield batteries on their own.
//
// Retail: Common.dll, class RepairManager.

#pragma once

#include "Exports.h"
#include "IObjInspect.h"
#include "Archetype.h"

#include <cstddef>

class SystemManager;
struct IObjRW;

// Every three seconds the cargo is counted. If the hull or the shield falls to m_UseAtRatio, the
// helper waits, uses an item and waits again.

enum PotionState
{
    POTION_STATE_ARMED = 0,
    POTION_STATE_PRE_USE_DELAY = 1,   // an item is used after it
    POTION_STATE_POST_USE_DELAY = 2,
};

struct CPotionHelper  // retail: PotionHelper
{
    CPotionHelper();

    virtual void SetType() = 0;
    // 0 to 1.
    virtual float GetRatio(IObjRW const* object) = 0;

    void Update(float dt, IObjRW* object);

    void AddCargo(unsigned short id, int count)
    {
        m_EquipID = id;
        m_Count = m_Count + count;
    }
    void ClearCount() { m_Count = 0; }
    // Both delays are in seconds.
    void SetUseParams(float preUseDelay, float postUseDelay, float useAtRatio)
    {
        m_PreUseDelay = preUseDelay;
        m_PostUseDelay = postUseDelay;
        m_UseAtRatio = useAtRatio;
    }

private:
    int m_State;                  // a PotionState

protected:
    int m_Type;                   // A_CLASS_REPAIR_KIT or A_CLASS_SHIELD_BATTERY

private:
    unsigned short m_EquipID;
    int m_Count;
    float m_PreUseDelay;          // in seconds
    float m_PostUseDelay;         // in seconds
    float m_UseAtRatio;
    float m_Timer;
};

struct CHullHelper : CPotionHelper  // retail: HullHelper
{
    void SetType() override;
    float GetRatio(IObjRW const* object) override;
};

struct CShieldHelper : CPotionHelper  // retail: ShieldHelper
{
    void SetType() override;
    float GetRatio(IObjRW const* object) override;
};

struct CRepairManager : IObjInspect::CCargoEnumerator  // retail: RepairManager
{
    // Needs Attach before the first use.
    CRepairManager();

    // Always true.
    bool Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int count) override;

    void Attach(SystemManager* owner)
    {
        m_Owner = owner;
        m_CheckTimer = 0.0f;
        m_Hull.ClearCount();
        m_Shield.ClearCount();
    }
    void Update(float dt);

private:
    SystemManager* m_Owner;
    CHullHelper m_Hull;
    CShieldHelper m_Shield;
    float m_CheckTimer;

public:
    // Takes the values from the Personality of the ship. A follower takes those of its leader if
    // LeaderMakesMeTougher is set. Always true.
    bool RefreshFromPersonality();
};
