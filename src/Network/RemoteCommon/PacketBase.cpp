// The packet base shared by rpclocal.dll, RemoteClient.dll and RemoteServer.dll: the refcounted
// root and CDAPacket. Each DLL compiles this file and has its own Encode and Decode
// (RPCLocal/Transport.cpp, RemoteCommon/PacketFactory.cpp).
//
// Retail: rpclocal.dll, RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"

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
}

// Retail: 0x06da1370 (rpclocal)
CDAPacket::~CDAPacket()
{
}

void CDAPacket::Dump(std::ostream&) const
{
}
