// Shared parts of the DirectPlay transport.
//
// Received data is a sequence of records that start with a 16-bit type. The types up to 999
// belong to the transport: 0 is a GunLatencyRecord, 1 a GunClockRecord with its data. Any other
// type is application data and reaches to the end of the buffer.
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

// The transport that received a record.
enum GunRecordContextKind : unsigned long
{
    GUN_RECORD_CONTEXT_CLIENT = 0,
    GUN_RECORD_CONTEXT_PEER = 2,   // not used by the decomp
};

struct GunRecordContext
{
    GunRecordContextKind Kind;
    CGunDP8Client* Client;
};

enum GunTransportRecordType : unsigned short
{
    GUN_RECORD_LATENCY = 0,
    GUN_RECORD_CLOCK = 1,
};

constexpr unsigned short GUN_LAST_TRANSPORT_RECORD = 999;

struct GunLatencyRecord
{
    unsigned short Type;       // GUN_RECORD_LATENCY
    unsigned short UnusedWord; // in the record; nothing reads it
    unsigned long Probe;
};

static_assert(sizeof(GunLatencyRecord) == 8, "latency record");

// The two halves of a clock measurement.
enum GunClockPhase : unsigned char
{
    GUN_CLOCK_FIRST_HALF = 1,  // the client only passes it on
    GUN_CLOCK_SECOND_HALF = 2, // the client only passes it on
};

// The head of a clock record.
struct GunClockRecord
{
    unsigned short Type;       // GUN_RECORD_CLOCK
    unsigned char Phase;       // GunClockPhase
    unsigned char UnusedByte;  // in the record; nothing reads it
    unsigned short Offset;     // bytes between the head and the data
    unsigned short Length;     // bytes of data
};

static_assert(sizeof(GunClockRecord) == 8, "clock record head");

// Gets the application records of reply data. The low 16 bits of the result are the number of
// bytes taken.
class CGunRecordSink
{
public:
    virtual unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                             GunRecordContext* context, unsigned long length,
                                             unsigned long time) = 0;
};

// Reads the records in the data of a CONNECT_COMPLETE, a TERMINATE_SESSION or a clock record.
class CGunRecordReader
{
public:
    CGunRecordReader(const unsigned char* data, unsigned long size, GunRecordContext* context,
                     CGunDP8Client* client);

    // Hands the application records to sink and handles the others. Offset and length have 16
    // bits.
    virtual void __stdcall Dispatch(CGunRecordSink* sink, unsigned long time);

private:
    const unsigned char* m_Data;
    unsigned long m_Size;
    GunRecordContext* m_Context;
    CGunDP8Client* m_Client;
};

// The offsets in a received buffer have 16 bits and can wrap.
inline bool GunIsProgress(unsigned long offset, unsigned long next)
{
    return (unsigned short)next > (unsigned short)offset;
}

// Handles one record of the transport and returns the bytes taken; 0 for an unknown type.
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* record, CGunDP8Client* client,
                                                 GunRecordContext* context, unsigned long time);
void GunOnLatencyRecord(const unsigned char* record, CGunDP8Client* client, GunRecordContext* context,
                        unsigned long time);
void GunOnClockRecord(const GunClockRecord* record, CGunDP8Client* client, GunRecordContext* context,
                      unsigned long time);
// Handles the transport records at the start of *data and moves *data and *size behind them.
void __stdcall GunStripTransportRecords(const unsigned char** data, unsigned long* size, CGunDP8Client* client,
                                        GunRecordContext* context, unsigned long time);

// The clock of the transport: QueryPerformanceCounter, corrected with timeGetTime when they
// differ by more than half a second.
struct GunTransportClock
{
    LARGE_INTEGER Frequency;
    LARGE_INTEGER Base;
    double Offset;
    DWORD LastTick;            // timeGetTime at the last comparison
    double Last;               // the clock at the last comparison
};

extern GunTransportClock g_GunTransportClock;

// Starts the clock at 0.
void GunClockInit();
// In seconds.
double GunClockNow();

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


