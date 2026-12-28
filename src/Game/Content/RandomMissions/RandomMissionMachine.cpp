// The random mission runtime machine: objectives of the players, spawns and radio messages. The
// objective classes are in RandomMissionObjectives.cpp, the sub-machines with their records in
// RandomMissionSpawnMachines.cpp, the states of the vignette machine in RandomMissionVignette.cpp.
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"

#include "RandomMissionMachine.h"

#include "RandomMissionEvents.h"
#include "Core/ContentInternal.h"
#include "SpaceSupport/SpacePop.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "Missions/MissionObject.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentSpaceObj.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionObject.h"
#include "SpaceSupport/SpacePaths.h"
#include "SpaceSupport/ShipFormations.h"
#include "Universe/SystemInfo.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Common/PubAI.h"
#include "Common/DecompExtended.h"
#include "Decomp/TextBuffer.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"
#include "Resources/StringIDs.h"

#include <cstdlib>
#include <cstring>

using pub::Controller::Message;
using pub::Controller::ReadMessage;

// Constants local to this file.
namespace
{
    // The squared range of the PLAYERS_IN_RANGE and PLAYERS_OUT_OF_RANGE listeners: 10 km.
    constexpr double PLAYER_RANGE_SQ = 100000000.0;
} // namespace

// Retail: 0x06f8a570
std::vector<CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayers() const
{
    return m_Mission->GetPlayerStates();
}

// Retail: 0x06f8a580
std::map<GameClientID, CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayerMap() const
{
    return m_Mission->GetPlayerStateMap();
}

// Each message owns a copy of the conversation.
// Retail: 0x06f84f10
void CRmOfferComponent::SendConversations(RmCommTrigger trigger, CRmRuntimeMachine* machine,
                                          CContentPlayerState const* player)
{
    for (CRmConversation& conversation : Conversations)
    {
        if (conversation.GetTrigger() != trigger)
            continue;
        PrepareConversation(&conversation, machine, player);
        CRmConversationMessage message(&conversation);
        unsigned int const target = static_cast<CMessageHandler*>(machine)->GetID();
        SendDelayedMessage(&message, conversation.GetDelay(), target);
    }
}

// Retail: 0x06f85020
void CRmOfferComponent::PrepareConversation(CRmConversation* conversation,
                                            CRmRuntimeMachine* machine,
                                            CContentPlayerState const* player)
{
    conversation->MarkReady();
    for (std::unique_ptr<CGcsLine> const& spokenLine : conversation->GetLines())
    {
        CRmLine* line = static_cast<CRmLine*>(spokenLine.get());
        line->TextIDs.clear();
        line->ClearPlayerIDs();
        ResolveLine(true, line, machine, player);
        ResolveLine(false, line, machine, player);
        if (line->VoiceID == NO_VOICE_ID)
            line->FetchSpeakerVoiceID();
        FixedString<0x40> const name = MakeVoiceLineName(line->Text.Data, "-", line->VoiceID);
        VoiceLineID const textID = (VoiceLineID)pub::GetNicknameID(name.Data);
        line->TextIDs.push_back(textID);
        line->PermutationIDs = IDS_COMM_ORDER_1;
        line->Prepared = true;
    }
}

// Retail: 0x06f852b0
bool CRmOfferComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState const* player)
{
    return machine->ResolveLine(speaker, line, player);
}

// Helpers local to this file.
namespace
{
    // The solar component has PLAYERS_IN_RANGE including the limit, and without a player asks
    // the machine for the listeners.
    bool RmResolveRangeLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                            CContentPlayerState const* player, bool solar)
    {
        if (speaker)
            return machine->ResolveLine(true, line, player);
        RmCommTarget const kind = line->TargetKind;
        if (kind != RM_TARGET_PLAYERS_IN_RANGE && kind != RM_TARGET_PLAYERS_OUT_OF_RANGE)
            return machine->ResolveLine(false, line, player);
        if (player == nullptr)
            return machine->ResolveLine(!solar, line, nullptr);

        std::vector<CContentPlayerState*> const* players = machine->GetMissionPlayers();
        line->ReservePlayerIDs(players->size());
        Vector center;
        player->GetShipObject()->GetPosition(&center);
        for (CContentPlayerState const* other : *players)
        {
            if (other->GetShipObject() == nullptr)
                continue;
            Vector position;
            other->GetShipObject()->GetPosition(&position);
            if (kind == RM_TARGET_PLAYERS_OUT_OF_RANGE)
            {
                float const dx = position.x - center.x;
                float const dy = position.y - center.y;
                float const dz = position.z - center.z;
                double const distanceSq = (double)dz * dz +
                                          (double)dy * dy +
                                          (double)dx * dx;
                if (distanceSq > PLAYER_RANGE_SQ)
                    line->AddPlayerID(other->GetPlayerID());
            }
            else
            {
                Vector const delta = position - center;
                double const distanceSq = (double)delta.z * delta.z +
                                          (double)delta.y * delta.y +
                                          (double)delta.x * delta.x;
                bool const inRange = solar ? distanceSq <= PLAYER_RANGE_SQ
                                             : distanceSq < PLAYER_RANGE_SQ;
                if (inRange)
                    line->AddPlayerID(other->GetPlayerID());
            }
        }
        return true;
    }
} // namespace

// Retail: 0x06f88df0
bool CRmShipComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                   CContentPlayerState const* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, false);
}

// Retail: 0x06f88af0
bool CRmSolarComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState const* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, true);
}

// Variables and helpers local to this file.
namespace
{
    float s_RmReturnToBattleTimeSp = 30.0f;
    float s_RmReturnToBattleTimeMp = 45.0f;
    // The NPCs stay within this distance of their group or of the main battle, and attack within
    // twice this distance.
    float s_RmNpcLeashRange = 2000.0f;
    // The search for a free position of every group after the first starts at this radius.
    float s_RmWaveSpawnDistance = 2625.0f;
    // The weapons random mission NPCs use against fighters, as JobStruct::ATTACK_WEAPON_*
    // flags.
    unsigned int s_RmNpcWeaponsVsFighters = pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS;

    const DecompExtended::EnumName RM_NPC_WEAPON_NAMES[] = {
        {"GUNS", pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS},
        {"GUIDED", pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUIDED},
        {"UNGUIDED", pub::AI::Personality::JobStruct::ATTACK_WEAPON_UNGUIDED},
        {"TORPEDO", pub::AI::Personality::JobStruct::ATTACK_WEAPON_TORPEDO},
    };

    // The mission fails when one second is left, so the time must be longer than one second.
    const DecompExtended::Key RANDOM_MISSION_KEYS[] = {
        DecompExtended::Float("RandomMission", "return_to_battle_time_sp", &s_RmReturnToBattleTimeSp,
                            30.0f, DecompExtended::SIDE_SERVER, "s",
                            "Time the player has in single player to return to the combat area "
                            "of a random mission before it fails.")
            .AtLeast(2.0),
        DecompExtended::Float("RandomMission", "return_to_battle_time_mp", &s_RmReturnToBattleTimeMp,
                            45.0f, DecompExtended::SIDE_SERVER, "s",
                            "Time the players have in multiplayer to return to the combat area of "
                            "a random mission before it fails.")
            .AtLeast(2.0),
        DecompExtended::Float("RandomMission", "wave_spawn_distance", &s_RmWaveSpawnDistance,
                            2625.0f, DecompExtended::SIDE_SERVER, "m",
                            "Initial search radius for a clear spawn "
                            "location for each wave after the first.")
            .AtLeast(0.0),
        DecompExtended::Float("RandomMission", "npc_leash_range", &s_RmNpcLeashRange, 2000.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance random mission NPCs stay within around their group's spawn "
                            "point or the main battle; they attack ships within twice this.")
            .AtLeast(0.0),
        DecompExtended::Flags("RandomMission", "npc_weapons_vs_fighters", &s_RmNpcWeaponsVsFighters,
                            pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS,
                            RM_NPC_WEAPON_NAMES, DecompExtended::SIDE_SERVER,
                            "Weapons random mission NPCs use against fighters; against weapons "
                            "platforms, solars and anything else they use all four."),
    };

    DecompExtended::Registration s_RandomMissionKeysRegistration(RANDOM_MISSION_KEYS);

    double RmDistanceSq(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return (dx * dx + dz * dz) + dy * dy;
    }
} // namespace

float GetRmReturnToBattleTime()
{
    return pub::SinglePlayer() ? s_RmReturnToBattleTimeSp : s_RmReturnToBattleTimeMp;
}

RefHandle<CObjListStayInRange> MakeRmStayInRange(Vector const& center)
{
    RefHandle<CObjListStayInRange> const stayInRange = MakeRef<CObjListStayInRange>();
    stayInRange->SetSphere(center, s_RmNpcLeashRange);
    return stayInRange;
}

// The group owns the three sub-machines.
// Retail: 0x06f89a00
CRmRuntimeMachine::CRmRuntimeMachine(CRmOffer* offer)
    : CRmMachineGroup(g_MessageRouter)
    , m_Mission(offer->Mission)
    , m_Offer(offer)
{
    m_Solars = new CRmSolarMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Solars);
    m_Ships = new CRmShipMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Ships);
    m_Loot = new CRmLootMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Loot);
}

// Retail: 0x06f89cc0
CRmRuntimeMachine::~CRmRuntimeMachine()
{
}

// Retail: 0x06f8a5c0
bool CRmRuntimeMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
        return false;
    if (state == RM_STATE_IDLE)
        OnIdle(event, state);
    else if (state == RM_STATE_WAIT_START)
        OnWaitStart(event, state);
    else if (state == RM_STATE_STARTED)
        OnStarted(event, state);
    return false;
}

// Retail: 0x06ebf720
void CRmRuntimeMachine::Shutdown()
{
}

// The system of the first active objective that has one, else the system of the offer.
// Retail: 0x06f89dc0
StarSystemID CRmRuntimeMachine::GetSystemID()
{
    if (m_Objectives.IsEmpty())
        return m_Offer->MissionSystem->GetSystemID();
    StarSystemID systemID = NO_SYSTEM_ID;
    std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
    for (; it != m_ActiveObjectives.end(); ++it)
    {
        if ((*it)->GetSystemID(&systemID))
            break;
    }
    if (it != m_ActiveObjectives.end())
        return systemID;
    return m_Offer->MissionSystem->GetSystemID();
}

CRmSpawnRecord* CRmRuntimeMachine::FindSolarByName(FixedString<0x30> name) const
{
    return m_Solars->Records.FindByName(name);
}

CRmSpawnRecord* CRmRuntimeMachine::FindShipByName(FixedString<0x30> name) const
{
    return m_Ships->Records.FindByName(name);
}

// Retail: 0x06f89e90
bool CRmRuntimeMachine::ResolveLine(bool speaker, CRmLine* line, CContentPlayerState const* player)
{
    return speaker ? ResolveSpeaker(line) : ResolveListeners(line, player);
}

bool CRmRuntimeMachine::ResolveSpeaker(CRmLine* line) const
{
    switch (line->SpeakerKind)
    {
    case RM_TARGET_BASE:
        line->Speaker = NO_OBJECT_ID;
        line->CostumeID = m_Offer->McCostume;
        line->VoiceID = m_Offer->VoiceID;
        line->CaptionIDs = IDS_MISSION_COMMISSION;
        return true;
    case RM_TARGET_BIG_SOLAR:
    {
        CRmRecordList const found = m_Solars->Query(RM_SOLAR_BIG, RM_RECORD_ALIVE, 0);
        if (found.Records.empty())
            return false;
        line->Speaker = found.Records.front()->ObjectID;
        return true;
    }
    case RM_TARGET_BIG_SHIP:
        for (CRmSpawnRecord const* record : m_Ships->Records.Records)
        {
            if (static_cast<CRmShipRecord const*>(record)->Kind == RM_SHIP_KIND_BIG)
            {
                line->Speaker = record->ObjectID;
                return true;
            }
        }
        return false;
    case RM_TARGET_DEFENSIVE_SHIP:
        for (CRmSpawnRecord const* record : m_Ships->Records.Records)
        {
            if (static_cast<CRmShipRecord const*>(record)->Kind == RM_SHIP_KIND_DEFENSIVE &&
                record->State == RM_RECORD_ALIVE)
            {
                line->Speaker = record->ObjectID;
                return true;
            }
        }
        return false;
    case RM_TARGET_FRIENDLY_SHIP:
        for (CRmSpawnRecord const* record : m_Ships->Records.Records)
        {
            if (record->Attitude > 0.0f && record->State == RM_RECORD_ALIVE)
            {
                line->Speaker = record->ObjectID;
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

bool CRmRuntimeMachine::ResolveListeners(CRmLine* line, CContentPlayerState const* player)
{
    switch (line->TargetKind)
    {
    case RM_TARGET_PLAYER:
        line->AddPlayerID(player->GetPlayerID());
        return true;
    case RM_TARGET_ALL_PLAYERS:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (CContentPlayerState const* listener : *players)
            line->AddPlayerID(listener->GetPlayerID());
        return true;
    }
    case RM_TARGET_PLAYERS_IN_RANGE:
    case RM_TARGET_PLAYERS_OUT_OF_RANGE:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        Vector center;
        if (player != nullptr)
            player->GetShipObject()->GetPosition(&center);
        else
            center = m_Position;
        for (CContentPlayerState const* listener : *players)
        {
            if (listener->GetShipObject() == nullptr)
                continue;
            Vector other;
            listener->GetShipObject()->GetPosition(&other);
            double const distanceSq = RmDistanceSq(other, center);
            bool const keep = line->TargetKind == RM_TARGET_PLAYERS_IN_RANGE
                                  ? distanceSq <= PLAYER_RANGE_SQ
                                  : distanceSq > PLAYER_RANGE_SQ;
            if (keep)
                line->AddPlayerID(listener->GetPlayerID());
        }
        return true;
    }
    case RM_TARGET_PLAYERS_IN_SYSTEM:
    case RM_TARGET_PLAYERS_OUT_OF_SYSTEM:
    {
        // Freelancer 1.1 never leaves this loop when a mission player has a ship.
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        std::vector<CContentPlayerState*>::iterator it = players->begin();
        while (it != players->end())
        {
            if ((*it)->GetShipObject() == nullptr)
            {
                ++it;
                continue;
            }
            StarSystemID const playerSystem = (*it)->GetSystemRecord()->GetSystemID();
            bool const same = playerSystem == GetSystemID();
            if (same == (line->TargetKind == RM_TARGET_PLAYERS_IN_SYSTEM))
                line->AddPlayerID((*it)->GetPlayerID());
            ++it;
        }
        return true;
    }
    default:
        return false;
    }
}

// Retail: 0x06f8a590
bool CRmRuntimeMachine::CanSave() const
{
    if (GetState() == RM_STATE_SUCCEEDED || GetState() == RM_STATE_FAILED ||
        GetState() == RM_STATE_DONE)
        return false;
    return true;
}

// Retail: 0x06f71100
bool CRmRuntimeMachine::OnIdle(CSMEventData const* event, int const& state)
{
    if (state == RM_STATE_IDLE && RmIsEnterEvent(event))
    {
        SetState(RM_STATE_WAIT_START);
        return true;
    }
    return false;
}

// Retail: 0x06f8a610
bool CRmRuntimeMachine::OnWaitStart(CSMEventData const* event, int const& state)
{
    if (state != RM_STATE_WAIT_START || !IsRmMessage(this, event, RM_MSG_START_MACHINE))
        return false;
    SetState(RM_STATE_STARTED);
    return true;
}

// Retail: 0x06f8a670
bool CRmRuntimeMachine::OnStarted(CSMEventData const* event, int const& state)
{
    if (state == RM_STATE_STARTED && RmIsEnterEvent(event))
    {
        SetState(RM_STATE_START);
        return true;
    }
    return false;
}

// Retail: 0x06f8b160
void CRmRuntimeMachine::RefreshObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (CContentPlayerState const* player : players)
    {
        StarSystemID const machineSystem = GetSystemID();
        if (player->GetSystemID() == machineSystem)
            UpdatePlayerObjectives(player->GetPlayerID());
    }
}

// Retail: 0x06f8b250
void CRmRuntimeMachine::SendPlaceholderObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (CContentPlayerState const* player : players)
    {
        CMissionPlayer* const record = m_Mission->GetOrCreatePlayer(player->GetPlayerID());
        if (record != nullptr)
            record->SendPlaceholderObjective();
    }
}

// Helpers local to this file.
namespace
{
    bool HasSameObjectives(std::list<CMissionObjective*>::const_iterator first,
                           std::list<CMissionObjective*>::const_iterator last,
                           std::list<CMissionObjective*> const& objectives)
    {
        std::list<CMissionObjective*>::const_iterator other = objectives.begin();
        for (; first != last; ++first, ++other)
        {
            if (other == objectives.end() || !(*first)->IsSame(*other))
                return false;
        }
        return other == objectives.end();
    }

    // Removes a leading path objective when the player is within 1000 units of its point.
    bool DropReachedPathObjective(CMissionPlayer* player)
    {
        MissionObjectiveList& objectives = player->GetObjectives();
        if (objectives.GetFrontType() != NNOBJ_PATH)
            return false;

        Vector now;
        player->PlayerState->GetPosition(&now);
        Vector const point =
            static_cast<CNNObjectivePath const*>(objectives.GetFront())->GetMarker().Position;
        Vector delta;
        Vec3Assign(&delta, now.x - point.x, now.y - point.y, now.z - point.z);
        double const distanceSq = (double)delta.z * delta.z +
                                  (double)delta.y * delta.y +
                                  (double)delta.x * delta.x;
        constexpr double PATH_REACH_SQ = 1000000.0;
        if (!(distanceSq < PATH_REACH_SQ))
            return false;
        objectives.PopFront();
        return true;
    }

    // Sends the objective after a path of one objective as pending.
    void RequestObjectiveAfterPath(std::list<CMissionObjective*>& objectives)
    {
        std::list<CMissionObjective*>::iterator it = objectives.begin();
        int pathCount = 0;
        while (it != objectives.end() && (*it)->GetType() == NNOBJ_PATH)
        {
            ++it;
            ++pathCount;
        }
        if (pathCount == 1 && it != objectives.end())
            (*it)->Objective.Type |= OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING;
    }
} // namespace

// Replaces only the mission's part of the list. Only players in this system get a change.
// Retail: 0x06f8b330
void CRmRuntimeMachine::UpdatePlayerObjectives(GameClientID playerID)
{
    CMissionPlayer* player = m_Mission->GetOrCreatePlayer(playerID);
    if (player == nullptr)
        return;
    std::list<CMissionObjective*>& list = player->GetObjectives().GetMutableObjectives();

    // The mission's part starts after the first objective of a player without a ship and after
    // the path. It ends at an NNOBJ_COUNT or NNOBJ_PATH objective.
    std::list<CMissionObjective*>::iterator first = list.begin();
    bool replaced = false;
    if (player->PlayerState->GetShipObject() == nullptr && first != list.end())
        ++first;
    while (first != list.end() && (*first)->GetType() == NNOBJ_PATH)
        ++first;
    std::list<CMissionObjective*>::iterator last = first;
    while (last != list.end() && (*last)->GetType() != NNOBJ_COUNT &&
           (*last)->GetType() != NNOBJ_PATH)
        ++last;

    // The machine's objectives are copied only when they differ.
    if (!HasSameObjectives(first, last, m_Objectives.GetObjectives()))
    {
        player->GetObjectives().EraseRange(first, last);
        player->GetObjectives().InsertClones(last, &m_Objectives, m_Mission);
        replaced = true;
    }

    // A player at the character selection is in no system.
    CContentPlayerState const* state = player->PlayerState;
    CSystemInfo const* const playerSystem = state->GetSystemRecord();
    if (playerSystem == nullptr || playerSystem->GetSystemID() != GetSystemID())
        return;

    bool pathChanged = false;
    if (state->GetShipObject() != nullptr && state->GetShipObject()->IsInTradeLane())
    {
        // Only once in each trade lane.
        if (!player->IsTradelanePathChecked())
        {
            player->MarkTradelanePathChecked();
            pathChanged = DropReachedPathObjective(player);
        }
    }
    else
    {
        player->ClearTradelanePathChecked();
        UpdatePathObjectives(player, &pathChanged);
        if (pathChanged)
            RequestObjectiveAfterPath(list);
    }

    bool countChanged = false;
    if (!pub::SinglePlayer())
        m_Mission->UpdatePlayerCountObjective(player, &countChanged);
    if (replaced || pathChanged || countChanged)
        player->SendObjectives();
}

int CRmRuntimeMachine::DrawPathTextID() const
{
    constexpr int PATH_TEXT_VARIANTS = 3;
    int firstTextID;
    switch (m_Offer->MachineType)
    {
    case RM_MACHINE_DESTROY_SOLARS:
        firstTextID = IDS_OBJECTIVE_LANE_TO_INSTALLATION;
        break;
    case RM_MACHINE_ASSASSINATE_SHIP:
        firstTextID = IDS_OBJECTIVE_LANE_TO_TARGET;
        break;
    case RM_MACHINE_ASSASSINATE_SOLAR:
        firstTextID = IDS_OBJECTIVE_LANE_TO_ENEMY_SHIPS;
        break;
    default:
        return 0;
    }
    return RandomIndex(PATH_TEXT_VARIANTS) + firstTextID;
}

// Helpers local to this file.
namespace
{
    // The first object that a player can dock with at the position, or NO_OBJECT_ID.
    WorldObjectID FindDockTargetAt(StarSystemID systemID, Vector const& position)
    {
        unsigned int const RM_SCAN_CAPACITY = 32;
        WorldObjectID buffer[RM_SCAN_CAPACITY] = {};
        unsigned int count = 0;
        pub::System::ScanObjects(systemID, buffer, RM_SCAN_CAPACITY, position, 0.0f,
                                 OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION |
                                 OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, count);
        return buffer[0];
    }
} // namespace

// Sets the path to the first objective. Without a position the leading path objectives are
// removed.
// Retail: 0x06f8b620
bool CRmRuntimeMachine::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    MissionObjectiveList* const list = &player->GetObjectives();
    Vector target;
    if (m_ActiveObjectives.empty() || !m_ActiveObjectives[0]->GetPosition(&target))
    {
        while (list->GetFrontType() == NNOBJ_PATH)
        {
            list->PopFront();
            *changed = true;
        }
        return *changed;
    }

    CSystemInfo* const system = FindSystemInfo(GetSystemID());
    CContentPlayerState const* const state = player->PlayerState;
    Vector from;
    state->GetPosition(&from);
    // A player at the origin gets no path.
    bool const placed = (double)from.x * from.x > 1.0 ||
                        (double)from.y * from.y > 1.0 ||
                        (double)from.z * from.z > 1.0;
    if (!placed)
        return *changed;

    std::list<NNPathLeg> legs;
    float const range = 0.1f;
    BuildNNPath(system, from, target, &legs, range);
    int const ids = DrawPathTextID();

    // The return objective names the first object at the target, or none.
    WorldObjectID targetObjectID = NO_OBJECT_ID;
    if (m_ActiveObjectives[0]->Key == RM_OBJ_RETURN_LOOT)
        targetObjectID = FindDockTargetAt(system->GetSystemID(), target);

    bool const hasShip = state->GetShipObject() != nullptr;
    std::list<CMissionObjective*>::iterator where = list->GetMutableObjectives().begin();
    bool const useDockedInsertPoint = !hasShip && !list->IsEmpty();
    int const firstType = hasShip ? OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING |
                                        OBJECTIVE_STATE_NUMBERED
                                  : OBJECTIVE_STATE_NUMBERED;
    *changed = m_Mission->BuildPathObjectives(system, &legs, list, ids, IDS_BLANK, IDS_BLANK,
                                             targetObjectID, firstType,
                                             OBJECTIVE_STATE_NO_NUMBER,
                                             OBJECTIVE_STATE_NUMBERED,
                                             useDockedInsertPoint ? &where : nullptr);
    return *changed;
}

// Rebuilding an objective puts it back at the same place.
// Retail: 0x06f8bac0
void CRmRuntimeMachine::OnPlayerJoined(GameClientID playerID)
{
    SetPlayerAttitudes(FindContentPlayerState(playerID));
    for (size_t index = 0; index < m_ActiveObjectives.size(); ++index)
    {
        CRmObjective* const objective = m_ActiveObjectives[index];
        if (objective->GetType() != RM_OBJECTIVE_KIND_TARGETS)
            continue;
        CRmObjectiveTargets* const targets = static_cast<CRmObjectiveTargets*>(objective);
        StarSystemID systemID = NO_SYSTEM_ID;
        targets->GetSystemID(&systemID);
        Vector where;
        targets->GetPosition(&where);
        targets->SetTargets(targets->GetIDs(), GetMissionPlayers(), systemID, where);
        RebuildObjective(targets->Key);
    }
    RefreshObjectives();
}

// Retail: 0x06f8b930
void CRmRuntimeMachine::SetPlayerAttitudes(CContentPlayerState const* player)
{
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (CRmSpawnRecord const* record : shipList.Records)
    {
        if (record->Attitude == NO_ATTITUDE)
            continue;
        int const playerRep = player->GetReputation();
        int const shipRep = record->NpcShip->GetReputation();
        pub::Reputation::SetAttitude(shipRep, playerRep, record->Attitude);
    }
    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (CRmSpawnRecord* spawnRecord : solarList.Records)
    {
        CRmSolarRecord const* const record = static_cast<CRmSolarRecord*>(spawnRecord);
        if (record->Attitude == NO_ATTITUDE)
            continue;
        int const playerRep = player->GetReputation();
        pub::Reputation::SetAttitude(record->Reputation, playerRep, record->Attitude);
    }
}

// Retail: 0x06f92680
void CRmRuntimeMachine::SpawnSolars(std::list<RmSolarSpawn> const* solars)
{
    for (RmSolarSpawn const& solar : *solars)
        SpawnSolar(&solar);
}

// Only a created solar gets a record.
// Retail: 0x06f926b0
bool CRmRuntimeMachine::SpawnSolar(RmSolarSpawn const* solar)
{
    if (m_Offer->MissionSystem == nullptr)
        return false;
    bool created = false;

    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    MatrixSetIdentity(info.Orientation);
    info.VibeHandle = -1;
    Costume solarCostume;
    CSystemInfo* system = FindSystemInfo(solar->DestSys);
    CopyToBuffer(info.Nickname, solar->Nickname.Data);
    info.ControllerID = m_Mission->ControllerID;
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = system != nullptr ? system->GetSystemID() : NO_SYSTEM_ID;
    info.Position = solar->Position;
    info.HitPts = solar->Hitpoints;
    info.Orientation = solar->Orientation;
    info.LoadoutID = solar->LoadoutID;
    info.VoiceID = solar->VoiceID;
    info.DockingBaseID = solar->BaseID;
    if (solar->CostumeID != 0)
    {
        pub::GF::GetCostumeByID((int)solar->CostumeID, solarCostume);
        info.CostumeHead = solarCostume.PartIDs[COSTUME_HEAD];
        info.CostumeBody = solarCostume.PartIDs[COSTUME_BODY];
        info.CostumeLeftHand = solarCostume.PartIDs[COSTUME_LEFT_HAND];
        info.CostumeRightHand = solarCostume.PartIDs[COSTUME_RIGHT_HAND];
        for (int index = 0; index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
            info.CostumeAccessory[index] = solarCostume.AccessoryIDs[index];
        info.CostumeAccessoryCount = (int)solarCostume.AccessoryCount;
    }
    info.VisitValue = 0;

    // 0x507d0 is the string id of the first installation name.
    FmtStr name;
    name.BeginMadLib((unsigned int)(solar->Arch->StringID + 0x507d0));
    {
        FmtStr empty;
        pub::Reputation::Alloc(info.VibeHandle, name, empty);
    }

    CRmSolarRecord record;
    record.Name = solar->Nickname.Data;
    record.State = RM_RECORD_ALIVE;
    record.Loot = solar->Loot;
    record.Flags = (unsigned int)solar->ModeFlag;
    record.Attitude = solar->Attitude;
    record.SolarType = solar->SolarType;
    record.Reputation = info.VibeHandle;
    record.Hostile = true;
    pub::Reputation::SetAffiliation(info.VibeHandle, solar->Faction);

    if (pub::SpaceObj::CreateSolar(record.ObjectID, info) == 0)
    {
        pub::AI::CSetPersonalityParams op;
        op.StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
        op.DirectiveCallbackObject = nullptr;
        op.ContentCallbackObject = nullptr;
        if (solar->Pilot)
        {
            op.ValueSet = 1;
            op.Value = solar->PilotPersonality;
        }
        pub::AI::SubmitState(record.ObjectID, &op);
        if ((solar->ModeFlag & RM_RECORD_FLAG_INVINCIBLE) != 0)
        {
            pub::SpaceObj::SetInvincible(record.ObjectID, true, solar->PlayerCanDamage,
                                         solar->MaxHPLoss);
        }
        if (record.Attitude != NO_ATTITUDE)
        {
            std::vector<CContentPlayerState*> const* players = GetMissionPlayers();
            for (CContentPlayerState const* player : *players)
            {
                int const playerRep = player->GetReputation();
                pub::Reputation::SetAttitude(info.VibeHandle, playerRep, record.Attitude);
            }
        }
        m_Solars->Records.Records.push_back(new CRmSolarRecord(record));
        system->AddMissionObject(record.ObjectID);
        created = true;
    }
    return created;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06efc7a0
    void RmSetIdentity(Matrix* out)
    {
        std::memset(out, 0, sizeof(Matrix));
        out->e[0][0] = 1.0f;
        out->e[1][1] = 1.0f;
        out->e[2][2] = 1.0f;
    }

    // When no free position is found, a second search starts higher and with another clearance.
    void RmFindSpawnPoint(RmShipGroup const* group, float startRadius, float clearance,
                          float secondClearance, float lift,
                          pub::SpaceObj::PosSelectionType selection, Vector* outPosition)
    {
        Transform base;
        RmSetIdentity(&base.rotation);
        base.translation = group->Position;
        StarSystemID systemID = group->System->GetSystemID();
        if (pub::SpaceObj::GetEmptyPos(systemID, base, startRadius, clearance, selection,
                                       *outPosition) == 0)
            return;
        clearance = secondClearance;
        Vector raised;
        raised.x = group->Position.x + 0.0f;
        raised.y = group->Position.y + lift;
        raised.z = group->Position.z + 0.0f;
        RmSetIdentity(&base.rotation);
        base.translation = raised;
        systemID = group->System->GetSystemID();
        pub::SpaceObj::GetEmptyPos(systemID, base, startRadius, clearance, selection,
                                   *outPosition);
    }

    // The ships do not flee when they are damaged. They attack fighters with
    // s_RmNpcWeaponsVsFighters and everything else with all their weapons.
    void RmTuneShipJob(pub::AI::Personality::JobStruct* job)
    {
        using JobStruct = pub::AI::Personality::JobStruct;
        float const range = s_RmNpcLeashRange + s_RmNpcLeashRange;
        int const kinds[4] = {JobStruct::ATTACK_CLASS_WEAPONS_PLATFORM,
                              JobStruct::ATTACK_CLASS_SOLAR, JobStruct::ATTACK_CLASS_ANYTHING,
                              JobStruct::ATTACK_CLASS_END};
        int const flags = JobStruct::ATTACK_WEAPON_GUNS | JobStruct::ATTACK_WEAPON_GUIDED |
                          JobStruct::ATTACK_WEAPON_UNGUIDED | JobStruct::ATTACK_WEAPON_TORPEDO;
        JobStruct::AttackPreference* const prefs = job->AttackPreferences;
        job->FleeSceneThreatStyle = pub::AI::Personality::TOUGHNESS_HARDEST;
        job->SceneToughnessThreshold = pub::AI::Personality::TOUGHNESS_HARDEST;
        job->RangeThreshold = 0;
        prefs[0].ShipClass = JobStruct::ATTACK_CLASS_FIGHTER;
        prefs[0].Range = range;
        prefs[1].Range = range;
        prefs[2].Range = range;
        prefs[3].Range = range;
        job->FleeWhenHullDamagedPercent = 0.0f;
        job->FleeWhenLeaderFleesStyle = 0;
        job->FleeNoWeaponsStyle = 0;
        prefs[0].WeaponFlags = s_RmNpcWeaponsVsFighters;
        prefs[1].ShipClass = kinds[0];
        prefs[1].WeaponFlags = flags;
        prefs[2].ShipClass = kinds[1];
        prefs[2].WeaponFlags = flags;
        prefs[3].ShipClass = kinds[2];
        prefs[3].WeaponFlags = flags;
        prefs[4].ShipClass = kinds[3];
    }

    // The first group is placed near its position, every later wave farther away.
    void RmFindGroupSpawnPoint(RmShipGroup const* group, bool notFirst, Vector* outPosition)
    {
        constexpr float FIRST_GROUP_SEARCH_RADIUS = 350.0f;
        constexpr float FIRST_GROUP_CLEARANCE = 50.0f;
        constexpr float FIRST_GROUP_LIFT = 250.0f;
        constexpr float WAVE_CLEARANCE = 1000.0f;
        constexpr float WAVE_SECOND_CLEARANCE = 250.0f;
        constexpr float WAVE_LIFT = 150.0f;
        if (!notFirst)
            RmFindSpawnPoint(group, FIRST_GROUP_SEARCH_RADIUS, FIRST_GROUP_CLEARANCE,
                             FIRST_GROUP_CLEARANCE, FIRST_GROUP_LIFT,
                             pub::SpaceObj::POS_SEL_3D_VOLUME, outPosition);
        else
            RmFindSpawnPoint(group, s_RmWaveSpawnDistance, WAVE_CLEARANCE, WAVE_SECOND_CLEARANCE,
                             WAVE_LIFT, pub::SpaceObj::POS_SEL_XZ_PLANE, outPosition);
    }

    // Gives the ship its own name, a random name or the name of the [NPC]. Returns the gender of
    // the name, GENDER_NONE for the name of the [NPC].
    CostumeGender RmCreateShipReputation(CRmShipSpawn const& ship, ContentNpcShipParams* params)
    {
        NpcNameParams name;
        if (ship.TargetName != nullptr)
        {
            name.First = ship.TargetName->First;
            name.Second = ship.TargetName->Second;
            name.Affiliation = ship.TargetName->Affiliation;
            name.Gender = ship.TargetName->Gender;
        }
        if (ship.TargetName != nullptr || ship.RandomName)
        {
            if (ship.TargetName == nullptr)
            {
                PickNpcNameGender(ship.Npc.Affiliation, &name);
                NpcNameRequest request;
                BuildNpcName(ship.Npc.Affiliation, &request, &name, true);
            }
            CreateNpcNameReputation(&name, params->ReputationHandle.GetAddress());
        }
        else
        {
            CreateMsnNpcReputation(&ship.Npc, params->ReputationHandle.GetAddress());
        }
        return name.Gender;
    }

    void RmAddStayInRange(RmShipGroup const& group, ContentNpcShipParams* params)
    {
        params->Directives.emplace_back(MakeRmStayInRange(group.Position));
    }

    void RmAddGotoGroup(RmShipGroup const& group, ContentNpcShipParams* params)
    {
        RefHandle<CObjListGotoVec> const gotoGroup = MakeRef<CObjListGotoVec>();
        constexpr float GOTO_GROUP_RANGE = 500.0f;
        gotoGroup->SetDestination(group.Position, GOTO_GROUP_RANGE, -1.0f, NO_OBJECT_ID, false, false);
        gotoGroup->Op.Priority = pub::AI::DIR_PRI_LOW;
        params->Directives.emplace_back(gotoGroup);
    }
} // namespace

void CRmRuntimeMachine::FillShipParams(RmShipGroup const& group, CRmShipSpawn const& ship,
                                       ContentNpcShipParams* params)
{
    CostumeGender const nameGender = RmCreateShipReputation(ship, params);
    params->Nickname = ship.Nickname.Data;
    ApplyNpcShipArchByID(params, ship.Npc.NpcShipArch.ID, nullptr, nullptr);
    ApplyNpcShipFaction(ship.Npc.Affiliation, nameGender, params);
    params->CreationType = NPC_CREATION_RANDOM_MISSION;
    params->Orientation = group.Orientation;
    params->ControllerID = m_Mission->ControllerID;
    params->LabelIDs = ship.LabelIDs;
    params->DockIndex = group.ArrivalDockIndex;
    params->Cargo.clear();
    for (MissionShipCargo const& cargo : ship.Cargo)
    {
        pub::SpaceObj::CargoDesc desc;
        desc.GoodID = cargo.GoodID;
        desc.Count = (unsigned int)cargo.Count;
        params->Cargo.push_back(desc);
    }
    params->Priority = ship.Priority;
    params->HitPoints = ship.HitPoints;
}

CRmShipRecord CRmRuntimeMachine::MakeShipRecord(RmShipGroup const& group,
                                                CRmShipSpawn const& ship)
{
    CRmShipRecord record;
    record.Name = ship.Nickname.Data;
    record.State = RM_RECORD_ALIVE;
    record.Loot = ship.Loot;
    record.Group = group.Serial;
    record.Flags = (unsigned int)ship.TargetFlags;
    record.Attitude = group.Attitude;
    record.Kind = ship.ShipKind;
    record.Hostile = ship.Npc.Affiliation == m_Offer->HostileGroup;
    return record;
}

void CRmRuntimeMachine::AddSpawnedShips(std::vector<CRmShipRecord>* records,
                                        std::list<CContentNpcShip*> const& created)
{
    std::list<CContentNpcShip*>::const_iterator spawned = created.begin();
    for (std::vector<CRmShipRecord>::iterator record = records->begin(); record != records->end();
         ++record, ++spawned)
    {
        CContentNpcShip* const npc = *spawned;
        record->ObjectID = npc->SpaceObjID;
        record->NpcShip = npc;
        pub::AI::Personality tuned = *npc->GetPersonality();
        RmTuneShipJob(&tuned.JobParams);
        pub::AI::CSetPersonalityParams op;
        op.ValueSet = 1;
        op.Value = tuned;
        op.StateGraphID = pub::AI::GetStateGraphID(npc->SpaceObjID);
        pub::AI::SubmitState(npc->SpaceObjID, &op);
        m_Ships->Records.Records.push_back(new CRmShipRecord(*record));
    }
}

// The ships are hostile to every other living ship with another attitude, in both directions.
void CRmRuntimeMachine::SetSpawnedAttitudes(std::vector<CRmShipRecord> const& records)
{
    std::vector<CContentPlayerState*> const* players = GetMissionPlayers();
    for (CRmShipRecord const& record : records)
    {
        if (record.Attitude == NO_ATTITUDE)
            continue;
        int const shipRep = record.NpcShip->GetReputation();
        for (CContentPlayerState const* player : *players)
            pub::Reputation::SetAttitude(shipRep, player->GetReputation(), record.Attitude);
        for (CRmSpawnRecord const* other : m_Ships->Records.Records)
        {
            if (other->State != RM_RECORD_ALIVE)
                continue;
            if (other->ObjectID == record.ObjectID)
                continue;
            if (other->Attitude == record.Attitude)
                continue;
            int const otherRep = other->NpcShip->GetReputation();
            pub::Reputation::SetAttitude(shipRep, otherRep, RM_ATTITUDE_HOSTILE);
            pub::Reputation::SetAttitude(otherRep, shipRep, RM_ATTITUDE_HOSTILE);
        }
    }
}

// Ships that launch from a dock get no record, and the result is false.
// Retail: 0x06f915a0
bool CRmRuntimeMachine::SpawnShipGroup(RmShipGroup* group, bool notFirst)
{
    group->Spawned = true;
    Vector spawnPoint;
    RmFindGroupSpawnPoint(group, notFirst, &spawnPoint);

    std::list<ContentNpcShipParams> blocks;
    std::vector<CRmShipRecord> records;
    records.reserve(group->Ships.size());
    for (CRmShipSpawn const& ship : group->Ships)
    {
        blocks.push_back(ContentNpcShipParams());
        FillShipParams(*group, ship, &blocks.back());
        RmAddStayInRange(*group, &blocks.back());
        if (&ship == &group->Ships.front())
            RmAddGotoGroup(*group, &blocks.back());
        records.push_back(MakeShipRecord(*group, ship));
    }

    if (!group->Formation.IsEmpty())
    {
        Transform placement;
        MatrixSetIdentity(placement.rotation);
        placement.translation = spawnPoint;
        PlaceFormationBlocks(&blocks, FindFormation(group->Formation.ID), placement);
    }

    WorldObjectID dockTarget = group->ArrivalObjID;
    if (group->Name.Length != 0)
        dockTarget = m_Solars->Records.FindByName(group->Name)->ObjectID;
    std::list<CContentNpcShip*> created;
    group->System->CreateNpcShips(blocks, dockTarget, &created);
    if (dockTarget != NO_OBJECT_ID)
        return false;

    AddSpawnedShips(&records, created);
    SetSpawnedAttitudes(records);
    return true;
}

// Loot without a parent object is not created when it is relative to one. Only critical loot
// gets a record.
// Retail: 0x06f90f60
bool CRmRuntimeMachine::SpawnLoot(RmLootSpawn* loot)
{
    CSystemInfo const* system = m_Offer->MissionSystem;
    if (system == nullptr)
        return false;
    pub::SpaceObj::LootInfo* info = &loot->Info;
    info->SystemID = system->GetSystemID();
    if (loot->Kind == RM_LOOT_CRITICAL)
        info->Mission = true;
    if (loot->CriticalLoot != nullptr)
        info->NameID = (unsigned int)(loot->CriticalLoot->Name + IDS_LOOT_ESCAPE_POD);
    if (loot->RelPos)
    {
        WorldObjectID const parent = info->OwnerObjID;
        if (IsSetID(parent))
        {
            Vector parentPosition;
            Matrix parentOrientation;
            pub::SpaceObj::GetLocation(parent, parentPosition, parentOrientation);
            Vector linear;
            Vector angular;
            pub::SpaceObj::GetMotion(parent, linear, angular);
            info->Position = parentPosition + loot->RelPosOffset;
            info->Velocity = linear;
            info->AngularVelocity = angular;
            MatrixSetIdentity(info->Orientation);
            pub::SpaceObj::CreateLoot(loot->SpaceObjID, *info);
        }
    }
    else
    {
        pub::SpaceObj::CreateLoot(loot->SpaceObjID, *info);
    }

    CRmLootRecord record;
    record.ObjectID = loot->SpaceObjID;
    record.ParentID = info->OwnerObjID;
    record.Units = (int)info->Units;
    record.CriticalLootMode = loot->CriticalLootMode;
    record.Kind = loot->Kind;
    record.HolderID = NO_CLIENT_ID;
    record.CargoSlot = SUBOBJ_ID_NONE;
    record.GoodID = NO_GOOD_ID;
    if (loot->Kind != RM_LOOT_CRITICAL)
        return true;

    record.Flags = RM_RECORD_FLAG_TARGET;
    if (loot->CriticalLootMode != RM_CRITICAL_LOOT_DESTROY)
        pub::SpaceObj::SetInvincible2(record.ObjectID, false, true, 1.0f);
    m_Loot->Records.Records.push_back(new CRmLootRecord(record));
    CRmLootMessage message(RM_MSG_CRITICAL_LOOT_SPAWNED, record.ObjectID, NO_OBJECT_ID);
    m_Loot->SendToOwner(&message);
    return true;
}

// The loot is created where the object was destroyed.
// Retail: 0x06f90f20
void CRmRuntimeMachine::SpawnRecordLoot(CRmSpawnRecord* record)
{
    for (RmLootSpawn& loot : record->Loot)
    {
        loot.Info.OwnerObjID = record->ObjectID;
        SpawnLoot(&loot);
    }
}

// Retail: 0x06f8ade0
void CRmRuntimeMachine::AddObjective(int key, CRmObjective* objective)
{
    objective->Key = key;
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.push_back(objective);
    m_Objectives.PushBack(built);
    RefreshObjectives();
}

// The place of an objective in m_Objectives, which has a path objective in front when there is
// a path.
std::list<CMissionObjective*>::iterator CRmRuntimeMachine::ObjectiveListPosition(
    std::vector<CRmObjective*>::iterator where)
{
    int offset = 0;
    for (CMissionObjective const* objective : m_Objectives.GetObjectives())
    {
        if (objective->GetType() == NNOBJ_PATH)
        {
            offset = 1;
            break;
        }
    }
    int steps = (int)(where - m_ActiveObjectives.begin()) + offset;
    std::list<CMissionObjective*>::iterator node = m_Objectives.GetMutableObjectives().begin();
    while (steps > 0)
    {
        --steps;
        ++node;
    }
    return node;
}

// Retail: 0x06f8ae70
void CRmRuntimeMachine::InsertObjective(int key, CRmObjective* objective,
                                        std::vector<CRmObjective*>::iterator where)
{
    objective->Key = key;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(where);
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.insert(where, objective);
    m_Objectives.GetMutableObjectives().insert(node, built);
    RefreshObjectives();
}

// Reuses the source objective, so its marks stay.
// Retail: 0x06f8af40
bool CRmRuntimeMachine::RebuildObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = FindObjective(key);
    if (it == m_ActiveObjectives.end())
        return false;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(it);
    CRmObjective* const objective = *it;
    size_t const index = (size_t)(it - m_ActiveObjectives.begin());
    m_ActiveObjectives.erase(it);
    std::list<CMissionObjective*>::iterator next = node;
    ++next;
    m_Objectives.EraseRange(node, next);
    InsertObjective(key, objective, m_ActiveObjectives.begin() + index);
    return true;
}

// The source objective is not freed.
// Retail: 0x06f8b030
bool CRmRuntimeMachine::RemoveObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = FindObjective(key);
    if (it == m_ActiveObjectives.end())
        return false;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(it);
    m_ActiveObjectives.erase(it);
    std::list<CMissionObjective*>::iterator next = node;
    ++next;
    m_Objectives.EraseRange(node, next);
    RefreshObjectives();
    return true;
}

// Retail: 0x06f8b110
std::vector<CRmObjective*>::iterator CRmRuntimeMachine::FindObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
    for (; it != m_ActiveObjectives.end(); ++it)
    {
        if ((*it)->Key == key)
            break;
    }
    return it;
}

bool CRmRuntimeMachine::HasObjective(int key)
{
    return FindObjective(key) != m_ActiveObjectives.end();
}

CRmVignetteMachine::CRmVignetteMachine(CRmVignetteOffer* offer)
    : CRmRuntimeMachine(offer)
    , m_VignetteOffer(offer)
{
}

// Retail: 0x06f8a6d0
CRmVignetteMachine::~CRmVignetteMachine()
{
}

// Retail: 0x06f8b140
bool CRmVignetteMachine::GetTextParam(RmTextParam param, FmtStr* out)
{
    return m_VignetteOffer->GetTextParam(param, out);
}

// Also removes the population exclusions.
// Retail: 0x06f8a820
void CRmVignetteMachine::Shutdown()
{
    CSystemInfo const* const system = m_VignetteOffer->MissionSystem;
    StarSystemID const systemID = system != nullptr ? system->GetSystemID() : NO_SYSTEM_ID;
    if (m_VignetteOffer->TargetShips.Active)
    {
        Vector const& center = m_VignetteOffer->TargetShips.Position;
        SpacePopRemoveExclusionSphere(systemID, center.x, center.y, center.z, RM_AREA_RANGE);
    }
    {
        Vector const& center = m_VignetteOffer->Solars.Active ? m_VignetteOffer->Solars.Position
                                                              : m_VignetteOffer->Ships.Position;
        SpacePopRemoveExclusionSphere(systemID, center.x, center.y, center.z, RM_AREA_RANGE);
    }

    // Every ship without a leader wanders from here on, and lives at most this long while no
    // player is near.
    constexpr float RELEASED_SHIP_LONGEVITY = 24.0f;
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    pub::AI::CSetZoneBehaviorParams zoneParams;
    zoneParams.ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE;
    for (CRmSpawnRecord const* record : shipList.Records)
    {
        CContentNpcShip* const ship = record->NpcShip;
        ship->Longevity = RELEASED_SHIP_LONGEVITY;
        pub::AI::SubmitState(ship->SpaceObjID, &zoneParams);
        if (!ship->IsFormationWingman())
        {
            CGuideDesc desc(GUIDE_TYPE_WANDER, ship);
            ship->SetGuideFromDesc(&desc, true);
        }
    }

    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (CRmSpawnRecord const* record : solarList.Records)
        m_VignetteOffer->MissionSystem->SetObjectFlag(record->ObjectID, true);

    CRmRecordList lootList =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, NO_OBJECT_ID, RM_RECORD_ALIVE, NO_CLIENT_ID);
    for (CRmSpawnRecord* spawnRecord : lootList.Records)
    {
        CRmLootRecord const* const record = static_cast<CRmLootRecord*>(spawnRecord);
        if (record->Kind == RM_LOOT_CRITICAL)
            pub::SpaceObj::Destroy(record->ObjectID, DESTROY_VANISH);
        else
            pub::SpaceObj::SetInvincible(record->ObjectID, false, true, 0.0f);
    }

    UnmarkObjects(*GetMissionPlayers());

    CRmOfferComponent const* const components[] = {&m_VignetteOffer->General, &m_VignetteOffer->TargetShips,
                                                   &m_VignetteOffer->Solars, &m_VignetteOffer->Ships};
    for (CRmOfferComponent const* component : components)
    {
        for (auto const& [key, objective] : component->Objectives.Objectives)
        {
            if (objective->GetType() == RM_OBJECTIVE_KIND_TARGETS)
                static_cast<CRmObjectiveTargets*>(objective.get())->ClearTargets();
        }
    }
}

// Players near the mission area get a timer for it.
// Retail: 0x06f8bb80
void CRmVignetteMachine::OnSucceeded()
{
    // Seconds.
    constexpr float MISSION_AREA_SECONDS = 120.0f;
    FmtStr const* text = m_VignetteOffer->RewardText.Build(this);
    std::vector<CContentPlayerState*> const* players = GetMissionPlayers();
    for (CContentPlayerState* player : *players)
    {
        bool inMissionArea = false;
        if (player->GetShipObject() != nullptr)
        {
            Vector where;
            player->GetPosition(&where);
            double const limit = (double)RM_AREA_RANGE * RM_AREA_RANGE;
            inMissionArea = RmDistanceSq(where, m_Position) < limit;
        }
        if (inMissionArea)
        {
            player->SetFlags(PLAYER_FLAG_MISSION_AREA);
            player->SetCountdown(MISSION_AREA_SECONDS);
        }
        else
        {
            player->SetFlags(0);
        }
    }
    GameClientID const firstPlayer = (*players->begin())->GetPlayerID();
    pub::Player::DisplayMissionMessage(firstPlayer, *text, MISSION_MSG_RANDOM_SUCCESS,
                                       true);
}

// Also takes the mission cargo from all players.
// Retail: 0x06f8ab10
void CRmVignetteMachine::UnmarkObjects(std::vector<CContentPlayerState*> const& players)
{
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (CRmSpawnRecord const* record : shipList.Records)
    {
        CContentNpcShip const* const ship = record->NpcShip;
        for (CContentPlayerState const* player : players)
            pub::Player::MarkObj(player->GetPlayerID(), ship->SpaceObjID, MARK_OBJ_UNMARK);
    }
    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (CRmSpawnRecord const* record : solarList.Records)
    {
        for (CContentPlayerState const* player : players)
            pub::Player::MarkObj(player->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
    CRmRecordList lootList =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, NO_OBJECT_ID, RM_RECORD_ALIVE, NO_CLIENT_ID);
    for (CRmSpawnRecord const* record : lootList.Records)
    {
        for (CContentPlayerState const* player : players)
            pub::Player::MarkObj(player->GetPlayerID(), record->ObjectID, MARK_OBJ_UNMARK);
    }
    // The critical loot is taken from its holder's cargo.
    lootList.Records =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, NO_OBJECT_ID, RM_RECORD_TRACTORED, NO_CLIENT_ID).Records;
    for (CRmSpawnRecord* spawnRecord : lootList.Records)
    {
        CRmLootRecord const* const record = static_cast<CRmLootRecord*>(spawnRecord);
        pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);
    }
}

// Retail: 0x06f890f0
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out)
{
    CRmRuntimeMachine* machine = nullptr;
    if (offer->MachineType > 0 && offer->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        machine = new CRmVignetteMachine(static_cast<CRmVignetteOffer*>(offer));
    *out = machine;
    return machine != nullptr;
}
