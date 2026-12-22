// The parts that make up the AI of one ship, apart from its behaviors.
//
// Declared in SystemManager.h.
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
#include "AISteerInternal.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// Retail: 0x062e6260
SystemManager::SystemManager()
    : Owner(nullptr)
    , Watcher()
    , ObjectDB(nullptr)
    , LeaderParamsBorrowed(0)
    , TractorOwner(nullptr)
    , TractorTargetWatcher()
    , TractorEquipID(SUBOBJ_ID_NONE)
    , Repair()
    , PersonalityData()
{
    std::memset(&Thrust, 0, sizeof(Thrust));

    Timers.Construct();
    GunGroups.Construct();

    std::memset(&SelfTarget, 0, sizeof(SelfTarget));
}

SystemManager::~SystemManager()
{
}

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

// Retail: 0x062e68e0
void SystemManager::SetObjectDB(IObjDB* objectDB)
{
    ObjectDB = objectDB;
    Timers.SetObjectDB(objectDB);

    SystemManager* ownerObject = Timers.GetOwner();
    if (!IsWatcherLive(ownerObject->Watcher) || objectDB == nullptr)
        return;

    Timers.ResetAITargetList();
}

// Retail: 0x062e6950
void SystemManager::NotifyPersonalityChanged()
{
    (void)GunGroups.RefreshFromPersonality();

    (void)Timers.RefreshTimerThresholdsFromPersonality();

    (void)Repair.RefreshFromPersonality();

    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetForceAttackFormation(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}

void SystemManagerGunGroupManager::Init(SystemManager* owner)
{
    m_Owner = owner;
    m_GunCount = 0;
    (void)ResolveHardpoints();
    for (int index = 0; index < m_GunCount; ++index)
        RandomizeSlotTiming(&m_Guns[index]);
    m_ScanPeriod = AUTO_TURRET_SCAN_PERIOD;
    m_ScanTimer = (float)rand() * RAND_UNIT_SCALE * AUTO_TURRET_SCAN_PERIOD;
}

// Retail: 0x062e6490
bool SystemManager::Init(IObjRW* object, IBehaviorManager* manager)
{
    Watcher.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);

    Owner = manager;

    (void)Timers.Arm(this);

    if (IsWatcherLive(Watcher))
    {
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

    (void)GunGroups.BindCmDroppers(this);

    return true;
}

// Retail: 0x062e66c0
void SystemManager::Update(float dt)
{
    // The values of the last update are no longer valid.
    if (IsWatcherLive(Watcher))
    {
        IObjRW* const own = OwnerObject();
        IObjRW* const timersOwnerObject = Timers.GetOwner()->OwnerObject();
        SelfTarget.Init(timersOwnerObject, own);
    }

    Timers.ResetAITargetList();

    Targeting.UpdateCommitTimer(dt);
    GunGroups.UpdateTimers(dt);
    GunGroups.UpdateCmDroppers(dt);

    Thrust.CruiseUnobstructed = Thrust.Owner->Owner->GetPathfind()->IsCruiseUnobstructed() ? 1 : 0;

    bool cruise = false;
    (void)Thrust.Owner->OwnerObject()->IsCruiseActive(cruise);
    if (cruise && !Thrust.IsCruiseUnobstructed())
        Thrust.EngageCruise(false);

    Timers.Update(dt);

    Repair.Update(dt);

    FormationLeaders.Update(dt);

    // The ship returns to its own settings when the leader that they came from is gone.
    if (LeaderParamsBorrowed == 0)
        return;
    if (SelfTarget.Iface->IsPlayer())
        return;
    if (PersonalityData.FormationParams.LeaderMakesMeTougher == 0)
        return;
    if (!FormationLeaders.IsLeaderSuppressed())
    {
        if (IsWatcherLive(FormationLeaders.GetFormationLeaderWatcher()))
            return;
    }

    LeaderParamsBorrowed = 0;
    PersonalityData.FormationParams.LeaderMakesMeTougher = 0;
    (void)GunGroups.RefreshFromPersonality();
    (void)Timers.RefreshTimerThresholdsFromPersonality();
    (void)this->Repair.RefreshFromPersonality();

    SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetForceAttackFormation(stateOwner->PersonalityData.JobParams.ForceAttackFormation);
}
