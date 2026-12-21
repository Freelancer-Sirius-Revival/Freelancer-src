// The random-mission runtime machine and the runtime slots of the offer components, declared
// in RandomMissionMachine.h, RandomMissionOffer.h and RandomMissionRuntime.h.
//
// The vignette machine's state machine is in RandomMissionVignette.cpp.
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
    // The squared range (10000) of RM_TARGET_PLAYERS_IN_RANGE / _OUT_OF_RANGE comm listeners.
    constexpr double PLAYER_RANGE_SQ = 100000000.0;
} // namespace

// =======================================================================================
// CRmObjective
// =======================================================================================

// A failed new returns null.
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

// The NNOBJ_TEXT factory always builds an objective.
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
bool CRmObjective::GetSystemID(unsigned int* /*Out*/)
{
    return false;
}

// =======================================================================================
// CRmObjectiveNavMarker
// =======================================================================================

// Retail: 0x06f855f0
CRmObjectiveNavMarker::CRmObjectiveNavMarker(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// Append the navigation marker after formatting the text and cache both together.
// Retail: 0x06f860a0
FmtStr* CRmObjectiveNavMarker::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() == 0)
    {
        m_Text.BeginMadLib((unsigned int)StrID);
        for (std::vector<RmTextParam>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
            source->GetTextParam(*param, &m_Text);
        m_Text.EndMadLib();
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.TextIDs = m_MarkerValue;
        marker.Position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    return &m_Text;
}

// Null when new fails.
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
bool CRmObjectiveNavMarker::GetSystemID(unsigned int* out)
{
    *out = m_MarkerSystemID;
    return true;
}

// Retail: 0x06f86030
void CRmObjectiveNavMarker::SetMarker(unsigned int systemID, int value, Vector position)
{
    m_MarkerSystemID = systemID;
    m_MarkerValue = value;
    m_MarkerPosition = position;
}

// =======================================================================================
// CRmObjectiveTargets
// =======================================================================================

// Retail: 0x06f858c0
CRmObjectiveTargets::CRmObjectiveTargets(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// Remove each remaining target mark from every player on the borrowed mission list.
// Retail: 0x06f85f60
CRmObjectiveTargets::~CRmObjectiveTargets()
{
    for (std::vector<unsigned int>::iterator id = m_IDs.begin(); id != m_IDs.end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = m_Players->begin();
             player != m_Players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, MARK_OBJ_UNMARK);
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

// The text is reset so the next Build rebuilds it.
// Retail: 0x06f85d90
void CRmObjectiveTargets::SetTargets(std::vector<unsigned int> const* ids,
                                   std::vector<CContentPlayerState*>* players,
                                   unsigned int systemID, Vector position)
{
    m_MarkerPosition = position;
    m_MarkerSystemID = systemID;
    m_MarkerValue = 0;
    m_Players = players;
    m_Text.Destroy();
    m_Text = FmtStr();
    for (std::vector<unsigned int>::iterator id = m_IDs.begin(); id != m_IDs.end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, MARK_OBJ_UNMARK);
    }
    if (&m_IDs != ids)
        m_IDs = *ids;
    for (std::vector<unsigned int>::const_iterator id = ids->begin(); id != ids->end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, MARK_OBJ_MARK);
    }
}

// Mark only living records with at least one requested flag.
// Retail: 0x06f85c40
void CRmObjectiveTargets::SetTargetRecords(CRmRecordList* records,
                                         std::vector<CContentPlayerState*>* players,
                                         unsigned int mask, unsigned int systemID,
                                         Vector position)
{
    std::vector<unsigned int> found;
    found.reserve(records->Records.size());
    for (std::list<CRmSpawnRecord*>::iterator it = records->Records.begin();
         it != records->Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if ((record->Flags & mask) != 0 && record->State == RM_RECORD_ALIVE)
            found.push_back(record->ObjectID);
    }
    SetTargets(&found, players, systemID, position);
}

// =======================================================================================
// CRmObjectiveCountdown
// =======================================================================================

// Helpers local to this file.
namespace
{
    // The "away from the origin" test: per coordinate, a square greater than 1.0 or unordered
    // is away.
    bool RmIsAwayFromOrigin(Vector const& at)
    {
        double const x = at.x;
        double const y = at.y;
        double const z = at.z;
        return !(x * x <= 1.0) || !(y * y <= 1.0) || !(z * z <= 1.0);
    }
} // namespace

// Append the seconds after the optional navigation marker.
// Retail: 0x06f86230
FmtStr* CRmObjectiveCountdown::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)StrID);
    for (std::vector<RmTextParam>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
        source->GetTextParam(*param, &m_Text);
    m_Text.EndMadLib();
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

// A position near the origin keeps the previous marker and updates only the countdown.
// Retail: 0x06f86120
void CRmObjectiveCountdown::SetCountdown(int seconds, unsigned int systemID, int value,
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

// =======================================================================================
// CRmRuntimeMachine helpers
// =======================================================================================

// Retail: 0x06f8a570
std::vector<CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayers()
{
    return m_Mission->GetPlayerStates();
}

// Retail: 0x06f8a580
std::map<unsigned int, CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayerMap()
{
    return m_Mission->GetPlayerStateMap();
}

// =======================================================================================
// CRmConversationMessage
// =======================================================================================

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

// =======================================================================================
// CRmOfferComponent conversations and the ResolveLine overrides
// =======================================================================================

// The message carries a clone of the conversation; its dtor deletes it.
// Retail: 0x06f84f10
void CRmOfferComponent::SendConversations(RmCommTrigger trigger, CRmRuntimeMachine* machine,
                                          CContentPlayerState* player)
{
    for (std::list<CRmConversation>::iterator it = Conversations.begin();
         it != Conversations.end(); ++it)
    {
        CRmConversation* conversation = &*it;
        if (conversation->GetTrigger() != trigger)
            continue;
        PrepareConversation(conversation, machine, player);
        CRmConversationMessage message(conversation);
        unsigned int const target = static_cast<CMessageHandler*>(machine)->GetID();
        SendDelayedMessage(&message, conversation->GetDelay(), target);
    }
}

// The speaker is resolved first, then the listeners.
// Retail: 0x06f85020
void CRmOfferComponent::PrepareConversation(CRmConversation* conversation,
                                            CRmRuntimeMachine* machine,
                                            CContentPlayerState* player)
{
    conversation->MarkReady();
    for (std::vector<CGcsLine*>::const_iterator it = conversation->GetLines().begin();
         it != conversation->GetLines().end(); ++it)
    {
        CRmLine* line = static_cast<CRmLine*>(*it);
        line->TextIDs.clear();
        line->ClearPlayerIDs();
        ResolveLine(true, line, machine, player);
        ResolveLine(false, line, machine, player);
        if (line->VoiceID == 0)
            line->FetchSpeakerVoiceID();
        FixedString<0x40> const name = MakeVoiceLineName(line->Text.Data, "-", line->VoiceID);
        unsigned int const textID = pub::GetNicknameID(name.Data);
        line->TextIDs.push_back(textID);
        line->PermutationIDs = IDS_COMM_ORDER_1;
        line->Prepared = true;
    }
}

// Retail: 0x06f852b0
bool CRmOfferComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState* player)
{
    return machine->ResolveLine(speaker, line, player);
}

// Helpers local to this file.
namespace
{
    // The ship and solar ResolveLine bodies differ in two places: the RM_TARGET_PLAYERS_IN_RANGE
    // test (ship <, solar <=) and the speaker argument passed to the machine without player
    // (ship true, solar false).
    bool RmResolveRangeLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                            CContentPlayerState* player, bool solar)
    {
        if (speaker)
            return machine->ResolveLine(true, line, player);
        RmCommTarget const kind = line->TargetKind;
        if (kind != RM_TARGET_PLAYERS_IN_RANGE && kind != RM_TARGET_PLAYERS_OUT_OF_RANGE)
            return machine->ResolveLine(false, line, player);
        if (player == nullptr)
            return machine->ResolveLine(!solar, line, nullptr);

        std::vector<CContentPlayerState*>* players = machine->GetMissionPlayers();
        line->ReservePlayerIDs(players->size());
        Vector center;
        player->GetShipObject()->GetPosition(&center);
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            CContentPlayerState* const other = *it;
            if (other->GetShipObject() == nullptr)
                continue;
            Vector position;
            other->GetShipObject()->GetPosition(&position);
            if (kind == RM_TARGET_PLAYERS_OUT_OF_RANGE)
            {
                // Float differences, summed unrounded against 1e8; the player is kept when
                // farther.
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
                Vector const delta = SubtractVectors(position, center);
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
                                   CContentPlayerState* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, false);
}

// Retail: 0x06f88af0
bool CRmSolarComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, true);
}

// =======================================================================================
// Sub-machine messages
// =======================================================================================

CRmSolarMessage::CRmSolarMessage(unsigned int type, unsigned int objectID)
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
CRmLootMessage::CRmLootMessage(unsigned int type, unsigned int objectID, unsigned int value)
    : CStateMachineMessage(type)
    , ObjectID(objectID)
    , Value(value)
{
}

// Retail: 0x06f86cb0
CStateMachineMessage* CRmLootMessage::Clone() const
{
    return new CRmLootMessage(*this);
}

CRmLootPlayerMessage::CRmLootPlayerMessage(unsigned int type, unsigned int objectID,
                                           unsigned int shipID, unsigned int baseID)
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

CRmShipMessage::CRmShipMessage(unsigned int type, unsigned int group, unsigned int objectID)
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

// =======================================================================================
// Records
// =======================================================================================

// Retail: 0x06f866a0
CRmSpawnRecord::CRmSpawnRecord()
{
    Name.Clear();
}

// Retail: 0x06f86700
CRmSpawnRecord::~CRmSpawnRecord()
{
}

// Delete owned records during teardown. The list nodes still contain their old pointers.
// Retail: 0x06f86820
void CRmRecordList::DeleteAll()
{
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
    }
}

// Retail: 0x06f86850
CRmSpawnRecord* CRmRecordList::FindByID(unsigned int id)
{
    if (id == 0)
        return nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
    {
        if (id == (*it)->ObjectID)
            return *it;
    }
    return nullptr;
}

// Retail: 0x06f86880
CRmSpawnRecord* CRmRecordList::FindByName(FixedString<0x30> name)
{
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
    {
        if (std::strcmp(name.Data, (*it)->Name.Data) == 0)
            return *it;
    }
    return nullptr;
}

// =======================================================================================
// Sub-machines
// =======================================================================================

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

// Retail: 0x06f86920
CRmSolarMachine::~CRmSolarMachine()
{
    Records.DeleteAll();
}

// True for every OBJECT_DESTROYED in state 0.
// Retail: 0x06f86a00
bool CRmSolarMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state != 0)
        return false;
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    unsigned int const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmSpawnRecord* record = Records.FindByID(id);
    if (record == nullptr)
        return true;

    unsigned int const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    CRmSolarMessage message(RM_MSG_SOLAR_DESTROYED, objectID);
    SendImmediateMessage(&message, GetOwnerID());
    return true;
}

// A local list, returned as a copy.
// Retail: 0x06f86ae0
CRmRecordList CRmSolarMachine::Query(RmSolarType kind, RmRecordState state, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = Records.Records.begin();
         it != Records.Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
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

// Retail: 0x06f87990
CRmShipMachine::~CRmShipMachine()
{
    Records.DeleteAll();
}

// RM_MSG_GROUP_DESTROYED: every member of the group destroyed; RM_MSG_GROUP_TARGETS_DESTROYED:
// the last alive flagged (RM_RECORD_FLAG_TARGET) member died. True for every OBJECT_DESTROYED
// in state 0.
// Retail: 0x06f87e90
bool CRmShipMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state != 0)
        return false;
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    unsigned int const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmShipRecord* record = static_cast<CRmShipRecord*>(Records.FindByID(id));
    if (record == nullptr)
        return true;

    unsigned int const group = record->Group;
    unsigned int const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    // The destroyed message lives to the exit; the group list and the two later messages nest
    // inside it.
    CRmShipMessage destroyed(RM_MSG_SHIP_DESTROYED, group, objectID);
    SendImmediateMessage(&destroyed, GetOwnerID());

    CRmRecordList members = QueryGroup(record->Group);
    bool const flagged = (record->Flags & RM_RECORD_FLAG_TARGET) != 0;
    bool noFlaggedAlive = true;
    unsigned int deadCount = 0;
    for (std::list<CRmSpawnRecord*>::iterator it = members.Records.begin();
         it != members.Records.end(); ++it)
    {
        RmRecordState const memberState = (*it)->State;
        if (memberState == RM_RECORD_DESTROYED)
            ++deadCount;
        if (memberState == RM_RECORD_ALIVE && ((*it)->Flags & RM_RECORD_FLAG_TARGET) != 0)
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

// Return borrowed ship records. Zero disables the corresponding filter.
// Retail: 0x06f87a50
CRmRecordList CRmShipMachine::Query(RmShipKind kind, RmRecordState state, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = Records.Records.begin();
         it != Records.Records.end(); ++it)
    {
        CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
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

// Return borrowed records for a group serial, including destroyed ships.
// Retail: 0x06f880c0
CRmRecordList CRmShipMachine::QueryGroup(unsigned int group)
{
    CRmRecordList result;
    if (group != 0xffffffff)
    {
        for (std::list<CRmSpawnRecord*>::iterator it = Records.Records.begin();
             it != Records.Records.end(); ++it)
        {
            CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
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

// Retail: 0x06f86ef0
CRmLootMachine::~CRmLootMachine()
{
    Records.DeleteAll();
}

// Track the loot across destruction, pickup, docking and drops. Drops reuse the record with a new ID.
// Retail: 0x06f86fb0
bool CRmLootMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state != 0)
        return false;

    // RM_MSG_DROP_LOOT {loot id, ship id}: the loot is taken from its holder and created again
    // next to the ship. Record and player are not null-tested.
    CStateMachineMessage const* dropMessage = RmMessageOf(this, event, RM_MSG_DROP_LOOT);
    if (dropMessage != nullptr)
    {
        CRmLootMessage const* drop = static_cast<CRmLootMessage const*>(dropMessage);
        unsigned int const* shipID = &drop->Value;
        CContentPlayerState* player = FindContentPlayerStateByShip(shipID);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(drop->ObjectID));
        pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);

        pub::SpaceObj::LootInfo info;
        info.EquipArchID = 0;
        info.NameID = 0;
        MatrixSetIdentity(info.Orientation);
        info.MarkForPlayer = 0;

        info.SystemID = player->GetSystemRecord()->GetSystemID();
        pub::SpaceObj::GetArchetypeID(record->GoodID, info.EquipArchID);
        unsigned int const playerShip = player->GetShipID();
        info.OwnerObjID = playerShip;
        Vector linear;
        Vector angular;
        pub::SpaceObj::GetMotion(playerShip, linear, angular);
        Vector shipPosition;
        player->GetShipObject()->GetPosition(&shipPosition);
        // The dropped loot starts above the ship and rises; its hit points scale is between
        // the minimum and 1.
        constexpr float DROP_HEIGHT = 10.0f;
        constexpr float DROP_RISE_SPEED = 10.0f;
        constexpr double MIN_DROP_HIT_POINTS_SCALE = 0.5;
        constexpr double DROP_HIT_POINTS_SCALE_SPREAD = 0.5;
        info.Position = Vector{shipPosition.x, shipPosition.y + DROP_HEIGHT, shipPosition.z};
        info.Velocity = Vector{linear.x, linear.y + DROP_RISE_SPEED, linear.z};
        info.AngularVelocity = angular;
        info.Units = 1;
        // rand() * 2^-15 in float, then * 0.5 + 0.5 in double.
        int const roll = std::rand();
        float const scaled = (float)roll * 3.0517578125e-05f;
        info.HitPtsScale =
            (float)((double)scaled * DROP_HIT_POINTS_SCALE_SPREAD + MIN_DROP_HIT_POINTS_SCALE);
        info.CanAITractor = false;
        info.Mission = true;
        pub::SpaceObj::CreateLoot(record->ObjectID, info);

        unsigned int const lootID = record->ObjectID;
        record->State = RM_RECORD_ALIVE;
        record->Units = (int)info.Units;
        record->HolderID = 0;
        record->CargoSlot = SUBOBJ_ID_NONE;
        CRmLootMessage reply(RM_MSG_LOOT_DROPPED, lootID, *shipID);
        SendImmediateMessage(&reply, GetOwnerID());
        return true;
    }

    using pub::Controller::Message;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);

    // OBJECT_DESTROYED: the loot is gone.
    if (IsRmControllerEvent(event, Message::OBJECT_DESTROYED))
    {
        ObjectDestroyedMessage const* destroyed =
            static_cast<ObjectDestroyedMessage const*>(controller->DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(destroyed->ObjID));
        if (record == nullptr)
            return true;
        DestroyType const cause = destroyed->Kind;
        if (cause == DESTROY_FUSE || cause == DESTROY_VANISH)
            record->State = RM_RECORD_DESTROYED;
        else
            record->State = RM_RECORD_TRACTORED;
        if (cause == DESTROY_FUSE)
        {
            CRmLootMessage message(RM_MSG_LOOT_DESTROYED, record->ObjectID, 0);
            SendImmediateMessage(&message, GetOwnerID());
        }
        else if (cause == DESTROY_VANISH)
        {
            CRmLootMessage message(RM_MSG_LOOT_LOST, record->ObjectID, 0);
            SendImmediateMessage(&message, GetOwnerID());
        }
        if (record->Kind != RM_LOOT_CRITICAL)
            return true;

        bool noneLeft = false;
        {
            CRmRecordList alive =
                Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
            noneLeft = alive.Records.empty();
        }
        if (noneLeft)
        {
            CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->ObjectID,
                                   destroyed->KillerID);
            SendImmediateMessage(&message, GetOwnerID());
        }
        return true;
    }

    // LOOT_ACQUIRED: picked up.
    if (IsRmControllerEvent(event, Message::LOOT_ACQUIRED))
    {
        LootAcquiredMessage const* acquired =
            static_cast<LootAcquiredMessage const*>(controller->DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(Records.FindByID(acquired->LootID));
        if (record == nullptr)
            return true;
        record->Units -= (int)acquired->Count;
        record->GoodID = acquired->GoodID;
        record->CargoSlot = acquired->SubObjID;
        unsigned int const* shipID = &acquired->ShipID;
        record->HolderID = FindContentPlayerStateByShip(shipID)->GetPlayerID();
        if (record->Units != 0)
            return true;

        // The picked-up message outlives the critical-loot test, the query and the
        // RM_MSG_CRITICAL_LOOT_GONE message.
        CRmLootMessage pickedUp(RM_MSG_LOOT_PICKED_UP, record->ObjectID, *shipID);
        SendImmediateMessage(&pickedUp, GetOwnerID());
        if (record->Kind == RM_LOOT_CRITICAL)
        {
            bool noneLeft = false;
            {
                CRmRecordList alive =
                    Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
                noneLeft = alive.Records.empty();
            }
            if (noneLeft)
            {
                CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->ObjectID, *shipID);
                SendImmediateMessage(&message, GetOwnerID());
            }
        }
        return true;
    }

    // DOCK_EVENT: the critical loot the docking ship's player holds.
    if (IsRmControllerEvent(event, Message::DOCK_EVENT))
    {
        pub::Controller::DockEventMessage const* const dock =
            static_cast<pub::Controller::DockEventMessage const*>(controller->DataPtr);
        CContentPlayerState* player = FindContentPlayerStateByShip(&dock->ShipID);
        if (player == nullptr)
            return true;
        CRmRecordList held =
            Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_TRACTORED, player->GetPlayerID());
        if (held.Records.empty())
            return true;

        for (std::list<CRmSpawnRecord*>::iterator it = held.Records.begin();
             it != held.Records.end(); ++it)
        {
            CRmLootPlayerMessage message(RM_MSG_LOOT_HOLDER_DOCKED, (*it)->ObjectID, dock->ShipID,
                                         dock->BaseID);
            SendImmediateMessage(&message, GetOwnerID());
        }
        return true;
    }

    // SYSTEM_UNLOADED {system}: the first alive critical loot, if in that system, is destroyed.
    if (!IsRmControllerEvent(event, Message::SYSTEM_UNLOADED))
        return false;

    unsigned int const* parms = static_cast<unsigned int const*>(controller->DataPtr);
    CRmRecordList alive = Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
    if (alive.Records.empty())
        return true;

    CRmSpawnRecord* const first = alive.Records.front();
    unsigned int system = 0;
    pub::SpaceObj::GetSystem(first->ObjectID, system);
    if (parms[0] == system)
        pub::SpaceObj::Destroy(first->ObjectID, DESTROY_VANISH);
    return true;
}

// =======================================================================================
// CRmRuntimeMachine
// =======================================================================================

float g_RmReturnToBattleTime = 30.0f;
float g_RmNpcLeashRange = 2000.0f;

// Helpers local to this file.
namespace
{
    // The countdown a runtime machine built outside single player sets g_RmReturnToBattleTime to.
    float s_RmReturnToBattleTimeMp = 45.0f;
    // The start radius of the empty-position search for every ship group after the first.
    float s_RmWaveSpawnDistance = 2625.0f;
    // The weapons random mission NPCs attack fighters with (the attack preference of ship
    // class 0), JobStruct::ATTACK_WEAPON_* flags.
    unsigned int s_RmNpcWeaponsVsFighters = pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS;

    const DecompExtended::EnumName RM_NPC_WEAPON_NAMES[] = {
        {"GUNS", pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUNS},
        {"GUIDED", pub::AI::Personality::JobStruct::ATTACK_WEAPON_GUIDED},
        {"UNGUIDED", pub::AI::Personality::JobStruct::ATTACK_WEAPON_UNGUIDED},
        {"TORPEDO", pub::AI::Personality::JobStruct::ATTACK_WEAPON_TORPEDO},
    };

    // The countdown also fails the mission at one second left, so it needs more than one second.
    const DecompExtended::Key RANDOM_MISSION_KEYS[] = {
        DecompExtended::Float("RandomMission", "return_to_battle_time_sp", &g_RmReturnToBattleTime,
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
        DecompExtended::Float("RandomMission", "npc_leash_range", &g_RmNpcLeashRange, 2000.0f,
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

    // The x87 squared distance of ResolveLine and OnSucceeded: the three differences kept in
    // extended precision, summed (x*x + z*z) + y*y.
    double RmDistanceSq(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return (dx * dx + dz * dz) + dy * dy;
    }
} // namespace

// The three sub-machines are added with CStateMachineGroup::AddStateMachine directly, so
// m_Machines does not list them.
// Retail: 0x06f89a00
CRmRuntimeMachine::CRmRuntimeMachine(CRmOffer* offer)
    : CRmMachineGroup(g_MessageRouter)
    , m_Mission(offer->Mission)
    , m_Offer(offer)
{
    if (!pub::SinglePlayer())
        g_RmReturnToBattleTime = s_RmReturnToBattleTimeMp;
    m_Solars = new CRmSolarMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Solars);
    m_Ships = new CRmShipMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Ships);
    m_Loot = new CRmLootMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Loot);
}

// The member destructors, then ~CRmMachineGroup.
// Retail: 0x06f89cc0
CRmRuntimeMachine::~CRmRuntimeMachine()
{
}

// Dispatch startup events but discard the individual handlers' return values.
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

// Prefer the first active objective with a system. Fall back to the offer's system.
// Retail: 0x06f89dc0
unsigned int CRmRuntimeMachine::GetSystemID()
{
    if (m_Objectives.IsEmpty())
        return m_Offer->MissionSystem->GetSystemID();
    unsigned int systemID = 0;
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

CRmSpawnRecord* CRmRuntimeMachine::FindSolarByName(FixedString<0x30> name)
{
    return m_Solars->Records.FindByName(name);
}

CRmSpawnRecord* CRmRuntimeMachine::FindShipByName(FixedString<0x30> name)
{
    return m_Ships->Records.FindByName(name);
}

// Speaker kinds RM_TARGET_BASE..RM_TARGET_FRIENDLY_SHIP, listener kinds
// RM_TARGET_PLAYER..RM_TARGET_PLAYERS_OUT_OF_SYSTEM.
// Retail: 0x06f89e90
bool CRmRuntimeMachine::ResolveLine(bool speaker, CRmLine* line, CContentPlayerState* player)
{
    if (speaker)
    {
        switch (line->SpeakerKind)
        {
        case RM_TARGET_BASE:
            line->Speaker = 0;
            line->CostumeID = m_Offer->McCostume;
            line->VoiceID = m_Offer->VoiceID;
            line->CaptionIDs = 0x32d7;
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
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->Records.Records.begin();
                 it != m_Ships->Records.Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->Kind == RM_SHIP_KIND_BIG)
                {
                    line->Speaker = (*it)->ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_DEFENSIVE_SHIP:
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->Records.Records.begin();
                 it != m_Ships->Records.Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->Kind == RM_SHIP_KIND_DEFENSIVE &&
                    (*it)->State == RM_RECORD_ALIVE)
                {
                    line->Speaker = (*it)->ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_FRIENDLY_SHIP:
            // Unordered skips.
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->Records.Records.begin();
                 it != m_Ships->Records.Records.end(); ++it)
            {
                if ((*it)->Attitude > 0.0f && (*it)->State == RM_RECORD_ALIVE)
                {
                    line->Speaker = (*it)->ObjectID;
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
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
            line->AddPlayerID((*it)->GetPlayerID());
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
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            if ((*it)->GetShipObject() == nullptr)
                continue;
            Vector other;
            (*it)->GetShipObject()->GetPosition(&other);
            double const distanceSq = RmDistanceSq(other, center);
            // Unordered is skipped by both kinds.
            bool const keep = line->TargetKind == RM_TARGET_PLAYERS_IN_RANGE
                                  ? distanceSq <= PLAYER_RANGE_SQ
                                  : distanceSq > PLAYER_RANGE_SQ;
            if (keep)
                line->AddPlayerID((*it)->GetPlayerID());
        }
        return true;
    }
    case RM_TARGET_PLAYERS_IN_SYSTEM:
    case RM_TARGET_PLAYERS_OUT_OF_SYSTEM:
    {
        // Every player is stepped past, like the range kinds above. The original advances the
        // index only past a player without a ship, so its loop never ends once a mission
        // player has one.
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        std::vector<CContentPlayerState*>::iterator it = players->begin();
        while (it != players->end())
        {
            if ((*it)->GetShipObject() == nullptr)
            {
                ++it;
                continue;
            }
            unsigned int const playerSystem = (*it)->GetSystemRecord()->GetSystemID();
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
bool CRmRuntimeMachine::CanSave()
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

// Over a copy of the mission's players.
// Retail: 0x06f8b160
void CRmRuntimeMachine::RefreshObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players.begin(); it != players.end();
         ++it)
    {
        unsigned int const machineSystem = GetSystemID();
        if ((*it)->GetSystemID() == machineSystem)
            UpdatePlayerObjectives((*it)->GetPlayerID());
    }
    m_ObjectivesChanged = false;
}

// Over a copy of the mission's players.
// Retail: 0x06f8b250
void CRmRuntimeMachine::SendPlaceholderObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players.begin(); it != players.end();
         ++it)
        m_Mission->GetOrCreatePlayer((*it)->GetPlayerID())->SendPlaceholderObjective();
}

// Replace only the mission's part of the list. Send changes only to players in this system.
// Retail: 0x06f8b330
void CRmRuntimeMachine::UpdatePlayerObjectives(unsigned int playerID)
{
    CMissionPlayer* player = m_Mission->GetOrCreatePlayer(playerID);
    if (player == nullptr)
        return;
    std::list<CMissionObjective*>& list = player->GetObjectives().GetMutableObjectives();

    // The machine's run starts after the first objective of a player without a ship and
    // after the path objectives; it ends at an NNOBJ_COUNT or NNOBJ_PATH objective.
    std::list<CMissionObjective*>::iterator first = list.begin();
    bool replaced = false;
    // On an empty list the iterator stays at end().
    if (player->PlayerState->GetShipObject() == nullptr && first != list.end())
        ++first;
    while (first != list.end() && (*first)->GetType() == NNOBJ_PATH)
        ++first;
    std::list<CMissionObjective*>::iterator last = first;
    while (last != list.end() && (*last)->GetType() != NNOBJ_COUNT &&
           (*last)->GetType() != NNOBJ_PATH)
        ++last;

    // The run is replaced by clones of the machine's objectives unless it already matches
    // them one by one (IsSame).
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

    // Only a player in this machine's system gets anything sent.
    CContentPlayerState* state = player->PlayerState;
    if (state->GetSystemRecord()->GetSystemID() != GetSystemID())
        return;

    bool pathChanged = false;
    if (state->GetShipObject() != nullptr && state->GetShipObject()->IsInTradeLane())
    {
        // Once per launch, a reached first path objective (within 1000 units) is dropped;
        // unordered skips.
        if (!player->IsTradelanePathChecked())
        {
            player->MarkTradelanePathChecked();
            if (!list.empty())
            {
                CMissionObjective* front = player->GetObjectives().GetFront();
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
        // A single path objective makes the objective after it carry flags 0x50.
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
                (*it)->Objective.Type |= 0x40 | OBJECTIVE_REQUEST_PENDING;
        }
    }

    bool countChanged = false;
    if (!pub::SinglePlayer())
        m_Mission->UpdatePlayerCountObjective(player, &countChanged);
    if (replaced || pathChanged || countChanged)
        player->SendObjectives();
}

// Route to the first objective. Without a target position, remove the leading path objectives.
// Retail: 0x06f8b620
bool CRmRuntimeMachine::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    MissionObjectiveList* list = &player->GetObjectives();
    Vector target;
    if (!m_ActiveObjectives.empty() && m_ActiveObjectives[0]->GetPosition(&target))
    {
        CRmObjective* const first = m_ActiveObjectives[0];
        std::list<NNPathLeg> legs;
        unsigned int systemID = GetSystemID();
        CSystemInfo* system = FindSystemInfo(&systemID);
        CContentPlayerState* state = player->PlayerState;
        Vector playerPosition;
        state->GetPosition(&playerPosition);
        // A player at the origin (every coordinate squared <= 1.0) gets no path; unordered
        // builds.
        bool const placed =
            !((double)playerPosition.x * playerPosition.x <= 1.0) ||
            !((double)playerPosition.y * playerPosition.y <= 1.0) ||
            !((double)playerPosition.z * playerPosition.z <= 1.0);
        if (placed)
        {
            float const range = 0.1f;
            Vector from;
            state->GetPosition(&from);
            BuildNNPath(system, &from, &target, &legs, 0x19, &range, 1);

            // A random one of the machine type's three "dock with the marked Trade Lane" texts.
            constexpr int PATH_TEXT_VARIANTS = 3;
            int ids = 0;
            RmMachineType const machineType = m_Offer->MachineType;
            if (machineType == RM_MACHINE_DESTROY_SOLARS)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + 0x3307;
            else if (machineType == RM_MACHINE_ASSASSINATE_SHIP)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + 0x3304;
            else if (machineType == RM_MACHINE_ASSASSINATE_SOLAR)
                ids = ((std::rand() * PATH_TEXT_VARIANTS) >> 15) + 0x330a;

            bool useDockedInsertPoint = false;
            if (state->GetShipObject() == nullptr && !list->IsEmpty())
                useDockedInsertPoint = true;
            std::list<CMissionObjective*>::iterator where = list->GetMutableObjectives().begin();

            // RM_OBJ_RETURN_LOOT: the first object found at the target, 0 when nothing was
            // found.
            unsigned int targetObjectID = 0;
            if (first->Key == RM_OBJ_RETURN_LOOT)
            {
                unsigned int scanSystem = system->GetSystemID();
                unsigned int const RM_SCAN_CAPACITY = 32;
                unsigned int buffer[RM_SCAN_CAPACITY] = {};
                unsigned int count = 0;
                pub::System::ScanObjects(scanSystem, buffer, RM_SCAN_CAPACITY, target, 0.0f,
                                         OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION |
                                         OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, count);
                targetObjectID = buffer[0];
            }
            int const firstType = state->GetShipObject() != nullptr
                                      ? 0x40 | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED
                                      : OBJECTIVE_STATE_NUMBERED;
            *changed = m_Mission->BuildPathObjectives(system, &legs, list, ids, IDS_BLANK, IDS_BLANK,
                                                     targetObjectID, firstType,
                                                     OBJECTIVE_STATE_NO_NUMBER,
                                                     OBJECTIVE_STATE_NUMBERED,
                                                     useDockedInsertPoint ? &where : nullptr);
        }
        return *changed;
    }

    // No target: the path objectives at the front are dropped.
    if (list->IsEmpty())
        return *changed;

    if (list->GetFrontType() == NNOBJ_PATH)
        *changed = true;
    while (!list->IsEmpty() && list->GetFrontType() == NNOBJ_PATH)
        list->PopFront();
    return *changed;
}

// The vector index stays valid across RebuildObjective (erase + insert at the same place, no
// reallocation).
// Retail: 0x06f8bac0
void CRmRuntimeMachine::OnPlayerJoined(unsigned int playerID)
{
    SetPlayerAttitudes(FindContentPlayerState(playerID));
    for (size_t index = 0; index < m_ActiveObjectives.size(); ++index)
    {
        CRmObjective* const objective = m_ActiveObjectives[index];
        if (objective->GetType() != RM_OBJECTIVE_KIND_TARGETS)
            continue;
        CRmObjectiveTargets* const targets = static_cast<CRmObjectiveTargets*>(objective);
        unsigned int systemID = 0;
        targets->GetSystemID(&systemID);
        Vector where;
        targets->GetPosition(&where);
        targets->SetTargets(&targets->GetIDs(), GetMissionPlayers(), systemID, where);
        RebuildObjective(targets->Key);
    }
    RefreshObjectives();
}

// Records with NO_ATTITUDE are skipped.
// Retail: 0x06f8b930
void CRmRuntimeMachine::SetPlayerAttitudes(CContentPlayerState* player)
{
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if (record->Attitude == NO_ATTITUDE)
            continue;
        int const playerRep = player->GetReputation();
        int const shipRep = record->NpcShip->GetReputation();
        pub::Reputation::SetAttitude(shipRep, playerRep, record->Attitude);
    }
    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
        if (record->Attitude == NO_ATTITUDE)
            continue;
        int const playerRep = player->GetReputation();
        pub::Reputation::SetAttitude(record->Reputation, playerRep, record->Attitude);
    }
}

// Retail: 0x06f92680
void CRmRuntimeMachine::SpawnSolars(std::list<RmSolarSpawn>* solars)
{
    for (std::list<RmSolarSpawn>::iterator it = solars->begin(); it != solars->end(); ++it)
        SpawnSolar(&*it);
}

// Allocate the solar's reputation before creation. Only a created solar enters the mission records.
// Retail: 0x06f926b0
bool CRmRuntimeMachine::SpawnSolar(RmSolarSpawn* solar)
{
    if (m_Offer->MissionSystem == nullptr)
        return false;
    bool created = false;

    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    MatrixSetIdentity(info.Orientation);
    info.VibeGroupID = -1;
    Costume solarCostume;
    CSystemInfo* system = FindSystemInfo(&solar->DestSys);
    std::strcpy(info.Nickname, solar->Nickname.Data);
    info.ControllerID = m_Mission->ControllerID;
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = system != nullptr ? system->GetSystemID() : 0;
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

    // The reputation is named by the killable solar's string (StringID + 0x507d0, the first
    // installation name).
    FmtStr name;
    name.BeginMadLib((unsigned int)(solar->Arch->StringID + 0x507d0));
    name.EndMadLib();
    {
        FmtStr empty;
        pub::Reputation::Alloc(info.VibeGroupID, name, empty);
    }

    CRmSolarRecord record;
    record.Name = solar->Nickname.Data;
    record.State = RM_RECORD_ALIVE;
    record.Loot = solar->Loot;
    record.Flags = (unsigned int)solar->ModeFlag;
    record.Attitude = solar->Attitude;
    record.SolarType = solar->SolarType;
    record.Reputation = info.VibeGroupID;
    record.Hostile = true;
    pub::Reputation::SetAffiliation(info.VibeGroupID, solar->Faction);

    if (pub::SpaceObj::CreateSolar(record.ObjectID, info) == 0)
    {
        pub::AI::CSetPersonalityParams op;
        op.StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
        op.DirectiveCallbackObject = nullptr;
        op.ContentCallbackObject = nullptr;
        if (solar->Pilot)
        {
            op.SetPersonality = 1;
            op.Value = solar->PilotPersonality;
        }
        pub::AI::SubmitState(record.ObjectID, &op);
        if ((solar->ModeFlag & RM_RECORD_FLAG_INVINCIBLE) != 0)
        {
            pub::SpaceObj::SetInvincible(record.ObjectID, true, solar->PlayerCanDamage,
                                         solar->MaxHPLoss);
        }
        if (!(record.Attitude == NO_ATTITUDE))
        {
            std::vector<CContentPlayerState*>* players = GetMissionPlayers();
            for (std::vector<CContentPlayerState*>::iterator it = players->begin();
                 it != players->end(); ++it)
            {
                int const playerRep = (*it)->GetReputation();
                pub::Reputation::SetAttitude(info.VibeGroupID, playerRep, record.Attitude);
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

    // Retry only if GetEmptyPos fails. Raise the starting point by lift and use the
    // second clearance. The second result is ignored.
    void RmFindSpawnPoint(RmShipGroup const* group, float startRadius, float clearance,
                          float secondClearance, float lift,
                          pub::SpaceObj::PosSelectionType selection, Vector* outPosition)
    {
        Transform base;
        RmSetIdentity(&base.rotation);
        base.translation = group->Position;
        unsigned int systemID = group->System->GetSystemID();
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

    // The stores into the copied JobStruct of SpawnShipGroup;
    // AttackPreferences gets four rows and the terminator class.
    void RmTuneShipJob(pub::AI::Personality::JobStruct* job)
    {
        using JobStruct = pub::AI::Personality::JobStruct;
        float const range = g_RmNpcLeashRange + g_RmNpcLeashRange;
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
} // namespace

// Ships launched from a dock (dockTarget != 0)
// get no record here and the result is false.
// Retail: 0x06f915a0
bool CRmRuntimeMachine::SpawnShipGroup(RmShipGroup* group, bool notFirst)
{
    bool spawnedFlag = false;
    std::list<CContentNpcShipParams> blocks;
    std::vector<CRmShipRecord> records;
    group->Spawned = true;
    if (!group->Ships.empty())
        records.reserve(group->Ships.size());

    // The point is not initialised, and need not be: GetEmptyPos fails only on a negative
    // radius / clearance or a selection type above 3, and every other exit writes the point.
    // The empty-position search of the first group (start radius, clearance, lift of the
    // second try) and of every later wave (clearance, clearance of the second try, lift).
    constexpr float FIRST_GROUP_SEARCH_RADIUS = 350.0f;
    constexpr float FIRST_GROUP_CLEARANCE = 50.0f;
    constexpr float FIRST_GROUP_LIFT = 250.0f;
    constexpr float WAVE_CLEARANCE = 1000.0f;
    constexpr float WAVE_SECOND_CLEARANCE = 250.0f;
    constexpr float WAVE_LIFT = 150.0f;
    Vector spawnPoint;
    if (!notFirst)
        RmFindSpawnPoint(group, FIRST_GROUP_SEARCH_RADIUS, FIRST_GROUP_CLEARANCE,
                         FIRST_GROUP_CLEARANCE, FIRST_GROUP_LIFT,
                         pub::SpaceObj::POS_SEL_3D_VOLUME, &spawnPoint);
    else
        RmFindSpawnPoint(group, s_RmWaveSpawnDistance, WAVE_CLEARANCE, WAVE_SECOND_CLEARANCE,
                         WAVE_LIFT, pub::SpaceObj::POS_SEL_XZ_PLANE, &spawnPoint);

    for (std::vector<CRmShipSpawn>::iterator ship = group->Ships.begin();
         ship != group->Ships.end(); ++ship)
    {
        blocks.push_back(CContentNpcShipParams());
        records.push_back(CRmShipRecord());
        CContentNpcShipParams* block = &blocks.back();
        CRmShipRecord* record = &records.back();

        // The name: the offer's target name on the target ship, a random name, or the [NPC]
        // block's.
        NpcNameParams name;
        if (ship->TargetName != nullptr)
        {
            name.First = ship->TargetName->First;
            name.Second = ship->TargetName->Second;
            name.Affiliation = ship->TargetName->Affiliation;
            name.Gender = ship->TargetName->Gender;
        }
        if (ship->TargetName != nullptr || ship->RandomName)
        {
            if (ship->TargetName == nullptr)
            {
                PickNpcNameGender(ship->Npc.Affiliation, &name);
                NpcNameRequest request;
                BuildNpcName(ship->Npc.Affiliation, &request, &name, true);
            }
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->ReputationHandle);
        }
        else
        {
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(&ship->Npc, &block->ReputationHandle);
        }

        block->Nickname = ship->Nickname.Data;
        ApplyNpcShipArchByID(block, &ship->Npc.NpcShipArch.ID, nullptr, nullptr);
        ApplyNpcShipFaction(ship->Npc.Affiliation, name.Gender, block);
        block->CreationType = NPC_CREATION_RANDOM_MISSION;
        block->Orientation = group->Orientation;
        block->ControllerID = m_Mission->ControllerID;
        block->LabelIDs = ship->LabelIDs;
        block->DockIndex = group->ArrivalDockIndex;
        block->Cargo.clear();
        for (std::vector<MissionShipCargo>::iterator cargo = ship->Cargo.begin();
             cargo != ship->Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.GoodID = cargo->GoodID;
            desc.Count = (unsigned int)cargo->Count;
            block->Cargo.push_back(desc);
        }
        block->Priority = ship->Priority;
        block->HitPoints = ship->HitPoints;

        record->Name = ship->Nickname.Data;
        record->State = RM_RECORD_ALIVE;
        record->Loot = ship->Loot;
        record->Group = group->Serial;
        record->Flags = (unsigned int)ship->TargetFlags;
        record->Attitude = group->Attitude;
        record->Kind = ship->ShipKind;
        record->Hostile = ship->Npc.Affiliation == m_Offer->HostileGroup;

        RefHandle<CObjListDirective> stayInRange;
        CreateObjListDirective(OBJLIST_STAY_IN_RANGE, &stayInRange.Pointer);
        static_cast<CObjListStayInRange*>(stayInRange.Pointer)
            ->SetSphere(&group->Position, g_RmNpcLeashRange);
        {
            CObjListDirective* const added = stayInRange.Pointer;
            block->Directives.Items.push_back(added);
            added->AddRef();
        }
        if (!(ship == group->Ships.begin()))
            continue;

        RefHandle<CObjListDirective> gotoGroup;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &gotoGroup.Pointer);
        CObjListGotoVec* const objListGotoVec = static_cast<CObjListGotoVec*>(gotoGroup.Pointer);
        // The first ship flies to within this range of the group's position.
        constexpr float GOTO_GROUP_RANGE = 500.0f;
        objListGotoVec->SetDestination(&group->Position, GOTO_GROUP_RANGE, -1.0f, 0, false, false);
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        CObjListDirective* const added = gotoGroup.Pointer;
        block->Directives.Items.push_back(added);
        added->AddRef();
    }

    // BuildRmShips builds a group only when formations.ini defines its formation.
    if (!group->Formation.IsEmpty())
    {
        Transform placement;
        MatrixSetIdentity(placement.rotation);
        placement.translation = spawnPoint;
        PlaceFormationBlocks(&blocks, FindFormation(&group->Formation.ID), &placement);
    }

    // The dock target: the solar of the group's name (not null-tested), else ArrivalObjID.
    unsigned int dockTarget = (unsigned int)group->ArrivalObjID;
    if (group->Name.Length != 0)
        dockTarget = m_Solars->Records.FindByName(group->Name)->ObjectID;
    std::list<CContentNpcShip*> created;
    group->System->CreateNpcShips(&blocks, dockTarget, &created);
    if (dockTarget != 0)
        return spawnedFlag;

    // Block i's ship goes with record i; the created list is walked without an end test.
    std::list<CContentNpcShip*>::iterator spawned = created.begin();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record, ++spawned)
    {
        CContentNpcShip* const npc = *spawned;
        record->ObjectID = npc->SpaceObjID;
        record->NpcShip = npc;
        pub::AI::Personality tuned = *npc->GetPersonality();
        RmTuneShipJob(&tuned.JobParams);
        pub::AI::CSetPersonalityParams op;
        op.SetPersonality = 1;
        op.Value = tuned;
        op.StateGraphID = pub::AI::GetStateGraphID(npc->SpaceObjID);
        pub::AI::SubmitState(npc->SpaceObjID, &op);
        m_Ships->Records.Records.push_back(new CRmShipRecord(*record));
    }

    // RM_ATTITUDE_HOSTILE is set both ways with every other alive ship of a different
    // attitude.
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record)
    {
        if (record->Attitude == NO_ATTITUDE)
            continue;
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
        {
            int const playerRep = (*player)->GetReputation();
            int const shipRep = record->NpcShip->GetReputation();
            pub::Reputation::SetAttitude(shipRep, playerRep, record->Attitude);
        }
        for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->Records.Records.begin();
             it != m_Ships->Records.Records.end(); ++it)
        {
            CRmSpawnRecord* const other = *it;
            if (other->State != RM_RECORD_ALIVE)
                continue;
            if (other->ObjectID == record->ObjectID)
                continue;
            if (other->Attitude == record->Attitude)
                continue;
            {
                int const otherRep = other->NpcShip->GetReputation();
                int const shipRep = record->NpcShip->GetReputation();
                pub::Reputation::SetAttitude(shipRep, otherRep, RM_ATTITUDE_HOSTILE);
            }
            {
                int const shipRep = record->NpcShip->GetReputation();
                int const otherRep = other->NpcShip->GetReputation();
                pub::Reputation::SetAttitude(otherRep, shipRep, RM_ATTITUDE_HOSTILE);
            }
        }
    }
    spawnedFlag = true;
    return spawnedFlag;
}

// Only a critical loot (RM_LOOT_CRITICAL) gets a record and a message; every loot is created
// (a relative one only when its parent object exists).
// Retail: 0x06f90f60
bool CRmRuntimeMachine::SpawnLoot(RmLootSpawn* loot)
{
    CSystemInfo* system = m_Offer->MissionSystem;
    if (system == nullptr)
        return false;
    pub::SpaceObj::LootInfo* info = &loot->Info;
    info->SystemID = system->GetSystemID();
    if (loot->Kind == RM_LOOT_CRITICAL)
        info->Mission = true;
    if (loot->CriticalLoot != nullptr)
        info->NameID = (unsigned int)(loot->CriticalLoot->Name + 0x50bb8);
    if (loot->RelPos)
    {
        unsigned int const parent = info->OwnerObjID;
        if ((parent & ID_VALUE_MASK) != 0)
        {
            Vector parentPosition;
            Matrix parentOrientation;
            pub::SpaceObj::GetLocation(parent, parentPosition, parentOrientation);
            Vector linear;
            Vector angular;
            pub::SpaceObj::GetMotion(parent, linear, angular);
            info->Position.x = parentPosition.x + loot->RelPosOffset.x;
            info->Position.y = parentPosition.y + loot->RelPosOffset.y;
            info->Position.z = parentPosition.z + loot->RelPosOffset.z;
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
    record.HolderID = 0;
    record.CargoSlot = SUBOBJ_ID_NONE;
    record.GoodID = 0;
    if (loot->Kind != RM_LOOT_CRITICAL)
        return true;

    record.Flags = RM_RECORD_FLAG_TARGET;
    if (loot->CriticalLootMode != RM_CRITICAL_LOOT_DESTROY)
        pub::SpaceObj::SetInvincible2(record.ObjectID, false, true, 1.0f);
    m_Loot->Records.Records.push_back(new CRmLootRecord(record));
    CRmLootMessage message(RM_MSG_CRITICAL_LOOT_SPAWNED, record.ObjectID, 0);
    m_Loot->SendToOwner(&message);
    return true;
}

// Use the destroyed object as the parent for every relative loot position.
// Retail: 0x06f90f20
void CRmRuntimeMachine::SpawnRecordLoot(CRmSpawnRecord* record)
{
    for (std::vector<RmLootSpawn>::iterator it = record->Loot.begin(); it != record->Loot.end();
         ++it)
    {
        it->Info.OwnerObjID = record->ObjectID;
        SpawnLoot(&*it);
    }
}

// Keep the source objective alongside its built mission objective and refresh the players immediately.
// Retail: 0x06f8ade0
void CRmRuntimeMachine::AddObjective(int key, CRmObjective* objective)
{
    objective->Key = key;
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.push_back(objective);
    m_Objectives.PushBack(built);
    m_ObjectivesChanged = true;
    RefreshObjectives();
}

// The m_Objectives node at the index of where, one further when a path objective is anywhere
// in the list.
std::list<CMissionObjective*>::iterator CRmRuntimeMachine::ObjectiveListPosition(
    std::vector<CRmObjective*>::iterator where)
{
    int offset = 0;
    for (std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
         it != m_Objectives.GetObjectives().end(); ++it)
    {
        if ((*it)->GetType() == NNOBJ_PATH)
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

// The list position is taken before the objective is built.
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
    m_ObjectivesChanged = true;
    RefreshObjectives();
}

// Replace the built objective at the same index, reusing its source.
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

// Remove the built objective and detach its source, which is not freed.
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
    m_ObjectivesChanged = true;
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

// =======================================================================================
// CRmVignetteMachine
// =======================================================================================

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

// Remove population exclusions, release surviving ships and solars, then clear loot and marks.
// Retail: 0x06f8a820
void CRmVignetteMachine::Shutdown()
{
    // The population exclusion spheres (RM_AREA_RANGE) of the mission's system.
    CSystemInfo const* const system = m_VignetteOffer->MissionSystem;
    unsigned int const systemID = system != nullptr ? system->GetSystemID() : 0;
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

    // A ship that is not a formation wingman also gets a GUIDE_TYPE_WANDER guide.
    // The life, in seconds, the released ships keep while no player is near.
    constexpr float RELEASED_SHIP_LONGEVITY = 24.0f;
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    pub::AI::CSetZoneBehaviorParams zoneParams;
    zoneParams.ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE;
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->NpcShip;
        ship->Longevity = RELEASED_SHIP_LONGEVITY;
        pub::AI::SubmitState(ship->SpaceObjID, &zoneParams);
        if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
        {
            CGuideDesc desc(GUIDE_TYPE_WANDER, ship);
            ship->SetGuideFromDesc(&desc, true);
        }
    }

    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
        m_VignetteOffer->MissionSystem->SetObjectFlag((*it)->ObjectID, true);

    CRmRecordList lootList =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (record->Kind == RM_LOOT_CRITICAL)
            pub::SpaceObj::Destroy(record->ObjectID, DESTROY_VANISH);
        else
            pub::SpaceObj::SetInvincible(record->ObjectID, false, true, 0.0f);
    }

    UnmarkObjects(GetMissionPlayers());
}

// Set the mission area timer for ships within RM_AREA_RANGE and broadcast the reward.
// Retail: 0x06f8bb80
void CRmVignetteMachine::OnSucceeded()
{
    // The seconds the players in the mission area keep PLAYER_FLAG_MISSION_AREA.
    constexpr float MISSION_AREA_SECONDS = 120.0f;
    FmtStr* text = m_VignetteOffer->RewardText.Build(this);
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players->begin(); it != players->end();
         ++it)
    {
        CContentPlayerState* const player = *it;
        // Only strictly closer players; unordered is far.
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
    unsigned int const firstPlayer = (*players->begin())->GetPlayerID();
    pub::Player::DisplayMissionMessage(firstPlayer, *text, MISSION_MSG_RANDOM_SUCCESS,
                                       true);
}

// Clear marks for the supplied players. Remove held mission cargo from all holders.
// Retail: 0x06f8ab10
void CRmVignetteMachine::UnmarkObjects(std::vector<CContentPlayerState*> const* players)
{
    CRmRecordList shipList = m_Ships->Query(RM_SHIP_KIND_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->NpcShip;
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), ship->SpaceObjID, MARK_OBJ_UNMARK);
    }
    CRmRecordList solarList = m_Solars->Query(RM_SOLAR_NONE, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), (*it)->ObjectID, MARK_OBJ_UNMARK);
    }
    CRmRecordList lootList =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), (*it)->ObjectID, MARK_OBJ_UNMARK);
    }
    // The held critical loot (RM_RECORD_TRACTORED) leaves its holder's cargo; the query is
    // assigned into the loot list above.
    lootList.Records =
        m_Loot->Query(RM_CRITICAL_LOOT_NONE, RM_LOOT_NONE, 0, RM_RECORD_TRACTORED, 0).Records;
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);
    }
}

// CRmVignetteMachine::OnStateEvent and its helpers: RandomMissionVignette.cpp.

// All three supported offer types run the same vignette machine.
// Retail: 0x06f890f0
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out)
{
    CRmRuntimeMachine* machine = nullptr;
    if (offer->MachineType > 0 && offer->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        machine = new CRmVignetteMachine(static_cast<CRmVignetteOffer*>(offer));
    *out = machine;
    return machine != nullptr;
}

// Return borrowed loot records. Each zero argument leaves that field unrestricted.
// Retail: 0x06f877c0
CRmRecordList CRmLootMachine::Query(RmCriticalLootMode criticalLootMode, RmLootKind kind,
                                   unsigned int parentID, RmRecordState state, unsigned int holderID)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = Records.Records.begin();
         it != Records.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (parentID != 0 && record->ParentID != parentID)
            continue;
        if (holderID != 0 && record->HolderID != holderID)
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
