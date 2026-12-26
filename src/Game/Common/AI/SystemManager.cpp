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
    , LeaderParamsBorrowed(false)
    , TractorOwner(nullptr)
    , TractorTargetWatcher()
    , TractorEquipID(SUBOBJ_ID_NONE)
    , Repair()
    , PersonalityData()
{
}

SystemManager::~SystemManager()
{
}

// Retail: 0x062e6990
void SystemManager::ClearFormationLeaderWatcherIfTarget(WorldObjectID targetID)
{
    BaseWatcher* const watchers[2] =
    {
        &FormationLeaders.GetFormationLeaderWatcher(),
        &FormationLeaders.GetFollowLeaderWatcher(),
    };

    for (int index = 0; index < 2; ++index)
    {
        BaseWatcher* const w = watchers[index];
        const IObjRW* const watched = WatchedObject(*w);
        if (watched == nullptr)
            continue;
        if (watched->GetID() != targetID)
            continue;
        w->Set(nullptr);
    }
}

// Retail: 0x062e68e0
void SystemManager::SetObjectDB(IObjDB* objectDB)
{
    ObjectDB = objectDB;
    TargetList.SetObjectDB(objectDB);

    if (!IsWatcherLive(Watcher) || objectDB == nullptr)
        return;

    TargetList.Reset();
}

// Retail: 0x062e6950
void SystemManager::NotifyPersonalityChanged()
{
    (void)GunGroups.RefreshFromPersonality();

    DamageReactions.ReadPersonality(PersonalityData);

    (void)Repair.RefreshFromPersonality();

    const SystemManager* const stateOwner = FormationLeaders.GetOwner();
    if (stateOwner != nullptr)
        FormationLeaders.SetForceAttackFormation(stateOwner->PersonalityData.JobParams.ForceAttackFormation != 0);
}

const pub::AI::Personality& SystemManager::TakeEffectivePersonality()
{
    if (SelfTarget.Iface->IsPlayer() || PersonalityData.FormationParams.LeaderMakesMeTougher == 0)
        return PersonalityData;

    const IObjRW* const leader = FormationLeaders.GetFormationLeader();
    if (leader == nullptr)
        return PersonalityData;
    CEqObj* const leaderObj = ObjectCast<CEqObj>(const_cast<CObject*>(leader->Cobject()), CObject::CLASS_EQ_OBJ);
    if (leaderObj == nullptr)
        return PersonalityData;
    const IBehaviorManager* const leaderManager = leaderObj->GetBehaviorInterface();
    if (leaderManager == nullptr)
        return PersonalityData;

    LeaderParamsBorrowed = true;
    return leaderManager->GetSys()->PersonalityData;
}

void GunGroupManager::Init(SystemManager* owner)
{
    m_Owner = owner;
    m_GunCount = 0;
    (void)ResolveHardpoints();
    for (int index = 0; index < m_GunCount; ++index)
        RandomizeSlotTiming(&m_Guns[index]);
    m_ScanTimer = (float)(RandomUnit() * AUTO_TURRET_SCAN_PERIOD);
}

// Retail: 0x062e6490
bool SystemManager::Init(const IObjRW* object, IBehaviorManager* manager)
{
    Watcher.Set(object != nullptr ? static_cast<const CWatchable*>(object) : nullptr);

    Owner = manager;

    DamageReactions.SetOwner(this);
    (void)TargetList.Init(this);
    const IObjRW* const own = OwnerObject();
    if (own != nullptr)
    {
        DamageReactions.ReadMaxHealth();
        SelfTarget.Init(own, own);
        Thrust.Init(this);
        GunGroups.Init(this);
        FormationLeaders.SetOwner(this);
    }

    (void)Targeting.Attach(this);

    if (own != nullptr)
    {
        TractorOwner = this;
        (void)own->FindEquipment(&TractorEquipID, 1, EQUIP_TYPE_TRACTOR);
        Repair.Attach(this);
        (void)own->EnumerateCargo(&Repair);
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
        const IObjRW* const own = OwnerObject();
        SelfTarget.Init(own, own);
    }

    TargetList.Reset();

    Targeting.UpdateDriftPause(dt);
    GunGroups.UpdateTimers(dt);
    GunGroups.UpdateCmDroppers(dt);

    Thrust.CruiseUnobstructed = Thrust.Owner->Owner->GetPathfind()->IsCruiseUnobstructed();

    bool cruise = false;
    (void)Thrust.Owner->OwnerObject()->IsCruiseActive(cruise);
    if (cruise && !Thrust.IsCruiseUnobstructed())
        Thrust.EngageCruise(false);

    TargetList.UpdateIncomingMissile();
    DamageReactions.Update(dt);

    Repair.Update(dt);

    FormationLeaders.Update(dt);

    // The ship returns to its own settings when the leader that they came from is gone.
    if (!LeaderParamsBorrowed)
        return;
    if (SelfTarget.Iface->IsPlayer())
        return;
    if (PersonalityData.FormationParams.LeaderMakesMeTougher == 0)
        return;
    if (FormationLeaders.GetFormationLeader() != nullptr)
        return;

    LeaderParamsBorrowed = false;
    PersonalityData.FormationParams.LeaderMakesMeTougher = 0;
    NotifyPersonalityChanged();
}
