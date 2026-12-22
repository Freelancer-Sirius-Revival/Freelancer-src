// CClientImpl's senders for the common packets: each IClient::SendCommon* call
// creates a packet, fills it from the arguments and pushes it to the client. Also the global
// g_Client object.
//
// The class is declared in ClientImpl.h.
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
    : m_PacketFactory(nullptr), m_Host(nullptr), m_ClientProxies{}, m_NumClients(0) {}
CClientImpl::~CClientImpl() {}

IClient::IClient() {}
IClient::IClient(const IClient& other) {}
IClient& IClient::operator=(const IClient& other) { return *this; }

void CClientImpl::SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info)
{
    SendPacket<CFireWeaponPacket>(clientID, info);
}

void CClientImpl::SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info)
{
    SendPacket<CActivateEquipPacket>(clientID, info);
}

void CClientImpl::SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info)
{
    SendPacket<CActivateCruisePacket>(clientID, info);
}

void CClientImpl::SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info)
{
    SendPacket<CActivateThrustersPacket>(clientID, info);
}

void CClientImpl::SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info)
{
    SendPacket<CSetTargetPacket>(clientID, info);
}

void CClientImpl::SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info)
{
    SendPacket<CTractorObjectsPacket>(clientID, info);
}

void CClientImpl::SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info)
{
    SendPacket<CGoTradeLanePacket>(clientID, info);
}

// Only the ship ID is sent with a value. Both ring IDs keep their initial zero.
void CClientImpl::SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int tradelaneRing2)
{
    CStopTradeLanePacket* packet = new CStopTradeLanePacket;
    packet->ShipID = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info)
{
    SendPacket<CJettisonCargoPacket>(clientID, info);
}

void CClientImpl::OnConnect(unsigned int clientID)
{
}

void CClientImpl::SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info)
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

void CClientImpl::SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    CSetWeaponGroupPacket* packet = new CSetWeaponGroupPacket;
    // BorrowData keeps the caller's block with the ownership byte 0 (never writes or
    // frees it); its parameter is non-const only because the packet field is.
    packet->BorrowData(const_cast<unsigned char*>(data), size);
    PushToClient(clientID, packet);
}

// The packet takes ownership of the supplied block once allocation succeeds.
void CClientImpl::SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size)
{
    CSetVisitedStatePacket* packet = new CSetVisitedStatePacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    CRequestBestPathPacket* packet = new CRequestBestPathPacket;
    packet->CopyData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size)
{
    CRequestPlayerStatsPacket* packet = new CRequestPlayerStatsPacket;
    packet->CopyData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons)
{
    CPopUpDialogPacket* packet = new CPopUpDialogPacket;
    // A dialog whose title or text block cannot be allocated (memory exhausted) is not sent.
    if (!RPCFlattenFmtStr(title, packet->TitleSize, packet->TitleData))
    {
        packet->Release();
        return;
    }
    if (!RPCFlattenFmtStr(text, packet->TextSize, packet->TextData))
    {
        packet->Release();
        return;
    }
    packet->Buttons = buttons;
    PushToClient(clientID, packet);
}

// The group, mission log, interface and rank replies all transfer their buffers to the packet.
void CClientImpl::SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size)
{
    CRequestGroupPositionsPacket* packet = new CRequestGroupPositionsPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size)
{
    CSetMissionLogPacket* packet = new CSetMissionLogPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size)
{
    CSetInterfaceStatePacket* packet = new CSetInterfaceStatePacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size)
{
    CRequestRankLevelPacket* packet = new CRequestRankLevelPacket;
    packet->AdoptData(data, size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->Reason = reason;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->TargetPlayer = shipID;
    packet->Accepted = (unsigned char)accepted;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->Money = (int)money;
    packet->TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->EquipArchID = item.ArchID;
    packet->EquipCount = item.Count;
    packet->EquipHealth = item.Health;
    packet->TargetPlayer = shipID;
    packet->EquipID = item.ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->EquipArchID = item.ArchID;
    packet->EquipCount = item.Count;
    packet->TargetPlayer = shipID;
    packet->EquipID = item.ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::DumpPacketStats(const char* name)
{
    // The factory is null when its first allocation failed.
    CPacketFactory* const factory = RPCGetRemotePacketFactory();
    if (factory == nullptr)
        return;
    factory->DumpStats(name);
}

// The low word selects the client. The packet carries both full chat IDs and a copy of the text.
void CClientImpl::SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data)
{
    CChatMsgPacket* packet = new CChatMsgPacket;
    if (data != nullptr && size != 0)
    {
        packet->DataSize = size;
        packet->Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        // A message whose copy cannot be allocated (memory exhausted) is not sent.
        if (packet->Data == nullptr)
        {
            packet->Release();
            return;
        }
        memcpy(packet->Data, data, size);
    }
    else
    {
        packet->DataSize = 0;
        packet->Data = nullptr;
    }
    packet->TargetID = targetID.ID;
    packet->SenderID = senderID.ID;
    PushToClient((unsigned short)targetID.ID, packet);
}

