// SystemManager, the per-ship AI system block behind IBehaviorManager::m_Sys: construction,
// SystemManager::Init, the per-tick SystemManager::Update, and the helpers and personality hook
// the AI parts use.
//
// The timer table and gun groups it holds are in SystemManagerTimerTable.cpp and
// SystemManagerGunGroups.cpp, RepairManager and ThrustManager in RepairManager.cpp and
// ThrustManager.cpp. The class is declared in SystemManager.h.
//
// Retail: Common.dll, class SystemManager.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Behavior.h"
#include "Common/CmnMisc.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "AITargetList.h"
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// Constants local to this file.
namespace
{
    // rand() times this is a fraction in [0, 1) (1/32768).
    constexpr float RAND_UNIT_SCALE = 1.0f / 32768.0f;
    // The period of the gun groups' auto-turret target scan.
    constexpr float AUTO_TURRET_SCAN_PERIOD = 1.0f;
} // namespace


// ============================================================================
// SystemManager
// ============================================================================
// Retail: 0x062e6260
SystemManager::SystemManager()
    : OwnerObjectID(0)
    , Owner(nullptr)
    , Watcher()
    , ObjectDB(nullptr)
    , LeaderParamsBorrowed(0)
    , TractorOwner(nullptr)
    , TractorTargetWatcher()
    , TractorEquipID(SUBOBJ_ID_NONE)
    , Repair()
    , PersonalityData()
{
    // Owner gets its real value from SystemManager::Init.
    //
    // OwnerObjectID, the ThrustManager (ThrustManager::Init fills it), TractorOwner, the
    // RepairManager's m_Owner/m_CheckTimer and SelfTarget's cached slices start at zero.
    std::memset(&Thrust, 0, sizeof(Thrust));

    Timers.Construct();
    GunGroups.Construct();
    // FormationLeaders and Targeting are built as member
    // initializers.


    std::memset(&SelfTarget, 0, sizeof(SelfTarget));
}

// Thrust, GunGroups' arrays, Targeting, the RepairManager and Personality have no destructor
// work.
//
// The sub-objects with destructor work are RAII members, so they unwind in reverse
// declaration order: TractorTargetWatcher, FormationLeaders (m_FollowLeaderWatcher then
// m_FormationLeaderWatcher), GunGroups' target watcher, Timers, Watcher.
SystemManager::~SystemManager()
{
}

// Drops either leader watcher that watches targetID.
// Retail: 0x062e6990
void SystemManager::ClearFormationLeaderWatcherIfTarget(int targetID)
{
    BaseWatcher* const watchers[2] =
    {
        &FormationLeaders.GetFormationLeaderWatcher(),
        &FormationLeaders.GetFollowLeaderWatcher(),
    };

    for (int index = 0; index < 2; ++index)
    {
        BaseWatcher* const w = watchers[index];
        IObjRW* const watched = WatchedObject(*w);
        if (watched == nullptr)
            continue;
        if ((int)watched->GetID() != targetID)
            continue;
        w->Set(nullptr);
    }
}

// Connecting a live ship invalidates its cached scan targets.
// Retail: 0x062e68e0
void SystemManager::SetObjectDB(IObjDB* objectDB)
{
    ObjectDB = objectDB;
    Timers.SetObjectDB(objectDB);

    SystemManager* ownerObject = Timers.GetOwner();
    if (!IsWatcherLive(ownerObject->Watcher) || objectDB == nullptr)
        return;

    // Empty the cached AI target list so the next SystemManagerTimerTable::BuildAITargetList
    // rebuilds it.
    Timers.ResetAITargetList();
}

// ============================================================================
// SystemManager's "personality changed" hook.
// ============================================================================
// Retail: 0x062e6950
void SystemManager::NotifyPersonalityChanged()
{
    (void)GunGroups.RefreshFromPersonality();

    (void)Timers.RefreshTimerThresholdsFromPersonality();

    (void)Repair.RefreshFromPersonality();

    // JobParams.ForceAttackFormation copied into FormationLeaders; SystemManager::Update
    // makes the same copy.
    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetForceAttackFormation(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}

// ============================================================================
// SystemManager initialisation and per-tick update.
// ============================================================================
// SystemManager::Init's gun-group initialiser block.
void SystemManagerGunGroupManager::Init(SystemManager* owner)
{
    m_Owner = owner;
    m_GunCount = 0;
    (void)ResolveHardpoints();
    for (int index = 0; index < m_GunCount; ++index)        // count re-read each pass
        RandomizeSlotTiming(&m_Guns[index]);
    m_ScanPeriod = AUTO_TURRET_SCAN_PERIOD;
    m_ScanTimer = (float)rand() * RAND_UNIT_SCALE * AUTO_TURRET_SCAN_PERIOD;
}

// Every "if live" below re-reads the watcher.
// Retail: 0x062e6490
bool SystemManager::Init(IObjRW* object, IBehaviorManager* manager)
{
    Watcher.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);

    Owner = manager;

    OwnerObjectID = (int)OwnerObject()->GetID();

    (void)Timers.Arm(this);

    if (IsWatcherLive(Watcher))
    {
        // Timers.Owner was just set by SystemManagerTimerTable::Arm, which succeeds on this
        // branch.
        IObjRW* const own = OwnerObject();
        IObjRW* const timersOwnerObject = Timers.GetOwner()->OwnerObject();
        SelfTarget.Init(timersOwnerObject, own);
    }

    if (IsWatcherLive(Watcher))
        Thrust.Init(this);

    if (IsWatcherLive(Watcher))
        GunGroups.Init(this);

    if (IsWatcherLive(Watcher))
    {
        FormationLeaders.SetOwner(this);
    }

    (void)Targeting.Attach(this);

    if (IsWatcherLive(Watcher))
    {
        TractorOwner = this;
        (void)OwnerObject()
            ->FindEquipment(&TractorEquipID, 1, EQUIP_TYPE_TRACTOR);
    }

    if (IsWatcherLive(Watcher))
    {
        Repair.Attach(this);
        (void)OwnerObject()->EnumerateCargo(&Repair);
    }

    // The countermeasure droppers.
    (void)GunGroups.BindCmDroppers(this);

    return true;
}

// Refresh the per-tick caches and ship systems, then restore local settings if the leader is gone.
// Retail: 0x062e66c0
void SystemManager::Update(float dt)
{
    // Clear the per-tick cache latches while the watcher is live.
    if (IsWatcherLive(Watcher))
    {
        IObjRW* const own = OwnerObject();
        IObjRW* const timersOwnerObject = Timers.GetOwner()->OwnerObject();
        SelfTarget.Init(timersOwnerObject, own);
    }

    Timers.ClearAITargetList();

    Targeting.UpdateCommitTimer(dt);
    GunGroups.UpdateTimers(dt);
    GunGroups.UpdateCmDroppers(dt);

    // The cruise gate EngageCruise reads.
    Thrust.CruiseUnobstructed = Thrust.Owner->Owner->GetPathfind()->IsCruiseUnobstructed() ? 1 : 0;

    // In cruise with the gate closed: disengage.
    bool cruise = false;
    (void)Thrust.Owner->OwnerObject()->IsCruiseActive(cruise);
    if (cruise && !Thrust.IsCruiseUnobstructed())
        Thrust.EngageCruise(false);

    Timers.Update(dt);

    Repair.Update(dt);

    FormationLeaders.Update(dt);

    // The personality-refresh latch. LeaderParamsBorrowed is set by
    // CRepairManager::RefreshFromPersonality / SystemManagerGunGroupManager::RefreshFromPersonality
    // when they copied
    // another ship's parameters; it is consumed here once that borrowing no longer applies.
    if (LeaderParamsBorrowed == 0)
        return;
    if (SelfTarget.Iface->IsPlayer())
        return;
    if (PersonalityData.FormationParams.LeaderMakesMeTougher == 0)
        return;
    if (!FormationLeaders.IsLeaderSuppressed())
    {
        // A live formation leader keeps the borrowed parameters.
        if (IsWatcherLive(FormationLeaders.GetFormationLeaderWatcher()))
            return;
    }

    LeaderParamsBorrowed = 0;
    PersonalityData.FormationParams.LeaderMakesMeTougher = 0;
    (void)GunGroups.RefreshFromPersonality();
    (void)Timers.RefreshTimerThresholdsFromPersonality();
    (void)this->Repair.RefreshFromPersonality();

    // The same copy SystemManager::NotifyPersonalityChanged makes.
    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetForceAttackFormation(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}
