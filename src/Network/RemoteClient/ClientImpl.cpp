// CClientImpl: the senders of the common packets and the global object g_Client. Each method
// fills a packet with its arguments and pushes it to the client.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include <windows.h>
#include "ClientImpl.h"
#include "Server/IServerTypes.h"
#include "Common/EquipDesc.h"
#include "RPC/IClientArgs.h"

#include "RPC/Packet.h"
#include "DALib/Net.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "Decomp/BitCast.h"

CClientImpl g_Client;

CClientImpl::CClientImpl()
    : m_PacketFactory(nullptr), m_Host(nullptr), m_ClientProxies{}, m_NumClients(0), m_DelayedLogouts{} {}
CClientImpl::~CClientImpl() {}

void CClientImpl::SendCommonFireWeapon(GameClientID clientID, const FireWeaponInfo& info)
{
    SendPacket<CFireWeaponPacket>(clientID, info);
}

void CClientImpl::SendCommonActivateEquip(GameClientID clientID, const ActivateEquipInfo& info)
{
    SendPacket<CActivateEquipPacket>(clientID, info);
}

void CClientImpl::SendCommonActivateCruise(GameClientID clientID, const ActivateCruiseInfo& info)
{
    SendPacket<CActivateCruisePacket>(clientID, info);
}

void CClientImpl::SendCommonActivateThrusters(GameClientID clientID, const ActivateThrustersInfo& info)
{
    SendPacket<CActivateThrustersPacket>(clientID, info);
}

void CClientImpl::SendCommonSetTarget(GameClientID clientID, const SetTargetInfo& info)
{
    SendPacket<CSetTargetPacket>(clientID, info);
}

void CClientImpl::SendCommonTractorObjects(GameClientID clientID, const TractorObjectsInfo& info)
{
    SendPacket<CTractorObjectsPacket>(clientID, info);
}

void CClientImpl::SendCommonGoTradeLane(GameClientID clientID, const GoTradelaneInfo& info)
{
    SendPacket<CGoTradeLanePacket>(clientID, info);
}

// The rings are not sent; the client gets 0 for both.
void CClientImpl::SendCommonStopTradeLane(GameClientID clientID, WorldObjectID shipID,
                                          WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2)
{
    CStopTradeLanePacket* packet = new CStopTradeLanePacket;
    packet->ShipID = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonJettisonCargo(GameClientID clientID, const JettisonCargoInfo& info)
{
    SendPacket<CJettisonCargoPacket>(clientID, info);
}

void CClientImpl::OnConnect(GameClientID clientID)
{
}

void CClientImpl::SendCommonUpdateObject(GameClientID clientID, const CommonUpdateObjectInfo& info)
{
    CUpdateObjectPacket* packet = new CUpdateObjectPacket;
    packet->State = info.State;
    packet->ObjectID = info.ObjectID;
    packet->Position = info.Position;
    packet->Orientation = info.Orientation;
    BitCopy(packet->UpdateTime, info.Timestamp);
    BitCopy(packet->Throttle, info.Throttle);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetWeaponGroup(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    CSetWeaponGroupPacket* packet = new CSetWeaponGroupPacket;
    // The packet neither changes nor frees data.
    packet->BorrowData(const_cast<unsigned char*>(data), size);
    PushToClient(clientID, packet);
}

// The packet takes data over.
void CClientImpl::SendCommonSetVisitedState(GameClientID clientID, unsigned char* data, unsigned int size)
{
    CSetVisitedStatePacket* packet = new CSetVisitedStatePacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestBestPath(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    CRequestBestPathPacket* packet = new CRequestBestPathPacket;
    packet->CopyData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestPlayerStats(GameClientID clientID, const unsigned char* data, unsigned int size)
{
    CRequestPlayerStatsPacket* packet = new CRequestPlayerStatsPacket;
    packet->CopyData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPopUpDialog(GameClientID clientID, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons)
{
    CPopUpDialogPacket* packet = new CPopUpDialogPacket;
    // Without memory for a text the dialog is not sent.
    if (!packet->Title.Set(title) || !packet->Text.Set(text))
    {
        packet->Release();
        return;
    }
    packet->Buttons = buttons;
    PushToClient(clientID, packet);
}

// The packets of the next four methods take data over.
void CClientImpl::SendCommonRequestGroupPositions(GameClientID clientID, unsigned char* data, unsigned int size)
{
    CRequestGroupPositionsPacket* packet = new CRequestGroupPositionsPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetMissionLog(GameClientID clientID, unsigned char* data, unsigned int size)
{
    CSetMissionLogPacket* packet = new CSetMissionLogPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetInterfaceState(GameClientID clientID, unsigned char* data, unsigned int size)
{
    CSetInterfaceStatePacket* packet = new CSetInterfaceStatePacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestRankLevel(GameClientID clientID, unsigned char* data, unsigned int size)
{
    CRequestRankLevelPacket* packet = new CRequestRankLevelPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeInitiateTrade(GameClientID clientID, WorldObjectID shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->TargetPlayer = (unsigned int)shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeTerminateTrade(GameClientID clientID, int reason)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->Reason = reason;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAcceptTrade(GameClientID clientID, WorldObjectID shipID, bool accepted)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->TargetPlayer = (unsigned int)shipID;
    packet->Accepted = (unsigned char)accepted;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeSetTradeMoney(GameClientID clientID, WorldObjectID shipID, unsigned long money)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->Money = (int)money;
    packet->TargetPlayer = (unsigned int)shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAddTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->EquipArchID = item.ArchID;
    packet->EquipCount = item.Count;
    packet->EquipHealth = item.Health;
    packet->TargetPlayer = (unsigned int)shipID;
    packet->EquipID = item.ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeDelTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->EquipArchID = item.ArchID;
    packet->EquipCount = item.Count;
    packet->TargetPlayer = (unsigned int)shipID;
    packet->EquipID = item.ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeRequestTrade(GameClientID clientID, WorldObjectID shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->TargetPlayer = (unsigned int)shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeStopTradeRequest(GameClientID clientID, WorldObjectID shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->TargetPlayer = (unsigned int)shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::DumpPacketStats(const char* name)
{
    // Null when it could not be allocated.
    CPacketFactory const* const factory = RPCGetRemotePacketFactory();
    if (factory == nullptr)
        return;
    factory->DumpStats(name);
}

// The packet goes to the client in the low word of targetID.
void CClientImpl::SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data)
{
    CChatMsgPacket* packet = new CChatMsgPacket;
    if (data != nullptr && size != 0)
    {
        // Without memory for the copy the message is not sent.
        if (!RPCWireCopyBlock(packet->Data, data, size))
        {
            packet->Release();
            return;
        }
        packet->DataSize = size;
    }
    packet->TargetID = targetID.ID;
    packet->SenderID = senderID.ID;
    PushToClient(targetID.GetPlayerID(), packet);
}

