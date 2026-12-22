// The fill functions of the channel 1 packets (FLPACKET_COMMON_*). The senders are the methods of
// the local client proxy and of IServerImpl; they leave the client id or session id out.
//
// Exists only in the decomp.

#pragma once

#include "CodecInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"

// The direction, for the packets that the two directions fill differently.
struct ClientBound {};  // sent by the local client proxy
struct ServerBound {};  // sent by IServerImpl

// How the packet holds the bytes of a block.
struct BufferBorrowed {};   // the caller's block; the packet does not free it
struct BufferTakenOver {};  // the caller's block; the packet frees it
struct BufferCopied {};     // a copy that the packet owns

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

// The messages of PLAYER_TRADE.
struct PlayerTradeInitiate {};
struct PlayerTradeTerminate {};
struct PlayerTradeSetMoney {};
struct PlayerTradeAddEquip {};
struct PlayerTradeDelEquip {};
struct PlayerTradeRequest {};
struct PlayerTradeAccept {};
struct PlayerTradeStopRequest {};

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
