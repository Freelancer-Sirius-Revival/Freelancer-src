// The 21 channel-1 (common) packet types, filled and delivered. Channel 1 travels in both
// directions.
// Each type has a Fill function (PayloadChannel1Internal.h) and two Deliver functions: one calls
// the real client, the other (...ToServer) the real server. The two tables at the end list them.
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

// Helpers local to this file.
namespace
{
    void DeliverUpdateObject(const CCommonUpdateObjectPacket& packet, IClient* client,
                             IChatClient*)
    {
        client->SendCommonUpdateObject(LOCAL_CLIENT_ID, packet.Wire);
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
} // namespace

void Fill(CCommonFireWeaponPacket& packet, const FireWeaponInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverFireWeapon(const CCommonFireWeaponPacket& packet, IClient* client,
                           IChatClient*)
    {
        client->SendCommonFireWeapon(LOCAL_CLIENT_ID, packet.Wire);
    }

    void DeliverFireWeaponToServer(const CCommonFireWeaponPacket& packet, IServer* server,
                                   unsigned int sessionID)
    {
        server->FireWeapon(sessionID, packet.Wire);
    }
} // namespace

void Fill(CCommonSetTargetPacket& packet, const SetTargetInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverSetTarget(const CCommonSetTargetPacket& packet, IClient* client,
                          IChatClient*)
    {
        client->SendCommonSetTarget(LOCAL_CLIENT_ID, packet.Wire);
    }

    void DeliverSetTargetToServer(const CCommonSetTargetPacket& packet, IServer* server,
                                  unsigned int sessionID)
    {
        server->SetTarget(sessionID, packet.Wire);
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
} // namespace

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

// Helpers local to this file.
namespace
{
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
} // namespace

void Fill(CCommonActivateEquipPacket& packet, const ActivateEquipInfo& info)
{
    PayloadCommonActivateEquip& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.Activate = info.Activate ? 1u : 0u;
    wire.EquipID = info.EquipID;
}

// Helpers local to this file.
namespace
{
    ActivateEquipInfo ToInfo(const PayloadCommonActivateEquip& wire)
    {
        ActivateEquipInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.EquipID = wire.EquipID;
        info.Activate = (wire.Activate != 0);
        return info;
    }

    void DeliverActivateEquip(const CCommonActivateEquipPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendCommonActivateEquip(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
    }

    void DeliverActivateEquipToServer(const CCommonActivateEquipPacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        server->ActivateEquip(sessionID, ToInfo(packet.Wire));
    }
} // namespace

void Fill(CCommonActivateCruisePacket& packet, const ActivateCruiseInfo& info)
{
    PayloadCommonActivateCruise& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.Activate = info.Activate ? 1u : 0u;
    wire.DisruptCruise = info.DisruptCruise ? 1u : 0u;
}

// Helpers local to this file.
namespace
{
    ActivateCruiseInfo ToInfo(const PayloadCommonActivateCruise& wire)
    {
        ActivateCruiseInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Activate = (wire.Activate != 0);
        info.DisruptCruise = wire.DisruptCruise != 0;
        return info;
    }

    void DeliverActivateCruise(const CCommonActivateCruisePacket& packet,
                               IClient* client, IChatClient*)
    {
        client->SendCommonActivateCruise(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
    }

    void DeliverActivateCruiseToServer(const CCommonActivateCruisePacket& packet, IServer* server,
                                       unsigned int sessionID)
    {
        server->ActivateCruise(sessionID, ToInfo(packet.Wire));
    }
} // namespace

void Fill(CCommonGoTradeLanePacket& packet, const GoTradelaneInfo& info)
{
    PayloadCommonGoTradelane& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.TradelaneRing1 = info.TradelaneRing1;
    wire.TradelaneRing2 = info.TradelaneRing2;
    wire.MidLane = info.MidLane ? 1u : 0u;
}

// Helpers local to this file.
namespace
{
    GoTradelaneInfo ToInfo(const PayloadCommonGoTradelane& wire)
    {
        GoTradelaneInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.TradelaneRing1 = wire.TradelaneRing1;
        info.TradelaneRing2 = wire.TradelaneRing2;
        info.MidLane = (wire.MidLane != 0);
        return info;
    }

    void DeliverGoTradelane(const CCommonGoTradeLanePacket& packet, IClient* client,
                            IChatClient*)
    {
        client->SendCommonGoTradeLane(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
    }

    void DeliverGoTradelaneToServer(const CCommonGoTradeLanePacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        server->GoTradelane(sessionID, ToInfo(packet.Wire));
    }
} // namespace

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

// Helpers local to this file.
namespace
{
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

    template<typename PacketType, void (IServer::*Method)(unsigned int, unsigned char*, int)>
    void DeliverBufferToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
    {
        (server->*Method)(sessionID, static_cast<unsigned char*>(packet.Wire.Buffer), (int)packet.Wire.Size);
    }

    void DeliverSetWeaponGroup(const CCommonSetWeaponGroupPacket& packet,
                               IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetWeaponGroup(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverSetVisitedState(const CCommonSetVisitedStatePacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetVisitedState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverRequestBestPath(const CCommonRequestBestPathPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestBestPath(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverRequestGroupPositions(const CCommonRequestGroupPositionsPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestGroupPositions(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverRequestPlayerStats(const CCommonRequestPlayerStatsPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestPlayerStats(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverSetMissionLog(const CCommonSetMissionLogPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetMissionLog(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverRequestRankLevel(const CCommonRequestRankLevelPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestRankLevel(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    void DeliverSetInterfaceState(const CCommonSetInterfaceStatePacket& packet,
                                  IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetInterfaceState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }
} // namespace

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

// Helpers local to this file.
namespace
{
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
} // namespace

void Fill(CCommonJettisonCargoPacket& packet, const JettisonCargoInfo& info)
{
    PayloadCommonJettisonCargo& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.ItemID = info.ItemID;
    wire.Count = info.Count;
}

// Helpers local to this file.
namespace
{
    JettisonCargoInfo ToInfo(const PayloadCommonJettisonCargo& wire)
    {
        JettisonCargoInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.ItemID = wire.ItemID;
        info.Count = wire.Count;
        return info;
    }

    void DeliverJettisonCargo(const CCommonJettisonCargoPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendCommonJettisonCargo(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
    }

    void DeliverJettisonCargoToServer(const CCommonJettisonCargoPacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        server->JettisonCargo(sessionID, ToInfo(packet.Wire));
    }
} // namespace

void Fill(CCommonActivateThrustersPacket& packet, const ActivateThrustersInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.Activate = info.Activate ? 1u : 0u;
}

// Helpers local to this file.
namespace
{
    ActivateThrustersInfo ToInfo(const PayloadCommonActivateThrusters& wire)
    {
        ActivateThrustersInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Activate = (wire.Activate != 0);
        return info;
    }

    void DeliverActivateThrusters(const CCommonActivateThrustersPacket& packet,
                                  IClient* client, IChatClient*)
    {
        client->SendCommonActivateThrusters(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
    }

    void DeliverActivateThrustersToServer(const CCommonActivateThrustersPacket& packet,
                                          IServer* server, unsigned int sessionID)
    {
        server->ActivateThrusters(sessionID, ToInfo(packet.Wire));
    }
} // namespace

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

// Helpers local to this file.
namespace
{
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

void Fill(CCommonTractorObjectsPacket& packet, const TractorObjectsInfo& info)
{
    packet.Wire = info;
}

// Helpers local to this file.
namespace
{
    void DeliverTractorObjects(const CCommonTractorObjectsPacket& packet,
                               IClient* client, IChatClient*)
    {
        client->SendCommonTractorObjects(LOCAL_CLIENT_ID, packet.Wire);
    }

    void DeliverTractorObjectsToServer(const CCommonTractorObjectsPacket& packet,
                                       IServer* server, unsigned int sessionID)
    {
        server->TractorObjects(sessionID, packet.Wire);
    }
} // namespace

const RPCClientBoundCodec COMMON_PACKET_CODECS[] = {
    { FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT),            RPCDeliverAs<DeliverUpdateObject> },
    { FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON),              RPCDeliverAs<DeliverFireWeapon> },
    { FLPacketOpcode(FLPACKET_COMMON_SETTARGET),               RPCDeliverAs<DeliverSetTarget> },
    { FLPacketOpcode(FLPACKET_COMMON_CHATMSG),                 RPCDeliverAs<DeliverChatMsg> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP),           RPCDeliverAs<DeliverActivateEquip> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE),          RPCDeliverAs<DeliverActivateCruise> },
    { FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE),             RPCDeliverAs<DeliverGoTradelane> },
    { FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE),           RPCDeliverAs<DeliverStopTradelane> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP),        RPCDeliverAs<DeliverSetWeaponGroup> },
    { FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE),            RPCDeliverAs<DeliverPlayerTrade> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE),       RPCDeliverAs<DeliverSetVisitedState> },
    { FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO),           RPCDeliverAs<DeliverJettisonCargo> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS),       RPCDeliverAs<DeliverActivateThrusters> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH),       RPCDeliverAs<DeliverRequestBestPath> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), RPCDeliverAs<DeliverRequestGroupPositions> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS),    RPCDeliverAs<DeliverRequestPlayerStats> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG),         RPCDeliverAs<DeliverSetMissionLog> },
    { FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL),      RPCDeliverAs<DeliverRequestRankLevel> },
    { FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG),           RPCDeliverAs<DeliverPopUpDialog> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE),     RPCDeliverAs<DeliverSetInterfaceState> },
    { FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS),          RPCDeliverAs<DeliverTractorObjects> },
};

const unsigned int COMMON_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(COMMON_PACKET_CODECS) / sizeof(COMMON_PACKET_CODECS[0]));

const RPCServerBoundCodec COMMON_SERVER_BOUND_CODECS[] = {
    { FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT),      RPCDeliverToServerAs<DeliverUpdateObjectToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON),        RPCDeliverToServerAs<DeliverFireWeaponToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SETTARGET),         RPCDeliverToServerAs<DeliverSetTargetToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_CHATMSG),           RPCDeliverToServerAs<DeliverChatMsgToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP),     RPCDeliverToServerAs<DeliverActivateEquipToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE),    RPCDeliverToServerAs<DeliverActivateCruiseToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE),       RPCDeliverToServerAs<DeliverGoTradelaneToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE),     RPCDeliverToServerAs<DeliverStopTradelaneToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetWeaponGroupPacket, &IServer::SetWeaponGroup>> },
    { FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE),      RPCDeliverToServerAs<DeliverPlayerTradeToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE),
      RPCDeliverToServerAs<DeliverBufferToServer<CCommonSetVisitedStatePacket, &IServer::SetVisitedState>> },
    { FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO),     RPCDeliverToServerAs<DeliverJettisonCargoToServer> },
    { FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), RPCDeliverToServerAs<DeliverActivateThrustersToServer> },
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
    { FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS),    RPCDeliverToServerAs<DeliverTractorObjectsToServer> },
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
