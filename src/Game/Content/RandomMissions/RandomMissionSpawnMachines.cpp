// The sub-machines that watch the solars, ships and loot of a random mission, their records and
// the messages they send. Declared in RandomMissionMachine.h.
//
// Retail: Content.dll.

#include "RandomMissionMachine.h"

#include "RandomMissionEvents.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObject.h"
#include "NPCs/ContentSpaceObj.h"
#include "NPCs/ContentNpcShip.h"
#include "RandomMissionObject.h"
#include "Universe/SystemInfo.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"

using pub::Controller::Message;
using pub::Controller::ReadMessage;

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
CRmSpawnGroupMessage::CRmSpawnGroupMessage(unsigned int groupSerial)
    : CStateMachineMessage(RM_MSG_SPAWN_GROUP)
    , GroupSerial(groupSerial)
{
}

// Retail: 0x06f87d40
CStateMachineMessage* CRmSpawnGroupMessage::Clone() const
{
    return new CRmSpawnGroupMessage(*this);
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
    ObjectDestroyedMessage const* const destroyedObject = RmRecordOf<Message::OBJECT_DESTROYED>(event);
    if (destroyedObject == nullptr)
        return false;
    CRmSpawnRecord* record = Records.FindByID(destroyedObject->ObjID);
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
    ObjectDestroyedMessage const* const destroyedObject = RmRecordOf<Message::OBJECT_DESTROYED>(event);
    if (destroyedObject == nullptr)
        return false;
    CRmShipRecord* record = static_cast<CRmShipRecord*>(Records.FindByID(destroyedObject->ObjID));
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
    switch ((Message)controller->MessageID)
    {
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(ReadMessage<Message::OBJECT_DESTROYED>(controller->DataPtr));
        return true;
    case Message::LOOT_ACQUIRED:
        OnLootAcquired(ReadMessage<Message::LOOT_ACQUIRED>(controller->DataPtr));
        return true;
    case Message::DOCK_EVENT:
        OnDockEvent(ReadMessage<Message::DOCK_EVENT>(controller->DataPtr));
        return true;
    case Message::SYSTEM_UNLOADED:
        OnSystemUnloaded(ReadMessage<Message::SYSTEM_UNLOADED>(controller->DataPtr));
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
    info.HitPtsScale =
        (float)((double)RandomUnit() * DROP_HIT_POINTS_SCALE_SPREAD + MIN_DROP_HIT_POINTS_SCALE);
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

// Destroys the critical loot that is left when the first piece is in the unloaded system.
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
