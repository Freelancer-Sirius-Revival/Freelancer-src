// The state machine of the vignette runtime machine, with one Handle function per state, and
// the triggers on ships. Declared in RandomMissionMachine.h.
//
// Retail: Content.dll.

#include "RandomMissionMachine.h"

#include "RandomMissionEvents.h"
#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "SpaceSupport/SpacePop.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "RandomMissionObject.h"
#include "Core/ContentRef.h"
#include "Universe/SystemInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"
#include "Common/DecompExtended.h"

#include <cstring>

// Constants local to this file.
namespace
{
    // How long the machine stays in the succeeded or failed state before it reports to the
    // mission, and the delay of the report.
    constexpr float END_WAIT_SECONDS = 5.0f;
    constexpr float RESULT_MESSAGE_DELAY = 0.001f;
} // namespace

float g_RmCombatAreaRadius = 3500.0f;
float g_RmVignetteOuterRadius = 3500.0f + 6000.0f;

// Types and helpers local to this file.
namespace
{
    // The distances at which the ships of a battle and the solars of the main battle spawn.
    float s_RmShipSpawnRange = 2500.0f;
    float s_RmSolarSpawnRange = 7500.0f;
    // Leaving counts this far outside the radius of the combat area, returning this far inside.
    float s_RmCombatAreaMargin = 250.0f;
    // Seconds.
    float s_RmReturnToBattleTick = 5.0f;

    // How much wider the combat area is on the way to the main battle.
    constexpr float RM_MAIN_BATTLE_AREA_EXTRA = 6000.0f;

    void UpdateRmVignetteOuterRadius()
    {
        g_RmVignetteOuterRadius = g_RmCombatAreaRadius + RM_MAIN_BATTLE_AREA_EXTRA;
    }

    const DecompExtended::Key RANDOM_MISSION_VIGNETTE_KEYS[] = {
        DecompExtended::Float("RandomMission", "ship_spawn_range", &s_RmShipSpawnRange, 2500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Spawn mission ships when the player comes within this "
                            "distance of a preliminary encounter or the main battle.")
            .AtLeast(0.0),
        DecompExtended::Float("RandomMission", "solar_spawn_range", &s_RmSolarSpawnRange, 7500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Spawn mission structures when the player comes "
                            "within this distance of the main battle.")
            .AtLeast(0.0),
        DecompExtended::Float("RandomMission", "combat_area_radius", &g_RmCombatAreaRadius, 3500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Radius of a random mission's combat area up to the main battle; from "
                            "the main battle on the area is 6000 m wider. Keep it above "
                            "combat_area_margin.")
            .AtLeast(0.0),
        DecompExtended::Float("RandomMission", "combat_area_margin", &s_RmCombatAreaMargin, 250.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance the player must travel beyond the combat "
                            "boundary to leave the area or back inside it to return.")
            .AtLeast(0.0),
        DecompExtended::Float("RandomMission", "return_to_battle_tick", &s_RmReturnToBattleTick,
                            5.0f, DecompExtended::SIDE_SERVER, "s",
                            "Interval at which the return-to-battle countdown of a random mission "
                            "updates its remaining time.")
            .AtLeast(0.1),
    };

    DecompExtended::Registration s_RandomMissionVignetteKeysRegistration(
        RANDOM_MISSION_VIGNETTE_KEYS, UpdateRmVignetteOuterRadius);

    // Every kind of trigger gets a cookie of its own.
    unsigned int s_RmVignetteNextCookie = 0;

    unsigned int RmNextVignetteCookie()
    {
        return s_RmVignetteNextCookie++;
    }

    struct RmVignetteEntryCookies
    {
        unsigned int LeaveArea;
        unsigned int ReenterArea;
        unsigned int Countdown;
    };

    const RmVignetteEntryCookies& GetRmVignetteEntryCookies()
    {
        static const RmVignetteEntryCookies cookies = {RmNextVignetteCookie(),
                                                        RmNextVignetteCookie(),
                                                        RmNextVignetteCookie()};
        return cookies;
    }

    using pub::Controller::Message;

    // Retail: 0x06f90b40
    bool RmHasUnspawnedGroup(const std::vector<RmShipGroup>& groups)
    {
        for (const RmShipGroup& group : groups)
        {
            if (group.Required && !group.Spawned)
                return true;
        }
        return false;
    }

    // The solars are the centre when there are any.
    const Vector* RmMainBattleCenter(const CRmVignetteOffer* offer)
    {
        if (offer->Solars.Active)
            return &offer->Solars.Position;
        return &offer->Ships.Position;
    }

    // The offer has no objective when VignetteParams.ini has no objective_text for it on the path
    // of the mission. It then gets one without a text.
    CRmObjective* RmFindOrAddObjective(CRmObjectiveMap* map, int key)
    {
        std::unique_ptr<CRmObjective>& objective = map->Objectives[key];
        if (objective == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: VignetteParams.ini has no objective_text for the "
                    "objective %d of a random mission; it is shown without a text\n",
                    __FILE__, __LINE__, key);
            const CRmParamText noText;
            if (key == RM_OBJ_GUIDE_TO_PRE_BATTLE || key == RM_OBJ_GUIDE_TO_MAIN_BATTLE ||
                key == RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)
                objective = std::make_unique<CRmObjectiveNavMarker>(&noText);
            else
                objective = std::make_unique<CRmObjectiveTargets>(&noText);
        }
        return objective.get();
    }

    CRmObjective* RmComponentObjective(CRmOfferComponent* component, int key)
    {
        return RmFindOrAddObjective(&component->Objectives, key);
    }

    void RmGetObjectPlace(unsigned int objectID, Vector& where, unsigned int& systemID)
    {
        Matrix orientation;
        pub::SpaceObj::GetLocation(objectID, where, orientation);
        pub::SpaceObj::GetSystem(objectID, systemID);
    }
} // namespace

CRmShipCountTrigger::CRmShipCountTrigger(unsigned int cookie, unsigned int ownerID,
                                         CRmRecordList* records, int threshold)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Records(records)
    , m_Threshold(threshold)
{
}

// Retail: 0x06f92dd0
bool CRmShipCountTrigger::OnArmed(const CSMEventData* event, const int& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        if (CountAlive() <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    if (RmControllerOf(event, Message::OBJECT_DESTROYED) != nullptr)
    {
        if (CountAlive() <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    return false;
}

// Retail: 0x06f92e50
int CRmShipCountTrigger::CountAlive() const
{
    int count = 0;
    for (const CRmSpawnRecord* record : m_Records->Records)
    {
        if (record->Hostile && record->State == RM_RECORD_ALIVE)
            ++count;
    }
    return count;
}

CRmShipHealthTrigger::CRmShipHealthTrigger(unsigned int cookie, unsigned int ownerID,
                                           CRmRecordList* records, int threshold, RmShipKind kind)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Records(records)
    , m_Threshold(threshold)
    , m_Kind(kind)
{
}

// On damage the health, less the damage of the event, must be below the threshold.
// Retail: 0x06f92ed0
bool CRmShipHealthTrigger::OnArmed(const CSMEventData* event, const int& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        const int lowest = GetLowestHealth();
        if (lowest != -1 && lowest <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    const CSMControllerEvent* controller = RmControllerOf(event, Message::OBJECT_DAMAGED);
    if (controller == nullptr)
        return false;

    const ObjectDamagedMessage* damage =
        static_cast<const ObjectDamagedMessage*>(controller->DataPtr);
    CRmSpawnRecord* record = nullptr;
    for (CRmSpawnRecord* spawnRecord : m_Records->Records)
    {
        if (spawnRecord->ObjectID == damage->ObjID)
        {
            record = spawnRecord;
            break;
        }
    }
    if (record == nullptr)
        return true;
    if (static_cast<CRmShipRecord*>(record)->Kind != m_Kind)
        return true;

    // RelativeDamage is the fraction of the hull that was lost. Both percentages are cut to
    // whole numbers.
    const unsigned int objectID = record->ObjectID;
    float current = 0.0f;
    float maximum = 0.0f;
    pub::SpaceObj::GetHealth(objectID, current, maximum);
    const int health = (int)((double)current /
                                        (double)maximum * -100.0);
    const int damagePercent =
        (int)((double)damage->RelativeDamage * -100.0);
    if (damagePercent - health < m_Threshold)
    {
        SetActivator(record->ObjectID);
        SetState(RM_TRIGGER_FIRED);
    }
    return true;
}

// In percent; -1 when no ship of the kind is alive.
// Retail: 0x06f92ff0
int CRmShipHealthTrigger::GetLowestHealth()
{
    int lowest = -1;
    for (CRmSpawnRecord* record : m_Records->Records)
    {
        if (!record->Hostile || record->State != RM_RECORD_ALIVE)
            continue;
        if (static_cast<CRmShipRecord*>(record)->Kind != m_Kind)
            continue;
        const unsigned int objectID = record->ObjectID;
        float current = 0.0f;
        float maximum = 0.0f;
        pub::SpaceObj::GetHealth(objectID, current, maximum);
        const int health = (int)((double)current /
                                            (double)maximum * 100.0);
        if (lowest == -1 || health < lowest)
            lowest = health;
    }
    return lowest;
}

// Retail: 0x06f8bc70
void CRmVignetteMachine::ClearShipTargets()
{
    RemoveObjective(RM_OBJ_KILL_SHIPS);
    RemoveObjective(RM_OBJ_KILL_BIG_SHIPS);
    CRmRecordList flagged = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (const CRmSpawnRecord* flaggedRecord : flagged.Records)
    {
        CRmSpawnRecord* const record = m_Ships->Records.FindByID(flaggedRecord->ObjectID);
        record->Flags = 0;
        const std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (const CContentPlayerState* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
}

// Retail: 0x06f8bd90
void CRmVignetteMachine::ClearSolarTargets()
{
    RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
    RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
    CRmRecordList flagged = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (const CRmSpawnRecord* flaggedRecord : flagged.Records)
    {
        CRmSpawnRecord* const record = m_Solars->Records.FindByID(flaggedRecord->ObjectID);
        record->Flags = 0;
        const std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (const CContentPlayerState* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
}

// serial must belong to a group of component.
// Retail: 0x06f8beb0
void CRmVignetteMachine::SpawnGroupWithTriggers(unsigned int serial, CRmShipComponent* component,
                                                unsigned int cookie)
{
    std::vector<RmShipGroup>::iterator group = component->Groups.begin();
    while (group != component->Groups.end() && group->Serial != serial)
        ++group;
    if (group->Spawned)
        return;
    if (group->ClearPriorTargets)
        ClearShipTargets();

    SpawnShipGroup(&*group, group != component->Groups.begin());
    CRmRecordList members = m_Ships->QueryGroup(group->Serial);
    MarkGroupTargets(&members, &component->Objectives);

    if (group->Attitude > 0.0f)
    {
        if (!m_FriendlySpawnSent)
        {
            m_VignetteOffer->General.SendConversations(RM_COMM_FIRST_FRIENDLY_SPAWN, this, nullptr);
            m_FriendlySpawnSent = true;
        }
    }
    else if (!m_BigShipSpawnSent || !m_DefensiveShipSpawnSent)
    {
        bool defensive = false;
        bool big = false;
        for (CRmSpawnRecord* member : members.Records)
        {
            const RmShipKind kind = static_cast<CRmShipRecord*>(member)->Kind;
            if (kind == RM_SHIP_KIND_DEFENSIVE)
                defensive = true;
            else if (kind == RM_SHIP_KIND_BIG)
                big = true;
        }
        if (!m_BigShipSpawnSent && big)
        {
            m_VignetteOffer->General.SendConversations(RM_COMM_FIRST_BIG_SHIP_SPAWN, this, nullptr);
            m_BigShipSpawnSent = true;
        }
        else if (!m_DefensiveShipSpawnSent && defensive)
        {
            m_VignetteOffer->General.SendConversations(RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN, this,
                                                     nullptr);
            m_DefensiveShipSpawnSent = true;
        }
    }

    // The next group spawns when all the ships before it are dead, or earlier when its
    // SpawnTriggerMode asks for it.
    std::vector<RmShipGroup>::iterator next = group + 1;
    while (next != component->Groups.end() && next->Spawned)
        ++next;
    if (next == component->Groups.end())
        return;

    CRmShipCountTrigger* allDead =
        new CRmShipCountTrigger(cookie, GetID(), &m_Ships->Records, 0);
    allDead->SetActivator(next->Serial);
    AddAndRecordStateMachine(allDead);
    if (next->SpawnTriggerMode == RM_SPAWN_WAVE_DELAY)
    {
        CRmCookieMessage delayed(next->Serial);
        SendDelayedMessageToMe(&delayed, (float)next->SpawnTriggerParam, SMMS_SELF, 0);
    }
    else if (next->SpawnTriggerMode == RM_SPAWN_SHIPS_LEFT)
    {
        CRmShipCountTrigger* fewLeft =
            new CRmShipCountTrigger(cookie, GetID(), &m_Ships->Records, next->SpawnTriggerParam);
        fewLeft->SetActivator(next->Serial);
        AddAndRecordStateMachine(fewLeft);
    }
}

// Retail: 0x06f8c200
void CRmVignetteMachine::OnFlaggedShipsLost(unsigned int objectID)
{
    const CRmShipRecord* record = static_cast<CRmShipRecord*>(m_Ships->Records.FindByID(objectID));
    const RmShipKind kind = record->Kind;
    if (kind == RM_SHIP_KIND_BIG)
    {
        CRmRecordList left = m_Ships->Query(RM_SHIP_KIND_BIG, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (left.Records.size() == 0)
            RemoveObjective(RM_OBJ_KILL_BIG_SHIPS);
    }
    else if (kind == RM_SHIP_KIND_DEFENSIVE)
    {
        CRmRecordList left = m_Ships->Query(RM_SHIP_KIND_DEFENSIVE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (left.Records.size() == 0)
            RemoveObjective(RM_OBJ_KILL_SHIPS);
    }
}

// Retail: 0x06f8c330
bool CRmVignetteMachine::HasTargetObjectives()
{
    return HasObjective(RM_OBJ_KILL_BIG_SHIPS) || HasObjective(RM_OBJ_KILL_BIG_SOLAR) ||
        HasObjective(RM_OBJ_KILL_SHIPS) || HasObjective(RM_OBJ_KILL_OTHER_SOLARS);
}

bool CRmVignetteMachine::HasLootObjective()
{
    return HasObjective(RM_OBJ_DESTROY_LOOT) || HasObjective(RM_OBJ_TRACTOR_LOOT) ||
        HasObjective(RM_OBJ_RETURN_LOOT) || HasObjective(RM_OBJ_JETTISON_LOOT);
}

// Retail: 0x06f8c3c0
void CRmVignetteMachine::SendSystemConversations(unsigned int playerID, unsigned int systemID)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
    if (it == playerMap->end())
        return;
    const CContentPlayerState* const player = it->second;
    if (player->GetShipObject() == nullptr)
        return;
    if (systemID == GetSystemID())
        m_VignetteOffer->General.SendConversations(RM_COMM_IN_SPACE_IN_SYSTEM, this, player);
    else
        m_VignetteOffer->General.SendConversations(RM_COMM_IN_SPACE_NOT_IN_SYSTEM, this, player);
}

// Retail: 0x06f90b70
void CRmVignetteMachine::MarkGroupTargets(const CRmRecordList* members, CRmObjectiveMap* map)
{
    if (members->Records.empty())
        return;
    bool marked = false;

    const CRmShipRecord* flagged = nullptr;
    for (CRmSpawnRecord* member : members->Records)
    {
        if ((member->Flags & RM_RECORD_FLAG_TARGET) != 0)
        {
            flagged = static_cast<CRmShipRecord*>(member);
            break;
        }
    }
    if (flagged != nullptr)
    {
        const int key = flagged->Kind != RM_SHIP_KIND_DEFENSIVE ? RM_OBJ_KILL_BIG_SHIPS
                                                                : RM_OBJ_KILL_SHIPS;
        std::vector<CRmObjective*>::iterator active = FindObjective(key);
        const unsigned int systemID = m_Offer->MissionSystem->GetSystemID();
        if (active == m_ActiveObjectives.end())
        {
            CRmObjectiveTargets* const kill =
                static_cast<CRmObjectiveTargets*>(RmFindOrAddObjective(map, key));
            kill->SetTargetRecords(members, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            AddObjective(key, kill);
        }
        else
        {
            CRmRecordList sameKind = m_Ships->Query(flagged->Kind, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            static_cast<CRmObjectiveTargets*>(*active)
                ->SetTargetRecords(&sameKind, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            RebuildObjective((*active)->Key);
        }
        RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        marked = true;
    }

    // Without a target in it, a hostile group gets the "don't kill" objective, unless a kill
    // objective is active.
    const CRmSpawnRecord* const first = members->Records.front();
    if (first->Attitude >= 0.0f)
        return;
    if (map->Objectives.find(RM_OBJ_DONT_KILL_SHIPS) == map->Objectives.end())
        return;
    if (marked)
        return;
    if (HasObjective(RM_OBJ_DONT_KILL_SHIPS))
        return;
    if (HasObjective(RM_OBJ_KILL_SHIPS))
        return;
    if (HasObjective(RM_OBJ_KILL_BIG_SHIPS))
        return;
    AddObjective(RM_OBJ_DONT_KILL_SHIPS, map->Objectives[RM_OBJ_DONT_KILL_SHIPS].get());
}

bool CRmVignetteMachine::IsMissionPlayer(unsigned int playerID) const
{
    const std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    return playerMap->find(playerID) != playerMap->end();
}

// True when no objective is left. The countdown does not count and is removed.
bool CRmVignetteMachine::DropLoneCountdown()
{
    if (!m_ActiveObjectives.empty())
    {
        if (m_ActiveObjectives.size() != 1)
            return false;
        if (!HasObjective(RM_OBJ_RETURN_TO_BATTLE))
            return false;
    }
    if (m_ActiveObjectives.size() == 1)
    {
        DeleteCountdown();
        m_LeftAreaTime = -1.0f;
    }
    return true;
}

void CRmVignetteMachine::DeleteCountdown()
{
    const std::vector<CRmObjective*>::iterator active = FindObjective(RM_OBJ_RETURN_TO_BATTLE);
    if (active == m_ActiveObjectives.end())
        return;
    CRmObjective* const countdown = *active;
    RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
    delete countdown;
}

const CRmTriggerFiredMessage* CRmVignetteMachine::TakeFiredTrigger(const CSMEventData* event,
                                                                   unsigned int cookie)
{
    const CRmTriggerFiredMessage* const fired = RmFiredTriggerOf(this, event, cookie);
    if (fired != nullptr && fired->Final)
        RemoveMachine(fired->Sender);
    return fired;
}

void CRmVignetteMachine::WatchApproach(unsigned int cookie, const Vector& center, float radius)
{
    AddAndRecordStateMachine(new CRmProximityTrigger(cookie, GetID(),
                                                     m_VignetteOffer->MissionSystem->GetSystemID(),
                                                     center, radius, GetMissionPlayers()));
}

void CRmVignetteMachine::WatchLeave(unsigned int cookie, const Vector& center)
{
    AddAndRecordStateMachine(new CRmProximityLeaveTrigger(cookie, GetID(),
                                                          m_VignetteOffer->MissionSystem->GetSystemID(), center,
                                                          m_AreaRadius + s_RmCombatAreaMargin,
                                                          GetMissionPlayers()));
}

void CRmVignetteMachine::SendDropLoot(const CRmLootRecord* record)
{
    const unsigned int shipID = FindContentPlayerState(record->HolderID)->GetShipID();
    CRmLootMessage drop(RM_MSG_DROP_LOOT, record->ObjectID, shipID);
    SendImmediateMessage(&drop, static_cast<CMessageHandler*>(m_Loot)->GetID());
}

// Retail: 0x06f8c460
bool CRmVignetteMachine::OnStateEvent(const CSMEventData* event, const int& state)
{
    GetRmVignetteEntryCookies();
    if (state < 0)
        return HandleAnyState(event);

    if (state == RM_STATE_IDLE)
    {
        OnIdle(event, state);
        return false;
    }
    if (state == RM_STATE_WAIT_START)
    {
        OnWaitStart(event, state);
        return false;
    }
    if (state == RM_STATE_STARTED)
    {
        OnStarted(event, state);
        return false;
    }
    if (state == RM_STATE_START)
        return HandleStart(event);
    if (state == RM_STATE_PRE_BATTLE)
        return HandlePreBattle(event);
    if (state == RM_STATE_TARGET_BATTLE)
        return HandleTargetBattle(event);
    if (state == RM_STATE_APPROACH_MAIN)
        return HandleApproachMain(event);
    if (state == RM_STATE_MAIN_BATTLE)
        return HandleMainBattle(event);
    if (state == RM_STATE_CRITICAL_LOOT)
        return HandleCriticalLoot(event);
    if (state == RM_STATE_SUCCEEDED)
        return HandleSucceeded(event);
    if (state == RM_STATE_FAILED)
        return HandleFailed(event);
    if (state == RM_STATE_DONE)
        return HandleDone(event);
    return false;
}

bool CRmVignetteMachine::HandleAnyState(const CSMEventData* event)
{
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();

    if (RmControllerOf(event, Message::HEARTBEAT) != nullptr)
    {
        RefreshObjectives();
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_CONVERSATION))
    {
        CRmConversationBase* const conversation =
            static_cast<const CRmConversationMessage*>(message)->Conversation;
        if (conversation->IsValid())
            g_GcsConversationManager->Add(conversation);
        return true;
    }

    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::SPACE_ENTER))
    {
        const pub::Controller::SpaceEnterMessage* spaceEnter =
            static_cast<const pub::Controller::SpaceEnterMessage*>(controller->DataPtr);
        SendSystemConversations(spaceEnter->PlayerID, spaceEnter->SystemID);
        return true;
    }
    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::SYSTEM_ENTER))
    {
        const pub::Controller::SystemEnterMessage* systemEnter =
            static_cast<const pub::Controller::SystemEnterMessage*>(controller->DataPtr);
        SendSystemConversations(systemEnter->PlayerID, systemEnter->SystemID);
        return true;
    }

    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::GROUP_MEMBER_JOINED))
    {
        const unsigned int* playerID = static_cast<const unsigned int*>(controller->DataPtr);
        if (!IsMissionPlayer(*playerID))
            return true;
        OnPlayerJoined(*playerID);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        const unsigned int playerID = static_cast<const CRmPlayerLeftMessage*>(message)->PlayerID;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
        if (it == playerMap->end())
            return true;
        std::vector<CContentPlayerState*> leaving;
        leaving.insert(leaving.begin(), it->second);
        UnmarkObjects(leaving);
        return true;
    }

    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::PLAYER_LOAD))
    {
        const pub::Controller::PlayerLoadMessage* load =
            static_cast<const pub::Controller::PlayerLoadMessage*>(controller->DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(load->PlayerID);
        if (it == playerMap->end())
            return true;
        SetPlayerAttitudes(it->second);
        return true;
    }

    // Docking fails the mission in single player, once the players were near the battle.
    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::DOCK_EVENT))
    {
        if (!pub::SinglePlayer())
            return true;
        if (!m_AreaReached)
            return true;
        const CContentPlayerState* player = FindContentPlayerStateByShip(
            static_cast<const pub::Controller::DockEventMessage*>(controller->DataPtr)->ShipID);
        if (player == nullptr)
            return true;
        if (!IsMissionPlayer(player->GetPlayerID()))
            return true;
        m_FailReason = RM_FAIL_DOCKED;
        SetState(RM_STATE_FAILED);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_CRITICAL_LOOT_SPAWNED))
    {
        OnCriticalLootSpawned(static_cast<const CRmLootMessage*>(message)->ObjectID);
        return true;
    }

    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        OnPlayerShipDestroyed(static_cast<const ObjectDestroyedMessage*>(controller->DataPtr));
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookies.LeaveArea))
    {
        OnLeftCombatArea(fired, cookies.ReenterArea, cookies.Countdown);
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookies.ReenterArea))
    {
        OnReenteredCombatArea(fired, cookies.LeaveArea);
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookies.Countdown))
    {
        OnReturnCountdownOver(fired);
        return true;
    }

    if (RmMessageOf(this, event, RM_MSG_COUNTDOWN_TICK) != nullptr)
    {
        OnReturnCountdownTick();
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_SHIP_DESTROYED))
    {
        const unsigned int objectID = static_cast<const CRmShipMessage*>(message)->ObjectID;
        SpawnRecordLoot(m_Ships->Records.FindByID(objectID));
        return true;
    }
    return false;
}

// The loot's objective marks it.
void CRmVignetteMachine::OnCriticalLootSpawned(unsigned int lootID)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(lootID));
    if (record->Kind != RM_LOOT_CRITICAL)
        return;
    ClearShipTargets();
    ClearSolarTargets();
    SetState(RM_STATE_CRITICAL_LOOT);
    int key = 0;
    if (record->CriticalLootMode == RM_CRITICAL_LOOT_DESTROY)
        key = RM_OBJ_DESTROY_LOOT;
    else if (record->CriticalLootMode == RM_CRITICAL_LOOT_TRACTOR ||
             record->CriticalLootMode == RM_CRITICAL_LOOT_RETURN)
        key = RM_OBJ_TRACTOR_LOOT;
    else
        return;

    Vector where;
    unsigned int systemID = 0;
    RmGetObjectPlace(record->ObjectID, where, systemID);
    std::vector<CRmObjective*>::iterator active = FindObjective(key);
    if (active != m_ActiveObjectives.end())
    {
        CRmRecordList critical = m_Loot->Query(record->CriticalLootMode, RM_LOOT_CRITICAL,
                                                0, RM_RECORD_ALIVE, 0);
        static_cast<CRmObjectiveTargets*>(*active)
            ->SetTargetRecords(&critical, m_Mission->GetPlayerStates(), RM_RECORD_FLAG_TARGET, systemID, where);
        RebuildObjective((*active)->Key);
    }
    else
    {
        CRmRecordList critical;
        critical.Records.push_back(record);
        static_cast<CRmObjectiveTargets*>(RmComponentObjective(&m_VignetteOffer->General, key))
            ->SetTargetRecords(&critical, m_Mission->GetPlayerStates(), RM_RECORD_FLAG_TARGET, systemID, where);
        AddObjective(key, RmComponentObjective(&m_VignetteOffer->General, key));
    }
}

// The loss of a player's ship near the battle costs a life. The mission fails without lives.
void CRmVignetteMachine::OnPlayerShipDestroyed(const ObjectDestroyedMessage* destroyed)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    std::map<unsigned int, CContentPlayerState*>::iterator it =
        playerMap->find(destroyed->OwnerPlayer);
    if (it == playerMap->end())
        return;
    const Vector* killed = &destroyed->Position;
    const Vector delta = *killed - m_Position;
    const double distanceSq = ((double)delta.x * delta.x +
                               (double)delta.z * delta.z) +
                              (double)delta.y * delta.y;
    if (distanceSq >= (double)RM_AREA_RANGE * RM_AREA_RANGE)
        return;
    if (m_Mission->DecrementPlayerCount() > 0)
        return;
    m_VignetteOffer->General.SendConversations(RM_COMM_GLOBAL_FAIL_OTHER, this, it->second);
    m_FailReason = pub::SinglePlayer() ? RM_FAIL_PLAYER_LOST_SP : RM_FAIL_PLAYER_LOST_MP;
    SetState(RM_STATE_FAILED);
}

// Starts the countdown and the trigger for the way back.
void CRmVignetteMachine::OnLeftCombatArea(const CRmTriggerFiredMessage* fired,
                                          unsigned int reenterCookie, unsigned int countdownCookie)
{
    m_LeftAreaTime = (float)GetContentGameTime();
    m_VignetteOffer->General.SendConversations(
        RM_COMM_LEFT_COMBAT_AREA, this, FindContentPlayerStateByShip(fired->Activator));
    CRmObjectiveCountdown* countdown = new CRmObjectiveCountdown();
    countdown->SetObjectiveType(OBJECTIVE_REQUEST_RESET | OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING |
                                OBJECTIVE_STATE_NUMBERED);
    countdown->StrID = 
        RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_RETURN_TO_BATTLE)->StrID;
    const unsigned int systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    countdown->SetCountdown((int)g_RmReturnToBattleTime, systemID, IDS_TIP_MISSION_WAYPOINT,
                            m_Position);
    InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
    AddMachine(new CRmProximityTrigger(reenterCookie, GetID(),
                                       m_VignetteOffer->MissionSystem->GetSystemID(), m_Position,
                                       m_AreaRadius - s_RmCombatAreaMargin, GetMissionPlayers()));
    AddMachine(new CRmTimerTrigger(countdownCookie, GetID(), g_RmReturnToBattleTime));
    CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
    SendDelayedMessageToMe(&tick, s_RmReturnToBattleTick, SMMS_BROADCAST, 0);
}

// Ends the countdown and starts to watch for the next leave.
void CRmVignetteMachine::OnReenteredCombatArea(const CRmTriggerFiredMessage* fired,
                                               unsigned int leaveCookie)
{
    m_VignetteOffer->General.SendConversations(
        RM_COMM_REENTERED_COMBAT_AREA, this, FindContentPlayerStateByShip(fired->Activator));
    SendPlaceholderObjectives();
    DeleteCountdown();
    WatchLeave(leaveCookie, m_Position);
    m_LeftAreaTime = -1.0f;
}

// Fails with one second left on the countdown.
void CRmVignetteMachine::OnReturnCountdownOver(const CRmTriggerFiredMessage* fired)
{
    if (m_LeftAreaTime == -1.0f)
        return;
    const double now = GetContentGameTime();
    const double left = m_LeftAreaTime;
    const double elapsed = GetContentTimeDistance(left, now);
    const double limit = (double)g_RmReturnToBattleTime - 1.0;
    if (limit > elapsed || limit != limit || elapsed != elapsed)
        return;
    m_VignetteOffer->General.SendConversations(
        RM_COMM_GLOBAL_FAIL_COMBAT_RANGE, this, FindContentPlayerStateByShip(fired->Activator));
    m_FailReason = pub::SinglePlayer() ? RM_FAIL_LEFT_COMBAT_SP : RM_FAIL_LEFT_COMBAT_MP;
    SetState(RM_STATE_FAILED);
    m_LeftAreaTime = -1.0f;
}

// Takes the countdown out and puts it back in front with the seconds left.
void CRmVignetteMachine::OnReturnCountdownTick()
{
    if (m_LeftAreaTime == -1.0f)
        return;
    const double now = GetContentGameTime();
    const double left = m_LeftAreaTime;
    const int elapsed = (int)GetContentTimeDistance(left, now);
    const double remaining = (double)g_RmReturnToBattleTime - (double)elapsed;
    if (remaining <= 0.0)
    {
        DeleteCountdown();
        return;
    }
    CRmObjective* const countdown = *FindObjective(RM_OBJ_RETURN_TO_BATTLE);
    RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
    const unsigned int systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    static_cast<CRmObjectiveCountdown*>(countdown)
        ->SetCountdown((int)remaining, systemID, IDS_TIP_MISSION_WAYPOINT, m_Position);
    InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
    CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
    SendDelayedMessageToMe(&tick, s_RmReturnToBattleTick, SMMS_BROADCAST, 0);
}

// Reports the start to the mission and shows the way to the first battle.
bool CRmVignetteMachine::HandleStart(const CSMEventData* event)
{
    if (!RmIsEnterEvent(event))
        return false;
    CStateMachineMessage started(RM_MSG_MACHINE_STARTED);
    SendImmediateMessage(&started, static_cast<CMessageHandler*>(m_Mission)->GetID());

    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();
    if (vignette->TargetShips.Active)
    {
        const unsigned int systemID = vignette->MissionSystem->GetSystemID();
        CRmObjective* const guide = RmComponentObjective(&vignette->General, RM_OBJ_GUIDE_TO_PRE_BATTLE);
        static_cast<CRmObjectiveNavMarker*>(guide)->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT,
                                                          vignette->TargetShips.Position);
        AddObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE, guide);
        SetState(RM_STATE_PRE_BATTLE);
    }
    else
    {
        const Vector* center = RmMainBattleCenter(vignette);
        const unsigned int systemID = vignette->MissionSystem->GetSystemID();
        CRmObjective* const guide =
            RmComponentObjective(&vignette->General, RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        static_cast<CRmObjectiveNavMarker*>(guide)
            ->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT, *center);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, guide);
        SetState(RM_STATE_APPROACH_MAIN);
    }
    m_AreaRadius = g_RmCombatAreaRadius;
    const std::vector<CContentPlayerState*>* players = m_Mission->GetPlayerStates();
    for (const CContentPlayerState* player : *players)
    {
        if (player->GetShipObject() == nullptr)
            continue;
        SendSystemConversations(player->GetPlayerID(), player->GetSystemRecord()->GetSystemID());
    }
    return true;
}

bool CRmVignetteMachine::HandlePreBattle(const CSMEventData* event)
{
    static const unsigned int cookieTargetFar = RmNextVignetteCookie();
    static const unsigned int cookieTargetNear = RmNextVignetteCookie();

    if (RmIsEnterEvent(event))
    {
        m_Position = m_VignetteOffer->TargetShips.Position;
        WatchApproach(cookieTargetNear, m_VignetteOffer->TargetShips.Position, s_RmShipSpawnRange);
        WatchApproach(cookieTargetFar, m_VignetteOffer->TargetShips.Position, RM_AREA_RANGE);
        return true;
    }

    // No other ships appear around the battle from now on.
    if (TakeFiredTrigger(event, cookieTargetFar) != nullptr)
    {
        const Vector& target = m_VignetteOffer->TargetShips.Position;
        SpacePopAddExclusionSphere(m_VignetteOffer->MissionSystem->GetSystemID(), target.x,
                                   target.y, target.z, RM_AREA_RANGE);
        m_AreaReached = true;
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookieTargetNear))
    {
        m_VignetteOffer->General.SendConversations(
            RM_COMM_PRE_BATTLE_SPAWN_RANGE, this, FindContentPlayerStateByShip(fired->Activator));
        RemoveObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE);
        SetState(RM_STATE_TARGET_BATTLE);
        return true;
    }
    return false;
}

bool CRmVignetteMachine::HandleTargetBattle(const CSMEventData* event)
{
    static const unsigned int cookieNextGroup = RmNextVignetteCookie();
    static const unsigned int cookieTargetDone = RmNextVignetteCookie();
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();
    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();

    // Spawns the first group and starts the timers of the delayed ones.
    if (RmIsEnterEvent(event))
    {
        WatchLeave(cookies.LeaveArea, vignette->TargetShips.Position);
        const std::vector<RmShipGroup>& groups = vignette->TargetShips.Groups;
        if (!groups.empty())
        {
            SpawnGroupWithTriggers(groups.front().Serial, &vignette->TargetShips, cookieNextGroup);
            for (std::vector<RmShipGroup>::iterator it = m_VignetteOffer->TargetShips.Groups.begin() + 1;
                 it != m_VignetteOffer->TargetShips.Groups.end(); ++it)
            {
                if (it->SpawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                    continue;
                CRmCookieMessage delayed(it->Serial);
                SendDelayedMessageToMe(&delayed, (float)it->SpawnTriggerParam,
                                           SMMS_SELF, 0);
            }
        }
        const RmEndTriggerMode mode = m_VignetteOffer->TargetShips.EndTriggerMode;
        if (mode == RM_END_TIMER)
        {
            AddAndRecordStateMachine(new CRmTimerTrigger(
                cookieTargetDone, GetID(),
                (float)m_VignetteOffer->TargetShips.EndTriggerParam));
        }
        else if (mode == RM_END_SHIP_COUNT)
        {
            AddAndRecordStateMachine(new CRmShipCountTrigger(cookieTargetDone, GetID(), &m_Ships->Records,
                                                    m_VignetteOffer->TargetShips.EndTriggerParam));
        }
        else if (mode == RM_END_SHIP_HEALTH)
        {
            AddAndRecordStateMachine(new CRmShipHealthTrigger(cookieTargetDone, GetID(),
                                                     &m_Ships->Records,
                                                     m_VignetteOffer->TargetShips.EndTriggerParam,
                                                     RM_SHIP_KIND_BIG));
        }
        return true;
    }

    if (TakeFiredTrigger(event, cookieTargetDone) != nullptr)
    {
        OnTargetBattleOver();
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookieNextGroup))
    {
        if (!RmHasUnspawnedGroup(m_VignetteOffer->TargetShips.Groups) && !HasTargetObjectives())
            return true;
        SpawnGroupWithTriggers(fired->Activator, &m_VignetteOffer->TargetShips, cookieNextGroup);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<const CRmCookieMessage*>(message)->Cookie,
                               &m_VignetteOffer->TargetShips, cookieNextGroup);
        return true;
    }

    if (RmMessageOf(this, event, RM_MSG_GROUP_DESTROYED) != nullptr)
        return true;

    // When all the target groups are done, the mission goes on to the main battle, or succeeds
    // when there is none.
    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<const CRmShipMessage*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(m_VignetteOffer->TargetShips.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        if (!RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
        {
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        m_VignetteOffer->General.SendConversations(RM_COMM_KILLED_ALL_GOING_TO_MAIN, this, nullptr);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE,
                     RmComponentObjective(&m_VignetteOffer->TargetShips, RM_OBJ_GUIDE_TO_MAIN_FROM_PRE));
        SetState(RM_STATE_APPROACH_MAIN);
        return true;
    }

    if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_EXIT)
        return false;

    if (m_PendingState != RM_STATE_APPROACH_MAIN)
        return true;
    SendShipsToMainBattle();
    return true;
}

// The battle ends only when every target group has spawned. Then the way to the main battle is
// shown.
void CRmVignetteMachine::OnTargetBattleOver()
{
    if (RmHasUnspawnedGroup(m_VignetteOffer->TargetShips.Groups))
        return;
    bool noneAlive = false;
    {
        CRmRecordList alive = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
        noneAlive = alive.Records.size() == 0;
    }
    if (noneAlive)
    {
        if (!RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
        {
            SetState(RM_STATE_SUCCEEDED);
            return;
        }
        m_VignetteOffer->General.SendConversations(RM_COMM_KILLED_ALL_GOING_TO_MAIN, this, nullptr);
    }
    else
    {
        m_VignetteOffer->General.SendConversations(RM_COMM_NOT_KILLED_ALL_GOING_TO_MAIN, this,
                                                 nullptr);
    }
    const Vector* center = RmMainBattleCenter(m_VignetteOffer.Get());
    const unsigned int systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    CRmObjective* const guide =
        RmComponentObjective(&m_VignetteOffer->TargetShips, RM_OBJ_GUIDE_TO_MAIN_FROM_PRE);
    static_cast<CRmObjectiveNavMarker*>(guide)
            ->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT, *center);
    InsertObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, guide,
                    m_ActiveObjectives.begin());
    SetState(RM_STATE_APPROACH_MAIN);
}

// The combat area becomes wider, and the living ships leave their formations and fly to the
// main battle.
void CRmVignetteMachine::SendShipsToMainBattle()
{
    m_AreaRadius = g_RmVignetteOuterRadius;
    const RefHandle<CObjListStayInRange> stayInRange = MakeRef<CObjListStayInRange>();
    stayInRange->SetSphere(*RmMainBattleCenter(m_VignetteOffer.Get()), g_RmNpcLeashRange);
    constexpr float GOTO_MAIN_BATTLE_RANGE = 750.0f;
    const RefHandle<CObjListGotoVec> gotoCenter = MakeRef<CObjListGotoVec>();
    gotoCenter->SetDestination(*RmMainBattleCenter(m_VignetteOffer.Get()), GOTO_MAIN_BATTLE_RANGE,
                               -1.0f, 0, false, true);
    CRmRecordList alive = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (const CRmSpawnRecord* record : alive.Records)
    {
        CContentNpcShip* const ship = record->NpcShip;
        RemoveFromFormation(ship);
        ship->CancelDirectives();
        ship->AddDirective(stayInRange);
        ship->AddDirective(gotoCenter);
        ship->RestartDirectives();
    }
}

bool CRmVignetteMachine::HandleApproachMain(const CSMEventData* event)
{
    static const unsigned int cookieSolarSpawn = RmNextVignetteCookie();
    static const unsigned int cookieMainFar = RmNextVignetteCookie();
    static const unsigned int cookieShipSpawn = RmNextVignetteCookie();
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();

    // The markers of the target battle move to the main battle.
    if (RmIsEnterEvent(event))
    {
        const Vector* centerPtr = RmMainBattleCenter(m_VignetteOffer.Get());
        const Vector center = *centerPtr;
        const Vector old = m_Position;
        for (CRmObjective* objective : m_ActiveObjectives)
        {
            Vector at;
            if (!objective->GetPosition(&at))
                continue;
            const double dx = (double)at.x - (double)old.x;
            if (dx * dx > 1.0)
                continue;
            const double dy = (double)at.y - (double)old.y;
            if (dy * dy > 1.0)
                continue;
            const double dz = (double)at.z - (double)old.z;
            if (dz * dz > 1.0)
                continue;
            objective->SetPosition(center);
        }
        m_Position = center;
        if (m_VignetteOffer->TargetShips.Active)
            WatchLeave(cookies.LeaveArea, *RmMainBattleCenter(m_VignetteOffer.Get()));
        WatchApproach(cookieSolarSpawn, *RmMainBattleCenter(m_VignetteOffer.Get()), s_RmSolarSpawnRange);
        WatchApproach(cookieMainFar, *RmMainBattleCenter(m_VignetteOffer.Get()), RM_AREA_RANGE);
        return true;
    }

    // Succeeds when every main group has spawned and no objective is left.
    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<const CRmShipMessage*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
            return true;
        if (HasTargetObjectives() || HasLootObjective())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        OnSolarDestroyedOnApproach(static_cast<const CRmSolarMessage*>(message)->ObjectID);
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookieSolarSpawn))
    {
        m_VignetteOffer->General.SendConversations(RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(fired->Activator));
        SpawnSolars(&m_VignetteOffer->Solars.Solars);
        WatchApproach(cookieShipSpawn, *RmMainBattleCenter(m_VignetteOffer.Get()), s_RmShipSpawnRange);
        return true;
    }

    if (TakeFiredTrigger(event, cookieMainFar) != nullptr)
    {
        const Vector* center = RmMainBattleCenter(m_VignetteOffer.Get());
        SpacePopAddExclusionSphere(m_VignetteOffer->MissionSystem->GetSystemID(), center->x,
                                   center->y, center->z, RM_AREA_RANGE);
        m_AreaReached = true;
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookieShipSpawn))
    {
        m_VignetteOffer->General.SendConversations(RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(fired->Activator));
        SetState(RM_STATE_MAIN_BATTLE);
        return true;
    }

    if (event->IsSmEvent() && event->GetEventType() == SMET_EXIT)
    {
        RemoveObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        return true;
    }
    return false;
}

// Removes the objective of the solar type once its last target is destroyed. Succeeds when
// nothing else is left.
void CRmVignetteMachine::OnSolarDestroyedOnApproach(unsigned int solarID)
{
    const CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->Records.FindByID(solarID));
    size_t typeLeft = 0;
    {
        CRmRecordList left = m_Solars->Query(record->SolarType, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        typeLeft = left.Records.size();
    }
    if (typeLeft != 0)
        return;
    if (record->SolarType == RM_SOLAR_BIG)
        RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
    else if (record->SolarType == RM_SOLAR_DEFENSIVE)
        RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
    size_t anyLeft = 0;
    {
        CRmRecordList left = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        anyLeft = left.Records.size();
    }
    if (anyLeft != 0)
        return;
    if (m_ActiveObjectives.size() == 1 &&
        HasObjective(RM_OBJ_DONT_KILL_SHIPS))
        RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
    if (RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
        return;
    if (HasLootObjective() || HasTargetObjectives())
        return;
    if (HasObjective(RM_OBJ_RETURN_TO_BATTLE))
    {
        DeleteCountdown();
        m_LeftAreaTime = -1.0f;
    }
    SetState(RM_STATE_SUCCEEDED);
}

// Success needs every required group to have spawned.
bool CRmVignetteMachine::HandleMainBattle(const CSMEventData* event)
{
    static const unsigned int cookieNextGroup = RmNextVignetteCookie();
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();

    // Marks the solar targets, spawns the first group and starts the timers of the delayed
    // ones.
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        m_AreaRadius = g_RmCombatAreaRadius;
        CRmRecordList others =
            m_Solars->Query(RM_SOLAR_DEFENSIVE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (others.Records.size() != 0)
        {
            CRmObjective* const kill =
                RmComponentObjective(&m_VignetteOffer->Solars, RM_OBJ_KILL_OTHER_SOLARS);
            static_cast<CRmObjectiveTargets*>(kill)->SetTargetRecords(
                &others, GetMissionPlayers(), RM_RECORD_FLAG_TARGET,
                m_VignetteOffer->MissionSystem->GetSystemID(), m_Position);
            AddObjective(RM_OBJ_KILL_OTHER_SOLARS, kill);
        }
        CRmRecordList big = m_Solars->Query(RM_SOLAR_BIG, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (big.Records.size() != 0)
        {
            CRmObjective* const kill =
                RmComponentObjective(&m_VignetteOffer->Solars, RM_OBJ_KILL_BIG_SOLAR);
            static_cast<CRmObjectiveTargets*>(kill)->SetTargetRecords(
                &big, GetMissionPlayers(), RM_RECORD_FLAG_TARGET,
                m_VignetteOffer->MissionSystem->GetSystemID(), m_Position);
            AddObjective(RM_OBJ_KILL_BIG_SOLAR, kill);
        }
        if (!m_VignetteOffer->Ships.Groups.empty())
        {
            std::vector<RmShipGroup>::iterator first = m_VignetteOffer->Ships.Groups.begin();
            if (first->SpawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                SpawnGroupWithTriggers(first->Serial, &m_VignetteOffer->Ships, cookieNextGroup);
            for (std::vector<RmShipGroup>::iterator it = first;
                 it != m_VignetteOffer->Ships.Groups.end(); ++it)
            {
                if (it->SpawnTriggerMode != RM_SPAWN_PHASE_DELAY)
                    continue;
                CRmCookieMessage delayed(it->Serial);
                SendDelayedMessageToMe(&delayed, (float)it->SpawnTriggerParam,
                                           SMMS_SELF, 0);
            }
        }
        WatchLeave(cookies.LeaveArea, *RmMainBattleCenter(m_VignetteOffer.Get()));
        return true;
    }

    if (const CRmTriggerFiredMessage* fired = TakeFiredTrigger(event, cookieNextGroup))
    {
        if (!RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups) && !HasTargetObjectives())
            return true;
        SpawnGroupWithTriggers(fired->Activator, &m_VignetteOffer->Ships, cookieNextGroup);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<const CRmCookieMessage*>(message)->Cookie,
                               &m_VignetteOffer->Ships, cookieNextGroup);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<const CRmShipMessage*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        const unsigned int solarID = static_cast<const CRmSolarMessage*>(message)->ObjectID;
        const CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->Records.FindByID(solarID));
        bool typeGone = false;
        {
            CRmRecordList left = m_Solars->Query(record->SolarType, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            typeGone = left.Records.empty();
        }
        if (!typeGone)
            return true;
        if (record->SolarType == RM_SOLAR_BIG)
            RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
        else if (record->SolarType == RM_SOLAR_DEFENSIVE)
            RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
        if (m_ActiveObjectives.size() == 1 &&
            HasObjective(RM_OBJ_DONT_KILL_SHIPS))
            RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        if (RmHasUnspawnedGroup(m_VignetteOffer->Ships.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }
    return false;
}

// Docking does not fail the mission here: a return mission ends with it.
bool CRmVignetteMachine::HandleCriticalLoot(const CSMEventData* event)
{
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
        return true;
    if (RmControllerOf(event, Message::DOCK_EVENT) != nullptr)
        return true;

    // The critical loot that the leaving player holds is dropped next to his ship. False,
    // because HandleAnyState has to see the message too.
    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        const unsigned int playerID = static_cast<const CRmPlayerLeftMessage*>(message)->PlayerID;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
        if (it == playerMap->end())
            return false;
        if (!it->second->HasShip())
            return false;
        CRmRecordList held =
            m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_TRACTORED, playerID);
        if (held.Records.empty())
            return false;

        const CRmLootRecord* const record = static_cast<CRmLootRecord*>(held.Records.front());
        SendDropLoot(record);
        return false;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_LOOT_PICKED_UP))
    {
        OnCriticalLootPickedUp(static_cast<const CRmLootMessage*>(message));
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_LOOT_DROPPED))
    {
        OnCriticalLootDropped(static_cast<const CRmLootMessage*>(message)->ObjectID);
        return true;
    }

    // Shooting the loot is the goal of a destroy mission and fails the others.
    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_LOOT_DESTROYED))
    {
        const CRmLootMessage* destroyed = static_cast<const CRmLootMessage*>(message);
        const CRmLootRecord* record =
            static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(destroyed->ObjectID));
        const RmCriticalLootMode mode = record->CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
        {
            RemoveObjective(RM_OBJ_DESTROY_LOOT);
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        if (mode != RM_CRITICAL_LOOT_TRACTOR && mode != RM_CRITICAL_LOOT_RETURN)
            return true;
        RemoveObjective(RM_OBJ_TRACTOR_LOOT);
        m_VignetteOffer->General.SendConversations(RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT, this,
                                                 FindContentPlayerStateByShip(destroyed->Value));
        m_FailReason = mode == RM_CRITICAL_LOOT_TRACTOR ? RM_FAIL_TRACTOR_LOOT_DESTROYED
                                                        : RM_FAIL_RETURN_LOOT_DESTROYED;
        SetState(RM_STATE_FAILED);
        return true;
    }

    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_LOOT_LOST))
    {
        const unsigned int lootID = static_cast<const CRmLootMessage*>(message)->ObjectID;
        const CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(lootID));
        const RmCriticalLootMode mode = record->CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
            m_FailReason = RM_FAIL_DESTROY_LOOT_LOST;
        else if (mode == RM_CRITICAL_LOOT_TRACTOR)
            m_FailReason = RM_FAIL_TRACTOR_LOOT_LOST;
        else if (mode == RM_CRITICAL_LOOT_RETURN)
            m_FailReason = RM_FAIL_RETURN_LOOT_LOST;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // Fails when the player who holds the loot dies. In this state there is always a critical
    // loot record.
    if (const CSMControllerEvent* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        const ObjectDestroyedMessage* destroyed =
            static_cast<const ObjectDestroyedMessage*>(controller->DataPtr);
        if (!IsMissionPlayer(destroyed->OwnerPlayer))
            return false;
        CRmRecordList critical =
            m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_ANY, 0);
        const CRmLootRecord* const first = static_cast<CRmLootRecord*>(critical.Records.front());
        if (first->State == RM_RECORD_TRACTORED && first->HolderID == destroyed->OwnerPlayer)
        {
            m_FailReason = RM_FAIL_LOOT_HOLDER_DIED;
            SetState(RM_STATE_FAILED);
        }
        return false;
    }

    // Bringing the loot to the offer base succeeds, docking elsewhere fails.
    if (const CStateMachineMessage* message = RmMessageOf(this, event, RM_MSG_LOOT_HOLDER_DOCKED))
    {
        const CRmLootPlayerMessage* docked = static_cast<const CRmLootPlayerMessage*>(message);
        const CRmLootRecord* record =
            static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(docked->ObjectID));
        if (record->CriticalLootMode != RM_CRITICAL_LOOT_RETURN)
            return true;
        if (docked->BaseID == m_VignetteOffer->OfferBase)
        {
            RemoveObjective(RM_OBJ_RETURN_LOOT);
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        m_FailReason = RM_FAIL_LOOT_DOCKED_ELSEWHERE;
        SetState(RM_STATE_FAILED);
        return true;
    }
    return false;
}

// The holder must be a mission player, and the loot must not be there to be destroyed; else it
// is dropped again. A return mission then shows the dock of the offer base.
void CRmVignetteMachine::OnCriticalLootPickedUp(const CRmLootMessage* picked)
{
    const CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(picked->ObjectID));
    const RmCriticalLootMode mode = record->CriticalLootMode;
    if (mode == RM_CRITICAL_LOOT_DESTROY)
    {
        SendDropLoot(record);
        return;
    }
    if (mode != RM_CRITICAL_LOOT_TRACTOR && mode != RM_CRITICAL_LOOT_RETURN)
        return;
    const CContentPlayerState* picker = FindContentPlayerStateByShip(picked->Value);
    if (!IsMissionPlayer(picker->GetPlayerID()))
    {
        SendDropLoot(record);
        return;
    }
    RemoveObjective(RM_OBJ_TRACTOR_LOOT);
    if (mode == RM_CRITICAL_LOOT_TRACTOR)
    {
        SetState(RM_STATE_SUCCEEDED);
        return;
    }

    const CContentPlayerState* holder = FindContentPlayerState(record->HolderID);
    const CContentBase* base = FindContentBaseInfo(m_VignetteOffer->OfferBase);
    Vector shipPosition;
    holder->GetShipObject()->GetPosition(&shipPosition);
    const unsigned int dockID = base->FindDockObject(&shipPosition);
    Vector where;
    Matrix orientation;
    pub::SpaceObj::GetLocation(dockID, where, orientation);
    std::vector<unsigned int> dock;
    dock.push_back(dockID);
    CRmObjective* const returnObject = RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_RETURN_LOOT);
    static_cast<CRmObjectiveTargets*>(returnObject)->SetTargets(
        dock, GetMissionPlayers(), base->GetSystemInfo()->GetSystemID(), where);
    AddObjective(RM_OBJ_RETURN_LOOT, returnObject);
}

// Marks the loot again.
void CRmVignetteMachine::OnCriticalLootDropped(unsigned int lootID)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(lootID));
    const RmCriticalLootMode mode = record->CriticalLootMode;
    if (mode == RM_CRITICAL_LOOT_RETURN)
    {
        RemoveObjective(RM_OBJ_RETURN_LOOT);
        RemoveObjective(RM_OBJ_TRACTOR_LOOT);
        Vector where;
        unsigned int systemID = 0;
        RmGetObjectPlace(record->ObjectID, where, systemID);
        CRmRecordList single;
        single.Records.push_back(record);
        CRmObjective* const tractor =
            RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_TRACTOR_LOOT);
        static_cast<CRmObjectiveTargets*>(tractor)->SetTargetRecords(
            &single, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, where);
        AddObjective(RM_OBJ_TRACTOR_LOOT, tractor);
        return;
    }
    if (mode != RM_CRITICAL_LOOT_DESTROY && mode != RM_CRITICAL_LOOT_TRACTOR)
        return;
    Vector where;
    unsigned int systemID = 0;
    RmGetObjectPlace(record->ObjectID, where, systemID);
    std::vector<CRmObjective*>::iterator active =
        FindObjective(mode == RM_CRITICAL_LOOT_DESTROY ? RM_OBJ_DESTROY_LOOT : RM_OBJ_TRACTOR_LOOT);
    CRmRecordList critical = m_Loot->Query(record->CriticalLootMode, RM_LOOT_CRITICAL,
                                                0, RM_RECORD_ALIVE, 0);
    CRmObjective* const objective = *active;
    static_cast<CRmObjectiveTargets*>(objective)
        ->SetTargetRecords(&critical, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, where);
    RebuildObjective(objective->Key);
}

bool CRmVignetteMachine::HandleSucceeded(const CSMEventData* event)
{
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        m_VignetteOffer->General.SendConversations(RM_COMM_GLOBAL_SUCCESS, this, nullptr);
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, END_WAIT_SECONDS, SMMS_SELF, 0);
        return true;
    }
    if (RmMessageOf(this, event, SMM_TIMEOUT) != nullptr)
    {
        OnSucceeded();
        CStateMachineMessage done(RM_MSG_MACHINE_SUCCEEDED);
        SendDelayedMessage(&done, RESULT_MESSAGE_DELAY, static_cast<CMessageHandler*>(m_Mission)->GetID());
        SetState(RM_STATE_DONE);
        return true;
    }
    if (TakeFiredTrigger(event, cookies.ReenterArea) != nullptr)
        return true;
    return false;
}

bool CRmVignetteMachine::HandleFailed(const CSMEventData* event)
{
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        CStateMachineMessage timeout(SMM_TIMEOUT);
        SendDelayedMessageToMe(&timeout, END_WAIT_SECONDS, SMMS_SELF, 0);
        return true;
    }
    if (RmMessageOf(this, event, SMM_TIMEOUT) != nullptr)
    {
        CRmMachineFailedMessage failed(m_FailReason);
        SendDelayedMessage(&failed, RESULT_MESSAGE_DELAY, static_cast<CMessageHandler*>(m_Mission)->GetID());
        SetState(RM_STATE_DONE);
        return true;
    }
    if (TakeFiredTrigger(event, cookies.ReenterArea) != nullptr)
        return true;
    return false;
}

bool CRmVignetteMachine::HandleDone(const CSMEventData* event)
{
    const RmVignetteEntryCookies& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        Shutdown();
        return true;
    }
    if (TakeFiredTrigger(event, cookies.ReenterArea) != nullptr)
        return true;
    return false;
}
