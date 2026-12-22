// CClientImpl's senders for the server packets: each IClient::SendServer* call
// creates a packet, fills it from the arguments and pushes it to the client.
//
// The class is declared in ClientImpl.h; the packet codecs are in RemoteCommon.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include "ClientImpl.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "../RemoteCommon/ServerChannelCodecs20To3F.h"
#include "../RemoteCommon/ServerChannelCodecs40To5B.h"
#include "RPC/IClientArgs.h"
#include "Server/CharacterSet.h"
#include "Server/CreateInfo.h"
#include "Common/Reputation.h"
#include "Decomp/BitCast.h"
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <list>
#include <new>

// Helpers local to this file.
namespace
{

// Sends a PacketType that carries a copy of the data. A blob that cannot be copied (memory
// exhausted) is not sent.
template<typename PacketType>
void SendBlob(CClientImpl* self, unsigned int clientID, const unsigned char* data, unsigned int size)
{
    PacketType* packet = new PacketType;
    if (!packet->SetData(data, size))
    {
        packet->Release();
        return;
    }
    self->PushToClient(clientID, packet);
}

} // namespace

void CClientImpl::SendServerLoginResponse(unsigned int clientID, const unsigned char& status)
{
    // An accepted login is also noted, which opens the connection to every client packet type
    // (CRemoteClientProxy::OnReceive).
    if (status == LOGIN_ACCEPTED)
        RemoteClientMarkLoginAccepted(clientID);
    SendPacket<CLoginResponsePacket>(clientID, status);
}

void CClientImpl::SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID)
{
    SendPacket<CSetShipArchPacket>(clientID, shipArchID);
}

// ===== SERVER 0x01..0x1f =====
// Every sender creates its packet, fills the payload and hands the packet to PushToClient. A
// failed allocation of a record or block the sender allocates itself (memory exhausted)
// releases the packet and sends nothing. A block a RemoteCommon setter or copy cannot allocate
// is left out of the packet, which is then sent without it. The client id is never in the
// payload.

// Walks the null-terminated MetaList and converts and appends every record. A null entry
// appends the previous entry's record again, so that record ships twice. A null entry before
// the first record is skipped.
// Retail: 0x06b35350
void CClientImpl::SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters)
{
    CDAPCharacterInfo* packet = new CDAPCharacterInfo;
    const CharacterSet* source = &characters;
    const CharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CharacterSet::CharacterInfo>* node = source->Characters.GetHead();
         node != nullptr; node = node->Next)
    {
        const CharacterSet::CharacterInfo* info = node->Data;
        if (info == nullptr)
        {
            info = previous;
            if (info == nullptr) continue;
        }
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        if (record == nullptr)
        {
            packet->Release();
            return;
        }
        record->FillFromInfo(info);
        packet->Records.push_back(record);
        previous = info;
    }
    packet->SaveFailureCount = source->SaveFailureCount;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34660
void CClientImpl::SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage)
{
    CDAPDamageSpaceObj* packet = new CDAPDamageSpaceObj;
    packet->ObjectID = objectID;
    packet->Damage = damage;
    PushToClient(clientID, packet);
}

// The double is copied bit for bit.
// Retail: 0x06b35af0
void CClientImpl::SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info)
{
    CServerCharSelectVerifiedPacket* packet = new CServerCharSelectVerifiedPacket;
    packet->RepInstance = (unsigned int)info.VibeHandle;
    BitCopy(packet->Time, info.ServerTime);
    PushToClient(clientID, packet);
}

// Retail: 0x06b34120
void CClientImpl::SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID)
{
    SendPacket<CServerSetStartRoomPacket>(clientID, baseID, roomID);
}

// Retail: 0x06b34c00
void CClientImpl::SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info)
{
    CServerDestroyObjectPacket* packet = new CServerDestroyObjectPacket;
    packet->ObjectID = info.ObjectID;
    packet->DestroyType = (unsigned char)info.DestroyType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35230
void CClientImpl::SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info)
{
    CServerActivateObjectPacket* packet = new CServerActivateObjectPacket;
    packet->ObjectID = info.ObjectID;
    packet->ActivateParam = info.ActivateParam;
    packet->Activate = info.Activate;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36450
void CClientImpl::SendServerLand(unsigned int clientID, const ServerLandInfo& info)
{
    SendPacket<CServerLandPacket>(clientID, info.ShipID, info.DockID, info.BaseID);
}

// Position and orientation are copied bit for bit.
// Retail: 0x06b35b40
void CClientImpl::SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info)
{
    CServerLaunchPacket* packet = new CServerLaunchPacket;
    packet->ShipID = info.ShipID;
    packet->LaunchObjID = info.LaunchObjID;
    packet->LaunchPosIndex = info.LaunchPosIndex;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    PushToClient(clientID, packet);
}

// GF list senders 0x0e..0x1f.

// Retail: 0x06b34170
void CClientImpl::SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key)
{
    SendPacket<CServerGFDestroyCharacterPacket>(clientID, roomID, key);
}

// Retail: 0x06b34210
void CClientImpl::SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID)
{
    SendPacket<CServerGFCompleteCharListPacket>(clientID, roomID);
}

// Retail: 0x06b34250
void CClientImpl::SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFScriptBehaviorPacket>(this, clientID, data, size);
}

// Retail: 0x06b342a0
void CClientImpl::SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID)
{
    SendPacket<CServerGFDestroyScriptBehaviorPacket>(clientID, roomID, behaviorID);
}

// Retail: 0x06b342f0
void CClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID)
{
    SendPacket<CServerGFCompleteScriptBehaviorListPacket>(clientID, roomID);
}

// Retail: 0x06b34330
void CClientImpl::SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateAmbientScriptPacket>(this, clientID, data, size);
}

// Retail: 0x06b34380
void CClientImpl::SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key)
{
    SendPacket<CServerGFDestroyAmbientScriptPacket>(clientID, roomID, key);
}

// Retail: 0x06b343d0
void CClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID)
{
    SendPacket<CServerGFCompleteAmbientScriptListPacket>(clientID, roomID);
}

// Retail: 0x06b34410
void CClientImpl::SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key)
{
    SendPacket<CServerGFDestroyMissionComputerPacket>(clientID, baseID, key);
}

// Retail: 0x06b34460
void CClientImpl::SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateMissionComputerPacket>(this, clientID, data, size);
}

// Retail: 0x06b344b0
void CClientImpl::SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID)
{
    SendPacket<CServerGFCompleteMissionComputerListPacket>(clientID, baseID);
}

// Retail: 0x06b34580
void CClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key)
{
    SendPacket<CServerGFDestroyNewsBroadcastPacket>(clientID, baseID, key);
}

// Retail: 0x06b345d0
void CClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateNewsBroadcastPacket>(this, clientID, data, size);
}

// Retail: 0x06b34620
void CClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID)
{
    SendPacket<CServerGFCompleteNewsBroadcastListPacket>(clientID, baseID);
}

// Copies name into a new block. DisplayName stays null when the block cannot be allocated
// (memory exhausted); SendServerCreateShip then sends nothing.
// Retail: 0x06b3f970
void CServerCreateShipPacket::SetDisplayName(const wchar_t* name)
{
    if (name == nullptr) return;
    DisplayNameLength = (int)std::wcslen(name);
    DisplayName = static_cast<wchar_t*>(::operator new(
        (unsigned int)DisplayNameLength * sizeof(wchar_t) + sizeof(wchar_t), std::nothrow));
    if (DisplayName == nullptr) return;
    std::wcscpy(DisplayName, name);
}

// Floats are copied bit for bit. Outside single player the vibe's display name ships when it is
// non-empty, else its two FmtStr names flattened (the result of Flatten ignored); then the vibe's
// affiliation and its attitude towards info.VibeOtherGroupID.
// Retail: 0x06b34ed0
void CClientImpl::SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info)
{
    CServerCreateShipPacket* packet = new CServerCreateShipPacket;
    RPCServerCreateObjectFill(&info, &packet->Object);
    packet->UsingTradelane = info.UsingTradelane;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->GroupNameID = (unsigned short)info.GroupNameID;
    packet->ReputationRank = (unsigned char)info.ReputationRank;
    BitCopy(packet->Throttle, info.Throttle);
    BitCopy(packet->Velocity, info.Velocity);
    BitCopy(packet->AngularVelocity, info.AngularVelocity);
    packet->MarkedBy = info.MarkedBy;
    packet->GroupID = (unsigned short)info.GroupID;
    if (!SinglePlayer())
    {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(packet->Object.VibeGroupID, nameA, nameB, displayName);
        if (displayName != nullptr && std::wcslen(displayName) != 0)
        {
            packet->SetDisplayName(displayName);
            if (packet->DisplayName == nullptr)
            {
                packet->Release();
                return;
            }
        }
        else
        {
            if (!RPCFlattenFmtStr(nameA, packet->NameASize, packet->NameA))
            {
                packet->Release();
                return;
            }
            if (!RPCFlattenFmtStr(nameB, packet->NameBSize, packet->NameB))
            {
                packet->Release();
                return;
            }
        }
        Reputation::Vibe::GetAffiliation(packet->Object.VibeGroupID, packet->Affiliation,
            false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeGroupID, info.VibeOtherGroupID,
            packet->Attitude);
    }
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x20..0x3f =====
// Same sender shape as above.

// Include mounted items as well as cargo in the equipment list.
// Retail: 0x06b33ef0
void CClientImpl::SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment)
{
    CServerSetEquipmentPacket* packet = new CServerSetEquipmentPacket;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&equipment, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// Same body as SendServerSetEquipment; only the packet type differs.
// Retail: 0x06b33f80
void CClientImpl::SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo)
{
    CServerSetCargoPacket* packet = new CServerSetCargoPacket;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// Only external equipment carries a hardpoint name.
// Retail: 0x06b34010
void CClientImpl::SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item)
{
    CServerSetAddItemPacket* packet = new CServerSetAddItemPacket;
    packet->ArchID = item.ArchID;
    packet->ID = item.ID;
    packet->Health = item.Health;
    packet->Count = item.Count;
    packet->Equipped = item.Equipped;
    packet->Mission = item.Mission; // raw byte, not a bool test
    packet->AddResult = (unsigned int)addResult;
    if (!item.IsInternal())
    {
        packet->SetHardpoint(item.Hardpoint.Value,
            (unsigned int)std::strlen(item.Hardpoint.Value));
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b36700
void CClientImpl::SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                                     const ServerMissionObjectiveStateInfo& info)
{
    CServerSetMissionObjectiveStatePacket* packet = new CServerSetMissionObjectiveStatePacket;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    packet->State = (unsigned short)info.State;
    PushToClient(clientID, packet);
}

// Only the object and the name go on the wire; the position and the camera mode do not.
// Retail: 0x06b36500
void CClientImpl::SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info)
{
    CServerRequestSpaceScriptPacket* packet = new CServerRequestSpaceScriptPacket;
    packet->ObjectID = info.ObjectID;
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name));
    PushToClient(clientID, packet);
}

// Retail: 0x06b36850
void CClientImpl::SendServerReplaceMissionObjective(const unsigned int& clientID,
                                                    const ServerReplaceMissionObjectiveInfo& info)
{
    CServerReplaceMissionObjectivePacket* packet = new CServerReplaceMissionObjectivePacket;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    if (!RPCFlattenFmtStr(info.Text, packet->TextSize, packet->TextData))
    {
        packet->Release();
        return;
    }
    PushToClient(clientID, packet);
}

// One record per entry; a record whose text block cannot be allocated is freed before the
// packet is released.
// Retail: 0x06b36ae0
void CClientImpl::SendServerSetMissionObjectives(const unsigned int& clientID,
                                                 const ServerSetMissionObjectivesInfo& info)
{
    CServerSetMissionObjectivesPacket* packet = new CServerSetMissionObjectivesPacket;
    packet->MissionID = info.MissionID;
    packet->MissionType = info.MissionType;
    if (!RPCFlattenFmtStr(info.Title, packet->Title.Size, packet->Title.Data))
    {
        packet->Release();
        return;
    }
    if (!RPCFlattenFmtStr(info.Description, packet->Description.Size, packet->Description.Data))
    {
        packet->Release();
        return;
    }
    for (unsigned int index = 0; index < info.Count; ++index)
    {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record == nullptr)
        {
            packet->Release();
            return;
        }
        const ServerMissionObjectiveEntry& entry = info.Entries[index];
        record->State = (unsigned char)entry.State;
        if (!RPCFlattenFmtStr(entry.Text, record->Size, record->Data))
        {
            ::operator delete(record);
            packet->Release();
            return;
        }
        packet->PushObjective(record);
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b340c0
void CClientImpl::SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count)
{
    SendPacket<CServerSetRemoveItemPacket>(clientID, itemID, (unsigned int)count, (unsigned int)removeResult);
}

// Retail: 0x06b341c0
void CClientImpl::SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateCharPacket>(this, clientID, data, size);
}

// Retail: 0x06b344f0
void CClientImpl::SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFMissionVendorAcceptancePacket>(this, clientID, data, size);
}

// The position is copied bit for bit.
// Retail: 0x06b35e20
void CClientImpl::SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info)
{
    CServerExplodeAsteroidMinePacket* packet = new CServerExplodeAsteroidMinePacket;
    packet->MineID = info.MineID;
    BitCopy(packet->Position, info.Offset);
    PushToClient(clientID, packet);
}

// Position and orientation are copied bit for bit.
// Retail: 0x06b36370
void CClientImpl::SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info)
{
    CServerSystemSwitchInPacket* packet = new CServerSystemSwitchInPacket;
    packet->ShipID = info.ShipID;
    packet->JumpObjTypeBits = info.JumpObjTypeBits;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b346b0
void CClientImpl::SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info)
{
    CServerItemTractoredPacket* packet = new CServerItemTractoredPacket;
    packet->LootID = info.LootID;
    packet->ShipID = info.ShipID;
    packet->TractorEquipID = info.TractorEquipID;
    packet->UnitsTaken = info.UnitsTaken;
    PushToClient(clientID, packet);
}

// Retail: 0x06b37aa0
void CClientImpl::SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info)
{
    CServerRepairObjectPacket* packet = new CServerRepairObjectPacket;
    packet->EquipID = info.EquipID;
    packet->ObjectID = info.ObjectID;
    packet->Points = (int)info.Points;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36320
void CClientImpl::SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info)
{
    SendPacket<CServerSystemSwitchOutPacket>(clientID, info.ShipID, info.GateID);
}

// Retail: 0x06b35bf0
void CClientImpl::SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID)
{
    CServerRequestCreateShipRespPacket* packet = new CServerRequestCreateShipRespPacket;
    packet->ShipID = shipID;
    packet->Success = (unsigned char)success;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34a30
void CClientImpl::SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info)
{
    CServerAdjustAttitudePacket* packet = new CServerAdjustAttitudePacket;
    packet->VibeHandle = info.VibeHandle;
    packet->Attitude = info.Attitude;
    PushToClient(clientID, packet);
}

// Floats are copied bit for bit.
// Retail: 0x06b361f0
void CClientImpl::SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info)
{
    CServerCreateGuidedPacket* packet = new CServerCreateGuidedPacket;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    packet->TargetID = info.TargetID;
    packet->TargetSubObjID = info.TargetSubObjID;
    packet->ObjID = info.ObjID;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    PushToClient(clientID, packet);
}

// Floats are copied bit for bit.
// Retail: 0x06b35d30
void CClientImpl::SendServerCreateCounter(const unsigned int& clientID, const ServerCreateProjectileInfo& info)
{
    CServerCreateCounterPacket* packet = new CServerCreateCounterPacket;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->ObjID = info.ObjID;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    BitCopy(packet->Velocity, info.Velocity);
    BitCopy(packet->AngularVelocity, info.AngularVelocity);
    PushToClient(clientID, packet);
}

// Retail: 0x06b36cd0
void CClientImpl::SendServerSetCash(const unsigned int& clientID, int cash)
{
    SendPacket<CServerSetCashPacket>(clientID, (unsigned int)cash);
}

// Retail: 0x06b36d10
void CClientImpl::SendServerSetNumKills(const unsigned int& clientID, int numKills)
{
    SendPacket<CServerSetNumKillsPacket>(clientID, (unsigned int)numKills);
}

// Retail: 0x06b36d50
void CClientImpl::SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses)
{
    SendPacket<CServerSetMissionSuccessesPacket>(clientID, (unsigned int)numSuccesses);
}

// Retail: 0x06b35ef0
void CClientImpl::SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID)
{
    SendPacket<CServerScanNotifyPacket>(clientID, scannerID, goodID);
}

// One record per item, its floats copied bit for bit. The record's orientation takes the
// item's w, y, x, z (x and y swapped).
// Retail: 0x06b365a0
void CClientImpl::SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info)
{
    CServerCreateLootPacket* packet = new CServerCreateLootPacket;
    const ServerCreateLootRequest* request = &info;
    packet->OwnerID = request->OwnerID;
    packet->Kind = (unsigned char)request->Kind;
    const ServerLootDesc* desc = request->Items;
    RPCServerLootRecord record;
    std::memset(&record, 0, sizeof(record));
    record.Orientation.w = 1.0f;
    for (unsigned int left = request->Count; left != 0; --left, ++desc)
    {
        record.LootID = desc->LootID;
        record.ContentsNickname = desc->ContentsNickname;
        BitCopy(record.ContentsHitPts, desc->ContentsHitPts);
        record.Units = (unsigned short)desc->Units;
        record.ContainerNickname = desc->ContainerNickname;
        BitCopy(record.HitPts, desc->HitPts);
        record.NameOverride = desc->NameOverride;
        BitCopy(record.Position, desc->Position);
        BitCopy(record.Velocity, desc->Velocity);
        BitCopy(record.Orientation.w, desc->Orientation.w);
        BitCopy(record.Orientation.x, desc->Orientation.y);
        BitCopy(record.Orientation.y, desc->Orientation.x);
        BitCopy(record.Orientation.z, desc->Orientation.z);
        record.MarkedBy = desc->MarkedBy;
        record.Temporary = desc->Temporary;
        packet->AddLoot(record);
    }
    PushToClient(clientID, packet);
}

// Floats are copied bit for bit.
// Retail: 0x06b35c40
void CClientImpl::SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info)
{
    CServerCreateMinePacket* packet = new CServerCreateMinePacket;
    packet->ObjID = info.ObjID;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    BitCopy(packet->Velocity, info.Velocity);
    BitCopy(packet->AngularVelocity, info.AngularVelocity);
    packet->OwnerPlayer = info.OwnerPlayer;
    PushToClient(clientID, packet);
}

// The relations are gathered in a local list, deep-copied into the packet and freed after the
// send; a relation whose copy cannot be allocated (memory exhausted) is left out, and a
// display name that cannot be allocated is left out of the packet.
// Retail: 0x06b34830
void CClientImpl::SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info)
{
    CServerSetReputationPacket* packet = new CServerSetReputationPacket;
    packet->Target = (unsigned int)info.VibeHandle;
    packet->Affiliation = info.Affiliation;
    if (!RPCFlattenFmtStr(info.NameA, packet->NameA.Size, packet->NameA.Data))
    {
        packet->Release();
        return;
    }
    if (!RPCFlattenFmtStr(info.NameB, packet->NameB.Size, packet->NameB.Data))
    {
        packet->Release();
        return;
    }
    packet->SetDisplayName(info.DisplayName,
        (unsigned int)std::wcslen(info.DisplayName));
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.RelationCount; ++index)
    {
        ::Reputation::Relation* copy = new (std::nothrow) ::Reputation::Relation;
        if (copy == nullptr)
            continue;
        copy->GroupID = info.Relations[index].GroupID;
        BitCopy(copy->Feeling, info.Relations[index].Feeling);
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(packet->Relations, local);
    BitCopy(packet->Attitude, info.Attitude);
    PushToClient(clientID, packet);
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it)
    {
        delete *it;
    }
}

// The name is set with its terminating zero; the relation list is built as in
// SendServerSetReputation.
// Retail: 0x06b36080
void CClientImpl::SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info)
{
    CServerSetGroupFeelingsPacket* packet = new CServerSetGroupFeelingsPacket;
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name) + 1);
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.RelationCount; ++index)
    {
        ::Reputation::Relation* copy = new (std::nothrow) ::Reputation::Relation;
        if (copy == nullptr)
            continue;
        copy->GroupID = info.Relations[index].GroupID;
        BitCopy(copy->Feeling, info.Relations[index].Feeling);
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(packet->Relations, local);
    PushToClient(clientID, packet);
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it)
    {
        delete *it;
    }
}

// The equipment handle takes only the unequipped items.
// Retail: 0x06b37b00
void CClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char flag)
{
    CServerRemoteObjectCargoUpdatePacket* packet = new CServerRemoteObjectCargoUpdatePacket;
    packet->Flag = flag;
    packet->ObjectID = objectID;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, false);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x20..0x3f =====

// ===== SERVER 0x40..0x5b =====
// Same sender shape as above.

// Retail: 0x06b33e70
void CClientImpl::SendServerSetHullStatus(unsigned int clientID, float hullStatus)
{
    SendPacket<CSetHullStatusPacket>(clientID, hullStatus);
}

// Retail: 0x06b34540
void CClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason)
{
    SendPacket<CServerGFMissionVendorWhyEmptyPacket>(clientID, (unsigned char)reason);
}

// Retail: 0x06b362c0
void CClientImpl::SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                            unsigned short targetSubObjID)
{
    CServerSetGuidedTargetPacket* packet = new CServerSetGuidedTargetPacket;
    packet->GuidedID = guidedID;
    packet->TargetID = targetID;
    packet->TargetSubObjID = targetSubObjID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34710
void CClientImpl::SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info)
{
    CServerUseItemPacket* packet = new CServerUseItemPacket;
    packet->ObjectID = info.ObjectID;
    packet->EquipID = info.EquipID;
    packet->Count = info.Count;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34bc0
void CClientImpl::SendServerSendNNMessage(unsigned int clientID, unsigned int messageID)
{
    SendPacket<CServerSendNNMessagePacket>(clientID, messageID);
}

// Retail: 0x06b36a20
void CClientImpl::SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message)
{
    CServerSetMissionMessagePacket* packet = new CServerSetMissionMessagePacket;
    if (!RPCFlattenFmtStr(message.Text, packet->TextSize, packet->TextData))
    {
        packet->Release();
        return;
    }
    packet->Type = message.Type;
    PushToClient(clientID, packet);
}

// The client echoes this mission ID in MissionSaveB.
// Retail: 0x06b36760
void CClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID)
{
    SendPacket<CServerMissionSaveAPacket>(clientID, missionID);
}

// Retail: 0x06b367a0
void CClientImpl::SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, MarkObjMode markType)
{
    CServerMarkObjPacket* packet = new CServerMarkObjPacket;
    packet->ObjectID = objectID;
    packet->MarkType = (unsigned char)markType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b367f0
void CClientImpl::SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                                     const PayloadServerCfgInterfaceNotification& info)
{
    CServerCfgInterfaceNotificationPacket* packet = new CServerCfgInterfaceNotificationPacket;
    packet->NotifType = info.NotifType;
    packet->Param = info.Param;
    packet->Enable = info.Enable;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36d90
void CClientImpl::SendServerSetMissionFailures(const unsigned int& clientID, int numFailures)
{
    SendPacket<CServerSetMissionFailuresPacket>(clientID, (unsigned int)numFailures);
}

// Retail: 0x06b364a0
void CClientImpl::SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                            int response, int extra)
{
    CServerRequestReturnedPacket* packet = new CServerRequestReturnedPacket;
    packet->ObjectID = shipID;
    packet->RequestType = (unsigned char)requestType;
    packet->Response = (unsigned char)response;
    packet->DockPort = (unsigned char)extra;
    PushToClient(clientID, packet);
}

// Retail: 0x06b37bb0
void CClientImpl::SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                              const EquipDesc& item)
{
    CServerObjectCargoUpdatePacket* packet = new CServerObjectCargoUpdatePacket;
    packet->ObjectID = objectID;
    packet->EquipID = item.ID;
    packet->ArchID = item.ArchID;
    packet->Count = (unsigned short)item.Count;
    packet->Status = item.Health;
    packet->Mission = item.Mission;
    PushToClient(clientID, packet);
}

// The two floats are copied bit for bit.
// Retail: 0x06b37c30
void CClientImpl::SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info)
{
    CServerBurnFusePacket* packet = new CServerBurnFusePacket;
    packet->SourceID = info.SourceID;
    packet->ObjectID = info.ObjectID;
    packet->FuseID = info.FuseID;
    packet->SubObjID = info.SubObjID;
    BitCopy(packet->AtT, info.AtT);
    BitCopy(packet->Lifetime, info.Lifetime);
    packet->Lit = info.Lit;
    PushToClient(clientID, packet);
}

// Every float is copied bit for bit.
// Retail: 0x06b36950
void CClientImpl::SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info)
{
    CServerSetCameraPacket* packet = new CServerSetCameraPacket;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orient);
    BitCopy(packet->Fov, info.Fov);
    BitCopy(packet->Aspect, info.Aspect);
    PushToClient(clientID, packet);
}

// The packet has no payload.
// Retail: 0x06b369e0
void CClientImpl::SendServerRevertCamera(const unsigned int& clientID)
{
    PushToClient(clientID, new CServerRevertCameraPacket);
}

// Retail: 0x06b36910
void CClientImpl::SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID)
{
    SendPacket<CServerSetStoryCuePacket>(clientID, cueID);
}

// The offset is copied bit for bit.
// Retail: 0x06b380c0
void CClientImpl::SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset)
{
    CServerFormationUpdatePacket* packet = new CServerFormationUpdatePacket;
    packet->LeaderID = leaderID;
    BitCopy(packet->Offset, offset);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38120
void CClientImpl::SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                     float fade)
{
    CServerSetMusicPacket* packet = new CServerSetMusicPacket;
    packet->SpaceMusic = spaceMusic;
    packet->DangerMusic = dangerMusic;
    packet->BattleMusic = battleMusic;
    packet->OverrideMusic = overrideMusic;
    packet->NoLoop = (unsigned char)flag;
    packet->Fade = fade;
    PushToClient(clientID, packet);
}

// The packet has no payload.
// Retail: 0x06b381a0
void CClientImpl::SendServerCancelMusic(unsigned int clientID)
{
    PushToClient(clientID, new CServerCancelMusicPacket);
}

// Retail: 0x06b381d0
void CClientImpl::SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID)
{
    SendPacket<CServerPlaySoundEffectPacket>(clientID, soundID);
}

// hint must not be null. Its serialized data goes to the packet with its kind, and back to
// CBaseHint::CleanUp before the send.
// Retail: 0x06b35e80
void CClientImpl::SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint)
{
    CServerLoadHintPacket* packet = new CServerLoadHintPacket;
    unsigned char* serialized = nullptr;
    const unsigned int serializedSize = hint->Serialize(&serialized);
    packet->SetData(serialized, serializedSize);
    packet->Kind = hint->GetKind();
    hint->CleanUp(serialized);
    PushToClient(clientID, packet);
}

// Copied field by field; padding bytes are not copied.
// Retail: 0x06b35f40
void CClientImpl::SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info)
{
    CServerSetDirectivePacket* packet = new CServerSetDirectivePacket;
    packet->SetDirective(info);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37fc0
void CClientImpl::SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                          bool alreadyPresent)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_ENTRY;
    packet->AlreadyPresent = (unsigned char)alreadyPresent;
    packet->SetEntry(name, playerID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38020
void CClientImpl::SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_DROP;
    packet->SetEntry(nullptr, playerID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38070
void CClientImpl::SendServerPlayerListClear(unsigned int clientID)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_CLEAR;
    packet->SetEntry(nullptr, 0);
    PushToClient(clientID, packet);
}

// Retail: 0x06b33eb0
void CClientImpl::SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups)
{
    CServerSetCollisionGroupsPacket* packet = new CServerSetCollisionGroupsPacket;
    packet->SetGroups(groups);
    PushToClient(clientID, packet);
}

// The accessory ids are copied from the costume, at most as many as the costume holds, and the
// packet carries that bounded count (the original copies the costume's count unbounded, past
// both arrays). A comm with texts whose TextIDs block cannot be allocated (memory exhausted) is
// not sent.
// Retail: 0x06b34a80
void CClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip)
{
    CServerSendCommPacket* packet = new CServerSendCommPacket;
    packet->SenderID = senderID;
    packet->ReceiverID = receiverID;
    packet->VoiceID = voiceID;
    packet->Body.PartIDs[COSTUME_HEAD] = commCostume.PartIDs[COSTUME_HEAD];
    packet->Body.PartIDs[COSTUME_BODY] = commCostume.PartIDs[COSTUME_BODY];
    packet->Body.PartIDs[COSTUME_LEFT_HAND] = commCostume.PartIDs[COSTUME_LEFT_HAND];
    packet->Body.PartIDs[COSTUME_RIGHT_HAND] = commCostume.PartIDs[COSTUME_RIGHT_HAND];
    // The costume and the packet have the same number of accessory slots; a negative
    // (high-bit) count gives none.
    unsigned int accessoryCount = commCostume.AccessoryCount;
    if ((int)accessoryCount < 0)
        accessoryCount = 0;
    else if (accessoryCount > COSTUME_ACCESSORY_CAPACITY)
        accessoryCount = COSTUME_ACCESSORY_CAPACITY;
    packet->Body.AccessoryCount = accessoryCount;
    for (unsigned int index = 0; index < accessoryCount; ++index)
    {
        packet->Body.AccessoryIDs[index] = commCostume.AccessoryIDs[index];
    }
    packet->CaptionIDs = captionIDs;
    packet->TextIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)textCount * sizeof(unsigned int), std::nothrow));
    if (packet->TextIDs == nullptr && textCount > 0)
    {
        packet->Release();
        return;
    }
    packet->TextCount = (signed char)textCount;
    for (int index = 0; index < textCount; ++index)
    {
        packet->TextIDs[index] = textIDs[index];
    }
    packet->PermutationIDs = permutationIDs;
    packet->Duration = duration;
    packet->ReceiverIsOwnShip = (unsigned char)receiverIsOwnShip;
    PushToClient(clientID, packet);
}

// The eight FLPACKET_SERVER_MISCOBJUPDATE senders; each fills its fields through the packet's
// setters.

// Retail: 0x06b37cb0
void CClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetObjectID(objectID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37d50
void CClientImpl::SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetMission(missionID, missionSetBy);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37ef0
void CClientImpl::SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetText(motd);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37d00
void CClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                     unsigned int affiliation)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetObjectID(objectID);
    packet->SetAffiliation(affiliation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37da0
void CClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetRank((unsigned short)rank);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37e50
void CClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37ea0
void CClientImpl::SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetSystemID(systemID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37df0
void CClientImpl::SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end(); ++it)
    {
        packet->AddID(*it);
    }
    PushToClient(clientID, packet);
}

// Outside single player the vibe's affiliation, its attitude and its two flattened names are
// added.
// Retail: 0x06b34c50
void CClientImpl::SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info)
{
    CServerCreateSolarPacket* packet = new CServerCreateSolarPacket;
    RPCServerCreateObjectFill(&info, &packet->Object);
    packet->Destructible = info.Destructible;
    packet->MarkedBy = info.MarkedBy;
    if (!SinglePlayer())
    {
        Reputation::Vibe::GetAffiliation(packet->Object.VibeGroupID, packet->Affiliation, false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeGroupID, info.VibeOtherGroupID,
            packet->Attitude);
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(packet->Object.VibeGroupID, nameA, nameB, displayName);
        if (!RPCFlattenFmtStr(nameA, packet->NameASize, packet->NameA))
        {
            packet->Release();
            return;
        }
        if (!RPCFlattenFmtStr(nameB, packet->NameBSize, packet->NameB))
        {
            packet->Release();
            return;
        }
    }
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x40..0x5b =====
