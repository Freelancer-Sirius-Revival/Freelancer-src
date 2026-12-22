// The 21 channel-1 (common) packet types, filled and delivered. Channel 1 travels in both
// directions: the senders of the local client proxy and of IServerImpl fill the payload through
// the Fill functions below (declared in PayloadChannel1Internal.h). Each type has two Deliver
// functions: one calls the real client (the table COMMON_PACKET_CODECS, read by
// IServerImpl::HandlePacket), the other the real server (COMMON_SERVER_BOUND_CODECS, read by
// RPCDispatchToServer). Where both directions rebuild the same argument record, one function
// does it for both.
//
// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket and of
// RPCDispatchToServer.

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

// Because the same types travel in BOTH directions, every layout has two independent
// readings: rpclocal's IClient method (server -> client) and its IServerImpl method
// (client -> server). Where a documented struct exists the two agree field for field.
//
// Every client-bound Deliver below makes the call of its HandlePacket case, with
// LOCAL_CLIENT_ID in place of the session id. Every server-bound Deliver (...ToServer) passes
// the session id the pump hands to RPCDispatchToServer, except STOP_TRADE_REQUEST.

// ===========================================================================
// ch1 op 0x01 FLPACKET_COMMON_UPDATEOBJECT
// ===========================================================================
void Fill(CCommonUpdateObjectPacket& packet, const CommonUpdateObjectInfo& info)
{
    packet.Wire = info;
}

// The IServer sender's record (IServerImpl::SPObjUpdate): the fields copy across by name, the
// double Timestamp narrowed to float.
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

    // SPObjUpdate widens the float timestamp back to double.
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

// ===========================================================================
// ch1 op 0x02 FLPACKET_COMMON_FIREWEAPON
// The argument struct is FireWeaponInfo (see IServerTypes.h).
// ===========================================================================
// The payload is the argument record; the packet holds its own copy of the hardpoint ids.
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

// ===========================================================================
// ch1 op 0x04 FLPACKET_COMMON_SETTARGET
// ===========================================================================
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

    // ===========================================================================
    // ch1 op 0x05 FLPACKET_COMMON_CHATMSG
    // The only channel-1 type that goes to the chat client rather than to IClient.
    // ===========================================================================
    // Only a non-null body with a non-zero size is copied; otherwise Size and Buffer stay
    // zero.
    void FillChatBody(PayloadCommonChatMsg& wire, unsigned int size, const void* data)
    {
        if (data != nullptr && size != 0)
        {
            wire.Size = size;
            wire.Buffer = RPCCopyBlock(data, size);
        }
    }
} // namespace

// The proxy's sender (IChatClient::SendCommonChatMsg): both chat ids go into the payload whole.
void Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data)
{
    packet.Wire.TargetID = targetID.ID;
    packet.Wire.SenderID = senderID.ID;
    FillChatBody(packet.Wire, size, data);
}

// IServerImpl::SubmitChat: the sender id and the system id are not sent, and SenderID is zero;
// the receiver rebuilds the two from the session id and -1.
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
    // The client receives the message under its local ID regardless of the target.
    void DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient)
    {
        const PayloadCommonChatMsg& wire = packet.Wire;
        chatClient->SendCommonChatMsg(ChatID(LOCAL_CLIENT_ID), ChatID(wire.SenderID),
                                      wire.Size, wire.Buffer);
    }

    // Only the player ID from the session identifies the sender.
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

// ===========================================================================
// ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP
// ===========================================================================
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
    // The ACTIVATEEQUIP record of both directions.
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

// ===========================================================================
// ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE
// ===========================================================================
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
    // The ACTIVATECRUISE record of both directions.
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

// ===========================================================================
// ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE
// ===========================================================================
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
    // The GOTRADELANE record of both directions.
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

// ===========================================================================
// ch1 op 0x10 FLPACKET_COMMON_STOPTRADELANE
// See the note on PayloadCommonStopTradelane.
// ===========================================================================
// The IClient sender sends the ship id only: the receiver gets 0 for both rings.
void Fill(CCommonStopTradeLanePacket& packet, ClientBound, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = 0;
    packet.Wire.TradelaneRing2 = 0;
}

// IServerImpl::StopTradelane sends ship, entrance and exit.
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

    // ===========================================================================
    // The buffer family. The senders fill these packets through the buffer templates of
    // PayloadChannel1Internal.h; the ownership tag of each sender is noted at the sender.
    // ===========================================================================

    // Toward the server: (session, Buffer, Size) to the packet's IServer method.
    template<typename PacketType, void (IServer::*Method)(unsigned int, unsigned char*, int)>
    void DeliverBufferToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
    {
        (server->*Method)(sessionID, static_cast<unsigned char*>(packet.Wire.Buffer), (int)packet.Wire.Size);
    }

    // op 0x11 FLPACKET_COMMON_SET_WEAPON_GROUP
    void DeliverSetWeaponGroup(const CCommonSetWeaponGroupPacket& packet,
                               IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetWeaponGroup(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x13 FLPACKET_COMMON_SET_VISITED_STATE
    void DeliverSetVisitedState(const CCommonSetVisitedStatePacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetVisitedState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x16 FLPACKET_COMMON_REQUEST_BEST_PATH
    void DeliverRequestBestPath(const CCommonRequestBestPathPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestBestPath(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x17 FLPACKET_COMMON_REQUEST_GROUP_POSITIONS
    void DeliverRequestGroupPositions(const CCommonRequestGroupPositionsPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestGroupPositions(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x18 FLPACKET_COMMON_REQUEST_PLAYER_STATS
    void DeliverRequestPlayerStats(const CCommonRequestPlayerStatsPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestPlayerStats(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x19 FLPACKET_COMMON_SET_MISSION_LOG
    void DeliverSetMissionLog(const CCommonSetMissionLogPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetMissionLog(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x1a FLPACKET_COMMON_REQUEST_RANK_LEVEL
    void DeliverRequestRankLevel(const CCommonRequestRankLevelPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestRankLevel(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // op 0x1c FLPACKET_COMMON_SET_INTERFACE_STATE
    void DeliverSetInterfaceState(const CCommonSetInterfaceStatePacket& packet,
                                  IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetInterfaceState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }
} // namespace

// ===========================================================================
// ch1 op 0x12 FLPACKET_COMMON_PLAYER_TRADE -- eight messages, one sub-switch.
//
// Each Fill writes its SubType and the fields its message needs; the others keep the
// constructor's defaults (EquipArchID 0xffffffff, every other field 0). So every message but
// ADD_TRADE_EQUIP and DEL_TRADE_EQUIP carries EquipArchID -1. The IServer senders that have
// no ship id (AcceptTrade, SetTradeMoney, AddTradeEquip, DelTradeEquip) pass 0.
// ===========================================================================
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

// As ADD_TRADE_EQUIP without the health: EquipStatus keeps the constructor's 0.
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
    // The equipment of ADD_TRADE_EQUIP and DEL_TRADE_EQUIP, for both directions:
    // EquipDesc::EquipDesc(), then SetArchID, SetCount, SetStatus and SetID. Only adding
    // equipment restores its status; removal skips SetStatus, so Health keeps the constructor's
    // default.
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
            // The byte goes out zero-extended; the sender only ever stored a bool's 0/1.
            client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, wire.ShipID, wire.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, wire.ShipID);
            break;
        default:
            // A packet with any other sub-type is dropped.
            break;
        }
    }

    // SET_TRADE_MONEY sends Money only, ACCEPT_TRADE the flag only; STOP_TRADE_REQUEST passes
    // ShipID in place of the session id.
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
            // A packet with any other sub-type is dropped.
            break;
        }
    }
} // namespace

// ===========================================================================
// ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO
// ===========================================================================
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
    // The JETTISONCARGO record of both directions.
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

// ===========================================================================
// ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS
// ===========================================================================
void Fill(CCommonActivateThrustersPacket& packet, const ActivateThrustersInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.Activate = info.Activate ? 1u : 0u;
}

// Helpers local to this file.
namespace
{
    // The ACTIVATETHRUSTERS record of both directions.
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

// ===========================================================================
// ch1 op 0x1b FLPACKET_COMMON_POP_UP_DIALOG
//
// Both FmtStrs are flattened through the COMMON.DLL exports (see the flattened-FmtStr
// section in PayloadChannel2RecordsInternal.h). GetFlattenedSize includes nested strings recursively.
// ===========================================================================
void Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons)
{
    PayloadCommonPopUpDialog& wire = packet.Wire;
    wire.TitleData = RPCFlattenFmtStr(title, wire.TitleSize);
    wire.TextData = RPCFlattenFmtStr(text, wire.TextSize);
    wire.Buttons = buttons;
}

// IServerImpl::PopUpDialog sends the clicked button only; the FmtStr fields stay zero.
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

    // Only Buttons is forwarded; the two FmtStr blocks (zero from the IServer sender) are not
    // read.
    void DeliverPopUpDialogToServer(const CCommonPopUpDialogPacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        server->PopUpDialog(sessionID, (PopUpButton)packet.Wire.Buttons);
    }
} // namespace

// ===========================================================================
// ch1 op 0x1d FLPACKET_COMMON_TRACTOROBJECTS
// ===========================================================================
// The packet holds its own copy of the target ids.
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

// ===========================================================================
// The tables, toward the client and toward the server. Order follows the opcode.
// ===========================================================================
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

// Looks up the deliver of a client-bound packet on the common and server channels.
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
        // SERVER_PACKET_CODECS lives in src/Network/RPCLocal/PayloadChannel2.cpp.
        codecs = SERVER_PACKET_CODECS;
        count = SERVER_PACKET_CODEC_COUNT;
    }
    // Channel 3 (client -> server) delivers to IServer, not IClient: see RPCFindServerBoundCodec
    // in src/Network/RPCLocal/PayloadChannel3.cpp.
    for (unsigned int i = 0; i < count; ++i)
    {
        if (codecs[i].Opcode == (unsigned short)opcode)
        {
            return codecs[i].Deliver;
        }
    }
    return nullptr;
}
