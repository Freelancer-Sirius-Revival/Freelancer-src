// The fill functions of the channel-1 packets (FLPACKET_COMMON_*). Channel 1 travels in both
// directions: a sender of the local client proxy (LocalClientProxy.cpp) or of IServerImpl
// (IServerImpl.cpp) allocates its packet and passes it to the Fill overload of the packet's
// class with its own arguments; the client id or session id is not among them. A Fill returns
// false only when a block cannot be allocated (memory exhausted), and the sender then releases
// the packet.
//
// The functions are defined in PayloadChannel1.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "PacketClasses.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"

// STOPTRADELANE, CHATMSG and POP_UP_DIALOG are filled differently by the two directions: their
// Fill overloads take the sender's direction first.
struct ClientBound {};  // a sender of the local client proxy (IClient)
struct ServerBound {};  // a sender of IServerImpl (IServer, IChatServer)

// The buffer family (CLocalBufferPacket, PayloadCommonBuffer): the sender says how the packet
// holds its bytes.
struct BufferBorrowed {};   // the caller's pointer; the packet does not free it
struct BufferTakenOver {};  // the caller's pointer; the packet frees the block
struct BufferCopied {};     // a copy in a block the packet owns

template<FLPacket ID>
inline bool Fill(CLocalBufferPacket<ID>& packet, BufferBorrowed, const unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = const_cast<unsigned char*>(data);
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = 0;
    return true;
}

template<FLPacket ID>
inline bool Fill(CLocalBufferPacket<ID>& packet, BufferTakenOver, unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = data;
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = 1;
    return true;
}

template<FLPacket ID>
inline bool Fill(CLocalBufferPacket<ID>& packet, BufferCopied, const unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = RPCCopyBlock(data, size);
    if (packet.Wire.Buffer == nullptr)
    {
        return false;
    }
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = 1;
    return true;
}

// PLAYER_TRADE carries eight messages, told apart by its SubType; each Fill overload takes its
// message's tag first. Both directions use the same overloads.
struct PlayerTradeInitiate {};
struct PlayerTradeTerminate {};
struct PlayerTradeSetMoney {};
struct PlayerTradeAddEquip {};
struct PlayerTradeDelEquip {};
struct PlayerTradeRequest {};
struct PlayerTradeAccept {};
struct PlayerTradeStopRequest {};

// UPDATEOBJECT: the IClient sender's record and the IServer sender's record.
bool Fill(CCommonUpdateObjectPacket& packet, const CommonUpdateObjectInfo& info);
bool Fill(CCommonUpdateObjectPacket& packet, const SPObjUpdateInfo& info);
bool Fill(CCommonFireWeaponPacket& packet, const FireWeaponInfo& info);
bool Fill(CCommonSetTargetPacket& packet, const SetTargetInfo& info);
bool Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data);
bool Fill(CCommonChatMsgPacket& packet, ServerBound, unsigned int size, const void* data,
          ChatID targetID);
bool Fill(CCommonActivateEquipPacket& packet, const ActivateEquipInfo& info);
bool Fill(CCommonActivateCruisePacket& packet, const ActivateCruiseInfo& info);
bool Fill(CCommonGoTradeLanePacket& packet, const GoTradelaneInfo& info);
bool Fill(CCommonStopTradeLanePacket& packet, ClientBound, unsigned int shipID);
bool Fill(CCommonStopTradeLanePacket& packet, ServerBound, unsigned int shipID,
          unsigned int entranceRingID, unsigned int exitRingID);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeInitiate, unsigned int shipID);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeTerminate, int reason);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeSetMoney, unsigned int shipID,
          unsigned int money);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeAddEquip, unsigned int shipID,
          const EquipDesc& item);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeDelEquip, unsigned int shipID,
          const EquipDesc& item);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeRequest, unsigned int shipID);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeAccept, unsigned int shipID, bool accepted);
bool Fill(CCommonPlayerTradePacket& packet, PlayerTradeStopRequest, unsigned int shipID);
bool Fill(CCommonJettisonCargoPacket& packet, const JettisonCargoInfo& info);
bool Fill(CCommonActivateThrustersPacket& packet, const ActivateThrustersInfo& info);
bool Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons);
bool Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons);
bool Fill(CCommonTractorObjectsPacket& packet, const TractorObjectsInfo& info);
