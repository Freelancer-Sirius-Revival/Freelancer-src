// The 21 channel-1 (common) packet types, filled and delivered. Channel 1 travels in both
// directions.
// Each type has a Fill function (PayloadChannel1Internal.h). The two tables at the end say how it is
// delivered: to the real client and to the real server (...ToServer).
//
// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket and of
// Network\FLServerPacketHandler.cpp.

#include "PayloadChannel1Internal.h"
#include "CodecInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"
#include "ContainersInternal.h"
#include "Common/EquipDesc.h"
#include "Server/IServer.h"
#include "Decomp/BitCast.h"

#include <cstring>
#include <new>

// The client gets LOCAL_CLIENT_ID as its client id, the server the session id of the pump.

// Helpers local to this file.
namespace
{
    // The packets that carry the argument record of their methods.
    template<typename PacketType, auto Method>
    void DeliverRecord(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, packet.Wire);
    }

    template<typename PacketType, auto Method>
    void DeliverRecordToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
    {
        (server->*Method)(sessionID, packet.Wire);
    }

    // The packets with one byte block.
    template<typename PacketType, auto Method>
    void DeliverBuffer(const PacketType& packet, IClient* client, IChatClient*)
    {
        (client->*Method)(LOCAL_CLIENT_ID, static_cast<unsigned char*>(packet.Wire.Buffer), packet.Wire.Size);
    }

    template<typename PacketType, void (IServer::*Method)(unsigned int, unsigned char*, int)>
    void DeliverBufferToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
    {
        (server->*Method)(sessionID, static_cast<unsigned char*>(packet.Wire.Buffer), (int)packet.Wire.Size);
    }

    void DeliverUpdateObjectToServer(const CCommonUpdateObjectPacket& packet, IServer* server,
                                     unsigned int sessionID)
    {
        const CommonUpdateObjectInfo& wire = packet.Wire;
        SPObjUpdateInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        info.Timestamp = (double)wire.Timestamp;
        BitCopy(info.Throttle, wire.Throttle);
        info.State = wire.State;
        server->SPObjUpdate(info, sessionID);
    }

    // Without a body Size and Buffer stay 0.
    void FillChatBody(PayloadCommonChatMsg& wire, unsigned int size, const void* data)
    {
        if (data != nullptr && size != 0)
        {
            wire.Size = size;
            wire.Buffer = RPCCopyBlock(data, size);
        }
    }

    // The client gets its own id as the target.
    void DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient)
    {
        const PayloadCommonChatMsg& wire = packet.Wire;
        chatClient->SendCommonChatMsg(ChatID(LOCAL_CLIENT_ID), ChatID(wire.SenderID),
                                      wire.Size, wire.Buffer);
    }

    void DeliverChatMsgToServer(const CCommonChatMsgPacket& packet, IServer*,
                                unsigned int sessionID)
    {
        IChatServer* const chatServer = RPCSession().RealChatServer;
        if (chatServer == nullptr)
        {
            return;
        }
        const PayloadCommonChatMsg& wire = packet.Wire;
        const ChatID sender((unsigned short)sessionID);
        const ChatID target(wire.TargetID);
        chatServer->SubmitChat(sender, wire.Size, wire.Buffer, target, NO_CHAT_SYSTEM_ID);
    }

    void DeliverStopTradelane(const CCommonStopTradeLanePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        client->SendCommonStopTradeLane(LOCAL_CLIENT_ID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
    }

    void DeliverStopTradelaneToServer(const CCommonStopTradeLanePacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        server->StopTradelane(sessionID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
    }

    // Only ADD_TRADE_EQUIP has the health; otherwise it keeps the default of EquipDesc.
    EquipDesc ToTradeEquip(const PayloadCommonPlayerTrade& wire)
    {
        EquipDesc desc;
        desc.SetArchID(wire.EquipArchID);
        desc.SetCount((int)wire.EquipCount);
        if (wire.SubType == PLAYER_TRADE_ADD_TRADE_EQUIP)
        {
            desc.SetStatus(wire.EquipStatus);
        }
        desc.SetID(wire.EquipID);
        return desc;
    }

    void DeliverPlayerTrade(const CCommonPlayerTradePacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.SubType)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID, wire.ShipID);
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, (int)wire.Reason);
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID, wire.ShipID, wire.Money);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
            client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID, wire.ShipID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
            client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID, wire.ShipID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID, wire.ShipID);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, wire.ShipID, wire.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, wire.ShipID);
            break;
        default:
            // Any other sub-type is dropped.
            break;
        }
    }

    // STOP_TRADE_REQUEST has the session id in ShipID.
    void DeliverPlayerTradeToServer(const CCommonPlayerTradePacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.SubType)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            server->InitiateTrade(sessionID, wire.ShipID);
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:
            server->TerminateTrade(sessionID, (TradeEndReason)wire.Reason);
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            server->SetTradeMoney(sessionID, wire.Money);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
            server->AddTradeEquip(sessionID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
            server->DelTradeEquip(sessionID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_REQUEST_TRADE:
            server->RequestTrade(sessionID, wire.ShipID);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            server->AcceptTrade(sessionID, wire.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            server->StopTradeRequest(wire.ShipID);
            break;
        default:
            // Any other sub-type is dropped.
            break;
        }
    }

    void DeliverPopUpDialog(const CCommonPopUpDialogPacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadCommonPopUpDialog& wire = packet.Wire;
        FmtStr title;
        FmtStr text;
        RPCUnflattenFmtStr(title, wire.TitleData, wire.TitleSize);
        RPCUnflattenFmtStr(text, wire.TextData, wire.TextSize);
        client->SendCommonPopUpDialog(LOCAL_CLIENT_ID, title, text, wire.Buttons);
    }

    void DeliverPopUpDialogToServer(const CCommonPopUpDialogPacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        server->PopUpDialog(sessionID, (PopUpButton)packet.Wire.Buttons);
    }
} // namespace

void Fill(CCommonUpdateObjectPacket& packet, const CommonUpdateObjectInfo& info)
{
    packet.Wire = info;
}

// The timestamp becomes a float.
void Fill(CCommonUpdateObjectPacket& packet, const SPObjUpdateInfo& info)
{
    CommonUpdateObjectInfo& wire = packet.Wire;
    wire.State = info.State;
    wire.ObjectID = info.ObjectID;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    wire.Timestamp = (float)info.Timestamp;
    BitCopy(wire.Throttle, info.Throttle);
}

void Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data)
{
    packet.Wire.TargetID = targetID.ID;
    packet.Wire.SenderID = senderID.ID;
    FillChatBody(packet.Wire, size, data);
}

// The sender id and the system id are not sent; the receiver sets them to the session id and -1.
void Fill(CCommonChatMsgPacket& packet, ServerBound, unsigned int size, const void* data,
          ChatID targetID)
{
    packet.Wire.TargetID = targetID.ID;
    packet.Wire.SenderID = 0;
    FillChatBody(packet.Wire, size, data);
}

// The client does not get the rings.
void Fill(CCommonStopTradeLanePacket& packet, ClientBound, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = 0;
    packet.Wire.TradelaneRing2 = 0;
}

void Fill(CCommonStopTradeLanePacket& packet, ServerBound, unsigned int shipID,
          unsigned int entranceRingID, unsigned int exitRingID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = entranceRingID;
    packet.Wire.TradelaneRing2 = exitRingID;
}

// COMMON_PLAYER_TRADE: eight messages, told apart by SubType. Each Fill sets only the fields of
// its message; the others keep the defaults (EquipArchID -1, the rest 0). A server method without
// a target sends the ShipID 0.
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeInitiate, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_INITIATE_TRADE;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeTerminate, int reason)
{
    packet.Wire.SubType = PLAYER_TRADE_TERMINATE_TRADE;
    packet.Wire.Reason = (unsigned int)reason;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeSetMoney, unsigned int shipID,
          unsigned int money)
{
    packet.Wire.SubType = PLAYER_TRADE_SET_TRADE_MONEY;
    packet.Wire.ShipID = shipID;
    packet.Wire.Money = money;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAddEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.SubType = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
    packet.Wire.EquipStatus = item.Health;
}

// The health is not sent.
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeDelEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.SubType = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeRequest, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_REQUEST_TRADE;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAccept, unsigned int shipID, bool accepted)
{
    packet.Wire.SubType = PLAYER_TRADE_ACCEPT_TRADE;
    packet.Wire.ShipID = shipID;
    packet.Wire.Accepted = accepted ? 1u : 0u;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeStopRequest, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons)
{
    PayloadCommonPopUpDialog& wire = packet.Wire;
    wire.TitleData = RPCFlattenFmtStr(title, wire.TitleSize);
    wire.TextData = RPCFlattenFmtStr(text, wire.TextSize);
    wire.Buttons = buttons;
}

// The server gets only the button; the texts stay empty.
void Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons)
{
    packet.Wire.Buttons = (unsigned int)buttons;
}

const RPCClientBoundCodec COMMON_PACKET_CODECS[] = {
    { FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT),
      RPCDeliverAs<DeliverRecord<CCommonUpdateObjectPacket, &IClient::SendCommonUpdateObject>> },
    { FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON),
      RPCDeliverAs<DeliverRecord<CCommonFireWeaponPacket, &IClient::SendCommonFireWeapon>> },
    { FLPacketOpcode(FLPACKET_COMMON_SETTARGET),
      RPCDeliverAs<DeliverRecord<CCommonSetTargetPacket, &IClient::SendCommonSetTarget>> },
    { FLPacketOpcode(FLPACKET_COMMON_CHATMSG),                 RPCDeliverAs<DeliverChatMsg> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP),
      RPCDeliverAs<DeliverRecord<CCommonActivateEquipPacket, &IClient::SendCommonActivateEquip>> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE),
      RPCDeliverAs<DeliverRecord<CCommonActivateCruisePacket, &IClient::SendCommonActivateCruise>> },
    { FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE),
      RPCDeliverAs<DeliverRecord<CCommonGoTradeLanePacket, &IClient::SendCommonGoTradeLane>> },
    { FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE),           RPCDeliverAs<DeliverStopTradelane> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP),
      RPCDeliverAs<DeliverBuffer<CCommonSetWeaponGroupPacket, &IClient::SendCommonSetWeaponGroup>> },
    { FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE),            RPCDeliverAs<DeliverPlayerTrade> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE),
      RPCDeliverAs<DeliverBuffer<CCommonSetVisitedStatePacket, &IClient::SendCommonSetVisitedState>> },
    { FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO),
      RPCDeliverAs<DeliverRecord<CCommonJettisonCargoPacket, &IClient::SendCommonJettisonCargo>> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS),
      RPCDeliverAs<DeliverRecord<CCommonActivateThrustersPacket, &IClient::SendCommonActivateThrusters>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH),
      RPCDeliverAs<DeliverBuffer<CCommonRequestBestPathPacket, &IClient::SendCommonRequestBestPath>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS),
      RPCDeliverAs<DeliverBuffer<CCommonRequestGroupPositionsPacket, &IClient::SendCommonRequestGroupPositions>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS),
      RPCDeliverAs<DeliverBuffer<CCommonRequestPlayerStatsPacket, &IClient::SendCommonRequestPlayerStats>> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG),
      RPCDeliverAs<DeliverBuffer<CCommonSetMissionLogPacket, &IClient::SendCommonSetMissionLog>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL),
      RPCDeliverAs<DeliverBuffer<CCommonRequestRankLevelPacket, &IClient::SendCommonRequestRankLevel>> },
    { FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG),           RPCDeliverAs<DeliverPopUpDialog> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE),
      RPCDeliverAs<DeliverBuffer<CCommonSetInterfaceStatePacket, &IClient::SendCommonSetInterfaceState>> },
    { FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS),
      RPCDeliverAs<DeliverRecord<CCommonTractorObjectsPacket, &IClient::SendCommonTractorObjects>> },
};

const unsigned int COMMON_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(COMMON_PACKET_CODECS) / sizeof(COMMON_PACKET_CODECS[0]));

const RPCServerBoundCodec COMMON_SERVER_BOUND_CODECS[] = {
    { FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT),      RPCDeliverToServerAs<DeliverUpdateObjectToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonFireWeaponPacket, &IServer::FireWeapon>> },
    { FLPacketOpcode(FLPACKET_COMMON_SETTARGET),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonSetTargetPacket, &IServer::SetTarget>> },
    { FLPacketOpcode(FLPACKET_COMMON_CHATMSG),           RPCDeliverToServerAs<DeliverChatMsgToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonActivateEquipPacket, &IServer::ActivateEquip>> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonActivateCruisePacket, &IServer::ActivateCruise>> },
    { FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonGoTradeLanePacket, &IServer::GoTradelane>> },
    { FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE),     RPCDeliverToServerAs<DeliverStopTradelaneToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetWeaponGroupPacket, &IServer::SetWeaponGroup>> },
    { FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE),      RPCDeliverToServerAs<DeliverPlayerTradeToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetVisitedStatePacket, &IServer::SetVisitedState>> },
    { FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonJettisonCargoPacket, &IServer::JettisonCargo>> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonActivateThrustersPacket, &IServer::ActivateThrusters>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonRequestBestPathPacket, &IServer::RequestBestPath>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonRequestGroupPositionsPacket, &IServer::RequestGroupPositions>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonRequestPlayerStatsPacket, &IServer::RequestPlayerStats>> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetMissionLogPacket, &IServer::SetMissionLog>> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonRequestRankLevelPacket, &IServer::RequestRankLevel>> },
    { FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG),     RPCDeliverToServerAs<DeliverPopUpDialogToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetInterfaceStatePacket, &IServer::SetInterfaceState>> },
    { FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS),
      RPCDeliverToServerAs<DeliverRecordToServer<CCommonTractorObjectsPacket, &IServer::TractorObjects>> },
};

const unsigned int COMMON_SERVER_BOUND_CODEC_COUNT =
    (unsigned int)(sizeof(COMMON_SERVER_BOUND_CODECS) / sizeof(COMMON_SERVER_BOUND_CODECS[0]));

RPCDeliverFn RPCFindClientBoundDeliver(unsigned int channel, unsigned int opcode)
{
    const RPCClientBoundCodec* codecs = nullptr;
    unsigned int count = 0;
    if (channel == PACKET_CHANNEL_COMMON)
    {
        codecs = COMMON_PACKET_CODECS;
        count = COMMON_PACKET_CODEC_COUNT;
    }
    else if (channel == PACKET_CHANNEL_SERVER)
    {
        codecs = SERVER_PACKET_CODECS;
        count = SERVER_PACKET_CODEC_COUNT;
    }
    for (unsigned int i = 0; i < count; ++i)
    {
        if (codecs[i].Opcode == (unsigned short)opcode)
        {
            return codecs[i].Deliver;
        }
    }
    return nullptr;
}
