// The packet base shared by rpclocal.dll, RemoteClient.dll and RemoteServer.dll: the refcounted
// root, CDAPacket and the packet-type registry. Each DLL compiles this file and has its own
// factory instance, factory constructor, Encode, Decode and statistics file
// (RPCLocal/Transport.cpp, RemoteCommon/PacketFactory.cpp).
//
// Retail: rpclocal.dll, RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"

#include <map>
#include <ostream>

// Retail: 0x06d8f4c0 (rpclocal)
CRPCRefObject::~CRPCRefObject()
{
}

// A count already at zero destroys nothing.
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

// MarshalLimit and the marshal buffer stay uninitialised.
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

void CDAPacket::Dump(std::ostream&) const
{
}

// Retail: 0x06d95f30 (rpclocal)
CPacketFactory::~CPacketFactory()
{
    for (auto const& [id, info] : m_Types)
    {
        delete info;
    }
}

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

// The packet id is (channel << 16) | opcode.
// Retail: 0x06d96300 (rpclocal), 0x06be1750 (RemoteServer)
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket)
{
    if (outPacket == nullptr)
    {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID =
        ((channel & RPC_PACKET_WORD_MASK) << RPC_PACKET_CHANNEL_SHIFT) | (opcode & RPC_PACKET_WORD_MASK);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end())
    {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->Factory(outPacket);
}
