// The transport of rpclocal: its part of CDAPacket and CPacketFactory (the shared part is
// RemoteCommon/PacketBase.cpp), the packet queues and the session.
//
// Retail: rpclocal.dll.

#include "TransportInternal.h"
#include "ContainersInternal.h"
#include "Server/IServerTypes.h"
#include "PacketClassesInternal.h"

#include <new>
#include <ostream>
#include <cstring>
#include <cstdio>

// The packets are passed as pointers, so nothing encodes or decodes them.
// Retail: 0x06da13d0
unsigned int CDAPacket::Encode(unsigned char**, unsigned int, unsigned int* outLength)
{
    *outLength = 0;
    return 0;
}

// Retail: 0x06da1470
unsigned int CDAPacket::Decode(const unsigned char*, unsigned int, unsigned int* outLength)
{
    *outLength = 0;
    return 0;
}

CPacketFactory::CPacketFactory()
{
}

// Variables local to this file.
namespace
{
    LocalSession s_Session;
} // namespace

LocalSession& RPCSession()
{
    return s_Session;
}

void RPCEndSession()
{
    delete s_Session.Connection;
    s_Session = LocalSession();
}

// Retail: 0x06d95e50
CPacketFactory* RPCGetPacketFactory()
{
    if (s_Session.Factory == nullptr)
    {
        s_Session.Factory = new CPacketFactory();
    }
    return s_Session.Factory;
}

// Writes only the header line: without Encode and Decode there are no counts. Does nothing when
// the file cannot be opened.
// Retail: 0x06d961b0
void CPacketFactory::DumpStats(const char* name) const
{
    FILE* file = fopen(name, "w");
    if (file == nullptr)
    {
        return;
    }
    fprintf(file,
            "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,"
            "Exec Time Total,Exec Time Avg,"
            "Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    fclose(file);
}

// Helpers local to this file.
namespace
{
    // Null when the queue is empty.
    CDAPacket* PopPacket(std::deque<CDAPacket*>& queue)
    {
        if (queue.empty())
        {
            return nullptr;
        }
        CDAPacket* packet = queue.front();
        queue.pop_front();
        return packet;
    }

    // Deletes the packets without regard to their references. A null entry ends it.
    void DeletePackets(std::deque<CDAPacket*>& queue)
    {
        while (!queue.empty())
        {
            CDAPacket* packet = queue.front();
            if (packet == nullptr)
            {
                break;
            }
            queue.pop_front();
            delete packet;
        }
    }
} // namespace

// Retail: 0x06d857c0
RPCConnection::~RPCConnection()
{
    DeletePackets(m_ClientBound);
    DeletePackets(m_ServerBound);
}

// Retail: 0x06d86150
void RPCConnection::PushServerBound(CDAPacket* packet)
{
    m_ServerBound.push_back(packet);
}

// Retail: 0x06d86580
CDAPacket* RPCConnection::PopServerBound()
{
    return PopPacket(m_ServerBound);
}

// Retail: 0x06d85e00
void RPCConnection::PushClientBound(CDAPacket* packet)
{
    m_ClientBound.push_back(packet);
}

// Retail: 0x06d864a0
CDAPacket* RPCConnection::PopClientBound()
{
    return PopPacket(m_ClientBound);
}

// Retail: 0x06d88280
RPCConnection* RPCCreateConnection()
{
    if (s_Session.Connection == nullptr)
    {
        s_Session.Connection = new RPCConnection();
    }
    return s_Session.Connection;
}
