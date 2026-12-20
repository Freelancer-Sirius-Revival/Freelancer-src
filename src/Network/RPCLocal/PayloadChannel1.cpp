// The 21 channel-1 (common) packet types, filled and delivered. Channel 1 travels in both
// directions: the senders of the local client proxy and of IServerImpl fill the payload through
// the Fill functions below (declared in PayloadChannel1.h). Each type has two Deliver
// functions: one calls the real client (the table COMMON_PACKET_CODECS, read by
// IServerImpl::HandlePacket), the other the real server (COMMON_SERVER_BOUND_CODECS, read by
// RPCDispatchToServer). Where both directions rebuild the same argument record, one function
// does it for both.
//
// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket and of
// RPCDispatchToServer.

#include "PayloadChannel1.h"
#include "Payloads.h"
#include "PacketClasses.h"
#include "RPC/IClient.h"
#include "Containers.h"
#include "Common/EquipDesc.h"
#include "Server/IServer.h"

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
// The IClient sender's record (CommonUpdateObjectInfo).
bool Fill(CCommonUpdateObjectPacket& packet, const CommonUpdateObjectInfo& info)
{
    PayloadCommonUpdateObject& wire = packet.Wire;
    wire.State = info.State;
    wire.ObjectID = info.ObjectID;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    wire.Timestamp = info.Timestamp;
    wire.Throttle = info.Throttle;
    return true;
}

// The IServer sender's record (IServerImpl::SPObjUpdate): the fields copy across by name, the
// double Timestamp narrowed to float and ThrottleBits copied bit for bit into Throttle.
bool Fill(CCommonUpdateObjectPacket& packet, const SPObjUpdateInfo& info)
{
    PayloadCommonUpdateObject& wire = packet.Wire;
    wire.State = info.State;
    wire.ObjectID = info.ObjectID;
    wire.Position = info.Position;
    wire.Orientation = info.Orientation;
    wire.Timestamp = (float)info.Timestamp;
    std::memcpy(&wire.Throttle, &info.ThrottleBits, sizeof(wire.Throttle));
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverUpdateObject(const CCommonUpdateObjectPacket& packet, IClient* client,
                             IChatClient*)
    {
        const PayloadCommonUpdateObject& wire = packet.Wire;
        CommonUpdateObjectInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        info.Timestamp = wire.Timestamp;
        info.Throttle = wire.Throttle;
        info.State = wire.State;
        client->SendCommonUpdateObject(LOCAL_CLIENT_ID, info);
        return true;
    }

    // SPObjUpdate: the wire float Timestamp is widened into the record's double, and Throttle
    // is copied bit for bit into ThrottleBits.
    bool DeliverUpdateObjectToServer(const CCommonUpdateObjectPacket& packet, IServer* server,
                                     unsigned int sessionID)
    {
        const PayloadCommonUpdateObject& wire = packet.Wire;
        SPObjUpdateInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        info.Timestamp = (double)wire.Timestamp;
        std::memcpy(&info.ThrottleBits, &wire.Throttle, sizeof(info.ThrottleBits));
        info.State = wire.State;
        server->SPObjUpdate(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x02 FLPACKET_COMMON_FIREWEAPON
// The argument struct is FireWeaponInfo (see IServerTypes.h).
// ===========================================================================
// The hardpoint ids are copied into a block the packet owns; an empty list leaves the
// constructor's null triple.
bool Fill(CCommonFireWeaponPacket& packet, const FireWeaponInfo& info)
{
    PayloadCommonFireWeapon& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.TargetPos = info.TargetPos;
    const unsigned int count = (unsigned int)info.Hardpoints.size();
    if (count != 0)
    {
        unsigned short* block = static_cast<unsigned short*>(
            RPCCopyBlock(info.Hardpoints.data(), count * 2));
        if (block == nullptr)
        {
            return false;
        }
        wire.Hardpoints.Begin = block;
        wire.Hardpoints.End = block + count;
        wire.Hardpoints.Cap = block + count;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The FIREWEAPON record of both directions: the object id and target position copied from
    // the payload, then the hardpoint list assigned as a vector (an empty source leaves it
    // empty, otherwise one block of count*2 bytes holds a COPY, never the packet's block). The
    // record's destructor frees the copy after the call.
    FireWeaponInfo ToInfo(const PayloadCommonFireWeapon& wire)
    {
        FireWeaponInfo info;
        info.ObjectID = wire.ObjectID;
        info.TargetPos = wire.TargetPos;
        const unsigned int count = wire.Hardpoints.Count();
        if (count != 0)
        {
            info.Hardpoints.assign(wire.Hardpoints.Begin, wire.Hardpoints.Begin + count);
        }
        return info;
    }

    bool DeliverFireWeapon(const CCommonFireWeaponPacket& packet, IClient* client,
                           IChatClient*)
    {
        client->SendCommonFireWeapon(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverFireWeaponToServer(const CCommonFireWeaponPacket& packet, IServer* server,
                                   unsigned int sessionID)
    {
        server->FireWeapon(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x04 FLPACKET_COMMON_SETTARGET
// ===========================================================================
bool Fill(CCommonSetTargetPacket& packet, const SetTargetInfo& info)
{
    PayloadCommonSetTarget& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.TargetObjectID = info.TargetObjectID;
    wire.SubObjID = info.SubObjID;
    wire.TargetSubObjID = info.TargetSubObjID;
    return true;
}

// Helpers local to this file.
namespace
{
    // The SETTARGET record of both directions. The wire packs both ids first, SetTargetInfo
    // interleaves them.
    SetTargetInfo ToInfo(const PayloadCommonSetTarget& wire)
    {
        SetTargetInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.TargetObjectID = wire.TargetObjectID;
        info.TargetSubObjID = wire.TargetSubObjID;
        return info;
    }

    bool DeliverSetTarget(const CCommonSetTargetPacket& packet, IClient* client,
                          IChatClient*)
    {
        client->SendCommonSetTarget(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverSetTargetToServer(const CCommonSetTargetPacket& packet, IServer* server,
                                  unsigned int sessionID)
    {
        server->SetTarget(sessionID, ToInfo(packet.Wire));
        return true;
    }

    // ===========================================================================
    // ch1 op 0x05 FLPACKET_COMMON_CHATMSG
    // The only channel-1 type that goes to the chat client rather than to IClient.
    // ===========================================================================
    // Only a non-null body with a non-zero size is copied; otherwise Size and Buffer keep the
    // constructor's zeros.
    bool FillChatBody(PayloadCommonChatMsg& wire, unsigned int size, const void* data)
    {
        if (data != nullptr && size != 0)
        {
            wire.Size = size;
            wire.Buffer = RPCCopyBlock(data, size);
            if (wire.Buffer == nullptr)
            {
                return false;
            }
        }
        return true;
    }
} // namespace

// The proxy's sender (IChatClient::SendCommonChatMsg): both chat ids go into the payload whole.
bool Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data)
{
    packet.Wire.TargetID = targetID.ID;
    packet.Wire.SenderID = senderID.ID;
    return FillChatBody(packet.Wire, size, data);
}

// IServerImpl::SubmitChat: the sender id and the system id are not sent, and SenderID is zero;
// the receiver rebuilds the two from the session id and -1.
bool Fill(CCommonChatMsgPacket& packet, ServerBound, unsigned int size, const void* data,
          ChatID targetID)
{
    packet.Wire.TargetID = targetID.ID;
    packet.Wire.SenderID = 0;
    return FillChatBody(packet.Wire, size, data);
}

// Helpers local to this file.
namespace
{
    // The first argument is a 4-byte struct, the word 1 then two zero bytes, i.e. the dword 1.
    bool DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient)
    {
        const PayloadCommonChatMsg& wire = packet.Wire;
        // SenderID, Size and Buffer go out with a literal 1; TargetID is written by the
        // sender and then never read.
        chatClient->SendCommonChatMsg(ChatID(1), ChatID(wire.SenderID), wire.Size, wire.Buffer);
        return true;
    }

    // IChatServer::SubmitChat(session & 0xffff, Size, Buffer, TargetID, -1). Without a chat
    // server the packet is not delivered.
    bool DeliverChatMsgToServer(const CCommonChatMsgPacket& packet, IServer*,
                                unsigned int sessionID)
    {
        IChatServer* const chatServer = RPCSession().RealChatServer;
        if (chatServer == nullptr)
        {
            return false;
        }
        const PayloadCommonChatMsg& wire = packet.Wire;
        const ChatID sender(sessionID & 0xffff);
        const ChatID target(wire.TargetID);
        chatServer->SubmitChat(sender, wire.Size, wire.Buffer, target, -1);
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP
// ===========================================================================
bool Fill(CCommonActivateEquipPacket& packet, const ActivateEquipInfo& info)
{
    PayloadCommonActivateEquip& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.Activate = info.Activate ? 1u : 0u;
    wire.EquipID = info.EquipID;
    return true;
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

    bool DeliverActivateEquip(const CCommonActivateEquipPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendCommonActivateEquip(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverActivateEquipToServer(const CCommonActivateEquipPacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        server->ActivateEquip(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE
// ===========================================================================
bool Fill(CCommonActivateCruisePacket& packet, const ActivateCruiseInfo& info)
{
    PayloadCommonActivateCruise& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.Activate = info.Activate ? 1u : 0u;
    wire.DisruptCruise = info.DisruptCruise ? 1u : 0u;
    return true;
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

    bool DeliverActivateCruise(const CCommonActivateCruisePacket& packet,
                               IClient* client, IChatClient*)
    {
        client->SendCommonActivateCruise(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverActivateCruiseToServer(const CCommonActivateCruisePacket& packet, IServer* server,
                                       unsigned int sessionID)
    {
        server->ActivateCruise(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE
// ===========================================================================
bool Fill(CCommonGoTradeLanePacket& packet, const GoTradelaneInfo& info)
{
    PayloadCommonGoTradelane& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.TradelaneRing1 = info.TradelaneRing1;
    wire.TradelaneRing2 = info.TradelaneRing2;
    wire.MidLane = info.MidLane ? 1u : 0u;
    return true;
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

    bool DeliverGoTradelane(const CCommonGoTradeLanePacket& packet, IClient* client,
                            IChatClient*)
    {
        client->SendCommonGoTradeLane(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverGoTradelaneToServer(const CCommonGoTradeLanePacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        server->GoTradelane(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x10 FLPACKET_COMMON_STOPTRADELANE
// See the note on PayloadCommonStopTradelane.
// ===========================================================================
// The IClient sender sends the ship id only: the receiver gets 0 for both rings.
bool Fill(CCommonStopTradeLanePacket& packet, ClientBound, unsigned int shipID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = 0;
    packet.Wire.TradelaneRing2 = 0;
    return true;
}

// IServerImpl::StopTradelane sends ship, entrance and exit.
bool Fill(CCommonStopTradeLanePacket& packet, ServerBound, unsigned int shipID,
          unsigned int entranceRingID, unsigned int exitRingID)
{
    packet.Wire.ShipID = shipID;
    packet.Wire.TradelaneRing1 = entranceRingID;
    packet.Wire.TradelaneRing2 = exitRingID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverStopTradelane(const CCommonStopTradeLanePacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        client->SendCommonStopTradeLane(LOCAL_CLIENT_ID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
        return true;
    }

    bool DeliverStopTradelaneToServer(const CCommonStopTradeLanePacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        server->StopTradelane(sessionID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
        return true;
    }

    // ===========================================================================
    // The buffer family. The senders fill these packets through the buffer templates of
    // PayloadChannel1.h; the ownership tag of each sender is noted at the sender.
    // ===========================================================================

    // Toward the server: (session, Buffer, Size) to the packet's IServer method.
    template<typename PacketType, void (IServer::*Method)(unsigned int, unsigned char*, int)>
    bool DeliverBufferToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
    {
        (server->*Method)(sessionID, static_cast<unsigned char*>(packet.Wire.Buffer), (int)packet.Wire.Size);
        return true;
    }

    // op 0x11 FLPACKET_COMMON_SET_WEAPON_GROUP
    bool DeliverSetWeaponGroup(const CCommonSetWeaponGroupPacket& packet,
                               IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetWeaponGroup(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x13 FLPACKET_COMMON_SET_VISITED_STATE
    bool DeliverSetVisitedState(const CCommonSetVisitedStatePacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetVisitedState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x16 FLPACKET_COMMON_REQUEST_BEST_PATH
    bool DeliverRequestBestPath(const CCommonRequestBestPathPacket& packet,
                                IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestBestPath(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x17 FLPACKET_COMMON_REQUEST_GROUP_POSITIONS
    bool DeliverRequestGroupPositions(const CCommonRequestGroupPositionsPacket& packet,
                                      IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestGroupPositions(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x18 FLPACKET_COMMON_REQUEST_PLAYER_STATS
    bool DeliverRequestPlayerStats(const CCommonRequestPlayerStatsPacket& packet,
                                   IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestPlayerStats(LOCAL_CLIENT_ID, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x19 FLPACKET_COMMON_SET_MISSION_LOG
    bool DeliverSetMissionLog(const CCommonSetMissionLogPacket& packet,
                              IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetMissionLog(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x1a FLPACKET_COMMON_REQUEST_RANK_LEVEL
    bool DeliverRequestRankLevel(const CCommonRequestRankLevelPacket& packet,
                                 IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestRankLevel(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x1c FLPACKET_COMMON_SET_INTERFACE_STATE
    bool DeliverSetInterfaceState(const CCommonSetInterfaceStatePacket& packet,
                                  IClient* client, IChatClient*)
    {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetInterfaceState(LOCAL_CLIENT_ID, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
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
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeInitiate, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_INITIATE_TRADE;
    packet.Wire.ShipID = shipID;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeTerminate, int reason)
{
    packet.Wire.SubType = PLAYER_TRADE_TERMINATE_TRADE;
    packet.Wire.Reason = (unsigned int)reason;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeSetMoney, unsigned int shipID,
          unsigned int money)
{
    packet.Wire.SubType = PLAYER_TRADE_SET_TRADE_MONEY;
    packet.Wire.ShipID = shipID;
    packet.Wire.Money = money;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeAddEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.SubType = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
    packet.Wire.EquipStatus = item.Health;
    return true;
}

// As ADD_TRADE_EQUIP without the health: EquipStatus keeps the constructor's 0.
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeDelEquip, unsigned int shipID,
          const EquipDesc& item)
{
    packet.Wire.SubType = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet.Wire.ShipID = shipID;
    packet.Wire.EquipArchID = item.ArchID;
    packet.Wire.EquipCount = (unsigned int)item.Count;
    packet.Wire.EquipID = item.ID;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeRequest, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_REQUEST_TRADE;
    packet.Wire.ShipID = shipID;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeAccept, unsigned int shipID, bool accepted)
{
    packet.Wire.SubType = PLAYER_TRADE_ACCEPT_TRADE;
    packet.Wire.ShipID = shipID;
    packet.Wire.Accepted = accepted ? 1u : 0u;
    return true;
}

bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeStopRequest, unsigned int shipID)
{
    packet.Wire.SubType = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet.Wire.ShipID = shipID;
    return true;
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

    bool DeliverPlayerTrade(const CCommonPlayerTradePacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.SubType)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(LOCAL_CLIENT_ID, wire.ShipID);
            return true;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(LOCAL_CLIENT_ID, (int)wire.Reason);
            return true;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(LOCAL_CLIENT_ID, wire.ShipID, wire.Money);
            return true;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
            client->SendCommonPlayerTradeAddTradeEquip(LOCAL_CLIENT_ID, wire.ShipID, ToTradeEquip(wire));
            return true;
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
            client->SendCommonPlayerTradeDelTradeEquip(LOCAL_CLIENT_ID, wire.ShipID, ToTradeEquip(wire));
            return true;
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(LOCAL_CLIENT_ID, wire.ShipID);
            return true;
        case PLAYER_TRADE_ACCEPT_TRADE:
            // The byte goes out zero-extended; the sender only ever stored a bool's 0/1.
            client->SendCommonPlayerTradeAcceptTrade(LOCAL_CLIENT_ID, wire.ShipID, wire.Accepted != 0);
            return true;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(LOCAL_CLIENT_ID, wire.ShipID);
            return true;
        default:
            // Any other sub-type falls out and the packet is dropped.
            return false;
        }
    }

    // SET_TRADE_MONEY sends Money only, ACCEPT_TRADE the flag only; STOP_TRADE_REQUEST passes
    // ShipID in place of the session id.
    bool DeliverPlayerTradeToServer(const CCommonPlayerTradePacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.SubType)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            server->InitiateTrade(sessionID, wire.ShipID);
            return true;
        case PLAYER_TRADE_TERMINATE_TRADE:
            server->TerminateTrade(sessionID, (TradeEndReason)wire.Reason);
            return true;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            server->SetTradeMoney(sessionID, wire.Money);
            return true;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
            server->AddTradeEquip(sessionID, ToTradeEquip(wire));
            return true;
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
            server->DelTradeEquip(sessionID, ToTradeEquip(wire));
            return true;
        case PLAYER_TRADE_REQUEST_TRADE:
            server->RequestTrade(sessionID, wire.ShipID);
            return true;
        case PLAYER_TRADE_ACCEPT_TRADE:
            server->AcceptTrade(sessionID, wire.Accepted != 0);
            return true;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            server->StopTradeRequest(wire.ShipID);
            return true;
        default:
            // Any other sub-type falls out and the packet is dropped.
            return false;
        }
    }
} // namespace

// ===========================================================================
// ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO
// ===========================================================================
bool Fill(CCommonJettisonCargoPacket& packet, const JettisonCargoInfo& info)
{
    PayloadCommonJettisonCargo& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.ItemID = info.ItemID;
    wire.Count = info.Count;
    return true;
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

    bool DeliverJettisonCargo(const CCommonJettisonCargoPacket& packet,
                              IClient* client, IChatClient*)
    {
        client->SendCommonJettisonCargo(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverJettisonCargoToServer(const CCommonJettisonCargoPacket& packet, IServer* server,
                                      unsigned int sessionID)
    {
        server->JettisonCargo(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS
// ===========================================================================
bool Fill(CCommonActivateThrustersPacket& packet, const ActivateThrustersInfo& info)
{
    packet.Wire.ObjectID = info.ObjectID;
    packet.Wire.Activate = info.Activate ? 1u : 0u;
    return true;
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

    bool DeliverActivateThrusters(const CCommonActivateThrustersPacket& packet,
                                  IClient* client, IChatClient*)
    {
        client->SendCommonActivateThrusters(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverActivateThrustersToServer(const CCommonActivateThrustersPacket& packet,
                                          IServer* server, unsigned int sessionID)
    {
        server->ActivateThrusters(sessionID, ToInfo(packet.Wire));
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x1b FLPACKET_COMMON_POP_UP_DIALOG
//
// Both FmtStrs are flattened through the COMMON.DLL exports (see the flattened-FmtStr
// section in Payloads.h). GetFlattenedSize includes nested strings recursively.
// ===========================================================================
// A block that cannot be allocated (memory exhausted) fails the packet; the packet's destructor
// frees a title block already made.
bool Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons)
{
    PayloadCommonPopUpDialog& wire = packet.Wire;
    wire.TitleData = RPCFlattenFmtStr(title, wire.TitleSize);
    if (wire.TitleData == nullptr)
    {
        return false;
    }
    wire.TextData = RPCFlattenFmtStr(text, wire.TextSize);
    if (wire.TextData == nullptr)
    {
        return false;
    }
    wire.Buttons = buttons;
    return true;
}

// IServerImpl::PopUpDialog sends the clicked button only; the FmtStr fields keep the
// constructor's zeros.
bool Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons)
{
    packet.Wire.Buttons = (unsigned int)buttons;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverPopUpDialog(const CCommonPopUpDialogPacket& packet, IClient* client,
                            IChatClient*)
    {
        const PayloadCommonPopUpDialog& wire = packet.Wire;
        FmtStr title;
        FmtStr text;
        RPCUnflattenFmtStr(title, wire.TitleData, wire.TitleSize);
        RPCUnflattenFmtStr(text, wire.TextData, wire.TextSize);
        client->SendCommonPopUpDialog(LOCAL_CLIENT_ID, title, text, wire.Buttons);
        return true;
    }

    // Only Buttons is forwarded; the two FmtStr blocks (zero from the IServer sender) are not
    // read.
    bool DeliverPopUpDialogToServer(const CCommonPopUpDialogPacket& packet, IServer* server,
                                    unsigned int sessionID)
    {
        server->PopUpDialog(sessionID, (PopUpButton)packet.Wire.Buttons);
        return true;
    }
} // namespace

// ===========================================================================
// ch1 op 0x1d FLPACKET_COMMON_TRACTOROBJECTS
// ===========================================================================
// The packet owns a copy of the target IDs until delivery completes; an empty list leaves the
// constructor's null triple.
bool Fill(CCommonTractorObjectsPacket& packet, const TractorObjectsInfo& info)
{
    PayloadCommonTractorObjects& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.TractorEquipID = info.TractorEquipID;
    const unsigned int count = (unsigned int)info.TargetIDs.size();
    if (count != 0)
    {
        unsigned int* block = static_cast<unsigned int*>(
            RPCCopyBlock(info.TargetIDs.data(), count * 4));
        if (block == nullptr)
        {
            return false;
        }
        wire.TargetIDs.Begin = block;
        wire.TargetIDs.End = block + count;
        wire.TargetIDs.Cap = block + count;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The TRACTOROBJECTS record of both directions: the object id and the tractor equip id
    // from the payload, then the target list assigned as a vector<uint> (an empty source leaves
    // it empty, otherwise one block of count*4 bytes holds a COPY). The record's destructor
    // frees the copy after the call.
    TractorObjectsInfo ToInfo(const PayloadCommonTractorObjects& wire)
    {
        TractorObjectsInfo info = {};
        info.ObjectID = wire.ObjectID;
        info.TractorEquipID = wire.TractorEquipID;
        const unsigned int count = wire.TargetIDs.Count();
        if (count != 0)
        {
            info.TargetIDs.assign(wire.TargetIDs.Begin, wire.TargetIDs.End);
        }
        return info;
    }

    bool DeliverTractorObjects(const CCommonTractorObjectsPacket& packet,
                               IClient* client, IChatClient*)
    {
        client->SendCommonTractorObjects(LOCAL_CLIENT_ID, ToInfo(packet.Wire));
        return true;
    }

    bool DeliverTractorObjectsToServer(const CCommonTractorObjectsPacket& packet,
                                       IServer* server, unsigned int sessionID)
    {
        server->TractorObjects(sessionID, ToInfo(packet.Wire));
        return true;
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
