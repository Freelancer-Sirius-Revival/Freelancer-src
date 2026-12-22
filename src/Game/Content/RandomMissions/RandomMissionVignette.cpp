// The vignette runtime machine's state machine (CRmVignetteMachine::OnStateEvent) and its
// helpers, with the two trigger classes it builds (CRmShipCountTrigger,
// CRmShipHealthTrigger).
//
// Declarations are in RandomMissionMachine.h. OnStateEvent is split by state (Handle*,
// RmMachineState).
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
#include "Server/Pub.h"
#include "Resources/StringIDs.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"
#include "Common/DecompExtended.h"

#include <cstring>

// Constants local to this file.
namespace
{
    // The seconds the succeeded and the failed state wait before they report to the mission,
    // and the delay of that report.
    constexpr float END_WAIT_SECONDS = 5.0f;
    constexpr float RESULT_MESSAGE_DELAY = 0.001f;
} // namespace

float g_RmCombatAreaRadius = 3500.0f;
float g_RmVignetteOuterRadius = 3500.0f + 6000.0f;

// Types and helpers local to this file.
namespace
{
    // The radius of the player proximity triggers at which the pre-battle's and the main
    // battle's ships spawn, and the one at which the main battle's solars spawn.
    float s_RmShipSpawnRange = 2500.0f;
    float s_RmSolarSpawnRange = 7500.0f;
    // The leave trigger of the combat area lies this far outside its radius, the trigger back
    // into it this far inside.
    float s_RmCombatAreaMargin = 250.0f;
    // The interval of the tick that refreshes the return-to-battle countdown.
    float s_RmReturnToBattleTick = 5.0f;

    // The combat area from the main battle on is this much wider than g_RmCombatAreaRadius.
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

    // The cookie counter of OnStateEvent's function-local statics; every cookie is the
    // counter's value the first time its code is reached, post-incremented.
    unsigned int s_RmVignetteNextCookie = 0;

    unsigned int RmNextVignetteCookie()
    {
        return s_RmVignetteNextCookie++;
    }

    // The three statics initialised on every entry of OnStateEvent, in this order.
    struct RmVignetteEntryCookies
    {
        unsigned int LeaveArea;     // CRmProximityLeaveTrigger of the combat area
        unsigned int ReenterArea;   // CRmProximityTrigger back into the area
        unsigned int Countdown;     // CRmTimerTrigger of the countdown
    };

    RmVignetteEntryCookies const& GetRmVignetteEntryCookies()
    {
        static RmVignetteEntryCookies const cookies = {RmNextVignetteCookie(),
                                                        RmNextVignetteCookie(),
                                                        RmNextVignetteCookie()};
        return cookies;
    }

    using pub::Controller::Message;

    // A required group has not spawned yet.
    // Retail: 0x06f90b40
    bool RmHasUnspawnedGroup(std::vector<RmShipGroup> const* groups)
    {
        for (std::vector<RmShipGroup>::const_iterator it = groups->begin(); it != groups->end();
             ++it)
        {
            if (it->Required && !it->Spawned)
                return true;
        }
        return false;
    }

    // The inline choice of the main battle centre: the solars' when that component is active,
    // else the ships'.
    Vector const* RmMainBattleCenter(CRmVignetteOffer const* offer)
    {
        if (offer->Solars.Active)
            return &offer->Solars.Position;
        return &offer->Ships.Position;
    }

    // The objective of key in a component's map (operator[]: {key, null} inserted when
    // missing).
    CRmParamText* RmComponentObjective(CRmOfferComponent* component, int key)
    {
        return component->Objectives.Objectives[key];
    }

    // The position and system of a space object (the orientation is not used).
    void RmGetObjectPlace(unsigned int objectID, Vector& where, unsigned int& systemID)
    {
        Matrix orientation;
        pub::SpaceObj::GetLocation(objectID, where, orientation);
        pub::SpaceObj::GetSystem(objectID, systemID);
    }
} // namespace

// =======================================================================================
// Triggers on the ship records
// =======================================================================================

CRmShipCountTrigger::CRmShipCountTrigger(unsigned int cookie, unsigned int ownerID,
                                         CRmRecordList* records, int threshold)
    : CRmTrigger(cookie, ownerID, true, RM_ONE_SHOT_REARM_DELAY)
    , m_Records(records)
    , m_Threshold(threshold)
{
}

// Check the hostile ship count on entry and after every object destruction.
// Retail: 0x06f92dd0
bool CRmShipCountTrigger::OnArmed(CSMEventData const* event, int const& state)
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
int CRmShipCountTrigger::CountAlive()
{
    int count = 0;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->Records.begin();
         it != m_Records->Records.end(); ++it)
    {
        if ((*it)->Hostile && (*it)->State == RM_RECORD_ALIVE)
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

// Entry includes the threshold. On damage, subtract the separately truncated percentages
// and require a value strictly below the threshold.
// Retail: 0x06f92ed0
bool CRmShipHealthTrigger::OnArmed(CSMEventData const* event, int const& state)
{
    if (state != RM_TRIGGER_ARMED)
        return false;
    if (RmIsEnterEvent(event))
    {
        int const lowest = GetLowestHealth();
        if (lowest != -1 && lowest <= m_Threshold)
            SetState(RM_TRIGGER_FIRED);
        return true;
    }
    CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DAMAGED);
    if (controller == nullptr)
        return false;

    // The record of the damaged object, of this trigger's kind.
    ObjectDamagedMessage const* damage =
        static_cast<ObjectDamagedMessage const*>(controller->DataPtr);
    CRmSpawnRecord* record = nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->Records.begin();
         it != m_Records->Records.end(); ++it)
    {
        if ((*it)->ObjectID == damage->ObjID)
        {
            record = *it;
            break;
        }
    }
    if (record == nullptr)
        return true;
    if (static_cast<CRmShipRecord*>(record)->Kind != m_Kind)
        return true;

    // RelativeDamage is hit points lost / max. Both products stay on the x87 stack and are
    // truncated; the doubles below are x87 registers as well (/arch:IA32), so they round the
    // same way.
    unsigned int const objectID = record->ObjectID;
    float current = 0.0f;
    float maximum = 0.0f;
    pub::SpaceObj::GetHealth(objectID, current, maximum);
    int const health = (int)((double)current /
                                        (double)maximum * -100.0);
    int const damagePercent =
        (int)((double)damage->RelativeDamage * -100.0);
    if (damagePercent - health < m_Threshold)
    {
        SetActivator(record->ObjectID);
        SetState(RM_TRIGGER_FIRED);
    }
    return true;
}

// Return the lowest whole health percentage of a living hostile ship of this kind, or -1.
// Retail: 0x06f92ff0
int CRmShipHealthTrigger::GetLowestHealth()
{
    int lowest = -1;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records->Records.begin();
         it != m_Records->Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if (!record->Hostile || record->State != RM_RECORD_ALIVE)
            continue;
        if (static_cast<CRmShipRecord*>(record)->Kind != m_Kind)
            continue;
        unsigned int const objectID = record->ObjectID;
        float current = 0.0f;
        float maximum = 0.0f;
        pub::SpaceObj::GetHealth(objectID, current, maximum);
        int const health = (int)((double)current /
                                            (double)maximum * 100.0);
        if (lowest == -1 || health < lowest)
            lowest = health;
    }
    return lowest;
}

// =======================================================================================
// CRmVignetteMachine helpers
// =======================================================================================

// The alive flagged ships are looked up again by id (not null-tested) before their flags are
// cleared.
// Retail: 0x06f8bc70
void CRmVignetteMachine::ClearShipTargets()
{
    RemoveObjective(RM_OBJ_KILL_SHIPS);
    RemoveObjective(RM_OBJ_KILL_BIG_SHIPS);
    CRmRecordList flagged = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (std::list<CRmSpawnRecord*>::iterator it = flagged.Records.begin();
         it != flagged.Records.end(); ++it)
    {
        CRmSpawnRecord* const record = m_Ships->Records.FindByID((*it)->ObjectID);
        record->Flags = 0;
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
}

// Remove both solar objectives, then clear the flags and marks on all surviving solar targets.
// Retail: 0x06f8bd90
void CRmVignetteMachine::ClearSolarTargets()
{
    RemoveObjective(RM_OBJ_KILL_BIG_SOLAR);
    RemoveObjective(RM_OBJ_KILL_OTHER_SOLARS);
    CRmRecordList flagged = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
    for (std::list<CRmSpawnRecord*>::iterator it = flagged.Records.begin();
         it != flagged.Records.end(); ++it)
    {
        CRmSpawnRecord* const record = m_Solars->Records.FindByID((*it)->ObjectID);
        record->Flags = 0;
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
}

// serial must be the serial of one of component's groups.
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

    // The first-spawn comm sequences. A positive attitude is a friendly group; unordered goes
    // to the hostile side.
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
        for (std::list<CRmSpawnRecord*>::iterator it = members.Records.begin();
             it != members.Records.end(); ++it)
        {
            RmShipKind const kind = static_cast<CRmShipRecord*>(*it)->Kind;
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

    // The next group not spawned yet gets a trigger for "all ships dead" and, by its
    // SpawnTriggerMode, a delayed cookie (RM_SPAWN_WAVE_DELAY) or a "SpawnTriggerParam ships
    // left" trigger (RM_SPAWN_SHIPS_LEFT).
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

// Drop the objective once the last flagged ship of this kind is gone across all groups.
// Retail: 0x06f8c200
void CRmVignetteMachine::OnFlaggedShipsLost(unsigned int objectID)
{
    CRmShipRecord* record = static_cast<CRmShipRecord*>(m_Ships->Records.FindByID(objectID));
    RmShipKind const kind = record->Kind;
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
    if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_BIG_SOLAR) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end())
        return true;
    if (FindObjective(RM_OBJ_KILL_OTHER_SOLARS) != m_ActiveObjectives.end())
        return true;
    return false;
}

// Retail: 0x06f8c3c0
void CRmVignetteMachine::SendSystemConversations(unsigned int playerID, unsigned int systemID)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
    if (it == playerMap->end())
        return;
    CContentPlayerState* const player = it->second;
    if (player->GetShipObject() == nullptr)
        return;
    if (systemID == GetSystemID())
        m_VignetteOffer->General.SendConversations(RM_COMM_IN_SPACE_IN_SYSTEM, this, player);
    else
        m_VignetteOffer->General.SendConversations(RM_COMM_IN_SPACE_NOT_IN_SYSTEM, this, player);
}

// members must not be empty (the spawn always gives the group a record).
// Retail: 0x06f90b70
void CRmVignetteMachine::MarkGroupTargets(CRmRecordList* members, CRmObjectiveMap* map)
{
    bool marked = false;

    // The first member flagged as a target (RM_RECORD_FLAG_TARGET).
    CRmShipRecord* flagged = nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = members->Records.begin();
         it != members->Records.end(); ++it)
    {
        if (((*it)->Flags & RM_RECORD_FLAG_TARGET) != 0)
        {
            flagged = static_cast<CRmShipRecord*>(*it);
            break;
        }
    }
    if (flagged != nullptr)
    {
        // Defensive ships RM_OBJ_KILL_SHIPS, any other kind RM_OBJ_KILL_BIG_SHIPS.
        int const key = flagged->Kind != RM_SHIP_KIND_DEFENSIVE ? RM_OBJ_KILL_BIG_SHIPS
                                                                : RM_OBJ_KILL_SHIPS;
        std::vector<CRmObjective*>::iterator active = FindObjective(key);
        unsigned int const systemID = m_Offer->MissionSystem->GetSystemID();
        if (active == m_ActiveObjectives.end())
        {
            // The component's objective marks the members.
            static_cast<CRmObjectiveTargets*>(map->Objectives[key])
                ->SetTargetRecords(members, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            AddObjective(key, static_cast<CRmObjective*>(map->Objectives[key]));
        }
        else
        {
            // The active objective marks every alive flagged ship of the kind.
            CRmRecordList sameKind = m_Ships->Query(flagged->Kind, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
            static_cast<CRmObjectiveTargets*>(*active)
                ->SetTargetRecords(&sameKind, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, m_Position);
            RebuildObjective((*active)->Key);
        }
        RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        marked = true;
    }

    // A hostile group (unordered attitude is not) gets the component's RM_OBJ_DONT_KILL_SHIPS
    // when nothing was marked above and none of RM_OBJ_DONT_KILL_SHIPS, RM_OBJ_KILL_SHIPS and
    // RM_OBJ_KILL_BIG_SHIPS is active.
    CRmSpawnRecord* const first = members->Records.front();
    if (!(first->Attitude < 0.0f))
        return;
    if (map->Objectives.find(RM_OBJ_DONT_KILL_SHIPS) == map->Objectives.end())
        return;
    if (marked)
        return;
    if (FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_KILL_BIG_SHIPS) != m_ActiveObjectives.end())
        return;
    AddObjective(RM_OBJ_DONT_KILL_SHIPS,
                 static_cast<CRmObjective*>(map->Objectives[RM_OBJ_DONT_KILL_SHIPS]));
}

// Whether playerID is in the mission's player map.
bool CRmVignetteMachine::IsMissionPlayer(unsigned int playerID)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    return playerMap->find(playerID) != playerMap->end();
}

// With no objective active, or only the countdown (RM_OBJ_RETURN_TO_BATTLE), the countdown is
// removed (m_LeftAreaTime back to -1) and the result is true; with another objective active,
// false.
bool CRmVignetteMachine::DropLoneCountdown()
{
    if (!m_ActiveObjectives.empty())
    {
        if (m_ActiveObjectives.size() != 1)
            return false;
        if (FindObjective(RM_OBJ_RETURN_TO_BATTLE) == m_ActiveObjectives.end())
            return false;
    }
    if (m_ActiveObjectives.size() == 1)
    {
        RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
        m_LeftAreaTime = -1.0f;
    }
    return true;
}

// The RM_MSG_DROP_LOOT of the loot record's holder, to the loot machine.
void CRmVignetteMachine::SendDropLoot(CRmLootRecord* record)
{
    unsigned int const shipID = FindContentPlayerState(record->HolderID)->GetShipID();
    CRmLootMessage drop(RM_MSG_DROP_LOOT, record->ObjectID, shipID);
    SendImmediateMessage(&drop, static_cast<CMessageHandler*>(m_Loot)->GetID());
}

// =======================================================================================
// CRmVignetteMachine::OnStateEvent
// =======================================================================================

// Allocate shared trigger cookies before dispatch, including on the any-state pass.
// Retail: 0x06f8c460
bool CRmVignetteMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    GetRmVignetteEntryCookies();
    if (state < 0)
        return HandleAnyState(event);

    // RM_STATE_IDLE..RM_STATE_STARTED go to the base's OnIdle, OnWaitStart and OnStarted, their
    // result dropped.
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

// The messages of every state.
bool CRmVignetteMachine::HandleAnyState(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // HEARTBEAT.
    if (RmControllerOf(event, Message::HEARTBEAT) != nullptr)
    {
        RefreshObjectives();
        return true;
    }

    // A comm sequence conversation goes to the GCS conversation manager when valid.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_CONVERSATION))
    {
        CRmConversationBase* const conversation =
            static_cast<CRmConversationMessage const*>(message)->Conversation;
        if (conversation->IsValid())
            g_GcsConversationManager->Add(conversation);
        return true;
    }

    // SPACE_ENTER and SYSTEM_ENTER.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::SPACE_ENTER))
    {
        pub::Controller::SpaceEnterMessage const* spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(controller->DataPtr);
        SendSystemConversations(spaceEnter->PlayerID, spaceEnter->SystemID);
        return true;
    }
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::SYSTEM_ENTER))
    {
        pub::Controller::SystemEnterMessage const* systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(controller->DataPtr);
        SendSystemConversations(systemEnter->PlayerID, systemEnter->SystemID);
        return true;
    }

    // GROUP_MEMBER_JOINED {player} of a mapped player.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::GROUP_MEMBER_JOINED))
    {
        unsigned int const* playerID = static_cast<unsigned int const*>(controller->DataPtr);
        if (!IsMissionPlayer(*playerID))
            return true;
        OnPlayerJoined(*playerID);
        return true;
    }

    // A player left (RM_MSG_PLAYER_LEFT).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        unsigned int const playerID = static_cast<CRmPlayerLeftMessage const*>(message)->PlayerID;
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(playerID);
        if (it == playerMap->end())
            return true;
        std::vector<CContentPlayerState*> leaving;
        leaving.insert(leaving.begin(), it->second);
        UnmarkObjects(&leaving);
        return true;
    }

    // PLAYER_LOAD of a mapped player.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::PLAYER_LOAD))
    {
        pub::Controller::PlayerLoadMessage const* load =
            static_cast<pub::Controller::PlayerLoadMessage const*>(controller->DataPtr);
        std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
        std::map<unsigned int, CContentPlayerState*>::iterator it = playerMap->find(load->PlayerID);
        if (it == playerMap->end())
            return true;
        SetPlayerAttitudes(it->second);
        return true;
    }

    // DOCK_EVENT: in single player, once the area was reached, a mapped player's dock fails the
    // mission (RM_FAIL_DOCKED).
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::DOCK_EVENT))
    {
        if (!pub::SinglePlayer())
            return true;
        if (!m_AreaReached)
            return true;
        CContentPlayerState* player = FindContentPlayerStateByShip(
            &static_cast<pub::Controller::DockEventMessage const*>(controller->DataPtr)->ShipID);
        if (player == nullptr)
            return true;
        if (!IsMissionPlayer(player->GetPlayerID()))
            return true;
        m_FailReason = RM_FAIL_DOCKED;
        SetState(RM_STATE_FAILED);
        return true;
    }

    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_CRITICAL_LOOT_SPAWNED))
    {
        OnCriticalLootSpawned(static_cast<CRmLootMessage const*>(message)->ObjectID);
        return true;
    }

    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        OnPlayerShipDestroyed(static_cast<ObjectDestroyedMessage const*>(controller->DataPtr));
        return true;
    }

    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.LeaveArea))
    {
        OnLeftCombatArea(fired, cookies.ReenterArea, cookies.Countdown);
        return true;
    }

    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.ReenterArea))
    {
        OnReenteredCombatArea(fired, cookies.LeaveArea);
        return true;
    }

    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.Countdown))
    {
        OnReturnCountdownOver(fired);
        return true;
    }

    if (RmMessageOf(this, event, RM_MSG_COUNTDOWN_TICK) != nullptr)
    {
        OnReturnCountdownTick();
        return true;
    }

    // A ship destroyed (RM_MSG_SHIP_DESTROYED): its loot.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SHIP_DESTROYED))
    {
        unsigned int const objectID = static_cast<CRmShipMessage const*>(message)->ObjectID;
        SpawnRecordLoot(m_Ships->Records.FindByID(objectID));
        return true;
    }
    return false;
}

// The critical loot was spawned: the loot's objective (RM_OBJ_DESTROY_LOOT or
// RM_OBJ_TRACTOR_LOOT by its mode) marks it -- the active one rebuilt, else the offer's
// added. Record not null-tested.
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
        AddObjective(key, static_cast<CRmObjective*>(
                              RmComponentObjective(&m_VignetteOffer->General, key)));
    }
}

// OBJECT_DESTROYED: a mapped player's ship destroyed within RM_AREA_RANGE of the area counts
// the players down; at 0 the mission fails (RM_FAIL_PLAYER_LOST_SP or
// RM_FAIL_PLAYER_LOST_MP).
void CRmVignetteMachine::OnPlayerShipDestroyed(ObjectDestroyedMessage const* destroyed)
{
    std::map<unsigned int, CContentPlayerState*>* playerMap = GetMissionPlayerMap();
    std::map<unsigned int, CContentPlayerState*>::iterator it =
        playerMap->find(destroyed->OwnerPlayer);
    if (it == playerMap->end())
        return;
    Vector const* killed = &destroyed->Position;
    Vector const delta = SubtractVectors(*killed, m_Position);
    // x87 sum in this order.
    double const distanceSq = ((double)delta.x * delta.x +
                               (double)delta.z * delta.z) +
                              (double)delta.y * delta.y;
    if (!(distanceSq < (double)RM_AREA_RANGE * RM_AREA_RANGE))
        return;
    if (m_Mission->DecrementPlayerCount() > 0)
        return;
    m_VignetteOffer->General.SendConversations(RM_COMM_GLOBAL_FAIL_OTHER, this, it->second);
    m_FailReason = pub::SinglePlayer() ? RM_FAIL_PLAYER_LOST_SP : RM_FAIL_PLAYER_LOST_MP;
    SetState(RM_STATE_FAILED);
}

// The players left the combat area: the countdown objective RM_OBJ_RETURN_TO_BATTLE, a
// trigger back into the area, the countdown timer and the RM_MSG_COUNTDOWN_TICK after
// s_RmReturnToBattleTick.
void CRmVignetteMachine::OnLeftCombatArea(CRmTriggerFiredMessage const* fired,
                                          unsigned int reenterCookie, unsigned int countdownCookie)
{
    if (fired->Final)
        RemoveMachine(fired->Sender);
    m_LeftAreaTime = (float)GetContentGameTime();
    m_VignetteOffer->General.SendConversations(
        RM_COMM_LEFT_COMBAT_AREA, this, FindContentPlayerStateByShip(&fired->Activator));
    CRmObjectiveCountdown* countdown = new CRmObjectiveCountdown();
    countdown->SetObjectiveType(OBJECTIVE_REQUEST_RESET | OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING |
                                OBJECTIVE_STATE_NUMBERED);
    countdown->StrID = 
        RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_RETURN_TO_BATTLE)->StrID;
    unsigned int const systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    countdown->SetCountdown((int)g_RmReturnToBattleTime, systemID, IDS_TIP_MISSION_WAYPOINT,
                            m_Position);
    InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
    AddMachine(new CRmProximityTrigger(reenterCookie, GetID(),
                                       m_VignetteOffer->MissionSystem->GetSystemID(), &m_Position,
                                       m_AreaRadius - s_RmCombatAreaMargin, GetMissionPlayers()));
    AddMachine(new CRmTimerTrigger(countdownCookie, GetID(), g_RmReturnToBattleTime));
    CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
    SendDelayedMessageToMe(&tick, s_RmReturnToBattleTick, SMMS_BROADCAST, 0);
}

// Back in the area: the countdown objective removed and deleted, a new leave trigger.
void CRmVignetteMachine::OnReenteredCombatArea(CRmTriggerFiredMessage const* fired,
                                               unsigned int leaveCookie)
{
    if (fired->Final)
        RemoveMachine(fired->Sender);
    m_VignetteOffer->General.SendConversations(
        RM_COMM_REENTERED_COMBAT_AREA, this, FindContentPlayerStateByShip(&fired->Activator));
    SendPlaceholderObjectives();
    std::vector<CRmObjective*>::iterator active = FindObjective(RM_OBJ_RETURN_TO_BATTLE);
    if (active != m_ActiveObjectives.end())
    {
        CRmObjective* const countdown = *active;
        RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
        delete countdown;
    }
    AddAndRecordStateMachine(new CRmProximityLeaveTrigger(leaveCookie, GetID(),
                                                 m_VignetteOffer->MissionSystem->GetSystemID(), &m_Position,
                                                 m_AreaRadius + s_RmCombatAreaMargin, GetMissionPlayers()));
    m_LeftAreaTime = -1.0f;
}

// The countdown ran out: fails when (g_RmReturnToBattleTime - 1.0) <= the time since the
// players left; unordered does not fail.
void CRmVignetteMachine::OnReturnCountdownOver(CRmTriggerFiredMessage const* fired)
{
    if (fired->Final)
        RemoveMachine(fired->Sender);
    if (m_LeftAreaTime == -1.0f)
        return;
    double const now = GetContentGameTime();
    double const left = m_LeftAreaTime;
    double const elapsed = GetContentTimeDistance(&left, &now);
    double const limit = (double)g_RmReturnToBattleTime - 1.0;
    if (limit > elapsed || limit != limit || elapsed != elapsed)
        return;
    m_VignetteOffer->General.SendConversations(
        RM_COMM_GLOBAL_FAIL_COMBAT_RANGE, this, FindContentPlayerStateByShip(&fired->Activator));
    m_FailReason = pub::SinglePlayer() ? RM_FAIL_LEFT_COMBAT_SP : RM_FAIL_LEFT_COMBAT_MP;
    SetState(RM_STATE_FAILED);
    m_LeftAreaTime = -1.0f;
}

// The tick every s_RmReturnToBattleTick: the countdown objective is taken out and, while
// time is left (unordered stops), put back at the front with the remaining seconds. The
// objective is read without an end test: the tick only runs while it is active.
void CRmVignetteMachine::OnReturnCountdownTick()
{
    if (m_LeftAreaTime == -1.0f)
        return;
    double const now = GetContentGameTime();
    double const left = m_LeftAreaTime;
    int const elapsed = (int)GetContentTimeDistance(&left, &now);
    CRmObjective* const countdown = *FindObjective(RM_OBJ_RETURN_TO_BATTLE);
    RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
    double const remaining = (double)g_RmReturnToBattleTime - (double)elapsed;
    if (!(remaining > 0.0))
        return;
    unsigned int const systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    static_cast<CRmObjectiveCountdown*>(countdown)
        ->SetCountdown((int)remaining, systemID, IDS_TIP_MISSION_WAYPOINT, m_Position);
    InsertObjective(RM_OBJ_RETURN_TO_BATTLE, countdown, m_ActiveObjectives.begin());
    CStateMachineMessage tick(RM_MSG_COUNTDOWN_TICK);
    SendDelayedMessageToMe(&tick, s_RmReturnToBattleTick, SMMS_BROADCAST, 0);
}

// RM_STATE_START: on enter the mission hears the machine started; the target ships' marker
// (RM_STATE_PRE_BATTLE) or the main battle's (RM_STATE_APPROACH_MAIN).
bool CRmVignetteMachine::HandleStart(CSMEventData const* event)
{
    if (!RmIsEnterEvent(event))
        return false;
    CStateMachineMessage started(RM_MSG_MACHINE_STARTED);
    SendImmediateMessage(&started, static_cast<CMessageHandler*>(m_Mission)->GetID());

    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();
    if (vignette->TargetShips.Active)
    {
        unsigned int const systemID = vignette->MissionSystem->GetSystemID();
        CRmParamText* const guide = RmComponentObjective(&vignette->General, RM_OBJ_GUIDE_TO_PRE_BATTLE);
        static_cast<CRmObjectiveNavMarker*>(guide)->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT,
                                                          vignette->TargetShips.Position);
        AddObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE, static_cast<CRmObjective*>(guide));
        SetState(RM_STATE_PRE_BATTLE);
    }
    else
    {
        Vector const* center = RmMainBattleCenter(vignette);
        unsigned int const systemID = vignette->MissionSystem->GetSystemID();
        CRmParamText* const guide =
            RmComponentObjective(&vignette->General, RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        static_cast<CRmObjectiveNavMarker*>(guide)
            ->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT, *center);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, static_cast<CRmObjective*>(guide));
        SetState(RM_STATE_APPROACH_MAIN);
    }
    m_AreaRadius = g_RmCombatAreaRadius;
    std::vector<CContentPlayerState*>* players = m_Mission->GetPlayerStates();
    for (std::vector<CContentPlayerState*>::iterator it = players->begin(); it != players->end();
         ++it)
    {
        if ((*it)->GetShipObject() == nullptr)
            continue;
        SendSystemConversations((*it)->GetPlayerID(), (*it)->GetSystemRecord()->GetSystemID());
    }
    return true;
}

// Reserve the target area at RM_AREA_RANGE. Enter the target battle at the ship spawn range.
bool CRmVignetteMachine::HandlePreBattle(CSMEventData const* event)
{
    static unsigned int const cookieTargetFar = RmNextVignetteCookie();
    static unsigned int const cookieTargetNear = RmNextVignetteCookie();

    if (RmIsEnterEvent(event))
    {
        m_Position = m_VignetteOffer->TargetShips.Position;
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieTargetNear, GetID(),
                                                m_VignetteOffer->MissionSystem->GetSystemID(),
                                                &m_VignetteOffer->TargetShips.Position, s_RmShipSpawnRange,
                                                GetMissionPlayers()));
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieTargetFar, GetID(),
                                                m_VignetteOffer->MissionSystem->GetSystemID(),
                                                &m_VignetteOffer->TargetShips.Position, RM_AREA_RANGE,
                                                GetMissionPlayers()));
        return true;
    }

    // A player within RM_AREA_RANGE: the population is kept out of the target's sphere of that
    // radius.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetFar))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        Vector const& target = m_VignetteOffer->TargetShips.Position;
        SpacePopAddExclusionSphere(m_VignetteOffer->MissionSystem->GetSystemID(), target.x,
                                   target.y, target.z, RM_AREA_RANGE);
        m_AreaReached = true;
        return true;
    }

    // A player within s_RmShipSpawnRange.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetNear))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        m_VignetteOffer->General.SendConversations(
            RM_COMM_PRE_BATTLE_SPAWN_RANGE, this, FindContentPlayerStateByShip(&fired->Activator));
        RemoveObjective(RM_OBJ_GUIDE_TO_PRE_BATTLE);
        SetState(RM_STATE_TARGET_BATTLE);
        return true;
    }
    return false;
}

// Spawn the target waves and arm their end condition. Send survivors on to the main battle.
bool CRmVignetteMachine::HandleTargetBattle(CSMEventData const* event)
{
    static unsigned int const cookieNextGroup = RmNextVignetteCookie();
    static unsigned int const cookieTargetDone = RmNextVignetteCookie();
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    CRmVignetteOffer* const vignette = m_VignetteOffer.Get();

    // The first target group spawns, the delayed ones (RM_SPAWN_PHASE_DELAY) get their cookie
    // after SpawnTriggerParam seconds; the end condition by EndTriggerMode.
    if (RmIsEnterEvent(event))
    {
        AddAndRecordStateMachine(new CRmProximityLeaveTrigger(cookies.LeaveArea, GetID(),
                                                     vignette->MissionSystem->GetSystemID(),
                                                     &vignette->TargetShips.Position,
                                                     m_AreaRadius + s_RmCombatAreaMargin, GetMissionPlayers()));
        std::vector<RmShipGroup>& groups = vignette->TargetShips.Groups;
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
        RmEndTriggerMode const mode = m_VignetteOffer->TargetShips.EndTriggerMode;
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

    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieTargetDone))
    {
        OnTargetBattleOver(fired);
        return true;
    }

    // The next target group, unless every group spawned and no target objective is left.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieNextGroup))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->TargetShips.Groups) && !HasTargetObjectives())
            return true;
        SpawnGroupWithTriggers(fired->Activator, &m_VignetteOffer->TargetShips, cookieNextGroup);
        return true;
    }

    // A delayed target group (RM_MSG_SPAWN_GROUP).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<CRmCookieMessage const*>(message)->Cookie,
                               &m_VignetteOffer->TargetShips, cookieNextGroup);
        return true;
    }

    // A whole group destroyed (RM_MSG_GROUP_DESTROYED) is taken.
    if (RmMessageOf(this, event, RM_MSG_GROUP_DESTROYED) != nullptr)
        return true;

    // The flagged ships of a group died (RM_MSG_GROUP_TARGETS_DESTROYED): once every target
    // group spawned and at most the countdown is active, the main battle starts (or
    // RM_STATE_SUCCEEDED with no main ships).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->TargetShips.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
        {
            SetState(RM_STATE_SUCCEEDED);
            return true;
        }
        m_VignetteOffer->General.SendConversations(RM_COMM_KILLED_ALL_GOING_TO_MAIN, this, nullptr);
        AddObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE,
                     static_cast<CRmObjective*>(RmComponentObjective(&m_VignetteOffer->TargetShips,
                                                                     RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)));
        SetState(RM_STATE_APPROACH_MAIN);
        return true;
    }

    // The exit to RM_STATE_APPROACH_MAIN: every alive ship leaves its formation for the main
    // battle.
    if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_EXIT)
        return false;

    if (m_PendingState != RM_STATE_APPROACH_MAIN)
        return true;
    SendShipsToMainBattle();
    return true;
}

// The target fight is over once every target group spawned; the target component's
// RM_OBJ_GUIDE_TO_MAIN_FROM_PRE marks the main battle (as RM_OBJ_GUIDE_TO_MAIN_BATTLE, at
// the front).
void CRmVignetteMachine::OnTargetBattleOver(CRmTriggerFiredMessage const* fired)
{
    if (fired->Final)
        RemoveMachine(fired->Sender);
    if (RmHasUnspawnedGroup(&m_VignetteOffer->TargetShips.Groups))
        return;
    bool noneAlive = false;
    {
        CRmRecordList alive = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
        noneAlive = alive.Records.size() == 0;
    }
    if (noneAlive)
    {
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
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
    Vector const* center = RmMainBattleCenter(m_VignetteOffer.Get());
    unsigned int const systemID = m_VignetteOffer->MissionSystem->GetSystemID();
    CRmParamText* const guide =
        RmComponentObjective(&m_VignetteOffer->TargetShips, RM_OBJ_GUIDE_TO_MAIN_FROM_PRE);
    static_cast<CRmObjectiveNavMarker*>(guide)
            ->SetMarker(systemID, IDS_TIP_MISSION_WAYPOINT, *center);
    InsertObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE, static_cast<CRmObjective*>(guide),
                    m_ActiveObjectives.begin());
    SetState(RM_STATE_APPROACH_MAIN);
}

// The exit to RM_STATE_APPROACH_MAIN: the combat area widens to g_RmVignetteOuterRadius, and
// every alive ship leaves its formation, stays in g_RmNpcLeashRange of the main battle's centre
// and flies to it.
void CRmVignetteMachine::SendShipsToMainBattle()
{
    m_AreaRadius = g_RmVignetteOuterRadius;
    RefHandle<CObjListDirective> stayInRange;
    CreateObjListDirective(OBJLIST_STAY_IN_RANGE, &stayInRange.Pointer);
    static_cast<CObjListStayInRange*>(stayInRange.Pointer)
        ->SetSphere(RmMainBattleCenter(m_VignetteOffer.Get()), g_RmNpcLeashRange);
    // The ships fly to within this range of the main battle's centre.
    constexpr float GOTO_MAIN_BATTLE_RANGE = 750.0f;
    RefHandle<CObjListDirective> gotoCenter;
    CreateObjListDirective(OBJLIST_GOTO_VEC, &gotoCenter.Pointer);
    static_cast<CObjListGotoVec*>(gotoCenter.Pointer)
        ->SetDestination(RmMainBattleCenter(m_VignetteOffer.Get()), GOTO_MAIN_BATTLE_RANGE, -1.0f, 0,
                         false, true);
    CRmRecordList alive = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = alive.Records.begin();
         it != alive.Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->NpcShip;
        RemoveFromFormation(ship);
        ship->CancelDirectives();
        ship->AddDirective(stayInRange.Pointer);
        ship->AddDirective(gotoCenter.Pointer);
        ship->RestartDirectives();
    }
}

// Move existing markers to the main battle and spawn its solars before arming the ship trigger.
bool CRmVignetteMachine::HandleApproachMain(CSMEventData const* event)
{
    static unsigned int const cookieSolarSpawn = RmNextVignetteCookie();
    static unsigned int const cookieMainFar = RmNextVignetteCookie();
    static unsigned int const cookieShipSpawn = RmNextVignetteCookie();
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // The objectives still at the old centre move to the main battle's (unordered skips).
    if (RmIsEnterEvent(event))
    {
        Vector const* centerPtr = RmMainBattleCenter(m_VignetteOffer.Get());
        Vector const center = *centerPtr;
        Vector const old = m_Position;
        for (std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
             it != m_ActiveObjectives.end(); ++it)
        {
            Vector at;
            if (!(*it)->GetPosition(&at))
                continue;
            double const dx = (double)at.x - (double)old.x;
            if (!(dx * dx <= 1.0))
                continue;
            double const dy = (double)at.y - (double)old.y;
            if (!(dy * dy <= 1.0))
                continue;
            double const dz = (double)at.z - (double)old.z;
            if (!(dz * dz <= 1.0))
                continue;
            (*it)->SetPosition(center);
        }
        m_Position = center;
        if (m_VignetteOffer->TargetShips.Active)
        {
            AddAndRecordStateMachine(new CRmProximityLeaveTrigger(
                cookies.LeaveArea, GetID(), m_VignetteOffer->MissionSystem->GetSystemID(),
                RmMainBattleCenter(m_VignetteOffer.Get()), m_AreaRadius + s_RmCombatAreaMargin, GetMissionPlayers()));
        }
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieSolarSpawn, GetID(),
                                                m_VignetteOffer->MissionSystem->GetSystemID(),
                                                RmMainBattleCenter(m_VignetteOffer.Get()), s_RmSolarSpawnRange,
                                                GetMissionPlayers()));
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieMainFar, GetID(),
                                                m_VignetteOffer->MissionSystem->GetSystemID(),
                                                RmMainBattleCenter(m_VignetteOffer.Get()), RM_AREA_RANGE,
                                                GetMissionPlayers()));
        return true;
    }

    // The flagged ships of a group died (RM_MSG_GROUP_TARGETS_DESTROYED): with every main group
    // spawned and no target, loot or dock objective left, RM_STATE_SUCCEEDED.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
            return true;
        if (HasTargetObjectives())
            return true;
        if (FindObjective(RM_OBJ_DESTROY_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_TRACTOR_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_RETURN_LOOT) != m_ActiveObjectives.end() ||
            FindObjective(RM_OBJ_JETTISON_LOOT) != m_ActiveObjectives.end())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        OnSolarDestroyedOnApproach(static_cast<CRmSolarMessage const*>(message)->ObjectID);
        return true;
    }

    // A player within s_RmSolarSpawnRange: the solars spawn, a trigger at s_RmShipSpawnRange for the ships.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieSolarSpawn))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        m_VignetteOffer->General.SendConversations(RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(&fired->Activator));
        SpawnSolars(&m_VignetteOffer->Solars.Solars);
        AddAndRecordStateMachine(new CRmProximityTrigger(cookieShipSpawn, GetID(),
                                                m_VignetteOffer->MissionSystem->GetSystemID(),
                                                RmMainBattleCenter(m_VignetteOffer.Get()), s_RmShipSpawnRange,
                                                GetMissionPlayers()));
        return true;
    }

    // A player within RM_AREA_RANGE.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieMainFar))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        Vector const* center = RmMainBattleCenter(m_VignetteOffer.Get());
        SpacePopAddExclusionSphere(m_VignetteOffer->MissionSystem->GetSystemID(), center->x,
                                   center->y, center->z, RM_AREA_RANGE);
        m_AreaReached = true;
        return true;
    }

    // A player within s_RmShipSpawnRange.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieShipSpawn))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        m_VignetteOffer->General.SendConversations(RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE, this,
                                                 FindContentPlayerStateByShip(&fired->Activator));
        SetState(RM_STATE_MAIN_BATTLE);
        return true;
    }

    // The exit drops the main battle marker (RM_OBJ_GUIDE_TO_MAIN_BATTLE).
    if (event->IsSmEvent() && event->GetEventType() == SMET_EXIT)
    {
        RemoveObjective(RM_OBJ_GUIDE_TO_MAIN_BATTLE);
        return true;
    }
    return false;
}

// A solar destroyed (RM_MSG_SOLAR_DESTROYED): the last flagged solar of its type takes
// RM_OBJ_KILL_BIG_SOLAR (RM_SOLAR_BIG) or RM_OBJ_KILL_OTHER_SOLARS (RM_SOLAR_DEFENSIVE);
// with no flagged solar left the lone RM_OBJ_DONT_KILL_SHIPS goes; once nothing else is
// left, RM_STATE_SUCCEEDED. Record not null-tested.
void CRmVignetteMachine::OnSolarDestroyedOnApproach(unsigned int solarID)
{
    CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->Records.FindByID(solarID));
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
        FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
        RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
    if (RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
        return;
    if (FindObjective(RM_OBJ_DESTROY_LOOT) != m_ActiveObjectives.end() ||
        FindObjective(RM_OBJ_TRACTOR_LOOT) != m_ActiveObjectives.end() ||
        FindObjective(RM_OBJ_RETURN_LOOT) != m_ActiveObjectives.end() ||
        FindObjective(RM_OBJ_JETTISON_LOOT) != m_ActiveObjectives.end())
        return;
    // A direct search for RM_OBJ_KILL_BIG_SHIPS.
    std::vector<CRmObjective*>::iterator big = m_ActiveObjectives.begin();
    while (big != m_ActiveObjectives.end() && (*big)->Key != RM_OBJ_KILL_BIG_SHIPS)
        ++big;
    if (big != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_KILL_BIG_SOLAR) != m_ActiveObjectives.end() ||
        FindObjective(RM_OBJ_KILL_SHIPS) != m_ActiveObjectives.end() ||
        FindObjective(RM_OBJ_KILL_OTHER_SOLARS) != m_ActiveObjectives.end())
        return;
    if (FindObjective(RM_OBJ_RETURN_TO_BATTLE) != m_ActiveObjectives.end())
    {
        RemoveObjective(RM_OBJ_RETURN_TO_BATTLE);
        m_LeftAreaTime = -1.0f;
    }
    SetState(RM_STATE_SUCCEEDED);
}

// Mark the solar targets and run the ship waves. Required groups must spawn before success.
bool CRmVignetteMachine::HandleMainBattle(CSMEventData const* event)
{
    static unsigned int const cookieNextGroup = RmNextVignetteCookie();
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();

    // The flagged solars are marked; the first main group spawns unless delayed, every
    // delayed group gets its cookie.
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        m_AreaRadius = g_RmCombatAreaRadius;
        CRmRecordList others =
            m_Solars->Query(RM_SOLAR_DEFENSIVE, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (others.Records.size() != 0)
        {
            CRmParamText* const kill =
                RmComponentObjective(&m_VignetteOffer->Solars, RM_OBJ_KILL_OTHER_SOLARS);
            static_cast<CRmObjectiveTargets*>(kill)->SetTargetRecords(
                &others, GetMissionPlayers(), RM_RECORD_FLAG_TARGET,
                m_VignetteOffer->MissionSystem->GetSystemID(), m_Position);
            AddObjective(RM_OBJ_KILL_OTHER_SOLARS, static_cast<CRmObjective*>(kill));
        }
        CRmRecordList big = m_Solars->Query(RM_SOLAR_BIG, RM_RECORD_ALIVE, RM_RECORD_FLAG_TARGET);
        if (big.Records.size() != 0)
        {
            CRmParamText* const kill =
                RmComponentObjective(&m_VignetteOffer->Solars, RM_OBJ_KILL_BIG_SOLAR);
            static_cast<CRmObjectiveTargets*>(kill)->SetTargetRecords(
                &big, GetMissionPlayers(), RM_RECORD_FLAG_TARGET,
                m_VignetteOffer->MissionSystem->GetSystemID(), m_Position);
            AddObjective(RM_OBJ_KILL_BIG_SOLAR, static_cast<CRmObjective*>(kill));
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
        AddAndRecordStateMachine(new CRmProximityLeaveTrigger(
            cookies.LeaveArea, GetID(), m_VignetteOffer->MissionSystem->GetSystemID(),
            RmMainBattleCenter(m_VignetteOffer.Get()), m_AreaRadius + s_RmCombatAreaMargin, GetMissionPlayers()));
        return true;
    }

    // The next main group.
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookieNextGroup))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        if (!RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups) && !HasTargetObjectives())
            return true;
        SpawnGroupWithTriggers(fired->Activator, &m_VignetteOffer->Ships, cookieNextGroup);
        return true;
    }

    // A delayed main group (RM_MSG_SPAWN_GROUP).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SPAWN_GROUP))
    {
        SpawnGroupWithTriggers(static_cast<CRmCookieMessage const*>(message)->Cookie,
                               &m_VignetteOffer->Ships, cookieNextGroup);
        return true;
    }

    // The flagged ships of a group died (RM_MSG_GROUP_TARGETS_DESTROYED).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_GROUP_TARGETS_DESTROYED))
    {
        OnFlaggedShipsLost(static_cast<CRmShipMessage const*>(message)->ObjectID);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }

    // A solar destroyed (RM_MSG_SOLAR_DESTROYED).
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_SOLAR_DESTROYED))
    {
        unsigned int const solarID = static_cast<CRmSolarMessage const*>(message)->ObjectID;
        CRmSolarRecord* record = static_cast<CRmSolarRecord*>(m_Solars->Records.FindByID(solarID));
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
            FindObjective(RM_OBJ_DONT_KILL_SHIPS) != m_ActiveObjectives.end())
            RemoveObjective(RM_OBJ_DONT_KILL_SHIPS);
        if (RmHasUnspawnedGroup(&m_VignetteOffer->Ships.Groups))
            return true;
        if (!DropLoneCountdown())
            return true;
        SetState(RM_STATE_SUCCEEDED);
        return true;
    }
    return false;
}

// Handle the cargo objective here so docking can complete a return mission.
bool CRmVignetteMachine::HandleCriticalLoot(CSMEventData const* event)
{
    // DOCK_EVENT is taken (the "any state" dock failure does not apply here).
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
        return true;
    if (RmControllerOf(event, Message::DOCK_EVENT) != nullptr)
        return true;

    // A mapped player with a ship left (RM_MSG_PLAYER_LEFT): the critical loot he holds is
    // dropped next to his ship. False: the "any state" handler runs as well.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_PLAYER_LEFT))
    {
        unsigned int const playerID = static_cast<CRmPlayerLeftMessage const*>(message)->PlayerID;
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

        CRmLootRecord* const record = static_cast<CRmLootRecord*>(held.Records.front());
        SendDropLoot(record);
        return false;
    }

    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_PICKED_UP))
    {
        OnCriticalLootPickedUp(static_cast<CRmLootMessage const*>(message));
        return true;
    }

    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_DROPPED))
    {
        OnCriticalLootDropped(static_cast<CRmLootMessage const*>(message)->ObjectID);
        return true;
    }

    // DESTROY_FUSE sends RM_MSG_LOOT_DESTROYED with zero as the ship ID.
    // RM_CRITICAL_LOOT_DESTROY succeeds, the other modes fail.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_DESTROYED))
    {
        CRmLootMessage const* destroyed = static_cast<CRmLootMessage const*>(message);
        CRmLootRecord* record =
            static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(destroyed->ObjectID));
        RmCriticalLootMode const mode = record->CriticalLootMode;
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
                                                 FindContentPlayerStateByShip(&destroyed->Value));
        m_FailReason = mode == RM_CRITICAL_LOOT_TRACTOR ? RM_FAIL_TRACTOR_LOOT_DESTROYED
                                                        : RM_FAIL_RETURN_LOOT_DESTROYED;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // The loot destroyed otherwise (RM_MSG_LOOT_LOST); the reason is unchanged for another mode.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_LOST))
    {
        unsigned int const lootID = static_cast<CRmLootMessage const*>(message)->ObjectID;
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(lootID));
        RmCriticalLootMode const mode = record->CriticalLootMode;
        if (mode == RM_CRITICAL_LOOT_DESTROY)
            m_FailReason = RM_FAIL_DESTROY_LOOT_LOST;
        else if (mode == RM_CRITICAL_LOOT_TRACTOR)
            m_FailReason = RM_FAIL_TRACTOR_LOOT_LOST;
        else if (mode == RM_CRITICAL_LOOT_RETURN)
            m_FailReason = RM_FAIL_RETURN_LOOT_LOST;
        SetState(RM_STATE_FAILED);
        return true;
    }

    // OBJECT_DESTROYED of a ship of a mapped player holding the first critical loot. False
    // either way. The first record is read without an empty test: in RM_STATE_CRITICAL_LOOT a
    // critical loot record exists.
    if (CSMControllerEvent const* controller = RmControllerOf(event, Message::OBJECT_DESTROYED))
    {
        ObjectDestroyedMessage const* destroyed =
            static_cast<ObjectDestroyedMessage const*>(controller->DataPtr);
        if (!IsMissionPlayer(destroyed->OwnerPlayer))
            return false;
        CRmRecordList critical =
            m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_ANY, 0);
        CRmLootRecord* const first = static_cast<CRmLootRecord*>(critical.Records.front());
        if (first->State == RM_RECORD_TRACTORED && first->HolderID == destroyed->OwnerPlayer)
        {
            m_FailReason = RM_FAIL_LOOT_HOLDER_DIED;
            SetState(RM_STATE_FAILED);
        }
        return false;
    }

    // The holder docked (RM_MSG_LOOT_HOLDER_DOCKED {loot, ship, base}): RM_CRITICAL_LOOT_RETURN
    // at the offer base succeeds, elsewhere fails.
    if (CStateMachineMessage const* message = RmMessageOf(this, event, RM_MSG_LOOT_HOLDER_DOCKED))
    {
        CRmLootPlayerMessage const* docked = static_cast<CRmLootPlayerMessage const*>(message);
        CRmLootRecord* record =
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

// The loot picked up (RM_MSG_LOOT_PICKED_UP {loot, ship}). RM_CRITICAL_LOOT_DESTROY:
// dropped again. RM_CRITICAL_LOOT_TRACTOR: a mission player has it -> RM_OBJ_TRACTOR_LOOT
// goes, RM_STATE_SUCCEEDED. RM_CRITICAL_LOOT_RETURN: a mission player has it ->
// RM_OBJ_TRACTOR_LOOT goes, the dock of the offer base becomes RM_OBJ_RETURN_LOOT. A
// non-mission picker gets it dropped again.
void CRmVignetteMachine::OnCriticalLootPickedUp(CRmLootMessage const* picked)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(picked->ObjectID));
    RmCriticalLootMode const mode = record->CriticalLootMode;
    if (mode == RM_CRITICAL_LOOT_DESTROY)
    {
        SendDropLoot(record);
        return;
    }
    if (mode != RM_CRITICAL_LOOT_TRACTOR && mode != RM_CRITICAL_LOOT_RETURN)
        return;
    CContentPlayerState* picker = FindContentPlayerStateByShip(&picked->Value);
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

    // The dock object of the offer base nearest the holder's ship.
    CContentPlayerState* holder = FindContentPlayerState(record->HolderID);
    CContentBase* base = FindContentBaseInfo(&m_VignetteOffer->OfferBase);
    Vector shipPosition;
    holder->GetShipObject()->GetPosition(&shipPosition);
    unsigned int const dockID = base->FindDockObject(&shipPosition);
    Vector where;
    Matrix orientation;
    pub::SpaceObj::GetLocation(dockID, where, orientation);
    std::vector<unsigned int> dock;
    dock.push_back(dockID);
    CRmParamText* const returnObject = RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_RETURN_LOOT);
    static_cast<CRmObjectiveTargets*>(returnObject)->SetTargets(
        &dock, GetMissionPlayers(), base->GetSystemInfo()->GetSystemID(), where);
    AddObjective(RM_OBJ_RETURN_LOOT, static_cast<CRmObjective*>(returnObject));
}

// The loot created again (RM_MSG_LOOT_DROPPED): RM_CRITICAL_LOOT_RETURN -> the offer's
// RM_OBJ_TRACTOR_LOOT marks the loot; RM_CRITICAL_LOOT_DESTROY / RM_CRITICAL_LOOT_TRACTOR
// -> the active RM_OBJ_DESTROY_LOOT / RM_OBJ_TRACTOR_LOOT marks every alive critical loot of
// the mode (no end test on the find).
void CRmVignetteMachine::OnCriticalLootDropped(unsigned int lootID)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Loot->Records.FindByID(lootID));
    RmCriticalLootMode const mode = record->CriticalLootMode;
    if (mode == RM_CRITICAL_LOOT_RETURN)
    {
        RemoveObjective(RM_OBJ_RETURN_LOOT);
        RemoveObjective(RM_OBJ_TRACTOR_LOOT);
        Vector where;
        unsigned int systemID = 0;
        RmGetObjectPlace(record->ObjectID, where, systemID);
        CRmRecordList single;
        single.Records.push_back(record);
        CRmParamText* const tractor =
            RmComponentObjective(&m_VignetteOffer->General, RM_OBJ_TRACTOR_LOOT);
        static_cast<CRmObjectiveTargets*>(tractor)->SetTargetRecords(
            &single, GetMissionPlayers(), RM_RECORD_FLAG_TARGET, systemID, where);
        AddObjective(RM_OBJ_TRACTOR_LOOT, static_cast<CRmObjective*>(tractor));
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

// Play the success conversation and wait END_WAIT_SECONDS before reporting success.
bool CRmVignetteMachine::HandleSucceeded(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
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
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.ReenterArea))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        return true;
    }
    return false;
}

// Wait END_WAIT_SECONDS before sending the stored failure reason to the mission.
bool CRmVignetteMachine::HandleFailed(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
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
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.ReenterArea))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        return true;
    }
    return false;
}

// Shut down on entry and consume any outstanding reentry trigger.
bool CRmVignetteMachine::HandleDone(CSMEventData const* event)
{
    RmVignetteEntryCookies const& cookies = GetRmVignetteEntryCookies();
    if (event->IsSmEvent() && event->GetEventType() == SMET_ENTER)
    {
        Shutdown();
        return true;
    }
    if (CRmTriggerFiredMessage const* fired = RmFiredTriggerOf(this, event, cookies.ReenterArea))
    {
        if (fired->Final)
            RemoveMachine(fired->Sender);
        return true;
    }
    return false;
}
