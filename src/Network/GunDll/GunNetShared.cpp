// The transport's shared pieces: transport records and the record reader, the transport clock,
// the copy of a DirectPlay message, the synthetic end of session, the endpoint list, the event
// log writer and the address reader.
//
// Retail: gundll.dll.

#include "GunNetShared.h"

#include "GunMemory.h"
#include "GunAllocator.h"
#include "GunDP8Client.h"
#include "GunEndpoint.h"
#include "GunEventQueue.h"
#include "SDK/DPlay8Min.h"
#include "GunDll/GunDll.h"

#include <mmsystem.h>

#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <new>

GunTransportClock g_GunTransportClock;

// Types and helpers local to this file.
namespace
{
    // The CRT static initialiser that runs GunClockInit when the library loads.
    // Retail: 0x10033290
    struct GunClockInitializer
    {
        GunClockInitializer()
        {
            GunClockInit();
        }
    };

    GunClockInitializer s_GunClockInitializer;

    // Constants local to this file.

    // The event-log types by the severity in the top two bits of an event id: success,
    // informational, warning, error.
    const WORD GUN_EVENT_TYPES[4] = {EVENTLOG_SUCCESS, EVENTLOG_INFORMATION_TYPE, EVENTLOG_WARNING_TYPE,
                                   EVENTLOG_ERROR_TYPE};
    // The position of the severity bits in an event id.
    constexpr int EVENT_SEVERITY_SHIFT = 30;

    // Seconds of the transport clock between two drift checks.
    constexpr double CLOCK_CHECK_INTERVAL = 1.0;
    // Seconds of drift against timeGetTime() beyond which the clock is corrected.
    constexpr double CLOCK_MAX_DRIFT = 0.5;

    // The 16-bit offset of a record loop must move forward.
    bool IsProgress(unsigned long offset, unsigned long next)
    {
        return (unsigned short)next > (unsigned short)offset;
    }
} // namespace

// Retail: 0x10033230
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* record, CGunDP8Client* client,
                                                 GunRecordContext* context, unsigned long time)
{
    switch (*reinterpret_cast<const unsigned short*>(record))
    {
    case GUN_RECORD_LATENCY:
        GunOnLatencyRecord(record, client, context, time);
        return sizeof(GunLatencyRecord);
    case GUN_RECORD_CLOCK:
    {
        const GunClockRecord* const clock = reinterpret_cast<const GunClockRecord*>(record);
        GunOnClockRecord(clock, client, context, time);
        return (unsigned short)(clock->Length + clock->Offset) + sizeof(GunClockRecord);
    }
    default:
        return 0;
    }
}

// Retail: 0x100332a0
void GunClockInit()
{
    g_GunTransportClock.Offset = 0.0;
    g_GunTransportClock.LastTick = timeGetTime();
    g_GunTransportClock.Last = 0.0;
    QueryPerformanceFrequency(&g_GunTransportClock.Frequency);
    QueryPerformanceCounter(&g_GunTransportClock.Base);
}

// Returns seconds. After more than a second, checks for drift against timeGetTime.
double GunClockNow()
{
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    double now = (double)(counter.QuadPart - g_GunTransportClock.Base.QuadPart) /
                     (double)g_GunTransportClock.Frequency.QuadPart +
                 g_GunTransportClock.Offset;
    if (!(now - g_GunTransportClock.Last > CLOCK_CHECK_INTERVAL))
        return now;

    const DWORD tick = timeGetTime();
    const double drift = (now - g_GunTransportClock.Last) -
                         (double)(unsigned long long)(tick - g_GunTransportClock.LastTick) * 0.001;
    if (drift > CLOCK_MAX_DRIFT || drift < -CLOCK_MAX_DRIFT)
    {
        g_GunTransportClock.Offset = g_GunTransportClock.Offset - drift;
        now = now - drift;
        QueryPerformanceFrequency(&g_GunTransportClock.Frequency);
        QueryPerformanceCounter(&g_GunTransportClock.Base);
    }
    g_GunTransportClock.LastTick = tick;
    g_GunTransportClock.Last = now;
    return now;
}

// Retail: 0x100332f0
void __stdcall GunParseIPv4W(const wchar_t* text, unsigned char* out)
{
    int parts[4] = {0, 0, 0, 0};
    swscanf(text, L"%d.%d.%d.%d", &parts[0], &parts[1], &parts[2], &parts[3]);
    out[0] = (unsigned char)parts[0];
    out[1] = (unsigned char)parts[1];
    out[2] = (unsigned char)parts[2];
    out[3] = (unsigned char)parts[3];
}

// The port has its own size in bytes. Both reads use the same type variable.
// Retail: 0x100333f0
HRESULT __stdcall GunAddressToHostPort(IDirectPlay8Address* address, GunHostPort* out)
{
    wchar_t hostName[0x40];
    DWORD size = sizeof(hostName);
    DWORD type = DPNA_DATATYPE_STRING;
    DWORD port;
    DWORD portSize = sizeof(port);
    HRESULT result = address->GetComponentByName(DPNA_KEY_HOSTNAME, hostName, &size, &type);
    if (result < 0)
        return result;
    GunParseIPv4W(hostName, out->Address);
    result = address->GetComponentByName(DPNA_KEY_PORT, &port, &portSize, &type);
    if (result >= 0)
        out->Port = (unsigned short)port;
    return result;
}

// The source pointers are read before any field is changed; a field whose pointer is
// null keeps it and takes no room.
// Retail: 0x10033480
void* __stdcall GunCopyDpnMessage(const void* message, unsigned long size, GunMessagePiece* pieces, int count,
                                  CGunAllocator* allocator)
{
    void** const sources = static_cast<void**>(_alloca(count * sizeof(void*)));
    unsigned long total = size;
    for (int index = 0; index < count; ++index)
        total += pieces[index].Size;
    for (int index = 0; index < count; ++index)
        sources[index] = *pieces[index].Field;
    unsigned char* const block = static_cast<unsigned char*>(allocator->Alloc(total));
    if (block == nullptr)
        return nullptr;
    unsigned long place = size;
    for (int index = 0; index < count; ++index)
    {
        if (sources[index] != nullptr)
        {
            *pieces[index].Field = block + place;
            place += pieces[index].Size;
        }
    }
    std::memcpy(block, message, size);
    unsigned long at = size;
    for (int index = 0; index < count; ++index)
    {
        std::memcpy(block + at, sources[index], pieces[index].Size);
        at += pieces[index].Size;
    }
    return block;
}

// Reports a local close through the same queue as a DirectPlay termination.
// Retail: 0x10033620
void __stdcall GunPostTerminateSession(CGunEventQueue* queue)
{
    DPNMSG_TERMINATE_SESSION message;
    message.dwSize = sizeof(DPNMSG_TERMINATE_SESSION);
    message.hResultCode = DPNERR_USERCANCEL;
    message.pvTerminateData = nullptr;
    message.dwTerminateDataSize = 0;
    const Gun2::GUNQueueMessage item =
        GunQueueItem(0, GUN_TRANSPORT_MESSAGE, DPN_MSGID_TERMINATE_SESSION, sizeof(DPNMSG_TERMINATE_SESSION), &message);
    queue->Post(&item);
}

void GunEndpointList::Init(unsigned char allocator)
{
    m_Allocator = allocator;
    GunEndpointNode* const sentinel = static_cast<GunEndpointNode*>(GunAlloc(sizeof(GunEndpointNode)));
    if (sentinel == nullptr)
    {
        m_Head = nullptr;
        m_Size = 0;
        return;
    }
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_Head = sentinel;
    m_Size = 0;
}

void GunEndpointList::DeleteAll()
{
    while (m_Size > 0)
    {
        GunEndpointNode* const node = m_Head->Next;
        delete node->Endpoint;
        Unlink(node);
    }
}

// Frees the nodes and sentinel. DeleteAll handles the endpoints separately.
void GunEndpointList::Destroy()
{
    if (m_Head == nullptr)
        return;
    for (GunEndpointNode* node = m_Head->Next; node != m_Head;)
    {
        GunEndpointNode* const next = node->Next;
        Unlink(node);
        node = next;
    }
    GunFree(m_Head);
    m_Head = nullptr;
    m_Size = 0;
}

bool GunEndpointList::PushBack(CGunClientEndpoint* endpoint)
{
    if (m_Head == nullptr)
        return false;
    GunEndpointNode* const last = m_Head->Prev;
    GunEndpointNode* const node = static_cast<GunEndpointNode*>(GunAlloc(sizeof(GunEndpointNode)));
    if (node == nullptr)
        return false;
    node->Next = m_Head;
    node->Prev = last != nullptr ? last : node;
    m_Head->Prev = node;
    node->Prev->Next = node;
    node->Endpoint = endpoint;
    ++m_Size;
    return true;
}

void GunEndpointList::Unlink(GunEndpointNode* node)
{
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    GunFree(node);
    --m_Size;
}

// Retail: 0x10033680
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** out, GunEndpointList* list, CGunDP8Sender* sender,
                                 unsigned long owner, CGunAllocator* allocator)
{
    CGunClientEndpoint* const endpoint = new (std::nothrow) CGunClientEndpoint(sender, owner, allocator);
    if (endpoint == nullptr)
        return E_OUTOFMEMORY;
    if (!list->PushBack(endpoint))
    {
        delete endpoint;
        return E_OUTOFMEMORY;
    }
    if (out != nullptr)
        *out = static_cast<CGunEndpoint*>(endpoint);
    return S_OK;
}

// Retail: 0x10033750
void __stdcall GunRemoveEndpoint(CGunEndpoint* endpoint, GunEndpointList* list)
{
    GunEndpointNode* const head = list->GetHead();
    GunEndpointNode* node = head->Next;
    while (node != head)
    {
        CGunEndpoint* const interfaceObject = node->Endpoint != nullptr ? static_cast<CGunEndpoint*>(node->Endpoint) : nullptr;
        if (interfaceObject == endpoint)
            break;
        node = node->Next;
    }
    list->Unlink(node);
    if (endpoint != nullptr)
        delete static_cast<CGunClientEndpoint*>(endpoint);
}

// The loop stops at the first record of a type of 1000 or above, or when the 16-bit
// offset reaches *size.
// Retail: 0x100337b0
void __stdcall GunStripTransportRecords(const unsigned char** data, unsigned long* size, CGunDP8Client* client,
                                        GunRecordContext* context, unsigned long time)
{
    unsigned long offset = 0;
    bool all = false;
    if (*size > 0)
    {
        unsigned long low = 0;
        do
        {
            const unsigned char* const record = *data + low;
            if (*reinterpret_cast<const unsigned short*>(record) > GUN_LAST_TRANSPORT_RECORD)
                break;
            const unsigned long next = offset + GunHandleTransportRecord(record, client, context, time);
            // When the 16-bit offset does not move forward (a record of a type from 2 to 999, or
            // a clock record whose lengths add up to 0xfff8), the rest of the data is taken as
            // consumed. The original loops forever there.
            if (!IsProgress(offset, next))
            {
                all = true;
                break;
            }
            offset = next;
            low = (unsigned short)offset;
        } while (low < *size);
    }
    unsigned long taken = (unsigned short)offset;
    // When the last record claims more than the data holds, the data is taken as consumed.
    // Subtracting the 16-bit offset from *size would wrap the size, and the glue's reader would
    // read past the data.
    if (all || taken > *size)
        taken = *size;
    *data += taken;
    *size -= taken;
}

// For received packets, adds the queue delay in milliseconds to the probe value.
// Retail: 0x10033810
void GunOnLatencyRecord(const unsigned char* record, CGunDP8Client* client, GunRecordContext* context,
                        unsigned long time)
{
    (void)client;
    const DWORD now = timeGetTime();
    const unsigned long value = reinterpret_cast<const GunLatencyRecord*>(record)->Probe - time + now;
    if (context->Kind == GUN_RECORD_CONTEXT_CLIENT)
        context->Client->OnLatencyProbe(value);
    // The peer transport (GUN_RECORD_CONTEXT_PEER) is not rebuilt (R1).
}

// Retail: 0x10033860
void GunOnClockRecord(const GunClockRecord* record, CGunDP8Client* client, GunRecordContext* context,
                      unsigned long time)
{
    (void)client;
    (void)time;
    if (context->Kind == GUN_RECORD_CONTEXT_CLIENT)
        context->Client->OnClockRecord(record);
    // The peer transport (GUN_RECORD_CONTEXT_PEER) is not rebuilt (R1).
}

// Retail: 0x10033890
void __stdcall GunReportEventA(const char* source, DWORD eventID, const char* first, const char* second)
{
    const HANDLE eventLog = RegisterEventSourceA(nullptr, source);
    if (eventLog == nullptr)
        return;
    const char* strings[2] = {first, second};
    ReportEventA(eventLog, GUN_EVENT_TYPES[eventID >> EVENT_SEVERITY_SHIFT], 0, eventID, nullptr,
                 (WORD)_countof(strings), 0, strings, nullptr);
    DeregisterEventSource(eventLog);
}

// Retail: 0x10034340
CGunRecordReader::CGunRecordReader(const unsigned char* newData, unsigned long newSize, GunRecordContext* newContext,
                                   CGunDP8Client* newClient)
{
    m_Data = newData;
    m_Size = newSize;
    m_Context = newContext;
    m_Client = newClient;
}

// Retail: 0x10034370
void __stdcall CGunRecordReader::Dispatch(CGunRecordSink* sink, unsigned long time)
{
    unsigned long offset = 0;
    if (m_Size == 0)
        return;
    unsigned long low = 0;
    do
    {
        const unsigned char* const record = m_Data + low;
        unsigned long taken;
        if (*reinterpret_cast<const unsigned short*>(record) <= GUN_LAST_TRANSPORT_RECORD)
            taken = GunHandleTransportRecord(record, m_Client, m_Context, time);
        else
            taken = sink->OnRecord(record, m_Client, m_Context,
                                   (unsigned short)((unsigned short)m_Size - (unsigned short)offset),
                                   time);
        // The loop stops when the 16-bit offset does not move forward.
        if (!IsProgress(offset, offset + taken))
            break;
        offset += taken;
        low = (unsigned short)offset;
    } while (low < m_Size);
}
