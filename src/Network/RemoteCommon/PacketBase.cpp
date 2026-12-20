// The packet base shared by rpclocal.dll, RemoteClient.dll and RemoteServer.dll: the
// refcounted root, the CDAPacket constructor, destructor and dump, and the packet-type
// registry. Each DLL compiles this file and keeps its own factory instance, factory
// constructor, Encode, Decode and statistics file (src/Network/RPCLocal/Transport.cpp,
// src/Network/RemoteCommon/PacketFactory.cpp).
//
// Retail: rpclocal.dll, RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"

#include <map>
#include <ostream>

// Retail: 0x06d8f4c0 (rpclocal)
CRPCRefObject::~CRPCRefObject()
{
}

// Only the decrement that reaches zero destroys; a count already at zero is returned
// untouched.
// Retail: 0x06d8f4a0 (rpclocal)
unsigned int CRPCRefObject::Release()
{
    if (UsageCount != 0 && --UsageCount == 0)
    {
        delete this;
        return 0;
    }
    return UsageCount;
}

// The use count is 1 (CRPCRefObject's); MarshalLimit and the marshal buffer are left alone.
CDAPacket::CDAPacket(unsigned int packetID) : PacketID(packetID)
{
    MarshalCursor = 0;
    MarshalError = 0;
    Field_0x08 = nullptr;
}

// Retail: 0x06da1370 (rpclocal)
CDAPacket::~CDAPacket()
{
}

// The body most classes keep; the classes with a dump of their own override it.
void CDAPacket::Dump(std::ostream&) const
{
}

// Frees every record; the map and the base destructor do the rest. Reached through
// CRPCRefObject::Release.
// Retail: 0x06d95f30 (rpclocal)
CPacketFactory::~CPacketFactory()
{
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin(); it != m_Types.end(); ++it)
    {
        delete it->second;
    }
}

// Finds the id first (PACKET_REGISTER_DUPLICATE when it is in the map), then stores a new record
// with the factory and the name through the map's operator[].
// Retail: 0x06d960a0 (rpclocal), 0x06be14f0 (RemoteServer), 0x06b3b220 (RemoteClient)
int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory)
{
    if (m_Types.find(packetID) != m_Types.end())
    {
        return PACKET_REGISTER_DUPLICATE;
    }
    PacketTypeInfo* info = new PacketTypeInfo();
    info->Factory = factory;
    info->Name = name;
    m_Types[packetID] = info;
    return 0;
}

// A null outPacket returns PACKET_ALLOCATE_NULL_OUT; the id is (channel word << 16) | opcode
// word; an unknown id returns PACKET_ALLOCATE_UNKNOWN_TYPE; otherwise the factory's own answer
// is returned. *outPacket is not pre-cleared here: every factory does that.
// Retail: 0x06d96300 (rpclocal), 0x06be1750 (RemoteServer)
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket)
{
    if (outPacket == nullptr)
    {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID = ((channel & 0xffff) << 16) | (opcode & 0xffff);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end())
    {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->Factory(outPacket);
}
