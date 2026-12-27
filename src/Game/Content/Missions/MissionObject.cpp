// The mission object base class declared in MissionObject.h: message handling, the player
// slots, the objective updates, the label and object lookups, the jumpers and the random
// encounters.
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Core/IDLists.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissions/RandomMissionOffer.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Decomp/MsvcrtCompat.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string.h>

// Helpers local to this file.
namespace
{
    // Seconds between two forced resends of the objectives.
    constexpr double OBJECTIVE_RESEND_INTERVAL = 180.0;
    // How far above a jump gate a jumper of a mission is placed.
    constexpr float JUMP_GATE_ARRIVAL_OFFSET = 700.0f;
    // The Longevity a random-encounter NPC gets once its encounter takes it.
    constexpr float RAND_ENC_NPC_LONGEVITY = 24.0f;
    constexpr int JUMPER_ARRIVAL_DELAY = 3;

    // Retail: 0x06f0e240
    FixedString<0x30> MakePlayerLabel()
    {
        FixedString<0x30> label;
        label = "Player";
        return label;
    }
} // namespace

extern unsigned int const ID_LOCAL_OBJECTIVE = CreateID("LOCAL_OBJECTIVE");
extern FixedString<0x30> const PLAYER_LABEL = MakePlayerLabel();
extern unsigned int const ID_MISSION_RANDOM_ENCOUNTER = CreateID("Mission_Random_Encounter");

// Retail: 0x06f683b0
bool __cdecl IsSpaceObjTypeSet(WorldObjectID objID)
{
    unsigned int type = (unsigned int)objID;
    if (pub::SpaceObj::GetType(objID, type) != 0)
        return false;
    return (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0;
}

// Retail: 0x06f0e3e0
CMissionObject::CMissionObject(unsigned int controllerID, void const* parms)
    : ControllerID(controllerID)
    , PlayerState(nullptr)
    , PlayerID(NO_CLIENT_ID)
    , Reward(0)
    , HeartbeatInterval(MISSION_HEARTBEAT_INTERVAL)
    , TriggerSavePending(false)
    , PendingDestroy(false)
    , JumpPending(false)
    , JumpTimer(-1.0f)
    , MissionType(RM_MISSION_TYPE_SCRIPTED)
    , Destroyed(false)
    , ObjectiveResendTimer(0.0f)
    , JumpDelay(JUMPER_ARRIVAL_DELAY)
{
    (void)parms;
    pub::Controller::SetHeartbeatInterval(ControllerID, HeartbeatInterval);
}

// Retail: 0x06f0ed00
CMissionObject::~CMissionObject()
{
    RandEncs.clear();
    while (!Players.empty() && Players.begin()->second != nullptr)
        RemovePlayer(FindPlayer(Players.begin()->second->GetPlayerID()));
    // No system owns a jumper that is not in one.
    for (MissionJumper& jumper : Jumpers)
    {
        if (jumper.Npc == nullptr || jumper.State == JUMPER_IN_SYSTEM)
            continue;
        delete jumper.Npc;
        jumper.Npc = nullptr;
        jumper.State = JUMPER_IN_SYSTEM;
    }
}

// Defer controller destruction until the current mission message returns.
// Retail: 0x06f0f100
void CMissionObject::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
{
    if (Destroyed)
        return;
    if (!PendingDestroy)
    {
        HandleMissionMessage(messageID, messageParms);
        if (!PendingDestroy)
            return;
    }
    pub::Controller::Destroy(ControllerID);
    Destroyed = true;
}

// Retail: 0x06ea1450
StarSystemID CMissionObject::GetTargetSystemID() { return NO_SYSTEM_ID; }
int CMissionObject::GetJumpPreference() const { return 0; }

// Helpers local to this file.
namespace
{
    Vector GetMarkerPosition(FmtStr::NavMarker const& marker)
    {
        return marker.Position;
    }

    bool IsAxisClose(float point, float marker)
    {
        double const delta = (double)point - (double)marker;
        return delta * delta <= 1.0;
    }
} // namespace

void CNNObjectivePath::FillPath(int repInstance, StarSystemID gotoSystemID,
                                 StarSystemID currentSystemID, Vector const& point)
{
    m_RepInstance = repInstance;
    m_SystemID = gotoSystemID;
    m_Marker.Position = point;
    m_Marker.TextIDs = 1;
    m_Marker.SystemID = currentSystemID;
}

// gotoSystemID becomes the system behind the connection when there is one. The first objective
// of the first trade lane leg takes firstType and firstIDs, of later ones legType and legIDs. A
// flight leg takes targetType and targetIDs.
// Retail: 0x06f1b9f0
bool CMissionObject::BuildPathObjectives(CSystemInfo const* system, std::list<NNPathLeg>* legs,
                                         MissionObjectiveList* list, int firstIDs, int legIDs,
                                         int targetIDs, WorldObjectID targetObjectID, int firstType,
                                         int legType, int targetType,
                                         std::list<CMissionObjective*>::iterator const* where)
{
    std::list<CMissionObjective*>& nodes = list->GetMutableObjectives();
    std::list<CMissionObjective*>::iterator first = nodes.begin();
    for (; first != nodes.end(); ++first)
    {
        if ((*first)->GetType() == NNOBJ_PATH)
            break;
    }

    if (legs->size() == 0)
    {
        if (first == nodes.end())
            return false;
        std::list<CMissionObjective*>::iterator runEnd = first;
        while (runEnd != nodes.end() && (*runEnd)->GetType() == NNOBJ_PATH)
            ++runEnd;
        list->EraseRange(first, runEnd);
        return true;
    }

    if (first != nodes.end() && (*first)->GetType() == NNOBJ_PATH)
    {
        NNPathLeg const& firstLeg = legs->front();
        Vector const& point = firstLeg.Kind == NN_PATH_LEG_FLIGHT ? firstLeg.PointB : firstLeg.PointA;
        Vector const markerPosition =
            GetMarkerPosition(static_cast<CNNObjectivePath*>(*first)->GetMarker());
        if (IsAxisClose(point.x, markerPosition.x) && IsAxisClose(point.y, markerPosition.y) &&
            IsAxisClose(point.z, markerPosition.z))
        {
            return false;
        }
        std::list<CMissionObjective*>::iterator runEnd = first;
        while (runEnd != nodes.end() && (*runEnd)->GetType() == NNOBJ_PATH)
            ++runEnd;
        list->EraseRange(first, runEnd);
    }

    std::list<CMissionObjective*>::iterator insertBefore = where != nullptr ? *where : nodes.begin();

    StarSystemID gotoSystemID = system->GetSystemID();
    if (targetObjectID != NO_OBJECT_ID)
    {
        if (GetConnectionGotoSystem(system->GetSystemID(), targetObjectID, &gotoSystemID) != 0)
            gotoSystemID = system->GetSystemID();
    }

    std::list<NNPathLeg>::iterator legIt = legs->begin();
    for (; legIt != legs->end(); ++legIt)
    {
        CMissionObjective* created = nullptr;
        if (CreateMissionObjective(NNOBJ_PATH, this, &created))
            nodes.insert(insertBefore, created);
        CNNObjectivePath* objective = static_cast<CNNObjectivePath*>(created);

        if (legIt->Kind == NN_PATH_LEG_TRADE_LANE)
        {
            if (legIt == legs->begin())
            {
                objective->Objective.Type = (unsigned int)firstType;
                objective->IDs = firstIDs;
            }
            else
            {
                objective->Objective.Type = (unsigned int)legType;
                objective->IDs = legIDs;
            }
            int repA = -1;
            pub::SpaceObj::GetRep(legIt->ObjectA, repA);
            objective->FillPath(repA, gotoSystemID, system->GetSystemID(), legIt->PointA);

            int repB = -1;
            pub::SpaceObj::GetRep(legIt->ObjectB, repB);
            CMissionObjective* createdB = nullptr;
            if (CreateMissionObjective(NNOBJ_PATH, this, &createdB))
                nodes.insert(insertBefore, createdB);
            CNNObjectivePath* objectiveB = static_cast<CNNObjectivePath*>(createdB);
            objectiveB->Objective.Type = (unsigned int)legType;
            objectiveB->IDs = legIDs;
            objectiveB->FillPath(repB, gotoSystemID, system->GetSystemID(), legIt->PointB);
        }
        else if (legIt->Kind == NN_PATH_LEG_FLIGHT)
        {
            int rep = -1;
            if (targetObjectID != NO_OBJECT_ID)
                pub::SpaceObj::GetRep(targetObjectID, rep);
            objective->IDs = targetIDs;
            objective->Objective.Type = (unsigned int)targetType;
            objective->FillPath(rep, gotoSystemID, system->GetSystemID(), legIt->PointB);
        }
    }
    return true;
}

// Retail: 0x06ea1460
bool CMissionObject::FailOnPlayerDeath() { return true; }
// Retail: 0x06ea1470
bool CMissionObject::FailOnGroupMemberDeath(GameClientID memberID) { (void)memberID; return false; }
bool CMissionObject::FailOnSoloPlayerDeath() { return true; }
// Retail: 0x06ea1480
bool CMissionObject::FailOnPlayerLeave() { return false; }
bool CMissionObject::FailOnGroupMemberLeave(GameClientID memberID) { (void)memberID; return false; }

// Retail: 0x06f1b6d0
CMissionPlayer* CMissionObject::GetOrCreatePlayer(GameClientID playerID)
{
    std::map<GameClientID, CMissionPlayer*>::iterator it = Players.find(playerID);
    if (it != Players.end())
        return it->second;
    CContentPlayerState const* state = FindContentPlayerState(playerID);
    if (state == nullptr)
        return nullptr;
    // In multiplayer the player must be in a system.
    if (!pub::SinglePlayer() && state->GetSystemRecord() == nullptr)
        return nullptr;
    CMissionPlayer* player = new CMissionPlayer(playerID, this);
    Players.insert(std::make_pair(playerID, player));
    return player;
}

// Retail: 0x06f1b830
CMissionPlayer* CMissionObject::FindPlayer(GameClientID playerID)
{
    std::map<GameClientID, CMissionPlayer*>::iterator it = Players.find(playerID);
    if (it == Players.end())
        return nullptr;
    return it->second;
}

CContentPlayerState* CMissionObject::GetPlayerState() const
{
    return FindContentPlayerState(PlayerID);
}

CContentPlayerState* CMissionObject::GetPlayerStateInSpace() const
{
    CContentPlayerState* const player = GetPlayerState();
    if (player == nullptr || player->GetShipObject() == nullptr || player->GetSystemRecord() == nullptr)
        return nullptr;
    return player;
}

// Retail: 0x06f1b8c0
void CMissionObject::RemovePlayer(CMissionPlayer* player)
{
    if (player == nullptr)
        return;
    player->GetObjectives().Clear();
    player->SendObjectives();
    Players.erase(player->GetPlayerID());
    delete player;
}

// Retail: 0x06f1b8a0
void CMissionObject::RemovePlayerByID(GameClientID playerID)
{
    RemovePlayer(FindPlayer(playerID));
}

// Retail: 0x06f1b890
CMissionPlayer* CMissionObject::GetFirstPlayer() const
{
    if (Players.empty())
        return nullptr;
    return Players.begin()->second;
}

// Retail: 0x06f0fc40
void CMissionObject::EndMission()
{
    CMissionPlayer const* player = GetFirstPlayer();
    while (player != nullptr)
    {
        RemovePlayerByID(player->GetPlayerID());
        player = GetFirstPlayer();
    }
    MissionTitle.Reset();
    MissionOffer.Reset();
    MissionNpcs.clear();
    NpcObjects.clear();
    MissionShips.clear();
    ObjLists.clear();
    MetaBehaviors.clear();
    Dialogs.clear();
    MissionSolars.clear();
    RandEncs.clear();
    PendingDestroy = true;
}

// Retail: 0x06f1ca50
void CMissionObject::SetPlayer(GameClientID playerID)
{
    PlayerID = playerID;
    PlayerState = FindContentPlayerState(playerID);
}

// Variables local to this file.
namespace
{
    // False between BASE_EXIT and SPACE_ENTER.
    bool s_ObjectiveTimerRunning = true;
} // namespace

// SendObjectives sets the timer back to 0.
// Retail: 0x06f1b4f0
void CMissionObject::UpdateObjectiveTimer(pub::Controller::Message messageID,
                                          void const* messageParms)
{
    if (messageID == pub::Controller::Message::BASE_EXIT)
    {
        pub::Controller::BaseMessage const* const baseExit =
            static_cast<pub::Controller::BaseMessage const*>(messageParms);
        if (baseExit->PlayerID == PlayerID && IsSetID(PlayerID))
            s_ObjectiveTimerRunning = false;
        return;
    }
    if (messageID == pub::Controller::Message::SPACE_ENTER)
    {
        pub::Controller::SpaceEnterMessage const* const spaceEnter =
            static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms);
        if (spaceEnter->PlayerID == PlayerID && IsSetID(PlayerID))
            s_ObjectiveTimerRunning = true;
        return;
    }
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;
    if (!s_ObjectiveTimerRunning)
        return;
    double const sum = (double)(*static_cast<float const*>(messageParms)) +
                       (double)ObjectiveResendTimer;
    ObjectiveResendTimer = (float)sum;
    if (sum < OBJECTIVE_RESEND_INTERVAL)
        return;
    for (auto const& [playerID, record] : Players)
    {
        CMissionPlayer* player = FindPlayer(playerID);
        if (player == nullptr)
            continue;
        player->SetForceResendObjectives(true);
        player->SendObjectives();
        player->SetForceResendObjectives(false);
    }
}

// Change only the first matching objective in each player's list.
// Retail: 0x06f1b260
bool CMissionObject::SetObjectiveVisible(unsigned int nicknameID, bool visible)
{
    bool found = false;
    for (auto const& [playerID, player] : Players)
    {
        if (player == nullptr)
            continue;
        for (CMissionObjective* objective : player->GetObjectives().GetObjectives())
        {
            if (nicknameID != objective->Nickname.ID)
                continue;
            objective->Hidden = !visible;
            found = true;
            break;
        }
    }
    return found;
}

// Retail: 0x06f1b310
void CMissionObject::SetObjectiveState(unsigned int nicknameID, int state)
{
    for (auto const& [playerID, player] : Players)
    {
        if (player == nullptr)
            continue;
        for (CMissionObjective* objective : player->GetObjectives().GetObjectives())
        {
            if (nicknameID != objective->Nickname.ID)
                continue;
            objective->Objective.Type = (unsigned int)state;
            if (objective->Index > -1)
                pub::Player::SetMissionObjectiveState(player->GetPlayerID(), ControllerID,
                                                      objective->Index,
                                                      (unsigned int)state);
        }
    }
}

// Retail: 0x06f1b3d0
void CMissionObject::ClearObjectives()
{
    for (auto const& [playerID, player] : Players)
    {
        player->GetObjectives().Clear();
        player->SendObjectives();
    }
}

// Retail: 0x06f1b480
void CMissionObject::HideAllObjectives()
{
    for (auto const& [playerID, player] : Players)
    {
        if (player == nullptr)
            continue;
        for (CMissionObjective* objective : player->GetObjectives().GetObjectives())
            objective->Hidden = true;
    }
}

// Retail: 0x06f1b610
void CMissionObject::RenumberAllObjectives()
{
    for (auto const& [playerID, player] : Players)
        RenumberObjectives(playerID);
}

// Retail: 0x06f1b670
void CMissionObject::RenumberObjectives(GameClientID playerID)
{
    CMissionPlayer* player = FindPlayer(playerID);
    int nextIndex = 0;
    for (CMissionObjective* objective : player->GetObjectives().GetObjectives())
    {
        if (objective->Hidden)
        {
            objective->Index = -1;
            continue;
        }
        if (nextIndex != 0)
            objective->Objective.Type = OBJECTIVE_STATE_NUMBERED;
        objective->Index = nextIndex;
        ++nextIndex;
    }
    player->SendObjectives();
}

// Retail: 0x06f0f150
void CMissionObject::HandleMissionMessage(pub::Controller::Message messageID,
                                          void const* messageParms)
{
    using pub::Controller::Message;
    if (GetPlayerState() == nullptr)
        return;
    if (messageID != Message::PLAYER_LOGOUT && messageID != Message::GROUP_MEMBER_LEFT)
        NotifyRandEncs(messageID, messageParms);

    switch (messageID)
    {
    case Message::PLAYER_SAVE:
        OnPlayerSave(*static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms));
        break;
    case Message::PLAYER_LOAD:
        OnPlayerLoad(*static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms));
        break;
    case Message::PLAYER_LAUNCH:
        OnPlayerLaunch(*static_cast<pub::Controller::PlayerLaunchMessage const*>(messageParms));
        break;
    case Message::PLAYER_LOGOUT:
    case Message::GROUP_MEMBER_LEFT:
        OnPlayerLeft(*static_cast<GameClientID const*>(messageParms));
        break;
    case Message::GROUP_MEMBER_JOINED:
        OnGroupMemberJoined(*static_cast<GameClientID const*>(messageParms));
        break;
    case Message::HEARTBEAT:
        UpdateJumpers(*static_cast<float const*>(messageParms));
        break;
    case Message::ABORT_MISSION:
        OnAbortMission(*static_cast<pub::Controller::AbortMissionMessage const*>(messageParms));
        break;
    case Message::SHIP_LEFT_SYSTEM:
        OnShipJump(static_cast<pub::Controller::ShipLeftSystemMessage const*>(messageParms)->ShipID);
        break;
    // The wait of the jumpers starts when the player has arrived.
    case Message::JUMP_IN_COMPLETE:
        if (JumpPending)
            JumpTimer = 0.0f;
        break;
    case Message::DOCK_EVENT:
        OnDockEvent(*static_cast<pub::Controller::DockEventMessage const*>(messageParms));
        break;
    case Message::SPACE_ENTER:
        OnSpaceEnter(*static_cast<pub::Controller::SpaceEnterMessage const*>(messageParms));
        break;
    case Message::SPACE_EXIT:
        OnSpaceExit(*static_cast<pub::Controller::SpaceExitMessage const*>(messageParms));
        break;
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(*static_cast<ObjectDestroyedMessage const*>(messageParms));
        break;
    case Message::SYSTEM_ENTER:
        PlaceJumpersAtLaunch(*static_cast<pub::Controller::SystemEnterMessage const*>(messageParms));
        break;
    case Message::GUIDE_NOT_FOLLOWED:
        OnMissionFail();
        break;
    case Message::FORMATION_LEADER_CHANGED:
        OnFormationLeaderChanged(
            *static_cast<pub::Controller::FormationLeaderChangedMessage const*>(messageParms));
        break;
    case Message::NPC_SHIP_CREATED:
        OnNpcShipCreated(messageParms);
        break;
    default:
        break;
    }

    if (GetPlayerState() == nullptr)
        return;
    if (PlayerState->GetLiveMission() != ControllerID)
        return;
    UpdateObjectiveTimer(messageID, messageParms);
}

void CMissionObject::OnPlayerSave(pub::Controller::PlayerSaveMessage const& save)
{
    if (GetPlayerState() == nullptr || save.PlayerID != PlayerID)
        return;
    if (!pub::SinglePlayer() || TriggerSavePending)
        return;
    if (PlayerState->GetShipObject() != nullptr)
        SnapshotMissionObjects();
    SaveMission(save.File);
    SaveRandEncs(save.File);
}

// Restores the reader position for the other controllers.
void CMissionObject::OnPlayerLoad(pub::Controller::PlayerLoadMessage const& load)
{
    if (GetPlayerState() == nullptr || load.PlayerID != PlayerID)
        return;
    INIReader* reader = load.Reader;
    INIReader::State saved;
    reader->GetState(saved);
    reader->Reset();
    LoadMissionSave(reader);
    reader->SetState(saved);
}

void CMissionObject::OnPlayerLaunch(pub::Controller::PlayerLaunchMessage const& launch)
{
    if (!pub::SinglePlayer() || launch.PlayerID != PlayerID)
        return;
    for (FixedString<0x30> const& solarName : RespawnSolars)
        SpawnMissionSolar(solarName, nullptr);
    RespawnSolars.clear();
}

void CMissionObject::OnPlayerLeft(GameClientID playerID)
{
    RemovePlayerByID(playerID);
    RemoveFirst(&DockedPlayerIDs, playerID);
    bool fail = false;
    if (PlayerID == playerID)
    {
        // The mission's own player leaves: fail, or give the mission to the first remaining
        // player.
        if (FailOnPlayerLeave())
        {
            fail = true;
        }
        else
        {
            CMissionPlayer const* first = GetFirstPlayer();
            SetPlayer(first != nullptr ? first->GetPlayerID() : NO_CLIENT_ID);
        }
    }
    else if (GetPlayerState() != nullptr && PlayerState->IsGroupMember(playerID) &&
             FailOnGroupMemberLeave(playerID))
    {
        fail = true;
    }
    if (fail)
    {
        OnMissionFail();
        SetPlayer(NO_CLIENT_ID);
    }
    if (PlayerState == nullptr)
        PendingDestroy = true;
}

// The mission is joined by members of the player's group.
void CMissionObject::OnGroupMemberJoined(GameClientID playerID)
{
    if (GetPlayerState() == nullptr || !PlayerState->IsGroupMember(playerID))
        return;
    FindContentPlayerState(playerID)->JoinMission(ControllerID, PlayerID, false, 0);
}

void CMissionObject::OnAbortMission(pub::Controller::AbortMissionMessage const& abort)
{
    if (abort.PlayerID != PlayerID || GetPlayerState() == nullptr)
        return;
    if (PlayerState->GetLiveMission() == ControllerID)
        OnMissionFail();
}

// A docked ship leaves space without a loss for its player.
void CMissionObject::OnDockEvent(pub::Controller::DockEventMessage const& dock)
{
    CContentPlayerState const* docked = FindContentPlayerStateByShip(dock.ShipID);
    if (docked != nullptr)
        DockedPlayerIDs.push_back(docked->GetPlayerID());
}

// Ships keep their hit points unless the player launched from a base.
void CMissionObject::OnSpaceEnter(pub::Controller::SpaceEnterMessage const& spaceEnter)
{
    RemoveFirst(&DockedPlayerIDs, spaceEnter.PlayerID);
    if (spaceEnter.PlayerID != PlayerID || !pub::SinglePlayer())
        return;
    bool keepHitPoints = true;
    if (IsSetID(spaceEnter.LaunchObjID))
    {
        unsigned int type;
        pub::SpaceObj::GetType(spaceEnter.LaunchObjID, type);
        if ((type & OBJ_DOCKING_RING) != 0 || (type & OBJ_STATION) != 0)
            keepHitPoints = false;
    }
    RespawnMissionObjects(keepHitPoints);
    ApplyVibeInfos();
}

void CMissionObject::OnSpaceExit(pub::Controller::SpaceExitMessage const& spaceExit)
{
    if (pub::SinglePlayer() && spaceExit.PlayerID == PlayerID)
        SnapshotMissionObjects();
}

// Remove the object and its labels before checking whether the loss fails the mission.
void CMissionObject::OnObjectDestroyed(ObjectDestroyedMessage const& destroyed)
{
    std::map<WorldObjectID, CContentNpcShip*>::iterator npcIt = NpcObjects.find(destroyed.ObjID);
    if (npcIt != NpcObjects.end() && npcIt->second != nullptr)
    {
        CMissionShip* ship = FindMissionShip(npcIt->second->Nickname);
        if (ship != nullptr)
            ship->Jumper = ship->OriginalJumpFlag;
    }
    // The jumper entry goes, not its NPC.
    {
        std::list<MissionJumper>::iterator it = Jumpers.begin();
        for (; it != Jumpers.end(); ++it)
        {
            if (it->Npc->SpaceObjID == destroyed.ObjID)
            {
                Jumpers.erase(it);
                break;
            }
        }
    }
    RemoveRandEncMember(destroyed.ObjID);
    {
        CContentPlayerState const* state = GetPlayerState();
        if (pub::SinglePlayer() && state != nullptr)
        {
            CSystemInfo* system = PlayerState->GetSystemRecord();
            if (system != nullptr)
                system->RemoveMissionObject(destroyed.ObjID);
        }
    }
    bool const noSystem = !IsSetID(destroyed.SystemID);
    npcIt = NpcObjects.find(destroyed.ObjID);
    if (npcIt != NpcObjects.end())
    {
        if (noSystem && npcIt->second != nullptr)
            delete npcIt->second;
        NpcObjects.erase(npcIt);
    }
    else
    {
        bool solar = false;
        for (MissionSolar& destroyedSolar : MissionSolars)
        {
            if (destroyedSolar.SpaceObjID != destroyed.ObjID)
                continue;

            destroyedSolar.SpawnState = MISSION_OBJECT_DESTROYED;
            destroyedSolar.SpaceObjID = NO_OBJECT_ID;
            solar = true;
            break;
        }
        if (!solar)
        {
            for (MissionLoot& loot : MissionLoots)
            {
                if (loot.SpaceObjID == destroyed.ObjID)
                {
                    loot.SpaceObjID = NO_OBJECT_ID;
                    break;
                }
            }
        }
    }
    {
        std::multimap<unsigned int, WorldObjectID>::iterator it = LabelObjects.begin();
        while (it != LabelObjects.end())
        {
            if (it->second == destroyed.ObjID)
                it = LabelObjects.erase(it);
            else
                ++it;
        }
    }
    // The destruction of a docked player's ship fails no mission.
    if (std::find(DockedPlayerIDs.begin(), DockedPlayerIDs.end(), destroyed.OwnerPlayer) !=
        DockedPlayerIDs.end())
        return;
    if (GetPlayerState() == nullptr)
        return;
    WorldObjectID shipID = NO_OBJECT_ID;
    if (PlayerState->GetShipObject() != nullptr)
        shipID = PlayerState->GetShipObject()->SpaceObjID;
    if (PlayerID == destroyed.OwnerPlayer && shipID == destroyed.ObjID && FailOnPlayerDeath())
    {
        OnMissionFail();
        return;
    }
    if (PlayerState->IsGroupMember(destroyed.OwnerPlayer) &&
        FailOnGroupMemberDeath(destroyed.OwnerPlayer))
    {
        OnMissionFail();
        return;
    }
    if (PlayerID == destroyed.OwnerPlayer && shipID == destroyed.ObjID &&
        PlayerState->GetGroupSize() == 1 && FailOnSoloPlayerDeath())
        OnMissionFail();
}

void CMissionObject::OnFormationLeaderChanged(pub::Controller::FormationLeaderChangedMessage const& changed)
{
    // Counts only when the old leader is an NPC of this mission.
    CContentSpaceObj const* object = changed.NewLeader;
    CContentNpcShip const* npc = static_cast<CContentNpcShip const*>(changed.OldLeader);
    if (npc->GetControllerID() != ControllerID)
        return;
    for (auto const& [playerID, record] : Players)
    {
        if (record == nullptr)
            continue;
        for (CMissionObjective* objective : record->GetObjectives().GetObjectives())
        {
            if (objective->Hidden)
                continue;
            if (objective->GetType() != NNOBJ_REP_INST)
                continue;
            FixedString<0x30> const* label = &static_cast<CNNObjectiveRepInst*>(objective)->GetLabel();
            WorldObjectID const targetID = GetLabelObjectID(*label);
            if (!IsSetID(targetID))
                continue;
            if (targetID != object->SpaceObjID)
                continue;
            for (auto const& [otherPlayerID, otherPlayer] : Players)
                RenumberObjectives(otherPlayerID);
            break;
        }
    }
}

void CMissionObject::OnNpcShipCreated(void const* messageParms)
{
    CContentNpcShip* const* npcParms = static_cast<CContentNpcShip* const*>(messageParms);
    CContentNpcShip* npc = *npcParms;
    if (npc->GetControllerID() != ControllerID)
        return;
    if (GetPlayerState() == nullptr)
        return;
    if (std::find(MarkObjNames.begin(), MarkObjNames.end(), npc->Nickname.Data) != MarkObjNames.end())
        pub::Player::MarkObj(PlayerID, npc->SpaceObjID, MARK_OBJ_MARK);
    CMissionShip const* ship = FindMissionShip(npc->Nickname);
    if (ship != nullptr && ship->Jumper)
    {
        MissionJumper jumper;
        jumper.Npc = nullptr;
        jumper.State = JUMPER_IN_SYSTEM;
        Jumpers.push_back(jumper);
        Jumpers.back().Npc = npc;
    }
    AttachRandEncNpc(npcParms);
    for (unsigned int labelID : npc->GetLabelIDs())
        LabelObjects.insert(std::make_pair(labelID, npc->SpaceObjID));
}

// The group shares the reward, and the mission ends for all of its members.
// Retail: 0x06f0fda0
void CMissionObject::OnMissionSucceed()
{
    CContentPlayerState* state = GetPlayerState();
    if (state == nullptr)
    {
        EndMission();
        return;
    }
    unsigned int const groupSize = state->GetGroupSize();
    state->RewardGroup((int)(Reward / groupSize));
    ClearObjectives();
    EndMission();
    state->EndLiveMission(VNPC_MISSION_SUCCEEDED, true);
}

// Always end the mission. Notify the group only if this is still the player's live mission.
// Retail: 0x06f0fea0
void CMissionObject::OnMissionFail()
{
    ClearObjectives();
    CContentPlayerState* state = GetPlayerState();
    if (state != nullptr && state->GetLiveMission() == ControllerID)
    {
        EndMission();
        state->EndLiveMission(VNPC_MISSION_FAILED, true);
        return;
    }
    EndMission();
}

// Retail: 0x06eef520
MissionState CMissionObject::MissionStateFromName(char const* name)
{
    (void)name;
    return MISSION_STATE_UNKNOWN;
}

// Retail: 0x06ea14a0
char const* CMissionObject::MissionStateToName(int state)
{
    (void)state;
    return "NOT_IMPLEMENTED";
}

// Retail: 0x06ebf6f0
void CMissionObject::OnNpcSystemEnter(void const* parms)
{
    (void)parms;
}

// Retail: 0x06f15940
WorldObjectID CMissionObject::GetLabelShipID(FixedString<0x30> const& label)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return NO_OBJECT_ID;
    if (player->GetShipObject() == nullptr)
        return NO_OBJECT_ID;
    if (_stricmp(label.Data, "Player") == 0)
        return player->GetShipObject()->SpaceObjID;
    CContentNpcShip const* npc = FindNpcByName(label);
    if (npc == nullptr)
        return NO_OBJECT_ID;
    return npc->SpaceObjID;
}

// Without a player ship, or without such an NPC, the name is looked up as a formation.
// Retail: 0x06f15710
CContentNpcShip* CMissionObject::FindNpcByName(FixedString<0x30> const& label)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player != nullptr && player->GetShipObject() != nullptr)
    {
        for (auto const& [npcID, npc] : NpcObjects)
        {
            if (npc == nullptr)
                continue;
            if (_stricmp(npc->Nickname.Data, label.Data) == 0)
                return npc;
        }
    }
    return FindFormationNpc(label);
}

// Only a formation leader or a ship without a formation counts.
// Retail: 0x06f15840
CContentNpcShip* CMissionObject::FindFormationNpc(FixedString<0x30> const& label)
{
    for (MissionShipGroup const& group : MissionShips)
    {
        if (_stricmp(group.Nickname.Data, label.Data) != 0)
            continue;
        for (CMissionShip const& ship : group.Ships)
        {
            std::map<WorldObjectID, CContentNpcShip*>::iterator it = NpcObjects.begin();
            for (; it != NpcObjects.end(); ++it)
            {
                if (it->second == nullptr)
                    continue;
                if (_stricmp(it->second->Nickname.Data, ship.Nickname.Data) == 0)
                    break;
            }
            if (it == NpcObjects.end())
                continue;
            CContentNpcShip* npc = it->second;
            if (!npc->IsFormationWingman())
                return npc;
        }
    }
    return FindRandEncFormationNpc(label);
}

// Only a formation leader or a ship without a formation counts.
// Retail: 0x06f15490
CContentNpcShip* CMissionObject::FindRandEncFormationNpc(FixedString<0x30> const& label)
{
    for (MissionRandEnc const& encounter : RandEncs)
    {
        for (MissionRandEncArm const& arm : encounter.Arms)
        {
            if (_stricmp(arm.Name.GetString(), label.Data) != 0)
                continue;
            for (WorldObjectID memberID : arm.MemberIDs)
            {
                std::map<WorldObjectID, CContentNpcShip*>::iterator it = NpcObjects.begin();
                for (; it != NpcObjects.end(); ++it)
                {
                    if (it->second->SpaceObjID == memberID)
                        break;
                }
                if (it == NpcObjects.end())
                    continue;
                CContentNpcShip* npc = it->second;
                if (!npc->IsFormationWingman())
                    return npc;
            }
        }
    }
    return nullptr;
}

// Finds nothing while the player has no ship.
// Retail: 0x06f15b90
WorldObjectID CMissionObject::GetLabelObjectID(FixedString<0x30> const& label)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return NO_OBJECT_ID;
    if (player->GetShipObject() == nullptr)
        return NO_OBJECT_ID;
    WorldObjectID shipID = GetLabelShipID(label);
    if (IsSetID(shipID))
        return shipID;
    WorldObjectID lootID = GetLootID(label);
    if (IsSetID(lootID))
        return lootID;
    return GetSolarID(label);
}

// Retail: 0x06f15b10
WorldObjectID CMissionObject::GetLootID(FixedString<0x30> const& label) const
{
    for (MissionLoot const& loot : MissionLoots)
    {
        if (std::strcmp(loot.Nickname.Data, label.Data) == 0)
            return loot.SpaceObjID;
    }
    return NO_OBJECT_ID;
}

// Case-sensitive for a mission solar. Any other name is looked up in the universe.
// Retail: 0x06f159f0
WorldObjectID CMissionObject::GetSolarID(FixedString<0x30> const& label) const
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return NO_OBJECT_ID;
    if (player->GetShipObject() == nullptr)
        return NO_OBJECT_ID;
    WorldObjectID solarID = NO_OBJECT_ID;
    for (MissionSolar const& solar : MissionSolars)
    {
        if (std::strcmp(solar.Nickname.Data, label.Data) == 0)
        {
            solarID = solar.SpaceObjID;
            break;
        }
    }
    if (IsSetID(solarID))
        return solarID;
    WorldObjectID const nicknameID = (WorldObjectID)pub::GetNicknameID(label.Data);
    if (IsSpaceObjTypeSet(nicknameID))
        return nicknameID;
    return NO_OBJECT_ID;
}

// Retail: 0x06f156b0
CContentNpcShip* CMissionObject::FindNpcByID(WorldObjectID id)
{
    std::map<WorldObjectID, CContentNpcShip*>::iterator it = NpcObjects.lower_bound(id);
    if (it == NpcObjects.end() || id < it->first)
        return nullptr;
    return it->second;
}

// Retail: 0x06f15ae0
MissionLoot* CMissionObject::FindLootByID(WorldObjectID spaceObjID)
{
    for (MissionLoot& loot : MissionLoots)
    {
        if (loot.SpaceObjID == spaceObjID)
            return &loot;
    }
    return nullptr;
}

// Retail: 0x06f15560
CMissionShip* CMissionObject::FindMissionShip(FixedString<0x30> const& nickname)
{
    for (MissionShipGroup& group : MissionShips)
    {
        for (CMissionShip& ship : group.Ships)
        {
            if (_stricmp(ship.Nickname.Data, nickname.Data) == 0)
                return &ship;
        }
    }
    return nullptr;
}

// Retail: 0x06f155f0
Costume* CMissionObject::GetMissionCostume(FixedString<0x30> const& nickname)
{
    CMissionShip const* ship = FindMissionShip(nickname);
    if (ship != nullptr)
    {
        std::map<unsigned int, MsnNpc>::iterator npcIt = MissionNpcs.lower_bound(ship->NpcID.ID);
        if (npcIt == MissionNpcs.end() || ship->NpcID.ID < npcIt->first)
            return nullptr;
        return &npcIt->second.Appearance;
    }
    for (MissionSolar& solar : MissionSolars)
    {
        if (_stricmp(solar.Nickname.Data, nickname.Data) == 0)
            return &solar.SpaceCostume;
    }
    return nullptr;
}

// Retail: 0x06f159c0
MissionSolar* CMissionObject::FindSolarByID(WorldObjectID objID)
{
    for (MissionSolar& solar : MissionSolars)
    {
        if (solar.SpaceObjID == objID)
            return &solar;
    }
    return nullptr;
}

// Retail: 0x06f15c70
FixedString<0x30> CMissionObject::GetMissionObjectName(WorldObjectID objID)
{
    FixedString<0x30> name;
    name.Clear();
    std::map<WorldObjectID, CContentNpcShip*>::iterator npcIt = NpcObjects.find(objID);
    if (npcIt != NpcObjects.end() && npcIt->second != nullptr)
    {
        name = npcIt->second->Nickname.Data;
        return name;
    }
    for (MissionSolar const& solar : MissionSolars)
    {
        if (solar.SpaceObjID == objID)
        {
            name = solar.Nickname.Data;
            return name;
        }
    }
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return name;
    if (player->GetShipObject() != nullptr && objID == player->GetShipObject()->SpaceObjID)
    {
        name = "Player";
        return name;
    }
    for (MissionLoot const& loot : MissionLoots)
    {
        if (loot.SpaceObjID == objID)
        {
            name = loot.Nickname.Data;
            return name;
        }
    }
    return name;
}

// The saved names change even when marking the live object fails.
// Retail: 0x06f199f0
bool CMissionObject::MarkMissionObject(WorldObjectID objID, MarkObjMode mode, FixedString<0x30> name)
{
    bool result = true;
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return result;
    if (pub::Player::MarkObj(player->GetPlayerID(), objID, mode) != 0)
        result = false;
    std::list<FixedString<0x30>>::iterator const it =
        std::find(MarkObjNames.begin(), MarkObjNames.end(), name.Data);
    if (mode == MARK_OBJ_UNMARK)
    {
        if (it != MarkObjNames.end())
            MarkObjNames.erase(it);
        return result;
    }
    if (mode != MARK_OBJ_MARK)
        return false;
    if (it == MarkObjNames.end())
        MarkObjNames.push_back(name);
    return result;
}

// Retail: 0x06f14980
MissionJumper* CMissionObject::FindJumperNpc(FixedString<0x30> const& nickname)
{
    for (MissionJumper& jumper : Jumpers)
    {
        if (std::strcmp(nickname.Data, jumper.Npc->Nickname.Data) == 0)
            return &jumper;
    }
    return nullptr;
}

// Retail: 0x06f14e30
void CMissionObject::RemoveJumperNpc(WorldObjectID objID)
{
    std::list<MissionJumper>::iterator it = Jumpers.begin();
    for (; it != Jumpers.end(); ++it)
    {
        if (it->Npc->SpaceObjID == objID)
        {
            Jumpers.erase(it);
            return;
        }
    }
}

// The jumpers leave the system until the player's jump timer has passed. A ship that jumped
// alone waits for the player's arrival.
// Retail: 0x06f149f0
void CMissionObject::OnShipJump(WorldObjectID shipID)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    CContentPlayerShip const* playerShip = player->GetShipObject();
    if (playerShip == nullptr)
        return;
    if (shipID == playerShip->SpaceObjID)
    {
        if (pub::SpaceObj::GetJumpTarget(playerShip->GetTargetID(), JumpSystemID, JumpGateID) != 0)
            return;
        std::list<MissionJumper>::iterator it = Jumpers.begin();
        for (; it != Jumpers.end(); ++it)
        {
            if (it->State != JUMPER_IN_SYSTEM)
                continue;
            it->State = JUMPER_WAITING_FOR_TIMER;
            it->Npc->Relocate(nullptr, nullptr, nullptr);
        }
        return;
    }
    std::map<WorldObjectID, CContentNpcShip*>::iterator found = NpcObjects.find(shipID);
    if (found == NpcObjects.end() || found->second == nullptr)
        return;
    std::list<MissionJumper>::iterator it = Jumpers.begin();
    for (; it != Jumpers.end(); ++it)
    {
        if (std::strcmp(found->second->Nickname.Data, it->Npc->Nickname.Data) != 0)
            continue;
        it->State = JUMPER_JUMPED_ALONE;
        it->Npc->Relocate(nullptr, nullptr, nullptr);
        return;
    }
}

// Retail: 0x06f14b40
void CMissionObject::UpdateJumpers(float deltaTime)
{
    if (!JumpPending)
        return;
    if (JumpTimer == -1.0f)
        return;
    if ((float)JumpDelay > JumpTimer)
    {
        JumpTimer = JumpTimer + deltaTime;
        return;
    }
    std::list<MissionJumper>::iterator it = Jumpers.begin();
    for (; it != Jumpers.end(); ++it)
    {
        if (it->State != JUMPER_WAITING_FOR_TIMER)
            continue;
        CSystemInfo* jumpSystem = FindSystemInfo(JumpSystemID);
        jumpSystem->AddJumpingInSpaceObj(it->Npc, JumpGateID);
        it->Npc->CancelDirectives();
        it->Npc->SetGuide(nullptr, false, false);
        // No condition reads the arrival object of a jumper.
        pub::Controller::NpcSystemEnterMessage arrival;
        arrival.ShipID = it->Npc->SpaceObjID;
        arrival.SystemID = jumpSystem->GetSystemID();
        arrival.ArrivalObjID = NO_OBJECT_ID;
        OnNpcSystemEnter(&arrival);
        it->State = JUMPER_IN_SYSTEM;
    }
    JumpPending = false;
    JumpTimer = -1.0f;
}

// Retail: 0x06f14c10
void CMissionObject::PlaceJumpersAtLaunch(pub::Controller::SystemEnterMessage const& systemEnter)
{
    std::list<MissionJumper>::iterator it = Jumpers.begin();
    for (; it != Jumpers.end(); ++it)
    {
        if (it->State != JUMPER_JUMPED_ALONE)
        {
            if (it->State == JUMPER_WAITING_FOR_TIMER)
                JumpPending = true;
            continue;
        }
        // Above a jump gate, at a jump hole, else near the player's ship.
        unsigned int type = 0;
        pub::SpaceObj::GetType(systemEnter.ArrivalObjID, type);
        Transform placement;
        TransformSetIdentity(placement);
        Vector position = {0.0f, 0.0f, 0.0f};
        Matrix orientation;
        MatrixSetIdentity(orientation);
        int kind = pub::SpaceObj::POS_SEL_XY_PLANE;
        bool anchor = true;
        if ((type & OBJ_JUMP_GATE) != 0)
        {
            pub::SpaceObj::GetLocation(systemEnter.ArrivalObjID, position, orientation);
            position.z = position.z + JUMP_GATE_ARRIVAL_OFFSET;
        }
        else if ((type & OBJ_JUMP_HOLE) != 0)
        {
            pub::SpaceObj::GetLocation(systemEnter.ArrivalObjID, position, orientation);
        }
        else if (GetPlayerState() != nullptr)
        {
            pub::SpaceObj::GetLocation(PlayerState->GetShipID(), position, orientation);
            kind = pub::SpaceObj::POS_SEL_3D_VOLUME;
        }
        else
        {
            anchor = false;
        }
        if (anchor)
        {
            placement.translation = position;
            placement.rotation = orientation;
        }
        // Without an empty position the jumper stays JUMPER_JUMPED_ALONE.
        float launchRadius = 0.0f;
        pub::SpaceObj::GetRadius(systemEnter.ArrivalObjID, launchRadius, position);
        float npcRadius = 0.0f;
        WorldObjectID npcID = it->Npc->SpaceObjID;
        Vector npcCentre;
        pub::SpaceObj::GetRadius(npcID, npcRadius, npcCentre);
        float const startRadius = launchRadius * 1.25f;
        pub::SpaceObj::PosSelectionType const selection =
            (pub::SpaceObj::PosSelectionType)kind;
        if (pub::SpaceObj::GetEmptyPos(systemEnter.SystemID, placement, startRadius, npcRadius, selection,
                                       position) != 0)
            continue;
        it->Npc->Relocate(FindSystemInfo(systemEnter.SystemID), &position, &orientation);
        it->Npc->CancelDirectives();
        pub::Controller::NpcSystemEnterMessage arrival;
        arrival.ShipID = it->Npc->SpaceObjID;
        arrival.SystemID = systemEnter.SystemID;
        arrival.ArrivalObjID = systemEnter.ArrivalObjID;
        OnNpcSystemEnter(&arrival);
        it->State = JUMPER_IN_SYSTEM;
    }
}

// Both lists are spawned before the first ship of each group gets its guide or directives.
// Retail: 0x06f145d0
void CMissionObject::RespawnMissionObjects(bool keepHitPoints)
{
    for (MissionShipGroup& group : RespawnShips)
    {
        if (!keepHitPoints)
        {
            for (CMissionShip& ship : group.Ships)
                ship.HitPoints = -1;
        }
        SpawnMissionShipGroup(&group);
    }
    for (MissionRandEncRespawn& respawn : RandEncRespawns)
    {
        for (MissionRandEnc const& encounter : RandEncs)
        {
            if (respawn.EncounterID.ID != encounter.NicknameID.ID)
                continue;
            encounter.Params->SpawnFormation(respawn.Placement, respawn.Count,
                                             respawn.Directives, &respawn.Choices,
                                             &respawn.Names, respawn.Priority, NO_OBJECT_ID);
            break;
        }
    }
    for (MissionShipGroup& group : RespawnShips)
    {
        if (group.Ships.empty())
            continue;
        CMissionShip const& first = group.Ships.front();
        CContentNpcShip* npc = FindNpcByName(first.Nickname);
        if (npc == nullptr)
            continue;
        if (first.Guide != nullptr)
            npc->SetGuide(first.Guide, true, true);
        else
            npc->SetDirectives(&first.Directives, npc->GetPriority());
    }
    RespawnShips.clear();
    RandEncRespawns.clear();
}

// An encounter is disabled after the first message its populator accepts.
// Retail: 0x06f148f0
void CMissionObject::NotifyRandEncs(pub::Controller::Message messageID, void const* messageParms)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    if (player->GetShipObject() == nullptr)
        return;
    for (MissionRandEnc& encounter : RandEncs)
    {
        if (!encounter.Enabled)
            continue;
        if (!encounter.Populator->Accept(encounter.Params, messageID, messageParms))
            continue;
        encounter.NpcCount = 0;
        encounter.Params->Spawn(true);
        encounter.Enabled = false;
    }
}

// Retail: 0x06f153a0
void CMissionObject::RemoveRandEncMember(WorldObjectID objID)
{
    for (MissionRandEnc& encounter : RandEncs)
    {
        std::list<MissionRandEncArm>::iterator armIt = encounter.Arms.begin();
        for (; armIt != encounter.Arms.end(); ++armIt)
        {
            std::list<WorldObjectID>::iterator memberIt =
                std::find(armIt->MemberIDs.begin(), armIt->MemberIDs.end(), objID);
            if (memberIt == armIt->MemberIDs.end())
                continue;
            armIt->MemberIDs.erase(memberIt);
            if (armIt->MemberIDs.empty())
                encounter.Arms.erase(armIt);
            break;
        }
        if (encounter.Arms.empty())
            encounter.FormationIndex = 0;
    }
}

MissionRandEnc::MissionRandEnc()
    : Enabled(false)
    , FormationIndex(0)
    , NpcCount(0)
{
    Nickname.Clear();
    NicknameID.Clear();
}

// When all ships of the encounter exist and it has an arrival object, the ships form one new
// formation, picked by weight. ENCOUNTER_LAUNCHED is then sent.
// Retail: 0x06f14e80
void CMissionObject::AttachRandEncNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    std::list<MissionRandEnc>::iterator encIt = RandEncs.begin();
    for (; encIt != RandEncs.end(); ++encIt)
    {
        if (npc->HasLabel(encIt->NicknameID.ID))
            break;
    }
    if (encIt == RandEncs.end())
        return;

    npc->Longevity = RAND_ENC_NPC_LONGEVITY;
    std::list<MissionRandEncArm>::iterator armIt = encIt->Arms.begin();
    for (; armIt != encIt->Arms.end(); ++armIt)
    {
        if (armIt->FormationRef == npc->GetFormationID())
            break;
    }
    if (armIt != encIt->Arms.end())
    {
        npc->AddLabelID(armIt->ID);
        armIt->MemberIDs.push_back(npc->SpaceObjID);
    }
    else
    {
        char formationName[0x40];
        sprintf(formationName, "%s_frm%d", encIt->Nickname.Data, encIt->FormationIndex);
        IDString armName;
        IDString armLabel;
        MissionRandEncArm arm;
        armName.ID = CreateID(formationName);
        armLabel.ID = CreateID(formationName);
        arm.Name = armName;
        arm.FormationRef = npc->GetFormationID();
        arm.ID = armLabel.ID;
        arm.MemberIDs.push_back(npc->SpaceObjID);
        npc->AddLabelID(armLabel.ID);
        encIt->Arms.push_back(arm);
        ++encIt->FormationIndex;
    }
    ++encIt->NpcCount;
    if ((unsigned int)encIt->Params->ShipsSpawned != encIt->NpcCount)
        return;

    if (IsSetID(encIt->Params->DockTarget))
    {
        std::list<CContentShipBase*> members;
        for (MissionRandEncArm const& arm : encIt->Arms)
        {
            for (WorldObjectID objectID : GetLabelledObjects(arm.ID))
            {
                std::map<WorldObjectID, CContentNpcShip*>::iterator object =
                    NpcObjects.find(objectID);
                CContentNpcShip* ship = object == NpcObjects.end() ? nullptr : object->second;
                members.push_back(ship);
            }
        }

        if (members.empty())
        {
            RemoveFromFormation(npc);
        }
        else
        {
            std::list<RandEncFormation> const& formations = encIt->Params->Formations;
            float total = 0.0f;
            for (RandEncFormation const& pack : formations)
                total = (float)((double)total + pack.Weight);
            // Without any weight no formation is picked.
            RandEncFormation const* picked = nullptr;
            if (total != 0.0f)
            {
                float const roll = (float)((double)rand() *
                                                      (1.0f / 32768.0f) * total);
                float sum = 0.0f;
                for (RandEncFormation const& pack : formations)
                {
                    sum = (float)((double)sum + pack.Weight);
                    if (roll <= sum)
                    {
                        picked = &pack;
                        break;
                    }
                }
            }
            FormFormation(&members, picked != nullptr ? picked->FormationArch : nullptr, false);
        }
    }

    std::list<unsigned int> launched;
    launched.push_back(encIt->NicknameID.ID);
    pub::Controller::_SendMessage(ControllerID, pub::Controller::Message::ENCOUNTER_LAUNCHED, &launched);
    encIt->NpcCount = 0;
}

// Retail: 0x06f19c70
bool MissionSolar::HasLabel(unsigned int labelID) const
{
    for (unsigned int ownLabelID : LabelIDs)
    {
        if (ownLabelID == labelID)
            return true;
    }
    return false;
}

// Retail: 0x06f19ca0
bool MissionLoot::HasLabel(unsigned int labelID) const
{
    for (unsigned int ownLabelID : LabelIDs)
    {
        if (ownLabelID == labelID)
            return true;
    }
    return false;
}

std::vector<WorldObjectID> CMissionObject::GetLabelledObjects(unsigned int labelID) const
{
    std::vector<WorldObjectID> objectIDs;
    auto const [first, last] = LabelObjects.equal_range(labelID);
    for (auto member = first; member != last; ++member)
        objectIDs.push_back(member->second);
    return objectIDs;
}

// Retail: 0x06f19b80
bool CMissionObject::HasObjectLabel(WorldObjectID objID, unsigned int labelID)
{
    std::map<WorldObjectID, CContentNpcShip*>::iterator npcIt = NpcObjects.find(objID);
    CContentNpcShip const* npc = npcIt == NpcObjects.end() ? nullptr : npcIt->second;

    MissionSolar const* solar = nullptr;
    for (MissionSolar const& missionSolar : MissionSolars)
    {
        if (missionSolar.SpaceObjID == objID)
        {
            solar = &missionSolar;
            break;
        }
    }

    MissionLoot const* loot = nullptr;
    for (MissionLoot const& missionLoot : MissionLoots)
    {
        if (missionLoot.SpaceObjID == objID)
        {
            loot = &missionLoot;
            break;
        }
    }

    if (npc != nullptr && npc->HasLabel(labelID))
        return true;
    if (solar != nullptr && solar->HasLabel(labelID))
        return true;
    if (loot != nullptr && loot->HasLabel(labelID))
        return true;
    return false;
}

// Retail: 0x06f15df0
bool CMissionObject::IsPlayerDocked(GameClientID playerID) const
{
    return std::find(DockedPlayerIDs.begin(), DockedPlayerIDs.end(), playerID) != DockedPlayerIDs.end();
}
