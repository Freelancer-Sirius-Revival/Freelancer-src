// The random mission runtime machine with its objectives, records and sub-machines. The states
// of the vignette machine are in RandomMissionVignette.cpp.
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
#include "SpaceSupport/DockQueues.h"
#include "Encounters/Formations.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "Missions/MissionObject.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentSpaceObj.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "Core/ContentRef.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionObject.h"
#include "SpaceSupport/SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Common/PubAI.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"
#include "Resources/StringIDs.h"

#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    // The squared range of the PLAYERS_IN_RANGE and PLAYERS_OUT_OF_RANGE listeners: 10 km.
    constexpr double PLAYER_RANGE_SQ = 100000000.0;
} // namespace

// Retail: 0x06f85440
CRmObjective* CRmObjective::Clone() const
{
    return new CRmObjective(*this);
}

// Retail: 0x06ee9e10
RmObjectiveKind CRmObjective::GetType() const
{
    return RM_OBJECTIVE_KIND_TEXT;
}

// Retail: 0x06f85590
CMissionObjective* CRmObjective::CreateMissionObjective(CMissionObject* mission,
                                                        CRmRuntimeMachine* machine)
{
    CMissionObjective* created = nullptr;
    ::CreateMissionObjective(NNOBJ_TEXT, mission, &created);
    created->Objective.Type = (unsigned int)m_ObjectiveType;
    IRmTextParamSource* source = nullptr;
    if (machine != nullptr)
        source = machine;
    static_cast<CNNObjectiveText*>(created)->SetText(*Build(source));
    created->Hidden = false;
    return created;
}

// Retail: 0x06ea1470
bool CRmObjective::GetPosition(Vector* /*Out*/)
{
    return false;
}

// Retail: 0x06f85580
void CRmObjective::SetPosition(Vector /*position*/)
{
}

// Retail: 0x06ea1470
bool CRmObjective::GetSystemID(StarSystemID* /*Out*/)
{
    return false;
}

// Retail: 0x06f855f0
CRmObjectiveNavMarker::CRmObjectiveNavMarker(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// The marker is part of the text and is built with it only once.
// Retail: 0x06f860a0
FmtStr* CRmObjectiveNavMarker::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() == 0)
    {
        m_Text.BeginMadLib((unsigned int)StrID);
        for (RmTextParam param : m_Params)
            source->GetTextParam(param, &m_Text);
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.TextIDs = m_MarkerValue;
        marker.Position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    return &m_Text;
}

// Retail: 0x06f85790
CRmObjective* CRmObjectiveNavMarker::Clone() const
{
    return new CRmObjectiveNavMarker(*this);
}

// Retail: 0x06ee9660
RmObjectiveKind CRmObjectiveNavMarker::GetType() const
{
    return RM_OBJECTIVE_KIND_NAV_MARKER;
}

// Retail: 0x06f86060
bool CRmObjectiveNavMarker::GetPosition(Vector* out)
{
    *out = m_MarkerPosition;
    return true;
}

// Retail: 0x06f86080
void CRmObjectiveNavMarker::SetPosition(Vector position)
{
    m_MarkerPosition = position;
}

// Retail: 0x06f858b0
bool CRmObjectiveNavMarker::GetSystemID(StarSystemID* out)
{
    *out = m_MarkerSystemID;
    return true;
}

// Retail: 0x06f86030
void CRmObjectiveNavMarker::SetMarker(StarSystemID systemID, int value, Vector position)
{
    m_MarkerSystemID = systemID;
    m_MarkerValue = value;
    m_MarkerPosition = position;
}

// Retail: 0x06f858c0
CRmObjectiveTargets::CRmObjectiveTargets(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// Removes the marks of the remaining targets.
// Retail: 0x06f85f60
CRmObjectiveTargets::~CRmObjectiveTargets()
{
    for (WorldObjectID id : m_IDs)
    {
        for (CContentPlayerState const* player : *m_Players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_UNMARK);
    }
}

// Retail: 0x06f85aa0
CRmObjective* CRmObjectiveTargets::Clone() const
{
    return new CRmObjectiveTargets(*this);
}

// Retail: 0x06f5e540
RmObjectiveKind CRmObjectiveTargets::GetType() const
{
    return RM_OBJECTIVE_KIND_TARGETS;
}

// Retail: 0x06f85d90
void CRmObjectiveTargets::SetTargets(std::vector<WorldObjectID> const& ids,
                                   std::vector<CContentPlayerState*>* players,
                                   StarSystemID systemID, Vector position)
{
    m_MarkerPosition = position;
    m_MarkerSystemID = systemID;
    m_MarkerValue = 0;
    m_Players = players;
    m_Text.Destroy();
    m_Text = FmtStr();
    for (WorldObjectID id : m_IDs)
    {
        for (CContentPlayerState const* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_UNMARK);
    }
    if (&m_IDs != &ids)
        m_IDs = ids;
    for (WorldObjectID id : ids)
    {
        for (CContentPlayerState const* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_MARK);
    }
}

// Only living objects with one of the flags are marked.
// Retail: 0x06f85c40
void CRmObjectiveTargets::SetTargetRecords(CRmRecordList const* records,
                                         std::vector<CContentPlayerState*>* players,
                                         unsigned int mask, StarSystemID systemID,
                                         Vector position)
{
    std::vector<WorldObjectID> found;
    found.reserve(records->Records.size());
    for (CRmSpawnRecord const* record : records->Records)
    {
        if ((record->Flags & mask) != 0 && record->State == RM_RECORD_ALIVE)
            found.push_back(record->ObjectID);
    }
    SetTargets(found, players, systemID, position);
}

// Helpers local to this file.
namespace
{
    // True when a coordinate is farther than 1 from 0.
    bool RmIsAwayFromOrigin(Vector const& at)
    {
        double const x = at.x;
        double const y = at.y;
        double const z = at.z;
        return x * x > 1.0 || y * y > 1.0 || z * z > 1.0;
    }
} // namespace

// The seconds come after the marker.
// Retail: 0x06f86230
FmtStr* CRmObjectiveCountdown::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)StrID);
    for (RmTextParam param : m_Params)
        source->GetTextParam(param, &m_Text);
    if (RmIsAwayFromOrigin(m_MarkerPosition))
    {
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.TextIDs = m_MarkerValue;
        marker.Position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    m_Text.AppendInt((unsigned int)m_Seconds);
    return &m_Text;
}

// Retail: 0x06f25080
RmObjectiveKind CRmObjectiveCountdown::GetType() const
{
    return RM_OBJECTIVE_KIND_COUNTDOWN;
}

// Retail: 0x06f861c0
bool CRmObjectiveCountdown::GetPosition(Vector* out)
{
    if (!RmIsAwayFromOrigin(m_MarkerPosition))
        return false;
    *out = m_MarkerPosition;
    return true;
}

// A position near the origin keeps the old marker.
// Retail: 0x06f86120
void CRmObjectiveCountdown::SetCountdown(int seconds, StarSystemID systemID, int value,
                                     Vector position)
{
    m_Text.Destroy();
    m_Text = FmtStr();
    if (RmIsAwayFromOrigin(position))
    {
        m_MarkerSystemID = systemID;
        m_MarkerValue = value;
        m_MarkerPosition = position;
    }
    m_Seconds = seconds;
}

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

CRmConversationMessage::CRmConversationMessage(CRmConversationBase* source)
    : CStateMachineMessage(RM_MSG_CONVERSATION)
    , Conversation(source->Clone())
{
}

// Retail: 0x06f87dc0
CRmConversationMessage::~CRmConversationMessage()
{
    delete Conversation;
}

// Retail: 0x06f87e10
CStateMachineMessage* CRmConversationMessage::Clone() const
{
    CRmConversationMessage* const copy = new CRmConversationMessage(*this);
    copy->Conversation = copy->Conversation->Clone();
    return copy;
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

CRmSolarMessage::CRmSolarMessage(unsigned int type, WorldObjectID objectID)
    : CStateMachineMessage(type)
    , ObjectID(objectID)
{
}

// Retail: 0x06f87cb0
CStateMachineMessage* CRmSolarMessage::Clone() const
{
    return new CRmSolarMessage(*this);
}

// Retail: 0x06f86c80
CRmLootMessage::CRmLootMessage(unsigned int type, WorldObjectID objectID, WorldObjectID shipID)
    : CStateMachineMessage(type)
    , ObjectID(objectID)
    , ShipID(shipID)
{
}

// Retail: 0x06f86cb0
CStateMachineMessage* CRmLootMessage::Clone() const
{
    return new CRmLootMessage(*this);
}

CRmLootPlayerMessage::CRmLootPlayerMessage(unsigned int type, WorldObjectID objectID,
                                           WorldObjectID shipID, UniverseBaseID baseID)
    : CStateMachineMessage(type)
    , ObjectID(objectID)
    , ShipID(shipID)
    , BaseID(baseID)
{
}

// Retail: 0x06f86d20
CStateMachineMessage* CRmLootPlayerMessage::Clone() const
{
    return new CRmLootPlayerMessage(*this);
}

CRmShipMessage::CRmShipMessage(unsigned int type, unsigned int group, WorldObjectID objectID)
    : CStateMachineMessage(type)
    , Group(group)
    , ObjectID(objectID)
{
}

// Retail: 0x06f87c40
CStateMachineMessage* CRmShipMessage::Clone() const
{
    return new CRmShipMessage(*this);
}

// Retail: 0x06f87d10
CRmCookieMessage::CRmCookieMessage(unsigned int cookie)
    : CStateMachineMessage(RM_MSG_SPAWN_GROUP)
    , Cookie(cookie)
{
}

// Retail: 0x06f87d40
CStateMachineMessage* CRmCookieMessage::Clone() const
{
    return new CRmCookieMessage(*this);
}

// Retail: 0x06f866a0
CRmSpawnRecord::CRmSpawnRecord()
{
    Name.Clear();
}

// Retail: 0x06f86700
CRmSpawnRecord::~CRmSpawnRecord()
{
}

// Retail: 0x06f86820
CRmOwnedRecordList::~CRmOwnedRecordList()
{
    for (CRmSpawnRecord* record : Records)
        delete record;
}

// Retail: 0x06f86850
CRmSpawnRecord* CRmRecordList::FindByID(WorldObjectID id)
{
    if (id == NO_OBJECT_ID)
        return nullptr;
    for (CRmSpawnRecord* record : Records)
    {
        if (id == record->ObjectID)
            return record;
    }
    return nullptr;
}

// Retail: 0x06f86880
CRmSpawnRecord* CRmRecordList::FindByName(FixedString<0x30> name)
{
    for (CRmSpawnRecord* record : Records)
    {
        if (std::strcmp(name.Data, record->Name.Data) == 0)
            return record;
    }
    return nullptr;
}

CRmSubMachine::CRmSubMachine(unsigned int ownerID)
    : CStateMachineMessageHandler(g_MessageRouter)
    , m_OwnerID(ownerID)
{
}

void CRmSubMachine::SendToOwner(CStateMachineMessage* message)
{
    SendImmediateMessage(message, m_OwnerID);
}

CRmSolarMachine::CRmSolarMachine(unsigned int ownerID)
    : CRmSubMachine(ownerID)
{
}

// Retail: 0x06f86a00
bool CRmSolarMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state != 0)
        return false;
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    WorldObjectID const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmSpawnRecord* record = Records.FindByID(id);
    if (record == nullptr)
        return true;

    WorldObjectID const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    CRmSolarMessage message(RM_MSG_SOLAR_DESTROYED, objectID);
    SendImmediateMessage(&message, GetOwnerID());
    return true;
}

// Retail: 0x06f86ae0
CRmRecordList CRmSolarMachine::Query(RmSolarType kind, RmRecordState state, unsigned int mask)
{
    CRmRecordList result;
    for (CRmSpawnRecord* spawnRecord : Records.Records)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(spawnRecord);
        if (kind != RM_SOLAR_NONE && record->SolarType != kind)
            continue;
        if (state != RM_RECORD_ANY && record->State != state)
            continue;
        if (mask != 0 && (record->Flags & mask) == 0)
            continue;
        result.Records.push_back(record);
    }
    return result;
}

CRmShipMachine::CRmShipMachine(unsigned int ownerID)
    : CRmSubMachine(ownerID)
{
}

// Reports a group when all its ships are destroyed, and also when its last living target is.
// Retail: 0x06f87e90
bool CRmShipMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state != 0)
        return false;
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    WorldObjectID const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmShipRecord* record = static_cast<CRmShipRecord*>(Records.FindByID(id));
    if (record == nullptr)
        return true;

    unsigned int const group = record->Group;
    WorldObjectID const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    CRmShipMessage destroyed(RM_MSG_SHIP_DESTROYED, group, objectID);
    SendImmediateMessage(&destroyed, GetOwnerID());

    CRmRecordList members = QueryGroup(record->Group);
    bool const flagged = (record->Flags & RM_RECORD_FLAG_TARGET) != 0;
    bool noFlaggedAlive = true;
    unsigned int deadCount = 0;
    for (CRmSpawnRecord const* member : members.Records)
    {
        RmRecordState const memberState = member->State;
        if (memberState == RM_RECORD_DESTROYED)
            ++deadCount;
        if (memberState == RM_RECORD_ALIVE && (member->Flags & RM_RECORD_FLAG_TARGET) != 0)
            noFlaggedAlive = false;
    }
    if (deadCount == members.Records.size())
    {
        CRmShipMessage message(RM_MSG_GROUP_DESTROYED, record->Group, record->ObjectID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    if (flagged && noFlaggedAlive)
    {
        CRmShipMessage message(RM_MSG_GROUP_TARGETS_DESTROYED, record->Group, record->ObjectID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    return true;
}

// The list does not own the records. A value of 0 matches everything.
// Retail: 0x06f87a50
CRmRecordList CRmShipMachine::Query(RmShipKind kind, RmRecordState state, unsigned int mask)
{
    CRmRecordList result;
    for (CRmSpawnRecord* spawnRecord : Records.Records)
    {
        CRmShipRecord* const record = static_cast<CRmShipRecord*>(spawnRecord);
        if (kind != RM_SHIP_KIND_NONE && record->Kind != kind)
            continue;
        if (state != RM_RECORD_ANY && record->State != state)
            continue;
        if (mask != 0 && (record->Flags & mask) == 0)
            continue;
        result.Records.push_back(record);
    }
    return result;
}

// Also has the destroyed ships of the group. The list does not own the records.
// Retail: 0x06f880c0
CRmRecordList CRmShipMachine::QueryGroup(unsigned int group)
{
    CRmRecordList result;
    if (group != 0xffffffff)
    {
        for (CRmSpawnRecord* spawnRecord : Records.Records)
        {
            CRmShipRecord* const record = static_cast<CRmShipRecord*>(spawnRecord);
            if (group == record->Group)
                result.Records.push_back(record);
        }
    }
    return result;
}

CRmLootMachine::CRmLootMachine(unsigned int ownerID)
    : CRmSubMachine(ownerID)
{
}

// Follows a loot object while it is destroyed, picked up, docked with or dropped.
// Retail: 0x06f86fb0
bool CRmLootMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    using pub::Controller::Message;
    if (state != 0)
        return false;

    CStateMachineMessage const* dropMessage = RmMessageOf(this, event, RM_MSG_DROP_LOOT);
    if (dropMessage != nullptr)
    {
        DropLoot(*static_cast<CRmLootMessage const*>(dropMessage));
        return true;
    }

    if (event->GetEventType() != SMET_CONTROLLER)
        return false;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    switch ((Message)controller->ControllerID)
    {
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(*static_cast<ObjectDestroyedMessage const*>(controller->DataPtr));
        return true;
    case Message::LOOT_ACQUIRED:
        OnLootAcquired(*static_cast<LootAcquiredMessage const*>(controller->DataPtr));
        return true;
    case Message::DOCK_EVENT:
        OnDockEvent(*static_cast<pub::Controller::DockEventMessage const*>(controller->DataPtr));
        return true;
    case Message::SYSTEM_UNLOADED:
        OnSystemUnloaded(*static_cast<StarSystemID const*>(controller->DataPtr));
        return true;
    default:
        return false;
    }
}

void CRmLootMachine::DropLoot(CRmLootMessage const& drop)
{
    CContentPlayerState const* player = FindContentPlayerStateByShip(drop.ShipID);
    CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(drop.ObjectID));
    pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);

    pub::SpaceObj::LootInfo info;
    info.EquipArchID = NO_ARCHETYPE_ID;
    info.NameID = 0;
    MatrixSetIdentity(info.Orientation);
    info.MarkForPlayer = NO_CLIENT_ID;

    info.SystemID = player->GetSystemRecord()->GetSystemID();
    pub::SpaceObj::GetArchetypeID(record->GoodID, info.EquipArchID);
    WorldObjectID const playerShip = player->GetShipID();
    info.OwnerObjID = playerShip;
    Vector linear;
    Vector angular;
    pub::SpaceObj::GetMotion(playerShip, linear, angular);
    Vector shipPosition;
    player->GetShipObject()->GetPosition(&shipPosition);
    // The loot appears above the ship and rises, with 50 to 100 percent of its hit points.
    constexpr float DROP_HEIGHT = 10.0f;
    constexpr float DROP_RISE_SPEED = 10.0f;
    constexpr double MIN_DROP_HIT_POINTS_SCALE = 0.5;
    constexpr double DROP_HIT_POINTS_SCALE_SPREAD = 0.5;
    info.Position = Vector{shipPosition.x, shipPosition.y + DROP_HEIGHT, shipPosition.z};
    info.Velocity = Vector{linear.x, linear.y + DROP_RISE_SPEED, linear.z};
    info.AngularVelocity = angular;
    info.Units = 1;
    int const roll = std::rand();
    float const scaled = (float)roll * 3.0517578125e-05f;
    info.HitPtsScale =
        (float)((double)scaled * DROP_HIT_POINTS_SCALE_SPREAD + MIN_DROP_HIT_POINTS_SCALE);
    info.CanAITractor = false;
    info.Mission = true;
    pub::SpaceObj::CreateLoot(record->ObjectID, info);

    WorldObjectID const lootID = record->ObjectID;
    record->State = RM_RECORD_ALIVE;
    record->Units = (int)info.Units;
    record->HolderID = NO_CLIENT_ID;
    record->CargoSlot = SUBOBJ_ID_NONE;
    CRmLootMessage reply(RM_MSG_LOOT_DROPPED, lootID, drop.ShipID);
    SendImmediateMessage(&reply, GetOwnerID());
}

void CRmLootMachine::OnObjectDestroyed(ObjectDestroyedMessage const& destroyed)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(destroyed.ObjID));
    if (record == nullptr)
        return;
    DestroyType const cause = destroyed.Kind;
    if (cause == DESTROY_FUSE || cause == DESTROY_VANISH)
        record->State = RM_RECORD_DESTROYED;
    else
        record->State = RM_RECORD_TRACTORED;
    if (cause == DESTROY_FUSE)
    {
        CRmLootMessage message(RM_MSG_LOOT_DESTROYED, record->ObjectID, NO_OBJECT_ID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    else if (cause == DESTROY_VANISH)
    {
        CRmLootMessage message(RM_MSG_LOOT_LOST, record->ObjectID, NO_OBJECT_ID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    ReportCriticalLootGone(record, destroyed.KillerID);
}

void CRmLootMachine::OnLootAcquired(LootAcquiredMessage const& acquired)
{
    CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(acquired.LootID));
    if (record == nullptr)
        return;
    record->Units -= (int)acquired.Count;
    record->GoodID = acquired.GoodID;
    record->CargoSlot = acquired.SubObjID;
    record->HolderID = FindContentPlayerStateByShip(acquired.ShipID)->GetPlayerID();
    if (record->Units != 0)
        return;

    CRmLootMessage pickedUp(RM_MSG_LOOT_PICKED_UP, record->ObjectID, acquired.ShipID);
    SendImmediateMessage(&pickedUp, GetOwnerID());
    ReportCriticalLootGone(record, acquired.ShipID);
}

void CRmLootMachine::ReportCriticalLootGone(CRmLootRecord const* record, WorldObjectID shipID)
{
    if (record->Kind != RM_LOOT_CRITICAL)
        return;
    if (!Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, NO_OBJECT_ID, RM_RECORD_ALIVE, NO_CLIENT_ID).Records.empty())
        return;
    CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->ObjectID, shipID);
    SendImmediateMessage(&message, GetOwnerID());
}

// Reports the critical loot that the docking player holds.
void CRmLootMachine::OnDockEvent(pub::Controller::DockEventMessage const& dock)
{
    CContentPlayerState const* player = FindContentPlayerStateByShip(dock.ShipID);
    if (player == nullptr)
        return;
    CRmRecordList held = Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, NO_OBJECT_ID, RM_RECORD_TRACTORED,
                               player->GetPlayerID());
    for (CRmSpawnRecord const* heldLoot : held.Records)
    {
        CRmLootPlayerMessage message(RM_MSG_LOOT_HOLDER_DOCKED, heldLoot->ObjectID, dock.ShipID,
                                     dock.BaseID);
        SendImmediateMessage(&message, GetOwnerID());
    }
}

// Destroys critical loot that is left in the unloaded system.
void CRmLootMachine::OnSystemUnloaded(StarSystemID systemID)
{
    CRmRecordList alive = Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, NO_OBJECT_ID, RM_RECORD_ALIVE, NO_CLIENT_ID);
    if (alive.Records.empty())
        return;
    CRmSpawnRecord const* const first = alive.Records.front();
    StarSystemID lootSystemID = NO_SYSTEM_ID;
    pub::SpaceObj::GetSystem(first->ObjectID, lootSystemID);
    if (systemID == lootSystemID)
        pub::SpaceObj::Destroy(first->ObjectID, DESTROY_VANISH);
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
    if (speaker)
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
            CRmRecordList found = m_Solars->Query(RM_SOLAR_BIG, RM_RECORD_ALIVE, 0);
            if (found.Records.empty())
                return false;
            line->Speaker = found.Records.front()->ObjectID;
            return true;
        }
        case RM_TARGET_BIG_SHIP:
            for (CRmSpawnRecord* record : m_Ships->Records.Records)
            {
                if (static_cast<CRmShipRecord*>(record)->Kind == RM_SHIP_KIND_BIG)
                {
                    line->Speaker = record->ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_DEFENSIVE_SHIP:
            for (CRmSpawnRecord* record : m_Ships->Records.Records)
            {
                if (static_cast<CRmShipRecord*>(record)->Kind == RM_SHIP_KIND_DEFENSIVE &&
                    record->State == RM_RECORD_ALIVE)
                {
                    line->Speaker = record->ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_FRIENDLY_SHIP:
            for (CRmSpawnRecord* record : m_Ships->Records.Records)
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
    bool same = true;
    {
        std::list<CMissionObjective*>::const_iterator mine = m_Objectives.GetObjectives().begin();
        std::list<CMissionObjective*>::iterator theirs = first;
        for (; theirs != last; ++theirs, ++mine)
        {
            if (mine == m_Objectives.GetObjectives().end() || !(*theirs)->IsSame(*mine))
            {
                same = false;
                break;
            }
        }
        if (same && mine != m_Objectives.GetObjectives().end())
            same = false;
    }
    if (!same)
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
        // A path objective that is reached, within 1000 units, is dropped once per launch.
        if (!player->IsTradelanePathChecked())
        {
            player->MarkTradelanePathChecked();
            if (!list.empty())
            {
                CMissionObjective const* front = player->GetObjectives().GetFront();
                if (front->GetType() == NNOBJ_PATH)
                {
                    Vector now;
                    state->GetPosition(&now);
                    CNNObjectivePath const* leg = static_cast<CNNObjectivePath const*>(front);
                    Vector const legPoint = leg->GetMarker().Position;
                    Vector delta;
                    Vec3Assign(&delta, now.x - legPoint.x, now.y - legPoint.y,
                               now.z - legPoint.z);
                    double const distanceSq = (double)delta.z * delta.z +
                                              (double)delta.y * delta.y +
                                              (double)delta.x * delta.x;
                    constexpr double PATH_REACH_SQ = 1000000.0;
                    if (distanceSq < PATH_REACH_SQ)
                    {
                        player->GetObjectives().PopFront();
                        pathChanged = true;
                    }
                }
            }
        }
    }
    else
    {
        player->ClearTradelanePathChecked();
        UpdatePathObjectives(player, &pathChanged);
        if (pathChanged)
        {
            std::list<CMissionObjective*>::iterator it = list.begin();
            int pathCount = 0;
            while (it != list.end() && (*it)->GetType() == NNOBJ_PATH)
            {
                ++it;
                ++pathCount;
            }
            if (pathCount == 1 && it != list.end())
                (*it)->Objective.Type |= OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING;
        }
    }

    bool countChanged = false;
    if (!pub::SinglePlayer())
        m_Mission->UpdatePlayerCountObjective(player, &countChanged);
    if (replaced || pathChanged || countChanged)
        player->SendObjectives();
}

// Sets the path to the first objective. Without a position the leading path objectives are
// removed.
// Retail: 0x06f8b620
bool CRmRuntimeMachine::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    MissionObjectiveList* list = &player->GetObjectives();
    Vector target;
    if (!m_ActiveObjectives.empty() && m_ActiveObjectives[0]->GetPosition(&target))
    {
        CRmObjective const* const first = m_ActiveObjectives[0];
        std::list<NNPathLeg> legs;
        CSystemInfo* system = FindSystemInfo(GetSystemID());
        CContentPlayerState const* state = player->PlayerState;
        Vector playerPosition;
        state->GetPosition(&playerPosition);
        // A player at the origin gets no path.
        bool const placed =
            (double)playerPosition.x * playerPosition.x > 1.0 ||
            (double)playerPosition.y * playerPosition.y > 1.0 ||
            (double)playerPosition.z * playerPosition.z > 1.0;
        if (placed)
        {
            float const range = 0.1f;
            Vector from;
            state->GetPosition(&from);
            BuildNNPath(system, from, target, &legs, range);

            // One of three texts per machine type.
            constexpr int PATH_TEXT_VARIANTS = 3;
            int ids = 0;
            RmMachineType const machineType = m_Offer->MachineType;
            if (machineType == RM_MACHINE_DESTROY_SOLARS)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + IDS_OBJECTIVE_LANE_TO_INSTALLATION;
            else if (machineType == RM_MACHINE_ASSASSINATE_SHIP)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + IDS_OBJECTIVE_LANE_TO_TARGET;
            else if (machineType == RM_MACHINE_ASSASSINATE_SOLAR)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + IDS_OBJECTIVE_LANE_TO_ENEMY_SHIPS;

            bool useDockedInsertPoint = false;
            if (state->GetShipObject() == nullptr && !list->IsEmpty())
                useDockedInsertPoint = true;
            std::list<CMissionObjective*>::iterator where = list->GetMutableObjectives().begin();

            // The return objective names the first object at the target, or none.
            WorldObjectID targetObjectID = NO_OBJECT_ID;
            if (first->Key == RM_OBJ_RETURN_LOOT)
            {
                StarSystemID scanSystem = system->GetSystemID();
                unsigned int const RM_SCAN_CAPACITY = 32;
                WorldObjectID buffer[RM_SCAN_CAPACITY] = {};
                unsigned int count = 0;
                pub::System::ScanObjects(scanSystem, buffer, RM_SCAN_CAPACITY, target, 0.0f,
                                         OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION |
                                         OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, count);
                targetObjectID = buffer[0];
            }
            int const firstType = state->GetShipObject() != nullptr
                                      ? OBJECTIVE_KEEP_PENDING | OBJECTIVE_REQUEST_PENDING |
                                            OBJECTIVE_STATE_NUMBERED
                                      : OBJECTIVE_STATE_NUMBERED;
            *changed = m_Mission->BuildPathObjectives(system, &legs, list, ids, IDS_BLANK, IDS_BLANK,
                                                     targetObjectID, firstType,
                                                     OBJECTIVE_STATE_NO_NUMBER,
                                                     OBJECTIVE_STATE_NUMBERED,
                                                     useDockedInsertPoint ? &where : nullptr);
        }
        return *changed;
    }

    if (list->IsEmpty())
        return *changed;

    if (list->GetFrontType() == NNOBJ_PATH)
        *changed = true;
    while (!list->IsEmpty() && list->GetFrontType() == NNOBJ_PATH)
        list->PopFront();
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
    std::strcpy(info.Nickname, solar->Nickname.Data);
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

// The list does not own the records. A value of 0 matches everything.
// Retail: 0x06f877c0
CRmRecordList CRmLootMachine::Query(RmCriticalLootMode criticalLootMode, RmLootKind kind,
                                   WorldObjectID parentID, RmRecordState state, GameClientID holderID)
{
    CRmRecordList result;
    for (CRmSpawnRecord* spawnRecord : Records.Records)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(spawnRecord);
        if (parentID != NO_OBJECT_ID && record->ParentID != parentID)
            continue;
        if (holderID != NO_CLIENT_ID && record->HolderID != holderID)
            continue;
        if (criticalLootMode != RM_CRITICAL_LOOT_NONE && record->CriticalLootMode != criticalLootMode)
            continue;
        if (kind != RM_LOOT_NONE && record->Kind != kind)
            continue;
        if (state != RM_RECORD_ANY && record->State != state)
            continue;
        result.Records.push_back(record);
    }
    return result;
}
