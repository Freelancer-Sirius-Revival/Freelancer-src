// The network sink and the glue. The connection sends through the sink; the transport reports to
// it, and the sink puts each report into the event queue of the connection. The glue connects a
// sink with a DirectPlay client and its queue.
//
// The connection deletes a sink through CNetSinkBase, whose destructor is not virtual.
//
// Retail: gundll.dll, the client glue, the sink base and the derived sink.

#pragma once

#include "GunDP8Client.h"
#include "GunEventQueue.h"
#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>

class CGunEndpoint;
class CGunEventQueue;
class CNetSinkBase;

enum GunTransportEventType : unsigned long
{
    GUN_TRANSPORT_CONNECTED = 0,
    GUN_TRANSPORT_CONNECT_FAILED = 1,
    GUN_TRANSPORT_DISCONNECTED = 2,
    // Decomp-only: posted by Disconnect behind the last event of its sink; the sink is deleted
    // when it is handled.
    GUN_TRANSPORT_SINK_RELEASED = 5,
};

struct GunTransportEvent
{
    unsigned long Kind;     // GunTransportEventType
    CNetSinkBase* Sink;
    HRESULT Result;         // the result of the connect or the reason of the end
};

// Posts a GUN_QUEUE_ITEM_TRANSPORT_EVENT.
HRESULT GunPostTransportEvent(CGunEventQueue* queue, unsigned long kind, CNetSinkBase* sink, HRESULT result);

class CNetSinkBase
{
public:
    CNetSinkBase();
    // Frees m_Glue without its destructor.
    ~CNetSinkBase();

    virtual CNetSinkBase* Clone() = 0;
    virtual HRESULT __stdcall OnConnectResult(HRESULT result) = 0;
    // Only the low 16 bits of length are used.
    virtual HRESULT __stdcall OnReceive(const char* data, unsigned long length) = 0;
    virtual HRESULT __stdcall OnDisconnected(HRESULT reason) = 0;

    // Sends bytes as one transport message. GUN_E_NOTCONNECTED without an endpoint or when the
    // send fails.
    HRESULT __stdcall Send(const char* bytes, unsigned long length);
    // S_OK without a connection.
    HRESULT __stdcall Close();
    // Handles the messages of the transport. GUN_E_NOTINITIALIZED without a glue.
    HRESULT __stdcall Pump();

    void SetGlue(void* glue) { m_Glue = glue; }
    void AttachTransport(CGunEndpoint* endpoint, void* client)
    {
        m_Endpoint = endpoint;
        m_Transport = client;
    }
    void ClearTransport()
    {
        m_Glue = nullptr;
        m_Endpoint = nullptr;
        m_Transport = nullptr;
    }

private:
    void* m_Glue;                    // CNetClientGlue; freed by the destructor
    CGunEndpoint* m_Endpoint;        // null when the transport is closed
    void* m_Transport;               // CGunDP8Transport
};

// Posts every report into the event queue of the connection.
class CNetSink : public CNetSinkBase
{
public:
    explicit CNetSink(CGunEventQueue* queue);

    // null without memory.
    CNetSinkBase* Clone() override;
    // A negative result gives GUN_TRANSPORT_CONNECT_FAILED.
    HRESULT __stdcall OnConnectResult(HRESULT result) override;
    // Parses the text and posts the message.
    HRESULT __stdcall OnReceive(const char* data, unsigned long length) override;
    HRESULT __stdcall OnDisconnected(HRESULT reason) override;

private:
    CGunEventQueue* m_Queue;         // of the connection
};

// Initialises COM and the library's allocator for a connection.
struct GunComInit
{
    GunComInit();
    // Uninitialises COM if Start has initialised it.
    ~GunComInit();

    // COM is initialised for the calling thread; a failure of that is not an error. E_OUTOFMEMORY
    // without the allocator.
    HRESULT Start();

    bool IsAllocatorReady() const { return m_AllocatorReady; }

private:
    bool m_AllocatorReady;
    bool m_ComInitialized;
};

// The session instance of every connect: GUID_NULL, which means any.
extern GUID g_GunInstanceGUID;

// The glue between a sink and its DirectPlay client. Its own Close or Pump deletes it.
//
// Only Pump and Close empty the transport queue. A Close while Pump runs only marks the glue;
// Pump then deletes the client and the glue at its end.
class CNetClientGlue
{
public:
    class CCallbacks : public CGunNetCallbacks
    {
    public:
        explicit CCallbacks(CNetClientGlue* glue) : m_Glue(glue) {}
        unsigned long __stdcall OnReceive(const unsigned char* data, CGunDP8Client* client,
                                          GunRecordContext* recordContext, unsigned long length,
                                          unsigned long context, unsigned long time) override;
        void __stdcall OnConnectComplete(unsigned long asyncHandle, unsigned long result, CGunRecordReader* replyData,
                                         unsigned long context) override;

        void __stdcall OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                    unsigned long* size, unsigned long capacity, CGunDP8Client* client) override;
        bool __stdcall OnReceiveFilter(unsigned char** data, unsigned long* size, unsigned long context) override;
        void __stdcall Slot5(unsigned long unusedA, unsigned long unusedB, unsigned long unusedC,
                                 unsigned long unusedD) override;
        void __stdcall OnSendComplete(unsigned long result, unsigned long asyncHandle, unsigned long sendTime,
                                      unsigned long headerWord, unsigned long context) override;
        void __stdcall OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                          unsigned long context) override;
        void __stdcall OnClockRecord(unsigned long state, const unsigned char* record, CGunRecordReader* data) override;
        void __stdcall OnLatency(unsigned long value) override;

    private:
        CNetClientGlue* m_Glue;
    };

    class CQueueHandler : public CGunQueueHandler
    {
    public:
        explicit CQueueHandler(CNetClientGlue* glue) : m_Glue(glue) {}
        // Always S_OK.
        HRESULT __stdcall OnQueueItem(const Gun2::GUNQueueMessage* item) override;

    private:
        CNetClientGlue* m_Glue;
    };

    class CReplySink : public CGunRecordSink
    {
    public:
        explicit CReplySink(CNetClientGlue* glue) : m_Glue(glue) {}
        unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                         GunRecordContext* context, unsigned long length,
                                         unsigned long time) override;

    private:
        CNetClientGlue* m_Glue;
    };

    // Create sets the other members.
    CNetClientGlue() : m_Callbacks(this), m_QueueHandler(this), m_ReplySink(this) {}

    // Starts to connect to host:port and attaches the sink. The endpoint sends guaranteed and
    // sends its buffer when it is full. GUN_E_CONNECTFAILED for any failure.
    static HRESULT __stdcall Create(const GunComInit* comInit, const char* host, unsigned long port, GUID application,
                                    CNetSinkBase* sink);

    virtual HRESULT Close(bool fromTransport);
    // Handles all items of the transport queue. GUN_E_NOTINITIALIZED without a queue.
    virtual HRESULT Pump();

private:
    // Empties the queue and deletes the client and this object.
    void Destroy();

    CNetSinkBase* m_Sink;
    CGunQueue* m_Queue;
    bool m_Pumping;
    bool m_CloseRequested;
    bool m_Closed;
    CCallbacks m_Callbacks;
    CQueueHandler m_QueueHandler;
    CReplySink m_ReplySink;
    CGunDP8Client* m_Client;
};
