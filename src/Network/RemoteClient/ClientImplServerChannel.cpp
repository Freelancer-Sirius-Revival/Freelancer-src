// CClientImpl: the senders of the server packets. Each method fills a packet with its arguments
// and pushes it to the client.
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
#include <utility>

// Helpers local to this file.
namespace
{

// The packet gets a copy of data. Without memory for it nothing is sent.
template<typename PacketType>
void SendBlob(CClientImpl* self, GameClientID clientID, const unsigned char* data, unsigned int size)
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

void CClientImpl::SendServerLoginResponse(GameClientID clientID, const unsigned char& status)
{
    // From now on the client may send every client packet (CRemoteClientProxy::OnReceive).
    if (status == LOGIN_ACCEPTED)
        RemoteClientMarkLoginAccepted(clientID);
    SendPacket<CLoginResponsePacket>(clientID, status);
}

void CClientImpl::SendServerSetShipArch(GameClientID clientID, GameArchetypeID shipArchID)
{
    SendPacket<CSetShipArchPacket>(clientID, shipArchID);
}

// Without memory for a flattened text or a blob nothing is sent. Any other block that cannot be
// allocated is left out of the packet.

// A null entry sends the entry before it again; null entries at the start are left out.
// Retail: 0x06b35350
void CClientImpl::SendServerCharacterInfo(GameClientID clientID, const CharacterSet& characters)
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
        packet->Records.emplace_back().FillFromInfo(info);
        previous = info;
    }
    packet->SaveFailureCount = source->SaveFailureCount;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34660
void CClientImpl::SendServerDamageObject(GameClientID clientID, WorldObjectID objectID, const DamageList& damage)
{
    CDAPDamageSpaceObj* packet = new CDAPDamageSpaceObj;
    packet->ObjectID = objectID;
    packet->Damage = damage;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35af0
void CClientImpl::SendServerCharSelectVerified(GameClientID clientID, const ServerCharSelectVerifiedInfo& info)
{
    CServerCharSelectVerifiedPacket* packet = new CServerCharSelectVerifiedPacket;
    packet->RepInstance = (unsigned int)info.VibeHandle;
    BitCopy(packet->Time, info.ServerTime);
    PushToClient(clientID, packet);
}

// Retail: 0x06b34120
void CClientImpl::SendServerSetStartRoom(GameClientID clientID, UniverseBaseID baseID, BaseRoomID roomID)
{
    SendPacket<CServerSetStartRoomPacket>(clientID, (unsigned int)baseID, (unsigned int)roomID);
}

// Retail: 0x06b34c00
void CClientImpl::SendServerDestroyObject(GameClientID clientID, const ServerDestroyObjectInfo& info)
{
    CServerDestroyObjectPacket* packet = new CServerDestroyObjectPacket;
    packet->ObjectID = info.ObjectID;
    packet->DestroyType = (unsigned char)info.DestroyType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35230
void CClientImpl::SendServerActivateObject(GameClientID clientID, const PayloadServerActivateObject& info)
{
    CServerActivateObjectPacket* packet = new CServerActivateObjectPacket;
    packet->ObjectID = info.ObjectID;
    packet->ActivateParam = info.ActivateParam;
    packet->Activate = info.Activate;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36450
void CClientImpl::SendServerLand(GameClientID clientID, const ServerLandInfo& info)
{
    SendPacket<CServerLandPacket>(clientID, (unsigned int)info.ShipID, (unsigned int)info.DockID, (unsigned int)info.BaseID);
}

// Retail: 0x06b35b40
void CClientImpl::SendServerLaunch(GameClientID clientID, const ServerLaunchInfo& info)
{
    CServerLaunchPacket* packet = new CServerLaunchPacket;
    packet->ShipID = info.ShipID;
    packet->LaunchObjID = info.LaunchObjID;
    packet->LaunchPosIndex = info.LaunchPosIndex;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b34170
void CClientImpl::SendServerGFDestroyCharacter(GameClientID clientID, BaseRoomID roomID, unsigned int key)
{
    SendPacket<CServerGFDestroyCharacterPacket>(clientID, (unsigned int)roomID, key);
}

// Retail: 0x06b34210
void CClientImpl::SendServerGFCompleteCharList(GameClientID clientID, BaseRoomID roomID)
{
    SendPacket<CServerGFCompleteCharListPacket>(clientID, roomID);
}

// Retail: 0x06b34250
void CClientImpl::SendServerGFScriptBehavior(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFScriptBehaviorPacket>(this, clientID, data, size);
}

// Retail: 0x06b342a0
void CClientImpl::SendServerGFDestroyScriptBehavior(GameClientID clientID, BaseRoomID roomID, unsigned int behaviorID)
{
    SendPacket<CServerGFDestroyScriptBehaviorPacket>(clientID, (unsigned int)roomID, behaviorID);
}

// Retail: 0x06b342f0
void CClientImpl::SendServerGFCompleteScriptBehaviorList(GameClientID clientID, BaseRoomID roomID)
{
    SendPacket<CServerGFCompleteScriptBehaviorListPacket>(clientID, roomID);
}

// Retail: 0x06b34330
void CClientImpl::SendServerGFUpdateAmbientScript(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateAmbientScriptPacket>(this, clientID, data, size);
}

// Retail: 0x06b34380
void CClientImpl::SendServerGFDestroyAmbientScript(GameClientID clientID, BaseRoomID roomID, unsigned int key)
{
    SendPacket<CServerGFDestroyAmbientScriptPacket>(clientID, (unsigned int)roomID, key);
}

// Retail: 0x06b343d0
void CClientImpl::SendServerGFCompleteAmbientScriptList(GameClientID clientID, BaseRoomID roomID)
{
    SendPacket<CServerGFCompleteAmbientScriptListPacket>(clientID, roomID);
}

// Retail: 0x06b34410
void CClientImpl::SendServerGFDestroyMissionComputer(GameClientID clientID, UniverseBaseID baseID, unsigned int key)
{
    SendPacket<CServerGFDestroyMissionComputerPacket>(clientID, (unsigned int)baseID, key);
}

// Retail: 0x06b34460
void CClientImpl::SendServerGFUpdateMissionComputer(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateMissionComputerPacket>(this, clientID, data, size);
}

// Retail: 0x06b344b0
void CClientImpl::SendServerGFCompleteMissionComputerList(GameClientID clientID, UniverseBaseID baseID)
{
    SendPacket<CServerGFCompleteMissionComputerListPacket>(clientID, baseID);
}

// Retail: 0x06b34580
void CClientImpl::SendServerGFDestroyNewsBroadcast(GameClientID clientID, UniverseBaseID baseID, unsigned int key)
{
    SendPacket<CServerGFDestroyNewsBroadcastPacket>(clientID, (unsigned int)baseID, key);
}

// Retail: 0x06b345d0
void CClientImpl::SendServerGFUpdateNewsBroadcast(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateNewsBroadcastPacket>(this, clientID, data, size);
}

// Retail: 0x06b34620
void CClientImpl::SendServerGFCompleteNewsBroadcastList(GameClientID clientID, UniverseBaseID baseID)
{
    SendPacket<CServerGFCompleteNewsBroadcastListPacket>(clientID, baseID);
}

// Without memory DisplayName stays null; SendServerCreateShip then sends nothing.
// Retail: 0x06b3f970
void CServerCreateShipPacket::SetDisplayName(const wchar_t* name)
{
    if (name == nullptr) return;
    DisplayNameLength = (int)std::wcslen(name);
    RPCWireCopyBlock(DisplayName, name, (unsigned int)DisplayNameLength + 1);
}

// Names and reputation are sent only in multiplayer. A display name takes the place of the two
// FmtStr names.
// Retail: 0x06b34ed0
void CClientImpl::SendServerCreateShip(GameClientID clientID, const CShipCreateInfo& info)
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
        Reputation::Vibe::GetName(packet->Object.VibeHandle, nameA, nameB, displayName);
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
            if (!packet->NameA.Set(nameA) || !packet->NameB.Set(nameB))
            {
                packet->Release();
                return;
            }
        }
        Reputation::Vibe::GetAffiliation(packet->Object.VibeHandle, packet->Affiliation,
            false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeHandle, info.PlayerVibeHandle,
            packet->Attitude);
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b33ef0
void CClientImpl::SendServerSetEquipment(GameClientID clientID, const EquipDescVector& equipment)
{
    CServerSetEquipmentPacket* packet = new CServerSetEquipmentPacket;
    RPCServerEquipRecordsFromVector(&equipment, packet->Equipment, true);
    PushToClient(clientID, packet);
}

// Retail: 0x06b33f80
void CClientImpl::SendServerSetCargo(GameClientID clientID, const EquipDescVector& cargo)
{
    CServerSetCargoPacket* packet = new CServerSetCargoPacket;
    RPCServerEquipRecordsFromVector(&cargo, packet->Equipment, true);
    PushToClient(clientID, packet);
}

// Internal equipment is sent without a hardpoint name.
// Retail: 0x06b34010
void CClientImpl::SendServerSetAddItem(GameClientID clientID, int addResult, const EquipDesc& item)
{
    CServerSetAddItemPacket* packet = new CServerSetAddItemPacket;
    packet->ArchID = item.ArchID;
    packet->ID = item.ID;
    packet->Health = item.Health;
    packet->Count = item.Count;
    packet->Equipped = item.Equipped;
    packet->Mission = item.Mission; // as it is, not made 0 or 1
    packet->AddResult = (unsigned int)addResult;
    if (!item.IsInternal())
    {
        packet->SetHardpoint(item.Hardpoint.Value,
            (unsigned int)std::strlen(item.Hardpoint.Value));
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b36700
void CClientImpl::SendServerSetMissionObjectiveState(GameClientID clientID,
                                                     const ServerMissionObjectiveStateInfo& info)
{
    CServerSetMissionObjectiveStatePacket* packet = new CServerSetMissionObjectiveStatePacket;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    packet->State = (unsigned short)info.State;
    PushToClient(clientID, packet);
}

// The position and the camera mode are not sent.
// Retail: 0x06b36500
void CClientImpl::SendServerRequestSpaceScript(GameClientID clientID, const ServerRequestSpaceScriptInfo& info)
{
    CServerRequestSpaceScriptPacket* packet = new CServerRequestSpaceScriptPacket;
    packet->ObjectID = info.ObjectID;
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name));
    PushToClient(clientID, packet);
}

// Retail: 0x06b36850
void CClientImpl::SendServerReplaceMissionObjective(GameClientID clientID,
                                                    const ServerReplaceMissionObjectiveInfo& info)
{
    CServerReplaceMissionObjectivePacket* packet = new CServerReplaceMissionObjectivePacket;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    if (!packet->Text.Set(info.Text))
    {
        packet->Release();
        return;
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b36ae0
void CClientImpl::SendServerSetMissionObjectives(GameClientID clientID,
                                                 const ServerSetMissionObjectivesInfo& info)
{
    CServerSetMissionObjectivesPacket* packet = new CServerSetMissionObjectivesPacket;
    packet->MissionID = info.MissionID;
    packet->MissionType = info.MissionType;
    if (!packet->Title.Set(info.Title) || !packet->Description.Set(info.Description))
    {
        packet->Release();
        return;
    }
    for (unsigned int index = 0; index < info.Count; ++index)
    {
        RPCServerMissionObjectiveRecord record;
        const ServerMissionObjectiveEntry& entry = info.Entries[index];
        record.State = (unsigned char)entry.State;
        if (!record.Text.Set(entry.Text))
        {
            packet->Release();
            return;
        }
        packet->PushObjective(std::move(record));
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b340c0
void CClientImpl::SendServerSetRemoveItem(GameClientID clientID, int removeResult, unsigned short itemID, int count)
{
    SendPacket<CServerSetRemoveItemPacket>(clientID, itemID, (unsigned int)count, (unsigned int)removeResult);
}

// Retail: 0x06b341c0
void CClientImpl::SendServerGFUpdateChar(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFUpdateCharPacket>(this, clientID, data, size);
}

// Retail: 0x06b344f0
void CClientImpl::SendServerGFMissionVendorAcceptance(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    SendBlob<CServerGFMissionVendorAcceptancePacket>(this, clientID, data, size);
}

// Retail: 0x06b35e20
void CClientImpl::SendServerExplodeAsteroidMine(GameClientID clientID, const MineExplosion& info)
{
    CServerExplodeAsteroidMinePacket* packet = new CServerExplodeAsteroidMinePacket;
    packet->MineID = info.MineID;
    BitCopy(packet->Position, info.Offset);
    PushToClient(clientID, packet);
}

// Retail: 0x06b36370
void CClientImpl::SendServerSystemSwitchIn(GameClientID clientID, const PayloadServerSystemSwitchIn& info)
{
    CServerSystemSwitchInPacket* packet = new CServerSystemSwitchInPacket;
    packet->ShipID = info.ShipID;
    packet->JumpObjTypeBits = info.JumpObjTypeBits;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orientation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b346b0
void CClientImpl::SendServerItemTractored(GameClientID clientID, const PayloadServerItemTractored& info)
{
    CServerItemTractoredPacket* packet = new CServerItemTractoredPacket;
    packet->LootID = info.LootID;
    packet->ShipID = info.ShipID;
    packet->TractorEquipID = info.TractorEquipID;
    packet->UnitsTaken = info.UnitsTaken;
    PushToClient(clientID, packet);
}

// Retail: 0x06b37aa0
void CClientImpl::SendServerRepairObject(GameClientID clientID, const ServerRepairObjectInfo& info)
{
    CServerRepairObjectPacket* packet = new CServerRepairObjectPacket;
    packet->EquipID = info.EquipID;
    packet->ObjectID = info.ObjectID;
    packet->Points = (int)info.Points;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36320
void CClientImpl::SendServerSystemSwitchOut(GameClientID clientID, const ServerSystemSwitchOutInfo& info)
{
    SendPacket<CServerSystemSwitchOutPacket>(clientID, (unsigned int)info.ShipID, (unsigned int)info.GateID);
}

// Retail: 0x06b35bf0
void CClientImpl::SendServerRequestCreateShipResp(GameClientID clientID, bool success, WorldObjectID shipID)
{
    CServerRequestCreateShipRespPacket* packet = new CServerRequestCreateShipRespPacket;
    packet->ShipID = shipID;
    packet->Success = (unsigned char)success;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34a30
void CClientImpl::SendServerAdjustAttitude(GameClientID clientID, const PayloadServerAdjustAttitude& info)
{
    CServerAdjustAttitudePacket* packet = new CServerAdjustAttitudePacket;
    packet->VibeHandle = info.VibeHandle;
    packet->Attitude = info.Attitude;
    PushToClient(clientID, packet);
}

// Retail: 0x06b361f0
void CClientImpl::SendServerCreateGuided(GameClientID clientID, const ServerCreateGuidedInfo& info)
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

// Retail: 0x06b35d30
void CClientImpl::SendServerCreateCounter(GameClientID clientID, const ServerCreateProjectileInfo& info)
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
void CClientImpl::SendServerSetCash(GameClientID clientID, int cash)
{
    SendPacket<CServerSetCashPacket>(clientID, (unsigned int)cash);
}

// Retail: 0x06b36d10
void CClientImpl::SendServerSetNumKills(GameClientID clientID, int numKills)
{
    SendPacket<CServerSetNumKillsPacket>(clientID, (unsigned int)numKills);
}

// Retail: 0x06b36d50
void CClientImpl::SendServerSetMissionSuccesses(GameClientID clientID, int numSuccesses)
{
    SendPacket<CServerSetMissionSuccessesPacket>(clientID, (unsigned int)numSuccesses);
}

// Retail: 0x06b35ef0
void CClientImpl::SendServerScanNotify(GameClientID clientID, WorldObjectID scannerID, TradeGoodID goodID)
{
    SendPacket<CServerScanNotifyPacket>(clientID, (unsigned int)scannerID, (unsigned int)goodID);
}

// X and Y of the orientation are exchanged in the packet.
// Retail: 0x06b365a0
void CClientImpl::SendServerCreateLoot(GameClientID clientID, const ServerCreateLootRequest& info)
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

// Retail: 0x06b35c40
void CClientImpl::SendServerCreateMine(GameClientID clientID, const ServerCreateProjectileInfo& info)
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

// Without memory for the display name the packet is sent without it.
// Retail: 0x06b34830
void CClientImpl::SendServerSetReputation(GameClientID clientID, const ServerSetReputationInfo& info)
{
    CServerSetReputationPacket* packet = new CServerSetReputationPacket;
    packet->Target = (unsigned int)info.VibeHandle;
    packet->Affiliation = info.Affiliation;
    if (!packet->NameA.Set(info.NameA) || !packet->NameB.Set(info.NameB))
    {
        packet->Release();
        return;
    }
    packet->SetDisplayName(info.DisplayName,
        (unsigned int)std::wcslen(info.DisplayName));
    packet->Relations.assign(info.Relations, info.Relations + info.RelationCount);
    BitCopy(packet->Attitude, info.Attitude);
    PushToClient(clientID, packet);
}

// The name is sent with its terminator.
// Retail: 0x06b36080
void CClientImpl::SendServerSetGroupFeelings(GameClientID clientID, const ServerSetGroupFeelingsInfo& info)
{
    CServerSetGroupFeelingsPacket* packet = new CServerSetGroupFeelingsPacket;
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name) + 1);
    packet->Relations.assign(info.Relations, info.Relations + info.RelationCount);
    PushToClient(clientID, packet);
}

// Only the items that are not equipped are sent.
// Retail: 0x06b37b00
void CClientImpl::SendServerRemoteObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                                    const EquipDescVector& cargo, unsigned char flag)
{
    CServerRemoteObjectCargoUpdatePacket* packet = new CServerRemoteObjectCargoUpdatePacket;
    packet->Flag = flag;
    packet->ObjectID = objectID;
    RPCServerEquipRecordsFromVector(&cargo, packet->Equipment, false);
    PushToClient(clientID, packet);
}

// Retail: 0x06b33e70
void CClientImpl::SendServerSetHullStatus(GameClientID clientID, float hullStatus)
{
    SendPacket<CSetHullStatusPacket>(clientID, hullStatus);
}

// Retail: 0x06b34540
void CClientImpl::SendServerGFMissionVendorWhyEmpty(GameClientID clientID, unsigned int reason)
{
    SendPacket<CServerGFMissionVendorWhyEmptyPacket>(clientID, (unsigned char)reason);
}

// Retail: 0x06b362c0
void CClientImpl::SendServerSetGuidedTarget(GameClientID clientID, WorldObjectID guidedID, WorldObjectID targetID,
                                            unsigned short targetSubObjID)
{
    CServerSetGuidedTargetPacket* packet = new CServerSetGuidedTargetPacket;
    packet->GuidedID = guidedID;
    packet->TargetID = targetID;
    packet->TargetSubObjID = targetSubObjID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34710
void CClientImpl::SendServerUseItem(GameClientID clientID, const PayloadServerUseItem& info)
{
    CServerUseItemPacket* packet = new CServerUseItemPacket;
    packet->ObjectID = info.ObjectID;
    packet->EquipID = info.EquipID;
    packet->Count = info.Count;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34bc0
void CClientImpl::SendServerSendNNMessage(GameClientID clientID, unsigned int messageID)
{
    SendPacket<CServerSendNNMessagePacket>(clientID, messageID);
}

// Retail: 0x06b36a20
void CClientImpl::SendServerSetMissionMessage(GameClientID clientID, const SetMissionMessageInfo& message)
{
    CServerSetMissionMessagePacket* packet = new CServerSetMissionMessagePacket;
    if (!packet->Text.Set(message.Text))
    {
        packet->Release();
        return;
    }
    packet->Type = message.Type;
    PushToClient(clientID, packet);
}

// The client answers with this missionID in MissionSaveB.
// Retail: 0x06b36760
void CClientImpl::SendServerMissionSaveA(GameClientID clientID, unsigned long missionID)
{
    SendPacket<CServerMissionSaveAPacket>(clientID, missionID);
}

// Retail: 0x06b367a0
void CClientImpl::SendServerMarkObj(GameClientID clientID, WorldObjectID objectID, MarkObjMode markType)
{
    CServerMarkObjPacket* packet = new CServerMarkObjPacket;
    packet->ObjectID = objectID;
    packet->MarkType = (unsigned char)markType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b367f0
void CClientImpl::SendServerCfgInterfaceNotification(GameClientID clientID,
                                                     const PayloadServerCfgInterfaceNotification& info)
{
    CServerCfgInterfaceNotificationPacket* packet = new CServerCfgInterfaceNotificationPacket;
    packet->NotifType = info.NotifType;
    packet->Param = info.Param;
    packet->Enable = info.Enable;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36d90
void CClientImpl::SendServerSetMissionFailures(GameClientID clientID, int numFailures)
{
    SendPacket<CServerSetMissionFailuresPacket>(clientID, (unsigned int)numFailures);
}

// Retail: 0x06b364a0
void CClientImpl::SendServerRequestReturned(GameClientID clientID, WorldObjectID shipID, int requestType,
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
void CClientImpl::SendServerObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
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

// Retail: 0x06b37c30
void CClientImpl::SendServerBurnFuse(GameClientID clientID, const ServerBurnFuseInfo& info)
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

// Retail: 0x06b36950
void CClientImpl::SendServerSetCamera(GameClientID clientID, const PayloadServerSetCamera& info)
{
    CServerSetCameraPacket* packet = new CServerSetCameraPacket;
    BitCopy(packet->Position, info.Position);
    BitCopy(packet->Orientation, info.Orient);
    BitCopy(packet->Fov, info.Fov);
    BitCopy(packet->Aspect, info.Aspect);
    PushToClient(clientID, packet);
}

// Retail: 0x06b369e0
void CClientImpl::SendServerRevertCamera(GameClientID clientID)
{
    PushToClient(clientID, new CServerRevertCameraPacket);
}

// Retail: 0x06b36910
void CClientImpl::SendServerSetStoryCue(GameClientID clientID, const unsigned int& cueID)
{
    SendPacket<CServerSetStoryCuePacket>(clientID, cueID);
}

// Retail: 0x06b380c0
void CClientImpl::SendServerFormationUpdate(GameClientID clientID, WorldObjectID leaderID, const Vector& offset)
{
    CServerFormationUpdatePacket* packet = new CServerFormationUpdatePacket;
    packet->LeaderID = leaderID;
    BitCopy(packet->Offset, offset);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38120
void CClientImpl::SendServerSetMusic(GameClientID clientID, unsigned int spaceMusic, unsigned int dangerMusic,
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

// Retail: 0x06b381a0
void CClientImpl::SendServerCancelMusic(GameClientID clientID)
{
    PushToClient(clientID, new CServerCancelMusicPacket);
}

// Retail: 0x06b381d0
void CClientImpl::SendServerPlaySoundEffect(GameClientID clientID, unsigned int soundID)
{
    SendPacket<CServerPlaySoundEffectPacket>(clientID, soundID);
}

// hint must not be null.
// Retail: 0x06b35e80
void CClientImpl::SendServerLoadHint(GameClientID clientID, CBaseHint* hint)
{
    CServerLoadHintPacket* packet = new CServerLoadHintPacket;
    unsigned char* serialized = nullptr;
    const unsigned int serializedSize = hint->Serialize(&serialized);
    packet->SetData(serialized, serializedSize);
    packet->Kind = hint->GetKind();
    hint->CleanUp(serialized);
    PushToClient(clientID, packet);
}

// Field by field, so that no padding bytes are sent.
// Retail: 0x06b35f40
void CClientImpl::SendServerSetDirective(GameClientID clientID, const PayloadServerSetDirective& info)
{
    CServerSetDirectivePacket* packet = new CServerSetDirectivePacket;
    packet->SetDirective(info);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37fc0
void CClientImpl::SendServerPlayerListAdd(GameClientID clientID, const wchar_t* name, GameClientID playerID,
                                          bool alreadyPresent)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_ENTRY;
    packet->AlreadyPresent = (unsigned char)alreadyPresent;
    packet->SetEntry(name, playerID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38020
void CClientImpl::SendServerPlayerListRemove(GameClientID clientID, GameClientID playerID)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_DROP;
    packet->SetEntry(nullptr, playerID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38070
void CClientImpl::SendServerPlayerListClear(GameClientID clientID)
{
    CServerPlayerListPacket* packet = new CServerPlayerListPacket;
    packet->Kind = PLAYER_LIST_KIND_CLEAR;
    packet->SetEntry(nullptr, NO_CLIENT_ID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b33eb0
void CClientImpl::SendServerSetCollisionGroups(GameClientID clientID, const std::list<CollisionGroupDesc>& groups)
{
    CServerSetCollisionGroupsPacket* packet = new CServerSetCollisionGroupsPacket;
    packet->SetGroups(groups);
    PushToClient(clientID, packet);
}

// Retail: 0x06b34a80
void CClientImpl::SendServerSendComm(GameClientID clientID, WorldObjectID senderID, WorldObjectID receiverID,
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
    // At most as many accessories as the packet has room for. A negative count gives none.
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
    if (textCount > 0)
    {
        packet->TextIDs.assign(textIDs, textIDs + textCount);
    }
    packet->PermutationIDs = permutationIDs;
    packet->Duration = duration;
    packet->ReceiverIsOwnShip = (unsigned char)receiverIsOwnShip;
    PushToClient(clientID, packet);
}

// Retail: 0x06b37cb0
void CClientImpl::SendServerMiscObjUpdateObjectGroup(GameClientID clientID, WorldObjectID objectID, PlayerGroupID groupID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetObjectID(objectID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37d50
void CClientImpl::SendServerMiscObjUpdateMission(GameClientID clientID, ContentControllerID missionID, GameClientID missionSetBy)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetMission(missionID, missionSetBy);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37ef0
void CClientImpl::SendServerMiscObjUpdateMotd(GameClientID clientID, const std::wstring& motd)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetText(motd);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37d00
void CClientImpl::SendServerMiscObjUpdateAffiliation(GameClientID clientID, WorldObjectID objectID,
                                                     ReputationGroupID affiliation)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetObjectID(objectID);
    packet->SetAffiliation(affiliation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37da0
void CClientImpl::SendServerMiscObjUpdateRank(GameClientID clientID, GameClientID playerID, int rank)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetRank((unsigned short)rank);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37e50
void CClientImpl::SendServerMiscObjUpdatePlayerGroup(GameClientID clientID, GameClientID playerID, PlayerGroupID groupID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37ea0
void CClientImpl::SendServerMiscObjUpdateSystem(GameClientID clientID, GameClientID playerID, StarSystemID systemID)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    packet->SetPlayerID(playerID);
    packet->SetSystemID(systemID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37df0
void CClientImpl::SendServerMiscObjUpdateFormation(GameClientID clientID, const std::vector<WorldObjectID>& memberIDs)
{
    CServerMiscObjUpdatePacket* packet = new CServerMiscObjUpdatePacket;
    for (WorldObjectID memberID : memberIDs)
    {
        packet->AddID(memberID);
    }
    PushToClient(clientID, packet);
}

// Names and reputation are sent only in multiplayer.
// Retail: 0x06b34c50
void CClientImpl::SendServerCreateSolar(GameClientID clientID, const CSolarCreateInfo& info)
{
    CServerCreateSolarPacket* packet = new CServerCreateSolarPacket;
    RPCServerCreateObjectFill(&info, &packet->Object);
    packet->Destructible = info.Destructible;
    packet->MarkedBy = info.MarkedBy;
    if (!SinglePlayer())
    {
        Reputation::Vibe::GetAffiliation(packet->Object.VibeHandle, packet->Affiliation, false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeHandle, info.PlayerVibeHandle,
            packet->Attitude);
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(packet->Object.VibeHandle, nameA, nameB, displayName);
        if (!packet->NameA.Set(nameA) || !packet->NameB.Set(nameB))
        {
            packet->Release();
            return;
        }
    }
    PushToClient(clientID, packet);
}
