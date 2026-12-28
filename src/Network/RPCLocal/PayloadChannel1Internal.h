// The fill functions of the channel 1 packets (FLPACKET_COMMON_*). The senders are the methods of
// the local client proxy and of IServerImpl; they leave the client id or session id out.
//
// Exists only in the decomp.

#pragma once

#include "PacketDeliveryInternal.h"
#include "PacketClassesInternal.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"

// The direction, for the packets that the two directions fill differently.
struct ClientBound {};  // sent by the local client proxy
struct ServerBound {};  // sent by IServerImpl

inline void Fill(CCommonSetWeaponGroupPacket& packet, const unsigned char* text, unsigned int size)
{
    packet.Wire.assign(text, text + size);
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
void Fill(CCommonChatMsgPacket& packet, ClientBound, ChatID targetID, ChatID senderID,
          unsigned int size, const void* data);
void Fill(CCommonChatMsgPacket& packet, ServerBound, unsigned int size, const void* data,
          ChatID targetID);
void Fill(CCommonStopTradeLanePacket& packet, ClientBound, WorldObjectID shipID);
void Fill(CCommonStopTradeLanePacket& packet, ServerBound, WorldObjectID shipID,
          WorldObjectID entranceRingID, WorldObjectID exitRingID);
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
void Fill(CCommonPopUpDialogPacket& packet, ClientBound, const FmtStr& title, const FmtStr& text,
          unsigned int buttons);
void Fill(CCommonPopUpDialogPacket& packet, ServerBound, PopUpButton buttons);
