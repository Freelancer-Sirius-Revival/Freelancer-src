// The 21 channel-1 (common) packet types, filled and delivered. Channel 1 travels in both
// directions.
// Each type has a Fill function (PayloadChannel1Internal.h). The two tables at the end say how it is
// delivered: to the real client and to the real server (...ToServer).
//
// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket and of
// Network\FLServerPacketHandler.cpp.

#include "PayloadChannel1Internal.h"
#include "PacketDeliveryInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"
#include "ContainersInternal.h"
#include "Common/EquipDesc.h"
#include "Server/IServer.h"

#include <cstring>
#include <new>

// The client gets LOCAL_CLIENT_ID as its client id, the server the session id of the pump.

// Helpers local to this file.
namespace
{
    // The packets with one byte block.
    template<typename PacketType, void (IServer::*Method)(GameClientID, unsigned char*, int)>
    void DeliverBytesToServer(const PacketType& packet, IServer* server, GameClientID sessionID)
    {
        (server->*Method)(sessionID, BlockBytes(packet.Wire), (int)packet.Wire.size());
    }

    void DeliverUpdateObjectToServer(const CCommonUpdateObjectPacket& packet, IServer* server,
                                     GameClientID sessionID)
    {
        const CommonUpdateObjectInfo& wire = packet.Wire;
        SPObjUpdateInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        info.Timestamp = (double)wire.Timestamp;
        info.Throttle = wire.Throttle;
        info.State = wire.State;
        server->SPObjUpdate(info, sessionID);
    }

    // data can be null.
    void FillChatBody(PayloadCommonChatMsg& wire, unsigned int size, const void* data)
    {
        if (data != nullptr)
        {
            const unsigned char* const bytes = static_cast<const unsigned char*>(data);
            wire.Buffer.assign(bytes, bytes + size);
        }
    }

    // The client gets its own id as the target.
    void DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient)
    {
        const PayloadCommonChatMsg& wire = packet.Wire;
        chatClient->SendCommonChatMsg(ChatID((unsigned int)LOCAL_CLIENT_ID), ChatID(wire.SenderID),
                                      (unsigned long)wire.Buffer.size(), wire.Buffer.data());
    }

    void DeliverChatMsgToServer(const CCommonChatMsgPacket& packet, IServer*,
                                GameClientID sessionID)
    {
        IChatServer* const chatServer = RPCSession().RealChatServer;
        if (chatServer == nullptr)
        {
            return;
        }
        const PayloadCommonChatMsg& wire = packet.Wire;
        const ChatID sender((unsigned short)sessionID);
        const ChatID target(wire.TargetID);
        chatServer->SubmitChat(sender, (unsigned long)wire.Buffer.size(), wire.Buffer.data(), target,
                               NO_CHAT_SYSTEM_ID);
    }

    void DeliverStopTradelane(const CCommonStopTradeLanePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        client->SendCommonStopTradeLane(LOCAL_CLIENT_ID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
    }

    void DeliverStopTradelaneToServer(const CCommonStopTradeLanePacket& packet, IServer* server,
                                      GameClientID sessionID)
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
        if (wire.Action == PLAYER_TRADE_ADD_TRADE_EQUIP)
        {
            desc.SetStatus(wire.EquipHealth);
        }
        desc.SetID(wire.EquipID);
        return desc;
    }

    void DeliverPlayerTrade(const CCommonPlayerTradePacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.Action)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID);
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, (int)wire.Reason);
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID, wire.Money);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
            client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
            client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID, ToTradeEquip(wire));
            break;
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID, wire.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, (WorldObjectID)wire.ShipID);
            break;
        default:
            // Any other sub-type is dropped.
            break;
        }
    }

    // STOP_TRADE_REQUEST has the session id in ShipID.
    void DeliverPlayerTradeToServer(const CCommonPlayerTradePacket& packet, IServer* server,
                                    GameClientID sessionID)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.Action)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            server->InitiateTrade(sessionID, (GameClientID)wire.ShipID);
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
            server->RequestTrade(sessionID, (GameClientID)wire.ShipID);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            server->AcceptTrade(sessionID, wire.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            server->StopTradeRequest((GameClientID)wire.ShipID);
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
        RPCUnflattenFmtStr(title, wire.Title);
        RPCUnflattenFmtStr(text, wire.Text);
        client->SendCommonPopUpDialog(LOCAL_CLIENT_ID, title, text, wire.Buttons);
    }

    void DeliverPopUpDialogToServer(const CCommonPopUpDialogPacket& packet, IServer* server,
                                    GameClientID sessionID)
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
    wire.Throttle = info.Throttle;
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
void Fill(CCommonStopTradeLanePacket& packet, ClientBound, WorldObjectID shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = NO_OBJECT_ID;
    packet.Wire.TradelaneRing2 = NO_OBJECT_ID;
}

void Fill(CCommonStopTradeLanePacket& packet, ServerBound, WorldObjectID shipID,
          WorldObjectID entranceRingID, WorldObjectID exitRingID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = entranceRingID;
    packet.Wire.TradelaneRing2 = exitRingID;
}

// COMMON_PLAYER_TRADE: eight messages, told apart by Action. Each Fill sets only the fields of
// its message; the others keep the defaults (EquipArchID -1, the rest 0). A server method without
// a target sends the ShipID 0.
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeInitiate, unsigned int shipID)
{
    packet.Wire.Action = PLAYER_TRADE_INITIATE_TRADE;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeTerminate, int reason)
{
    packet.Wire.Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet.Wire.Reason = (unsigned int)reason;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeSetMoney, unsigned int shipID,
          unsigned int money)
{
    packet.Wire.Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet.Wire.ShipID = shipID;
    packet.Wire.Money = money;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAddEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
    packet.Wire.EquipHealth = item.Health;
}

// The health is not sent.
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeDelEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeRequest, unsigned int shipID)
{
    packet.Wire.Action = PLAYER_TRADE_REQUEST_TRADE;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAccept, unsigned int shipID, bool accepted)
{
    packet.Wire.Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet.Wire.ShipID = shipID;
    packet.Wire.Accepted = accepted ? 1u : 0u;
}

void Fill(CCommonPlayerTradePacket& packet, PlayerTradeStopRequest, unsigned int shipID)
{
    packet.Wire.Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet.Wire.ShipID = shipID;
}

void Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons)
{
    PayloadCommonPopUpDialog& wire = packet.Wire;
    wire.Title = RPCFlattenFmtStr(title);
    wire.Text = RPCFlattenFmtStr(text);
    wire.Buttons = buttons;
}

// The server gets only the button; the texts stay empty.
void Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons)
{
    packet.Wire.Buttons = (unsigned int)buttons;
}

// In the order of the opcodes, like every table of packets.
namespace
{
    const PacketHandler<IClient*, IChatClient*> COMMON_TO_CLIENT[] = {
        { FLPACKET_COMMON_UPDATEOBJECT,
          HandlePacketAs<DeliverRecord<CCommonUpdateObjectPacket, &IClient::SendCommonUpdateObject>> },
        { FLPACKET_COMMON_FIREWEAPON,
          HandlePacketAs<DeliverRecord<CCommonFireWeaponPacket, &IClient::SendCommonFireWeapon>> },
        { FLPACKET_COMMON_SETTARGET,
          HandlePacketAs<DeliverRecord<CCommonSetTargetPacket, &IClient::SendCommonSetTarget>> },
        { FLPACKET_COMMON_CHATMSG,                 HandlePacketAs<DeliverChatMsg> },
        { FLPACKET_COMMON_ACTIVATEEQUIP,
          HandlePacketAs<DeliverRecord<CCommonActivateEquipPacket, &IClient::SendCommonActivateEquip>> },
        { FLPACKET_COMMON_ACTIVATECRUISE,
          HandlePacketAs<DeliverRecord<CCommonActivateCruisePacket, &IClient::SendCommonActivateCruise>> },
        { FLPACKET_COMMON_GOTRADELANE,
          HandlePacketAs<DeliverRecord<CCommonGoTradeLanePacket, &IClient::SendCommonGoTradeLane>> },
        { FLPACKET_COMMON_STOPTRADELANE,           HandlePacketAs<DeliverStopTradelane> },
        { FLPACKET_COMMON_SET_WEAPON_GROUP,
          HandlePacketAs<DeliverBytes<CCommonSetWeaponGroupPacket, &IClient::SendCommonSetWeaponGroup>> },
        { FLPACKET_COMMON_PLAYER_TRADE,            HandlePacketAs<DeliverPlayerTrade> },
        { FLPACKET_COMMON_SET_VISITED_STATE,
          HandlePacketAs<DeliverBytes<CCommonSetVisitedStatePacket, &IClient::SendCommonSetVisitedState>> },
        { FLPACKET_COMMON_JETTISONCARGO,
          HandlePacketAs<DeliverRecord<CCommonJettisonCargoPacket, &IClient::SendCommonJettisonCargo>> },
        { FLPACKET_COMMON_ACTIVATETHRUSTERS,
          HandlePacketAs<DeliverRecord<CCommonActivateThrustersPacket, &IClient::SendCommonActivateThrusters>> },
        { FLPACKET_COMMON_REQUEST_BEST_PATH,
          HandlePacketAs<DeliverBytes<CCommonRequestBestPathPacket, &IClient::SendCommonRequestBestPath>> },
        { FLPACKET_COMMON_REQUEST_GROUP_POSITIONS,
          HandlePacketAs<DeliverBytes<CCommonRequestGroupPositionsPacket, &IClient::SendCommonRequestGroupPositions>> },
        { FLPACKET_COMMON_REQUEST_PLAYER_STATS,
          HandlePacketAs<DeliverBytes<CCommonRequestPlayerStatsPacket, &IClient::SendCommonRequestPlayerStats>> },
        { FLPACKET_COMMON_SET_MISSION_LOG,
          HandlePacketAs<DeliverBytes<CCommonSetMissionLogPacket, &IClient::SendCommonSetMissionLog>> },
        { FLPACKET_COMMON_REQUEST_RANK_LEVEL,
          HandlePacketAs<DeliverBytes<CCommonRequestRankLevelPacket, &IClient::SendCommonRequestRankLevel>> },
        { FLPACKET_COMMON_POP_UP_DIALOG,           HandlePacketAs<DeliverPopUpDialog> },
        { FLPACKET_COMMON_SET_INTERFACE_STATE,
          HandlePacketAs<DeliverBytes<CCommonSetInterfaceStatePacket, &IClient::SendCommonSetInterfaceState>> },
        { FLPACKET_COMMON_TRACTOROBJECTS,
          HandlePacketAs<DeliverRecord<CCommonTractorObjectsPacket, &IClient::SendCommonTractorObjects>> },
    };

    const PacketHandler<IServer*, GameClientID> COMMON_TO_SERVER[] = {
        { FLPACKET_COMMON_UPDATEOBJECT,      HandlePacketAs<DeliverUpdateObjectToServer> },
        { FLPACKET_COMMON_FIREWEAPON,
          HandlePacketAs<DeliverRecordToServer<CCommonFireWeaponPacket, &IServer::FireWeapon>> },
        { FLPACKET_COMMON_SETTARGET,
          HandlePacketAs<DeliverRecordToServer<CCommonSetTargetPacket, &IServer::SetTarget>> },
        { FLPACKET_COMMON_CHATMSG,           HandlePacketAs<DeliverChatMsgToServer> },
        { FLPACKET_COMMON_ACTIVATEEQUIP,
          HandlePacketAs<DeliverRecordToServer<CCommonActivateEquipPacket, &IServer::ActivateEquip>> },
        { FLPACKET_COMMON_ACTIVATECRUISE,
          HandlePacketAs<DeliverRecordToServer<CCommonActivateCruisePacket, &IServer::ActivateCruise>> },
        { FLPACKET_COMMON_GOTRADELANE,
          HandlePacketAs<DeliverRecordToServer<CCommonGoTradeLanePacket, &IServer::GoTradelane>> },
        { FLPACKET_COMMON_STOPTRADELANE,     HandlePacketAs<DeliverStopTradelaneToServer> },
        { FLPACKET_COMMON_SET_WEAPON_GROUP,
          HandlePacketAs<DeliverBytesToServer<CCommonSetWeaponGroupPacket, &IServer::SetWeaponGroup>> },
        { FLPACKET_COMMON_PLAYER_TRADE,      HandlePacketAs<DeliverPlayerTradeToServer> },
        { FLPACKET_COMMON_SET_VISITED_STATE,
          HandlePacketAs<DeliverBytesToServer<CCommonSetVisitedStatePacket, &IServer::SetVisitedState>> },
        { FLPACKET_COMMON_JETTISONCARGO,
          HandlePacketAs<DeliverRecordToServer<CCommonJettisonCargoPacket, &IServer::JettisonCargo>> },
        { FLPACKET_COMMON_ACTIVATETHRUSTERS,
          HandlePacketAs<DeliverRecordToServer<CCommonActivateThrustersPacket, &IServer::ActivateThrusters>> },
        { FLPACKET_COMMON_REQUEST_BEST_PATH,
          HandlePacketAs<DeliverBytesToServer<CCommonRequestBestPathPacket, &IServer::RequestBestPath>> },
        { FLPACKET_COMMON_REQUEST_GROUP_POSITIONS,
          HandlePacketAs<DeliverBytesToServer<CCommonRequestGroupPositionsPacket, &IServer::RequestGroupPositions>> },
        { FLPACKET_COMMON_REQUEST_PLAYER_STATS,
          HandlePacketAs<DeliverBytesToServer<CCommonRequestPlayerStatsPacket, &IServer::RequestPlayerStats>> },
        { FLPACKET_COMMON_SET_MISSION_LOG,
          HandlePacketAs<DeliverBytesToServer<CCommonSetMissionLogPacket, &IServer::SetMissionLog>> },
        { FLPACKET_COMMON_REQUEST_RANK_LEVEL,
          HandlePacketAs<DeliverBytesToServer<CCommonRequestRankLevelPacket, &IServer::RequestRankLevel>> },
        { FLPACKET_COMMON_POP_UP_DIALOG,     HandlePacketAs<DeliverPopUpDialogToServer> },
        { FLPACKET_COMMON_SET_INTERFACE_STATE,
          HandlePacketAs<DeliverBytesToServer<CCommonSetInterfaceStatePacket, &IServer::SetInterfaceState>> },
        { FLPACKET_COMMON_TRACTOROBJECTS,
          HandlePacketAs<DeliverRecordToServer<CCommonTractorObjectsPacket, &IServer::TractorObjects>> },
    };
} // namespace

void DispatchCommonToClient(const CDAPacket* packet, IClient* client, IChatClient* chatClient)
{
    DispatchPacket(COMMON_TO_CLIENT, packet, client, chatClient);
}

void DispatchCommonToServer(const CDAPacket* packet, IServer* server, GameClientID sessionID)
{
    DispatchPacket(COMMON_TO_SERVER, packet, server, sessionID);
}
