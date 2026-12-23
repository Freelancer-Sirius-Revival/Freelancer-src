// The network sink and the glue between it and the DirectPlay client.
//
// Retail: gundll.dll, the client glue, the sink base and the derived sink.

#include "NetGlue.h"

#include "GunMemory.h"
#include "MessageFactory.h"
#include "GunMessages.h"
#include "GunAllocator.h"
#include "GunEndpoint.h"
#include "GunDll/Protocol.h"

#include <new>

GUID g_GunInstanceGUID = {};

HRESULT GunPostTransportEvent(CGunEventQueue* queue, unsigned long kind, CNetSinkBase* sink, HRESULT result)
{
    GunTransportEvent event;
    event.Kind = kind;
    event.Sink = sink;
    event.Result = result;
    const Gun2::GUNQueueMessage item = GunQueueItem(0, GUN_QUEUE_ITEM_TRANSPORT_EVENT, 0, sizeof(GunTransportEvent), &event);
    return queue->Post(&item);
}

// Retail: 0x10008900
CNetSinkBase::CNetSinkBase()
{
    m_Glue = nullptr;
    m_Endpoint = nullptr;
    m_Transport = nullptr;
}

// Retail: 0x10008920
CNetSinkBase::~CNetSinkBase()
{
    GunFree(m_Glue);
}

// Retail: 0x10008940
HRESULT __stdcall CNetSinkBase::Send(const char* bytes, unsigned long length)
{
    if (m_Endpoint == nullptr)
        return GUN_E_NOTCONNECTED;
    void* out = this;
    HRESULT result = m_Endpoint->Append(&out, bytes, length);
    if (result >= 0)
    {
        result = m_Endpoint->Flush();
        if (result < 0)
            result = GUN_E_NOTCONNECTED;
    }
    return result;
}

// Retail: 0x10008980
HRESULT __stdcall CNetSinkBase::Close()
{
    if (m_Glue != nullptr)
        return static_cast<CNetClientGlue*>(m_Glue)->Close(false);
    HRESULT result = S_OK;
    CGunDP8Transport* const client = static_cast<CGunDP8Transport*>(m_Transport);
    if (client == nullptr)
        return result;

    m_Glue = nullptr;
    m_Endpoint = nullptr;
    m_Transport = nullptr;
    result = client->Close(0);
    return result;
}

// Retail: 0x100089c0
HRESULT __stdcall CNetSinkBase::Pump()
{
    if (m_Glue == nullptr)
        return GUN_E_NOTINITIALIZED;
    static_cast<CNetClientGlue*>(m_Glue)->Pump();
    return S_OK;
}

// Retail: 0x1000c960
CNetSink::CNetSink(CGunEventQueue* newQueue)
{
    m_Queue = newQueue;
}

// Retail: 0x1000c980
CNetSinkBase* CNetSink::Clone()
{
    return new (std::nothrow) CNetSink(m_Queue);
}

// Retail: 0x1000c9e0
HRESULT __stdcall CNetSink::OnConnectResult(HRESULT result)
{
    return GunPostTransportEvent(m_Queue, result < 0 ? GUN_TRANSPORT_CONNECT_FAILED : GUN_TRANSPORT_CONNECTED, this, result);
}


// OnMessage deletes the message later.
// Retail: 0x1000cb20
HRESULT __stdcall CNetSink::OnReceive(const char* data, unsigned long length)
{
    CGunMessage* message = nullptr;
    HRESULT result = GunParseMessage(data, length, &message);
    if (result >= 0)
    {
        const Gun2::GUNQueueMessage item = GunQueueItem(GUN_QUEUE_FLAG_KEEP_BODY, GUN_QUEUE_ITEM_MESSAGE, 0, 0, message);
        result = m_Queue->Post(&item);
        if (result >= 0)
            return result;
    }
    delete message;
    return result;
}

// Retail: 0x1000ca80
HRESULT __stdcall CNetSink::OnDisconnected(HRESULT reason)
{
    return GunPostTransportEvent(m_Queue, GUN_TRANSPORT_DISCONNECTED, this, reason);
}


// Retail: 0x100080d0
HRESULT __stdcall CNetClientGlue::Create(const GunComInit* comInit, const char* host, unsigned long port,
                                         GUID application, CNetSinkBase* sink)
{
    GUID instance = g_GunInstanceGUID;
    CGunDP8Client* client = nullptr;
    CGunQueue* queue = nullptr;
    if (!comInit->IsAllocatorReady())
        return GUN_E_CONNECTFAILED;
    HRESULT result;
    CNetClientGlue* const glue = new (std::nothrow) CNetClientGlue;
    if (glue == nullptr)
    {
        result = E_OUTOFMEMORY;
    }
    else
    {
        glue->m_Sink = nullptr;
        glue->m_Queue = nullptr;
        glue->m_Pumping = false;
        glue->m_CloseRequested = false;
        glue->m_Closed = false;
        glue->m_Client = nullptr;
        result = CGunQueue::Create(&queue, g_GunAllocator);
        if (result >= 0)
            result = CGunDP8Client::Create(&client, g_GunAllocator, &glue->m_Callbacks, queue);
        if (result >= 0)
        {
            GunHostPort hostPort;
            hostPort.Address[0] = 0;
            hostPort.Address[1] = 0;
            hostPort.Address[2] = 0;
            hostPort.Address[3] = 0;
            hostPort.Port = (unsigned short)port;
            hostPort.Pad = 0;
            result = client->Connect(host, hostPort, &application, &instance, nullptr);
        }
        if (result >= 0)
        {
            client->SetGlue(glue);
            glue->m_Client = client;
            glue->m_Sink = sink;
            sink->SetGlue(glue);
            CGunEndpoint* const endpoint = client->GetServerEndpoint();
            sink->AttachTransport(endpoint, static_cast<CGunDP8Transport*>(client));
            if (endpoint != nullptr)
            {
                endpoint->SetNoGuarantee(0);
                endpoint->SetAutoFlush(1);
            }
            glue->m_Queue = queue;
            return S_OK;
        }
        GunFree(glue);
    }
    if (client != nullptr)
    {
        client->Close(0);
        client->Destroy();
    }
    if (queue != nullptr)
        queue->Release();
    return GUN_E_CONNECTFAILED;
}

// Closes the client at once; a running connect is cancelled. While Pump runs the rest waits until
// it is done. Otherwise the transport queue is emptied, which reports the end to the sink and
// returns the received buffers, and the glue deletes itself.
// Retail: 0x10008340
HRESULT CNetClientGlue::Close(bool fromTransport)
{
    HRESULT result = S_OK;
    if (m_Closed)
        return result;
    if (!fromTransport && m_Client != nullptr)
        result = m_Client->Close(0);
    if (m_Pumping)
    {
        m_CloseRequested = true;
        return result;
    }
    m_Closed = true;
    if (m_Queue != nullptr)
    {
        while (m_Queue->Pop(&m_QueueHandler) >= 0)
        {
        }
        m_Queue->Release();
        m_Queue = nullptr;
    }
    if (m_Client != nullptr)
    {
        m_Client->Destroy();
        m_Client = nullptr;
    }
    GunFree(this);
    return result;
}

// A Close during the loop is done afterwards.
// Retail: 0x100083f0
HRESULT CNetClientGlue::Pump()
{
    if (m_Queue == nullptr)
        return GUN_E_NOTINITIALIZED;
    m_Pumping = true;
    while (m_Queue->Pop(&m_QueueHandler) >= 0)
    {
    }
    m_Pumping = false;
    if (!m_CloseRequested)
        return S_OK;

    m_Closed = true;
    if (m_Queue != nullptr)
    {
        while (m_Queue->Pop(&m_QueueHandler) >= 0)
        {
        }
        m_Queue->Release();
        m_Queue = nullptr;
    }
    if (m_Client != nullptr)
    {
        m_Client->Destroy();
        m_Client = nullptr;
    }
    GunFree(this);
    return S_OK;
}

// The low 16 bits of the result count.
// Retail: 0x10008d10
unsigned long __stdcall CNetClientGlue::CCallbacks::OnReceive(const unsigned char* data, CGunDP8Client* client,
                                                              GunRecordContext* recordContext, unsigned long length,
                                                              unsigned long context, unsigned long time)
{
    (void)client;
    (void)recordContext;
    (void)context;
    (void)time;
    const unsigned short count = (unsigned short)length;
    CNetSinkBase* const sink = m_Glue->m_Sink;
    if (sink != nullptr)
        sink->OnReceive(reinterpret_cast<const char*>(data), count);
    return count;
}

// Handles the reply data first, then tells the sink the result: S_OK, GUN_E_CONNECTFAILED or
// E_ACCESSDENIED (refused by the host). After a failure the glue closes itself.
// Retail: 0x10008c00
void __stdcall CNetClientGlue::CCallbacks::OnConnectComplete(unsigned long asyncHandle, unsigned long result,
                                                             CGunRecordReader* replyData, unsigned long context)
{
    (void)asyncHandle;
    (void)context;
    CNetClientGlue* const self = m_Glue;
    if (replyData != nullptr)
        replyData->Dispatch(&self->m_ReplySink, 0);
    if (self->m_Closed)
        return;
    HRESULT error = S_OK;
    if (result == GUN_CONNECT_FAILED)
        error = GUN_E_CONNECTFAILED;
    else if (result == GUN_CONNECT_REJECTED)
        error = E_ACCESSDENIED;
    CNetSinkBase* const sink = self->m_Sink;
    if (sink != nullptr)
    {
        if (result != GUN_CONNECT_OK)
            sink->ClearTransport();
        sink->OnConnectResult(error);
    }
    if (result != GUN_CONNECT_OK)
        self->Close(true);
}


// Retail: 0x100082d0
void __stdcall CNetClientGlue::CCallbacks::OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                                        unsigned long* size, unsigned long capacity, CGunDP8Client* client)
{
    (void)endpoint;
    (void)handleOut;
    (void)data;
    (void)size;
    (void)capacity;
    (void)client;
}

// Retail: 0x100082e0
bool __stdcall CNetClientGlue::CCallbacks::OnReceiveFilter(unsigned char** data, unsigned long* size,
                                                           unsigned long context)
{
    (void)data;
    (void)size;
    (void)context;
    return true;
}

// Retail: 0x100082f0
void __stdcall CNetClientGlue::CCallbacks::Slot5(unsigned long unusedA, unsigned long unusedB,
                                                     unsigned long unusedC, unsigned long unusedD)
{
    (void)unusedA;
    (void)unusedB;
    (void)unusedC;
    (void)unusedD;
}

// Retail: 0x10008300
void __stdcall CNetClientGlue::CCallbacks::OnSendComplete(unsigned long result, unsigned long asyncHandle,
                                                          unsigned long sendTime, unsigned long headerWord,
                                                          unsigned long context)
{
    (void)result;
    (void)asyncHandle;
    (void)sendTime;
    (void)headerWord;
    (void)context;
}

// Tells the sink why the session ended and closes the glue.
// Retail: 0x10008c90
void __stdcall CNetClientGlue::CCallbacks::OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                                              unsigned long context)
{
    (void)terminateData;
    (void)context;
    HRESULT error = S_OK;
    switch (reason)
    {
    case GUN_TERMINATE_NO_CONNECTION:
        error = GUN_E_DROPPED_0E;
        break;
    case GUN_TERMINATE_HOST:
        error = GUN_E_DROPPED_0C;
        break;
    case GUN_TERMINATE_CANCELLED:
        error = GUN_E_DROPPED_0D;
        break;
    case GUN_TERMINATE_OTHER:
        error = GUN_E_DROPPED_0F;
        break;
    default:
        break;
    }
    CNetClientGlue* const self = m_Glue;
    CNetSinkBase* const sink = self->m_Sink;
    if (sink != nullptr)
    {
        sink->ClearTransport();
        sink->OnDisconnected(error);
        self->m_Sink = nullptr;
    }
    self->Close(true);
}

// Retail: 0x10008320
void __stdcall CNetClientGlue::CCallbacks::OnClockRecord(unsigned long state, const unsigned char* record,
                                                         CGunRecordReader* data)
{
    (void)state;
    (void)record;
    (void)data;
}

// Retail: 0x10008330
void __stdcall CNetClientGlue::CCallbacks::OnLatency(unsigned long value)
{
    (void)value;
}

// An error does not stop the queue.
// Retail: 0x10008d90
HRESULT __stdcall CNetClientGlue::CQueueHandler::OnQueueItem(Gun2::GUNQueueMessage* item)
{
    if (item->Kind == GUN_TRANSPORT_RECEIVE || item->Kind == GUN_TRANSPORT_MESSAGE)
    {
        CGunDP8Client* const client = m_Glue->m_Client;
        if (client != nullptr)
            client->HandleEvent(item, 0);
    }
    return S_OK;
}

// Hands the rest of the reply data to the sink as one message.
// Retail: 0x10008d50
unsigned long __stdcall CNetClientGlue::CReplySink::OnRecord(const unsigned char* record, CGunDP8Client* client,
                                                             GunRecordContext* context, unsigned long length,
                                                             unsigned long time)
{
    (void)client;
    (void)context;
    (void)time;
    const unsigned short count = (unsigned short)length;
    CNetSinkBase* const sink = m_Glue->m_Sink;
    if (sink != nullptr)
        sink->OnReceive(reinterpret_cast<const char*>(record), count);
    return count;
}
