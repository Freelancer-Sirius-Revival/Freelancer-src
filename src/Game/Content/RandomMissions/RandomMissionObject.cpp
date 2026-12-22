// The random mission object: CRandomMissionObject, the CMissionObject that every random
// mission controller derives from (players, objectives, reputation, group changes and the state
// machine events).
//
// Declared in RandomMissionObject.h.
//
// Retail: Content.dll.

#include "RandomMissionObject.h"

#include "RandomMissionDB.h"

#include "RandomMission.h"
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "NPCs/Cargo.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/EncounterParameters.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "Missions/MissionObjList.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "Missions/ObjListDirective.h"
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "SpaceSupport/SpacePaths.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/Csys.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"
#include "Resources/StringIDs.h"
#include "Decomp/BitCast.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string.h>

// ---------------------------------------------------------------------------------------
// The random mission object base (CRandomMissionObject, RandomMissionObject.h).
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // A position counts as set when one axis squared exceeds it.
    float const RM_POSITION_AXIS_SQ = 1.0f;
    // Squared reach of the first path objective (1000 units).
    double const RM_PATH_REACH_SQ = 1000000.0;
    // FadeBits of the victory / failure music.
    float const RM_MUSIC_FADE = 0.25f;
    // Seconds between the heartbeats of a random mission.
    float const RM_HEARTBEAT_SECONDS = 1.0f;

    // The axis tests of UpdateDockedObjective and UpdatePathObjectives: any axis whose square
    // is not <= 1.0f (unordered included) makes the position usable.
    bool RmHasPosition(Vector const& position)
    {
        return !(position.x * position.x <= RM_POSITION_AXIS_SQ) ||
               !(position.y * position.y <= RM_POSITION_AXIS_SQ) ||
               !(position.z * position.z <= RM_POSITION_AXIS_SQ);
    }

    // The music local of FailMission / OnMissionSucceed.
    pub::Audio::Tryptich RmMissionMusic(char const* nickname)
    {
        pub::Audio::Tryptich music;
        music.SpaceMusic = 0;
        music.DangerMusic = 0;
        music.BattleMusic = 0;
        music.OverrideMusic = pub::GetNicknameID(nickname);
        music.PlayOnce = true;
        music.FadeBits = BitCast<unsigned int>(RM_MUSIC_FADE);
        return music;
    }
} // namespace

// SetPlayer and CMissionObject::GetOrCreatePlayer are called directly, not virtually.
// Retail: 0x06f4b0d0
CRandomMissionObject::CRandomMissionObject(unsigned int const* controllerID,
                                           CRandomMissionData* data)
    : CMissionObject(controllerID, data)
    , CStateMachineGroup(g_MessageRouter)
    , m_Data(data)
{
    MissionOffer = m_Data->Description;
    HeartbeatInterval = RM_HEARTBEAT_SECONDS;
    pub::Controller::SetHeartbeatInterval(ControllerID, RM_HEARTBEAT_SECONDS);
    SetPlayer(m_Data->PlayerID);
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CMissionPlayer* record = CMissionObject::GetOrCreatePlayer(m_PlayerStates[index]->GetPlayerID());
        if (record->GetForceResendObjectives())
            record->SetForceResendObjectives(false);
        record->SendPlaceholderObjective();
    }
    {
        // The empty FmtStr is destroyed before the second message.
        FmtStr empty;
        pub::Player::DisplayMissionMessage(m_Data->PlayerID, empty,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    pub::Player::DisplayMissionMessage(m_Data->PlayerID, MissionOffer, MISSION_MSG_HISTORY,
                                       true);
}

// The members go in reverse declaration order, then the group and the CMissionObject base.
// Retail: 0x06f4b460
CRandomMissionObject::~CRandomMissionObject()
{
}

// Random missions clear the base player's forced resend flag even for an existing record.
// Retail: 0x06f4b650
CMissionPlayer* CRandomMissionObject::GetOrCreatePlayer(unsigned int playerID)
{
    CMissionPlayer* record = CMissionObject::GetOrCreatePlayer(playerID);
    if (record->GetForceResendObjectives())
        record->SetForceResendObjectives(false);
    return record;
}

// Rebuild the current roster in group order while retaining names seen earlier.
// Retail: 0x06f4c3b0
void CRandomMissionObject::SetPlayer(unsigned int playerID)
{
    m_PlayerStateMap.clear();
    m_PlayerStates.clear();
    CMissionObject::SetPlayer(playerID);
    if (playerID == 0)
    {
        PlayerID = 0;
        PlayerState = nullptr;
        return;
    }
    std::vector<unsigned int> members;
    PlayerState->GetGroupMembers(&members);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentPlayerState* state = FindContentPlayerState(members[index]);
        m_PlayerStateMap.insert(
            std::map<unsigned int, CContentPlayerState*>::value_type(members[index], state));
        m_PlayerStates.push_back(state);
        std::wstring name;
        state->GetName(&name);
        AddPlayerName(name);
    }
}

// The count grows only while fewer than 8 names are listed.
void CRandomMissionObject::AddPlayerName(std::wstring const& name)
{
    // The most names that add to the count.
    constexpr unsigned int MAX_COUNTED_NAMES = 8;

    if (std::find(m_PlayerNames.begin(), m_PlayerNames.end(), name) != m_PlayerNames.end())
        return;
    if (m_PlayerNames.size() < MAX_COUNTED_NAMES)
        ++m_PlayerCount;
    m_PlayerNames.insert(m_PlayerNames.end(), name);
}

// The CMissionObject body is reached from OnStateEvent.
// Retail: 0x06f4b680
void CRandomMissionObject::HandleMissionMessage(pub::Controller::Message messageID,
                                                void const* messageParms)
{
    // CSMControllerEvent keeps the message id as a plain int in its ControllerID field; the
    // readers in OnStateEvent cast it back.
    CSMControllerEvent event((int)messageID, messageParms);
    Process(&event);
}

// No flag reset here (unlike FailMission).
// Retail: 0x06f4c9c0
void CRandomMissionObject::OnMissionSucceed()
{
    pub::Audio::Tryptich const music = RmMissionMusic("music_victory");
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CContentPlayerState* state = m_PlayerStates[index];
        state->CountRandomMissionCompleted(MissionType);
        if (state->GetShipObject() != nullptr)
            pub::Audio::SetMusic(state->GetPlayerID(), music);
    }
    unsigned int const group = (unsigned int)m_Data->OfferGroup;
    float const rate = GetFactionEventRate(group, FACTION_EVENT_RANDOM_MISSION_SUCCESS);
    ChangeGroupReputationAlways(group, rate);
    CMissionObject::OnMissionSucceed();
}

// Retail: 0x06f4b6c0
std::vector<CContentPlayerState*>* CRandomMissionObject::GetPlayerStates()
{
    return &m_PlayerStates;
}

// Retail: 0x06f4b6d0
std::map<unsigned int, CContentPlayerState*>* CRandomMissionObject::GetPlayerStateMap()
{
    return &m_PlayerStateMap;
}

// A single listed name leaves *changed as it is. The Add result is not null-tested.
// Retail: 0x06f4b7b0
bool CRandomMissionObject::UpdatePlayerCountObjective(CMissionPlayer* player, bool* changed)
{
    if (m_PlayerNames.size() == 1)
        return *changed;
    std::list<CMissionObjective*>& list = player->GetObjectives().GetMutableObjectives();
    std::list<CMissionObjective*>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        if ((*it)->GetType() == NNOBJ_COUNT)
            break;
    }
    if (it != list.end())
    {
        CNNObjectiveCount* existing = static_cast<CNNObjectiveCount*>(*it);
        if (m_PlayerCount <= 0 || existing->Count == (unsigned int)(m_PlayerCount - 1))
            return *changed;

        existing->Count = (unsigned int)(m_PlayerCount - 1);
        existing->Objective.Type |= OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING;
        existing->BuildDescription();
        *changed = true;
        return *changed;
    }
    CNNObjectiveCount* created = static_cast<CNNObjectiveCount*>(
        player->GetObjectives().Add(NNOBJ_COUNT, this));
    created->Objective.Type = OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING |
                              OBJECTIVE_STATE_LISTED;
    created->Hidden = false;
    created->IDs = IDS_GROUP_LIVES_REMAINING;
    created->Count = (unsigned int)(m_PlayerCount - 1);
    created->BuildDescription();
    *changed = true;
    return *changed;
}

// Retail: 0x06f4bd00
int CRandomMissionObject::DecrementPlayerCount()
{
    --m_PlayerCount;
    return m_PlayerCount;
}

// Retail: 0x06f4bd10
int CRandomMissionObject::IncrementPlayerCount()
{
    ++m_PlayerCount;
    return m_PlayerCount;
}

// Retail: 0x06f4bd20
int CRandomMissionObject::GetPlayerCount()
{
    return m_PlayerCount;
}

// Leaving the group counts as an abort for statistics and reputation.
// Retail: 0x06f4c6f0
void CRandomMissionObject::FailMission(RmFailReason reason)
{
    pub::Audio::Tryptich const music = RmMissionMusic("music_failure");
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
    {
        CContentPlayerState* state = m_PlayerStates[index];
        state->SetFlags(0);
        if (reason == RM_FAIL_LEFT_GROUP)
            state->CountRandomMissionAborted(MissionType);
        else
            state->CountRandomMissionFailed(MissionType);
        if (state->GetShipObject() != nullptr)
            pub::Audio::SetMusic(state->GetPlayerID(), music);
    }
    unsigned int const group = (unsigned int)m_Data->OfferGroup;
    float const rate = GetFactionEventRate(group, reason == RM_FAIL_LEFT_GROUP
        ? FACTION_EVENT_RANDOM_MISSION_ABORTION : FACTION_EVENT_RANDOM_MISSION_FAILURE);
    ChangeGroupReputation(group, rate, reason != RM_FAIL_LEFT_GROUP);
    ClearObjectives();
    EndMission();
    CContentPlayerState* owner = FindContentPlayerState(PlayerID);
    if (owner != nullptr && owner->GetLiveMission() == ControllerID)
        owner->EndLiveMission(ControllerID, VNPC_MISSION_FAILED, true);
}

// Retail: 0x06f4c830
void CRandomMissionObject::RemoveMissionPlayer(unsigned int playerID, RmFailReason reason)
{
    unsigned int const group = (unsigned int)m_Data->OfferGroup;
    float const rate = GetFactionEventRate(group, reason == RM_FAIL_LEFT_GROUP
        ? FACTION_EVENT_RANDOM_MISSION_ABORTION : FACTION_EVENT_RANDOM_MISSION_FAILURE);
    ChangePlayerReputation(playerID, group, rate, false, true);
    RemovePlayerByID(playerID);
    m_PlayerStateMap.erase(playerID);
    m_PlayerStates.clear();
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        m_PlayerStates.push_back(it->second);
    if (!m_PlayerStateMap.empty())
        CMissionObject::SetPlayer(m_PlayerStateMap.begin()->first);
    else
        CMissionObject::SetPlayer(0);
    CContentPlayerState* state = FindContentPlayerState(playerID);
    if (state == nullptr)
        return;
    state->SetFlags(0);
    if (reason == RM_FAIL_LEFT_GROUP)
    {
        state->CountRandomMissionAborted(MissionType);
        state->EndLiveMission(ControllerID, VNPC_MISSION_ABORTED, false);
        return;
    }
    if (reason == RM_FAIL_LOGGED_OUT)
        return;
    state->CountRandomMissionFailed(MissionType);
    state->EndLiveMission(ControllerID, VNPC_MISSION_FAILED, false);
}

// Retail: 0x06f4b6e0
void CRandomMissionObject::RefreshAllObjectives()
{
    for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
        RefreshObjectives(m_PlayerStates[index]->GetPlayerID());
}

// Send objectives only when the path, docking marker or multiplayer count changes.
// Retail: 0x06f4b720
void CRandomMissionObject::RefreshObjectives(unsigned int playerID)
{
    CMissionPlayer* record = GetOrCreatePlayer(playerID);
    if (record == nullptr)
        return;
    bool pathChanged = false;
    bool dockedChanged = false;
    bool countChanged = false;
    UpdatePathObjectives(record, &pathChanged);
    UpdateDockedObjective(record, &dockedChanged);
    if (!pub::SinglePlayer())
        UpdatePlayerCountObjective(record, &countChanged);
    if (dockedChanged || pathChanged || countChanged)
        record->SendObjectives();
}

// The "docked" objective (IDS_OBJECTIVE_LAUNCH_TO_SPACE) is shown while the player has no ship.
// Retail: 0x06f4b870
bool CRandomMissionObject::UpdateDockedObjective(CMissionPlayer* player, bool* changed)
{
    *changed = false;
    CMissionObjective* front = player->GetObjectives().GetFront();
    if (player->PlayerState->GetShipObject() == nullptr)
    {
        if (front != nullptr && front->IDs == IDS_OBJECTIVE_LAUNCH_TO_SPACE)
            return *changed;
        CContentPlayerState* state = FindContentPlayerState(player->GetPlayerID());
        if (state == nullptr)
            return false;
        Vector position;
        state->GetPosition(&position);
        if (!RmHasPosition(position))
            return false;
        CMissionObjective* created = nullptr;
        CreateMissionObjective(NNOBJ_NAVMARKER, this, &created);
        created->Hidden = false;
        created->IDs = IDS_OBJECTIVE_LAUNCH_TO_SPACE;
        created->Objective.Type = OBJECTIVE_REQUEST_PENDING;
        CNNObjectiveNavMarker* marker = static_cast<CNNObjectiveNavMarker*>(created);
        marker->SetMarker(state->GetSystemID(), 0, position);
        player->GetObjectives().PushFront(created);
        *changed = true;
        return *changed;
    }
    if (front != nullptr && front->IDs == IDS_OBJECTIVE_LAUNCH_TO_SPACE)
    {
        player->GetObjectives().PopFront();
        *changed = true;
    }
    return *changed;
}

// In a trade lane, once per trip, a first path objective within 1000 units is popped;
// otherwise the path is rebuilt towards the next jump of the route. Some early returns leave
// *changed unset.
// Retail: 0x06f4b9e0
bool CRandomMissionObject::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    unsigned int const targetSystem = (unsigned int)GetTargetSystemID();
    if (targetSystem == 0)
    {
        *changed = false;
        return false;
    }
    CContentPlayerState* state = FindContentPlayerState(player->GetPlayerID());
    if (state == nullptr)
        return false;
    Vector position;
    state->GetPosition(&position);
    if (!RmHasPosition(position))
        return false;
    MissionObjectiveList* list = &player->GetObjectives();
    CSystemInfo* system = state->GetSystemRecord();
    if (system == nullptr || system->GetSystemID() == targetSystem)
    {
        *changed = false;
        return false;
    }
    CContentPlayerShip* ship = state->GetShipObject();
    if (ship != nullptr && ship->IsInTradeLane())
    {
        if (player->IsTradelanePathChecked())
            return *changed;
        player->MarkTradelanePathChecked();
        if (list->IsEmpty())
            return *changed;
        CMissionObjective* front = list->GetFront();
        if (front->GetType() != NNOBJ_PATH)
            return *changed;
        Vector now;
        state->GetPosition(&now);
        CNNObjectivePath const* leg = static_cast<CNNObjectivePath const*>(front);
        Vector const legPoint = leg->GetMarker().Position;
        // Each difference is stored as a float; the sum y*y + z*z + x*x stays on the x87
        // stack. Unordered keeps the objective.
        float const deltaX = now.x - legPoint.x;
        float const deltaY = now.y - legPoint.y;
        float const deltaZ = now.z - legPoint.z;
        double const distanceSq = (double)deltaY * deltaY +
                                  (double)deltaZ * deltaZ +
                                  (double)deltaX * deltaX;
        if (!(distanceSq <= RM_PATH_REACH_SQ))
            return *changed;
        list->PopFront();
        *changed = true;
        return true;
    }
    player->ClearTradelanePathChecked();
    unsigned int const jumpObject =
        GetNextHopConnectionObject(system->GetSystemID(), targetSystem, GetJumpPreference());
    // Zero when GetConnectionPosition finds no connection.
    Vector jumpPosition = {0.0f, 0.0f, 0.0f};
    GetConnectionPosition(system->GetSystemID(), jumpObject, &jumpPosition);
    std::list<NNPathLeg> legs;
    // BuildNNPath's result is not read.
    float const noRange = 0.0f;
    BuildNNPath(system, &position, &jumpPosition, &legs, 0x19, &noRange, 1);
    // The first objective's text is one of five variants.
    constexpr int PATH_TEXT_VARIANTS = 5;
    *changed = BuildPathObjectives(system, &legs, list,
                                    IDS_OBJECTIVE_LANE_TO_JUMPGATE + RandomIndex(PATH_TEXT_VARIANTS),
                                    IDS_BLANK, IDS_OBJECTIVE_DOCK_JUMPGATE, jumpObject,
                                    OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED,
                                    OBJECTIVE_STATE_NO_NUMBER,
                                    OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED, nullptr);
    return *changed;
}

// Record each change by player name and faction. A forced change skips the duplicate check.
// Retail: 0x06f4cd50
void CRandomMissionObject::ChangePlayerReputation(unsigned int playerID, unsigned int group,
                                                  float delta, bool force, bool empathy)
{
    if (!force && HasReputationEntry(playerID, group))
        return;
    std::wstring name;
    pub::Player::GetName(playerID, name);
    // The pair lives to the end of the function; the insert takes a converted
    // pair<const wstring, uint> copy that dies right after the insert.
    std::pair<std::wstring, unsigned int> const entry(name, group);
    m_ReputationChanges.insert(std::multimap<std::wstring, unsigned int>::value_type(entry));
    int reputation = 0;
    pub::Player::GetRep(playerID, reputation);
    ApplyFactionReputationChange(reputation, delta, group, empathy);
}

// Apply empathy without checking or updating the mission's record of reputation changes.
// Retail: 0x06f4cf50
void CRandomMissionObject::ChangePlayerReputationAlways(unsigned int playerID, unsigned int group,
                                                        float delta)
{
    int reputation = 0;
    pub::Player::GetRep(playerID, reputation);
    ApplyFactionReputationChange(reputation, delta, group, true);
}

// Apply the mission's duplicate check separately for each player.
// Retail: 0x06f4cf80
void CRandomMissionObject::ChangeGroupReputation(unsigned int group, float delta, bool empathy)
{
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        ChangePlayerReputation(it->first, group, delta, false, empathy);
}

// Retail: 0x06f4d010
void CRandomMissionObject::ChangeGroupReputationAlways(unsigned int group, float delta)
{
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        ChangePlayerReputationAlways(it->first, group, delta);
}

// The walk from the name's first entry runs to the end of the multimap,
// not of the name's range: any entry from there on with value group answers true.
// Retail: 0x06f4d090
bool CRandomMissionObject::HasReputationEntry(unsigned int playerID, unsigned int group)
{
    std::wstring name;
    pub::Player::GetName(playerID, name);
    std::multimap<std::wstring, unsigned int>::iterator it = m_ReputationChanges.lower_bound(name);
    if (it != m_ReputationChanges.end() && name < it->first)
        it = m_ReputationChanges.end();
    for (; it != m_ReputationChanges.end(); ++it)
    {
        if (it->second == group)
            return true;
    }
    return false;
}

// pub::GetSystem writes into offerSystem, which starts as systemID, so a failed lookup
// compares equal to systemID.
// Retail: 0x06f4be60
void CRandomMissionObject::UpdatePlayerSystemFlags(unsigned int playerID, unsigned int systemID)
{
    std::map<unsigned int, CContentPlayerState*>::iterator entry = m_PlayerStateMap.find(playerID);
    if (entry == m_PlayerStateMap.end())
        return;
    CContentPlayerState* state = entry->second;
    if (systemID == m_Data->DestSys)
    {
        if (state->GetShipObject() != nullptr)
            state->SetFlags(state->GetFlags() | PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM);
        return;
    }
    unsigned int offerSystem = systemID;
    pub::GetSystem(offerSystem, m_Data->OfferBase);
    if (systemID == offerSystem)
    {
        if (state->GetShipObject() != nullptr)
            state->SetFlags(state->GetFlags() | PLAYER_FLAG_MISSION_AREA);
        return;
    }
    if (state->GetShipObject() != nullptr)
        state->SetFlags(state->GetFlags() &
                        ~(PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM));
}

// Rejoin after a load, then discard the old mission player record.
// Retail: 0x06f4bd30
void CRandomMissionObject::RejoinPlayer(unsigned int playerID)
{
    CContentPlayerState* state = FindContentPlayerState(playerID);
    if (PlayerID == playerID)
        PlayerState = state;
    state->JoinMission(&ControllerID, state->GetPlayerID(), false, 0);
    m_PlayerStateMap.insert(
        std::map<unsigned int, CContentPlayerState*>::value_type(playerID, nullptr))
        .first->second = state;
    m_PlayerStates.clear();
    for (std::map<unsigned int, CContentPlayerState*>::iterator it = m_PlayerStateMap.begin();
         it != m_PlayerStateMap.end(); ++it)
        m_PlayerStates.push_back(FindContentPlayerState(it->first));
    CMissionPlayer* record = FindPlayer(playerID);
    if (record != nullptr)
    {
        record->PlayerState = state;
        RemovePlayer(record);
    }
}

// Alone in his group, the player aborts the mission.
// Retail: 0x06f4c610
void CRandomMissionObject::OnPlayerLeftGroup(unsigned int const* playerID)
{
    std::map<unsigned int, CContentPlayerState*>::iterator entry = m_PlayerStateMap.find(*playerID);
    if (entry == m_PlayerStateMap.end())
        return;
    std::vector<unsigned int> members;
    entry->second->GetGroupMembers(&members);
    if (members.size() > 1)
        pub::Player::RemoveFromGroup(*playerID);
    else
        FailMission(RM_FAIL_LEFT_GROUP);
}

// Unlike the ctor, the two mission messages are not broadcast.
// Retail: 0x06f4caa0
void CRandomMissionObject::AddGroupMember(unsigned int playerID)
{
    if (m_PlayerStateMap.find(playerID) != m_PlayerStateMap.end())
        return;
    if (m_PlayerStates.empty())
        return;
    if (!m_PlayerStates[0]->IsGroupMember(playerID))
        return;
    CContentPlayerState* found = FindContentPlayerState(playerID);
    std::map<unsigned int, CContentPlayerState*>::iterator entry =
        m_PlayerStateMap.insert(
            std::map<unsigned int, CContentPlayerState*>::value_type(playerID, found))
            .first;
    CContentPlayerState* state = entry->second;
    m_PlayerStates.push_back(state);
    // The name local lives to the end of the function.
    std::wstring name;
    state->GetName(&name);
    AddPlayerName(name);
    state->JoinMission(&ControllerID, 0, false, 0);
    GetOrCreatePlayer(state->GetPlayerID())->SendPlaceholderObjective();
    unsigned int const target = state->GetPlayerID();
    {
        // The empty FmtStr dies before the second message.
        FmtStr empty;
        pub::Player::DisplayMissionMessage(target, empty, MISSION_MSG_PRUNE_HISTORY,
                                           false);
    }
    pub::Player::DisplayMissionMessage(target, MissionOffer, MISSION_MSG_HISTORY, false);
}

// Only for the "any state" call (state < 0); every controller event (SMET_CONTROLLER) is
// answered true. Unordered m_ElapsedTime / FlagTime compares skip the flag update and keep
// adding frame time.
// Retail: 0x06f4bf30
bool CRandomMissionObject::OnStateEvent(CSMEventData const* event, int const& state)
{
    // m_ElapsedTime once the flag time has run out.
    constexpr float FLAG_TIME_OVER = -1.0f;

    if (m_PlayerStates.empty())
        return false;
    if (state >= 0)
        return false;
    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    using pub::Controller::Message;
    // The controller event's ControllerID is the controller message id (see
    // HandleMissionMessage).
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    switch ((Message)controller->ControllerID)
    {
    case Message::SYSTEM_ENTER:
    {
        pub::Controller::SystemEnterMessage const* systemEnter =
            static_cast<pub::Controller::SystemEnterMessage const*>(controller->DataPtr);
        if (m_ElapsedTime <= m_Data->FlagTime)
            UpdatePlayerSystemFlags(systemEnter->PlayerID, systemEnter->SystemID);
        return true;
    }
    case Message::SPACE_ENTER:
    {
        pub::Controller::SpaceEnterMessage const* spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(controller->DataPtr);
        if (m_PlayerStateMap.find(spaceEnter->PlayerID) != m_PlayerStateMap.end())
        {
            GetOrCreatePlayer(spaceEnter->PlayerID)->ClearObjectives();
            RefreshObjectives(spaceEnter->PlayerID);
        }
        if (m_ElapsedTime <= m_Data->FlagTime)
            UpdatePlayerSystemFlags(spaceEnter->PlayerID, spaceEnter->SystemID);
        return true;
    }
    case Message::HEARTBEAT:
    {
        bool count = false;
        if (pub::SinglePlayer() && PlayerState->GetShipObject() != nullptr)
            count = true;
        else if (!pub::SinglePlayer())
            count = true;
        if (count && m_ElapsedTime != FLAG_TIME_OVER)
        {
            if (!(m_ElapsedTime >= m_Data->FlagTime))
            {
                m_ElapsedTime += *static_cast<float const*>(controller->DataPtr);
            }
            else
            {
                m_ElapsedTime = FLAG_TIME_OVER;
                for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
                    m_PlayerStates[index]->SetFlags(m_PlayerStates[index]->GetFlags() &
                                                 ~PLAYER_FLAG_MISSION_AREA);
            }
        }
        CMissionObject::HandleMissionMessage((Message)controller->ControllerID,
                                             controller->DataPtr);
        return true;
    }
    case Message::ABORT_MISSION:
        OnPlayerLeftGroup(&static_cast<pub::Controller::AbortMissionMessage const*>(controller->DataPtr)->PlayerID);
        return true;
    case Message::OBJECT_DESTROYED:
    {
        ObjectDestroyedMessage const* destroyed =
            static_cast<ObjectDestroyedMessage const*>(controller->DataPtr);
        if (m_PlayerStateMap.find(destroyed->OwnerPlayer) == m_PlayerStateMap.end())
            return true;
        if (DecrementPlayerCount() > 0)
            return true;
        if (pub::SinglePlayer())
            FailMission(RM_FAIL_PLAYER_LOST_SP);
        else
            FailMission(RM_FAIL_PLAYER_LOST_MP);
        return true;
    }
    case Message::FORMATION_LEADER_CHANGED:
        return true;
    case Message::PLAYER_LOAD:
    {
        pub::Controller::PlayerLoadMessage const* load =
            static_cast<pub::Controller::PlayerLoadMessage const*>(controller->DataPtr);
        if (m_PlayerStateMap.find(load->PlayerID) == m_PlayerStateMap.end())
            return true;
        RejoinPlayer(load->PlayerID);
        return true;
    }
    case Message::GROUP_MEMBER_JOINED:
        AddGroupMember(*static_cast<unsigned int const*>(controller->DataPtr));
        return true;
    case Message::PLAYER_LOGOUT:
    {
        unsigned int const leaving = *static_cast<unsigned int const*>(controller->DataPtr);
        if (m_PlayerStateMap.find(leaving) != m_PlayerStateMap.end())
            RemoveMissionPlayer(leaving, RM_FAIL_LOGGED_OUT);
        CMissionObject::HandleMissionMessage((Message)controller->ControllerID,
                                             controller->DataPtr);
        return true;
    }
    case Message::GROUP_MEMBER_LEFT:
    {
        unsigned int const leaving = *static_cast<unsigned int const*>(controller->DataPtr);
        if (m_PlayerStateMap.find(leaving) != m_PlayerStateMap.end())
            RemoveMissionPlayer(leaving, RM_FAIL_LEFT_GROUP);
        CMissionObject::HandleMissionMessage((Message)controller->ControllerID,
                                             controller->DataPtr);
        return true;
    }
    default:
        CMissionObject::HandleMissionMessage((Message)controller->ControllerID,
                                             controller->DataPtr);
        return true;
    }
}
