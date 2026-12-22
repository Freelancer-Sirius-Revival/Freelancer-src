// The fill functions of the channel-1 packets (FLPACKET_COMMON_*). Channel 1 travels in both
// directions: a sender of the local client proxy (LocalClientProxy.cpp) or of IServerImpl
// (IServerImpl.cpp) allocates its packet and passes it to the Fill overload of the packet's
// class with its own arguments; the client id or session id is not among them.
//
// The functions are defined in PayloadChannel1.cpp beside the packet's Deliver.
//
// Exists only in the decomp.

#pragma once

#include "CodecInternal.h"
#include "PacketClassesInternal.h"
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
inline void Fill(CLocalBufferPacket<ID>& packet, BufferBorrowed, const unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = const_cast<unsigned char*>(data);
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = false;
}

template<FLPacket ID>
inline void Fill(CLocalBufferPacket<ID>& packet, BufferTakenOver, unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = data;
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = true;
}

template<FLPacket ID>
inline void Fill(CLocalBufferPacket<ID>& packet, BufferCopied, const unsigned char* data,
                 unsigned int size)
{
    packet.Wire.Buffer = RPCCopyBlock(data, size);
    packet.Wire.Size = size;
    packet.Wire.OwnsBuffer = true;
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
void Fill(CCommonUpdateObjectPacket& packet, const CommonUpdateObjectInfo& info);
void Fill(CCommonUpdateObjectPacket& packet, const SPObjUpdateInfo& info);
void Fill(CCommonFireWeaponPacket& packet, const FireWeaponInfo& info);
void Fill(CCommonSetTargetPacket& packet, const SetTargetInfo& info);
void Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data);
void Fill(CCommonChatMsgPacket& packet, ServerBound, unsigned int size, const void* data,
          ChatID targetID);
void Fill(CCommonActivateEquipPacket& packet, const ActivateEquipInfo& info);
void Fill(CCommonActivateCruisePacket& packet, const ActivateCruiseInfo& info);
void Fill(CCommonGoTradeLanePacket& packet, const GoTradelaneInfo& info);
void Fill(CCommonStopTradeLanePacket& packet, ClientBound, unsigned int shipID);
void Fill(CCommonStopTradeLanePacket& packet, ServerBound, unsigned int shipID,
          unsigned int entranceRingID, unsigned int exitRingID);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeInitiate, unsigned int shipID);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeTerminate, int reason);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeSetMoney, unsigned int shipID,
          unsigned int money);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAddEquip, unsigned int shipID,
          const EquipDesc& item);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeDelEquip, unsigned int shipID,
          const EquipDesc& item);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeRequest, unsigned int shipID);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeAccept, unsigned int shipID, bool accepted);
void Fill(CCommonPlayerTradePacket& packet, PlayerTradeStopRequest, unsigned int shipID);
void Fill(CCommonJettisonCargoPacket& packet, const JettisonCargoInfo& info);
void Fill(CCommonActivateThrustersPacket& packet, const ActivateThrustersInfo& info);
void Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons);
void Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons);
void Fill(CCommonTractorObjectsPacket& packet, const TractorObjectsInfo& info);
