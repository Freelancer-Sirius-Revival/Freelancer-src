// The fill functions of the channel 3 packets (FLPACKET_CLIENT_*). The senders are the methods of
// IServerImpl; they leave the session id out.
//
// Exists only in the decomp.

#pragma once

#include "PacketClassesInternal.h"
#include "Server/IServer.h"

#include <list>

// The packets that carry one argument itself, a record or a number, use the general Fill of
// CLocalPacket. So do those with a PayloadClient record of several arguments; IServerImpl makes
// the record.

inline void Fill(CRPCCharacterIDPacket& packet, const CharacterID& charID)
{
    packet.Wire = charID;
}

void Fill(CClientRequestAddItemPacket& packet, unsigned int archID, const char* hardpoint, int count,
          float health, bool mounted);
void Fill(CClientRequestModifyItemPacket& packet, unsigned short equipID, const char* hardpoint,
          int count, float health, bool mounted);
void Fill(CClientSaveGamePacket& packet, const CharacterID& charID, const wchar_t* description);
void Fill(CClientTradeResponsePacket& packet, const unsigned char* data, int size);
void Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment);
void Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo);
