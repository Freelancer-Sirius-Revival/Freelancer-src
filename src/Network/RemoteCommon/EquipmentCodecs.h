// The base of the RPC packets that carry an equipment list, one RPCEquipWireRecord
// (RPC/EquipWireRecord.h) per item.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPC/Packet.h"
#include "RPC/EquipWireRecord.h"
#include <list>

class RPCWireStream;

class CServerEquipListPacketBase : public CDAPacket
{
public:
    explicit CServerEquipListPacketBase(unsigned int packetTypeID)
        : CDAPacket(packetTypeID) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::list<RPCEquipWireRecord> Equipment;
protected:
    void EncodeEquipment(RPCWireStream& stream);
    void DecodeEquipment(RPCWireStream& stream);
};
