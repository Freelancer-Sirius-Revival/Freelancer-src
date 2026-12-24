// The fill functions of the channel 3 packets (FLPACKET_CLIENT_*). The senders are the methods of
// IServerImpl; they leave the session id out.
//
// Exists only in the decomp.

#pragma once

#include "PacketClassesInternal.h"
#include "Server/IServer.h"

// Most packets use the general Fill of CLocalPacket: they carry the one argument of their method, or
// a PayloadClient record that IServerImpl makes from several. A text argument must not be null; the
// record copies it.

inline void Fill(CRPCCharacterIDPacket& packet, const CharacterID& charID)
{
    packet.Wire = charID;
}

void Fill(CClientTradeResponsePacket& packet, const unsigned char* data, int size);
void Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment);
void Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo);
