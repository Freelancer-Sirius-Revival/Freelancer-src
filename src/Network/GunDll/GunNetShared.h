// Shared parts of the DirectPlay transport.
//
// Received data is a sequence of records that start with a 16-bit type. The types up to 999
// belong to the transport: 0 is a GunLatencyRecord, 1 a GunClockRecord with its data. The library
// does not use their content and skips them. Any other type is application data and reaches to the
// end of the buffer.
//
// Retail: gundll.dll.

#pragma once

#include <windows.h>

#include <cstddef>

// Keys of dpaddr.h that SDK/DPlay8Min.h does not have.
#ifndef DPNA_KEY_HOSTNAME
#define DPNA_KEY_HOSTNAME L"hostname"
#define DPNA_KEY_PORT L"port"
#endif

class CGunAllocator;
class CGunDP8Client;
class CGunEventQueue;
class CGunEndpoint;
struct GunHostPort;

enum GunTransportRecordType : unsigned short
{
    GUN_RECORD_LATENCY = 0,
    GUN_RECORD_CLOCK = 1,
};

constexpr unsigned short GUN_LAST_TRANSPORT_RECORD = 999;

struct GunLatencyRecord
{
    unsigned short Type;       // GUN_RECORD_LATENCY
    unsigned short UnusedWord;
    unsigned long Probe;
};

static_assert(sizeof(GunLatencyRecord) == 8, "latency record");

// The head of a clock record.
struct GunClockRecord
{
    unsigned short Type;       // GUN_RECORD_CLOCK
    unsigned char Phase;       // 1 or 2: the halves of a clock measurement
    unsigned char UnusedByte;
    unsigned short Offset;     // bytes between the head and the data
    unsigned short Length;     // bytes of data
};

static_assert(sizeof(GunClockRecord) == 8, "clock record head");

// Gets the application records of reply data. The low 16 bits of the result are the number of
// bytes taken.
class CGunRecordSink
{
public:
    virtual unsigned long __stdcall OnRecord(const unsigned char* record, unsigned long length) = 0;
};

// Reads the records in the data of a CONNECT_COMPLETE or a TERMINATE_SESSION.
class CGunRecordReader
{
public:
    CGunRecordReader(const unsigned char* data, unsigned long size);

    // Hands the application records to sink and skips the others. Offset and length have 16 bits.
    void Dispatch(CGunRecordSink* sink) const;

private:
    const unsigned char* m_Data;
    unsigned long m_Size;
};

// The offsets in a received buffer have 16 bits and can wrap.
inline bool GunIsProgress(unsigned long offset, unsigned long next)
{
    return (unsigned short)next > (unsigned short)offset;
}

// Reads the first two bytes of the record.
bool GunIsTransportRecord(const unsigned char* record);
// The bytes of a transport record with its data; 0 for an unknown type.
unsigned long GunGetTransportRecordLength(const unsigned char* record);
// Moves *data and *size behind the transport records at the start of *data.
void __stdcall GunStripTransportRecords(const unsigned char** data, unsigned long* size);

// Copies message and the blocks that its pointer fields point to into one block. The pointers in
// message itself are changed to the copies too. null without memory.
struct GunMessagePiece
{
    void** Field;              // the pointer field in the message
    unsigned long Size;        // bytes it points to
};
void* __stdcall GunCopyDpnMessage(const void* message, unsigned long size, GunMessagePiece const* pieces, int count,
                                  CGunAllocator* allocator);

// Posts a TERMINATE_SESSION with DPNERR_USERCANCEL.
void __stdcall GunPostTerminateSession(CGunEventQueue* queue);

// The endpoints of the client. The list needs Init before its first use, and DeleteAll and
// Destroy at its end.
struct GunEndpointNode
{
    GunEndpointNode* Next;
    GunEndpointNode* Prev;
    class CGunClientEndpoint* Endpoint;
};

class GunEndpointList
{
public:
    // Without memory the head stays null.
    void Init(unsigned char allocator);
    // Deletes the endpoints and their nodes.
    void DeleteAll();
    // Frees the nodes, but not the endpoints.
    void Destroy();
    // false without memory.
    bool PushBack(class CGunClientEndpoint* endpoint);
    void Unlink(GunEndpointNode* node);

    GunEndpointNode* GetHead() const { return m_Head; }
    // Also true when Init had no memory.
    bool IsEmpty() const { return m_Head == nullptr || m_Head->Next == m_Head; }
    // The list must not be empty.
    class CGunClientEndpoint* FrontEndpoint() const { return m_Head->Next->Endpoint; }

private:
    unsigned char m_Allocator;
    GunEndpointNode* m_Head;
    unsigned long m_Size;
};

// Makes an endpoint at the end of the list. out can be null. E_OUTOFMEMORY without memory.
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** out, GunEndpointList* list, class CGunDP8Sender* sender,
                                 unsigned long owner, CGunAllocator* allocator);
// endpoint must be in the list. It is deleted.
void __stdcall GunRemoveEndpoint(CGunEndpoint* endpoint, GunEndpointList* list);

// Writes to the Windows event log. The top two bits of eventID are the severity.
void __stdcall GunReportEventA(const char* source, DWORD eventID, const char* first, const char* second);


