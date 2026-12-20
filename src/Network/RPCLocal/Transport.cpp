// The transport of rpclocal: the refcounted packet base, the packet-type registry and the
// CDAConnection queues. The classes are declared in Transport.h.
//
// Retail: rpclocal.dll.

#include "Transport.h"
#include "Payloads.h"
#include "Containers.h"
#include "Server/IServerTypes.h"
#include "PacketClasses.h"

#include <new>
#include <ostream>
#include <cstring>
#include <cstdio>

// ===========================================================================
// CRPCRefObject -- the refcounted root.
// ===========================================================================

// Only restores the vtable.
// Retail: 0x06d8f4c0
CRPCRefObject::~CRPCRefObject()
{
}

// Only the decrement that reaches zero destroys; a count already at zero is
// returned untouched.
// Retail: 0x06d8f4a0
unsigned int CRPCRefObject::Release()
{
    if (UsageCount == 0)
    {
        return UsageCount;
    }
    --UsageCount;
    if (UsageCount != 0)
    {
        return UsageCount;
    }
    delete this;
    return 0;
}

// ===========================================================================
// CDAPacket -- the packet base class.
// ===========================================================================

// The five CDAPacket stores every packet constructor makes: the use count 1
// (CRPCRefObject's), Field_0x08, MarshalCursor and MarshalError zero, PacketID the packet id.
// MarshalLimit and the marshal buffer are left alone.
CDAPacket::CDAPacket(unsigned int packetID)
    : Field_0x08(nullptr), PacketID(packetID), MarshalCursor(0), MarshalError(0)
{
}

// Retail: 0x06da1370
CDAPacket::~CDAPacket()
{
}

// Local packets cross by pointer; nothing encodes them. Every class keeps this body and
// Decode's.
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

// The empty body 150 classes keep. Twelve override it.
void CDAPacket::Dump(std::ostream&) const
{
}

// The two links every node starts with.
struct RPCEmbeddedListNode
{
    RPCEmbeddedListNode* Next;
    RPCEmbeddedListNode* Prev;
};

// The MSVCP60 std::list header, as every embedded list in this module wears it.
// Type-agnostic on purpose: the node size comes from the caller, so one body covers
// node sizes 0x0c, 0x10, 0x14 and 0x50 alike.
struct RPCEmbeddedListHeader
{
    unsigned char Allocator;
    RPCEmbeddedListNode* Head;     // the sentinel node
    unsigned int Size;
};

// Nothing is tested, not even the operator new result; the sentinel's value bytes are left as
// operator new returned them.
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize)
{
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    header->Allocator = 0;
    RPCEmbeddedListNode* sentinel =
        static_cast<RPCEmbeddedListNode*>(::operator new(nodeSize));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    header->Size = 0;
    header->Head = sentinel;
}

// list::erase in a loop, then the sentinel.
void RPCPacketDestroyEmbeddedList(void* listHeader)
{
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    RPCEmbeddedListNode* sentinel = header->Head;
    RPCEmbeddedListNode* node = sentinel->Next;
    while (node != sentinel)
    {
        RPCEmbeddedListNode* erased = node;
        node = node->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --header->Size;
    }
    ::operator delete(header->Head);
    header->Head = nullptr;
    header->Size = 0;
}

// ===========================================================================
// CPacketFactory -- the packet-type registry.
// Registration call: RegisterType(channel << 16 | opcode, name, factory).
// ===========================================================================

CPacketFactory::CPacketFactory()
{
}

// Frees every record (and its std::string) and nulls the node's value; the std::map member
// and the base destructor do the rest. Reached through CRPCRefObject::Release.
// Retail: 0x06d95f30
CPacketFactory::~CPacketFactory()
{
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin();
         it != m_Types.end(); ++it)
    {
        delete it->second;
        it->second = nullptr;
    }
}

// Variables local to this file.
namespace
{
    // The packet factory singleton, written once and never cleared.
    CPacketFactory* s_RPCPacketFactory = nullptr;
} // namespace

// Return the cached singleton, else construct and publish it (null included,
// since VC6 operator new returned null rather than throwing; nothrow new is the same
// contract).
// Retail: 0x06d95e50
CPacketFactory* RPCGetPacketFactory()
{
    if (s_RPCPacketFactory != nullptr)
    {
        return s_RPCPacketFactory;
    }
    s_RPCPacketFactory = new (std::nothrow) CPacketFactory();
    return s_RPCPacketFactory;
}

// The same code as RemoteClient's and RemoteServer's: a find of the id
// (PACKET_REGISTER_DUPLICATE when it is in the map), a new record with the factory field
// zeroed, the factory and the name assigned, then the record
// stored through the map's operator[]. Nothing is range-checked.
// Retail: 0x06d960a0
int CPacketFactory::RegisterType(unsigned int packetID, const char* name,
                                    PacketFactoryFn factory)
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
// Retail: 0x06d96300
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode,
                                CDAPacket** outPacket)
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

// IServerImpl::DumpPacketStats and the IClient proxy's stats dump both land here. The
// argument is a file name passed straight to fopen(.., "w"); nothing happens when the open
// fails. Local packets are never encoded or decoded, so no packet type has a count and the
// file holds only the header line.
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

// The three per-channel registrators live in PacketRegistry.cpp.

// ===========================================================================
// RPCConnection -- the connection and its two queues.
// ===========================================================================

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

    // Deletes the queued packets in order; a null entry stops it. The packet is deleted
    // through its virtual destructor, not released: its use count is ignored.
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

// Run by IServerImpl::Shutdown before the free.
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

// Drained by the client pump (RPCClientPump).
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

// Drained by IServerImpl::Update.
// Retail: 0x06d864a0
CDAPacket* RPCConnection::PopClientBound()
{
    return PopPacket(m_ClientBound);
}

// ===========================================================================
// Module-wide transport state
// ===========================================================================
RPCConnection* g_RPCConnection = nullptr;
IClient* g_RealClient = nullptr;
IChatClient* g_RealChatClient = nullptr;
char g_CallerModulePath[MAX_PATH] = { 0 };

// Return the cached singleton, creating it on the first call (caching null
// again when operator new fails). It does not start the connection.
// Retail: 0x06d88280
RPCConnection* RPCCreateConnection()
{
    if (g_RPCConnection == nullptr)
    {
        g_RPCConnection = new (std::nothrow) RPCConnection();
    }
    return g_RPCConnection;
}
