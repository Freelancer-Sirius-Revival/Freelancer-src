// The DirectPlay 8 client.
//
// DirectPlay calls MessageHandler on its own threads. It copies the message into the transport
// queue and frees buffers that were sent. Everything else happens on the thread that empties the
// queue (IGunConnection::DispatchQueue or the glue's Close). The only locks are the queue's spin
// lock and, inside it, that of the link pool.
//
// Retail: gundll.dll, class CDP8Client.

#pragma once

#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>
#include <memory>

namespace Gun2
{
    struct GUNQueueMessage;
}

class CGunAllocator;
class CGunClientEndpoint;
class CGunEndpoint;
class CGunQueue;
class CGunRecordReader;
struct IDirectPlay8Address;
struct IDirectPlay8Client;
struct _BUFFERDESC;

// The kinds of the items in the transport queue: a RECEIVE or any other message.
constexpr unsigned long GUN_TRANSPORT_RECEIVE = 50000;
constexpr unsigned long GUN_TRANSPORT_MESSAGE = 50001;

enum GunSendPriority : unsigned long
{
    GUN_PRIORITY_LOW = 0,
    GUN_PRIORITY_NORMAL = 1,
    GUN_PRIORITY_HIGH = 2,
};

// For CGunNetCallbacks::OnConnectComplete.
enum GunConnectResult : unsigned long
{
    GUN_CONNECT_OK = 0,
    GUN_CONNECT_FAILED = 1,
    GUN_CONNECT_REJECTED = 2, // refused by the host
};

// For CGunNetCallbacks::OnSendComplete.
enum GunSendResult : unsigned long
{
    GUN_SEND_OK = 0,
    GUN_SEND_TIMED_OUT = 1,
    GUN_SEND_FAILED = 2,
    GUN_SEND_CANCELLED = 3,
};

// For CGunNetCallbacks::OnTerminateSession.
enum GunTerminateReason : unsigned long
{
    GUN_TERMINATE_NO_CONNECTION = 0,
    GUN_TERMINATE_HOST = 1,            // the host ended the session
    GUN_TERMINATE_CANCELLED = 2,       // closed by the library
    GUN_TERMINATE_OTHER = 3,
};


// Address is the IPv4 address that is used without a host name.
struct GunHostPort
{
    unsigned char Address[4];
    unsigned short Port;
    unsigned short Pad;
};

// The transport calls the glue through this interface, on the thread that empties the queue.
// context is the argument of HandleEvent.
class CGunNetCallbacks
{
public:
    // Application data. The low 16 bits of the result are the number of bytes taken.
    virtual unsigned long __stdcall OnReceive(const unsigned char* data, CGunDP8Client* client,
                                              GunRecordContext* recordContext, unsigned long length,
                                              unsigned long context, unsigned long time) = 0;
    // result is a GunConnectResult.
    virtual void __stdcall OnConnectComplete(unsigned long asyncHandle, unsigned long result,
                                             CGunRecordReader* replyData, unsigned long context) = 0;

    // May replace the data that is about to be sent. The glue does not.
    virtual void __stdcall OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                        unsigned long* size, unsigned long capacity, CGunDP8Client* client) = 0;
    // May replace the data that was received. The glue does not.
    virtual bool __stdcall OnReceiveFilter(unsigned char** data, unsigned long* size, unsigned long context) = 0;
    // Never called.
    virtual void __stdcall Slot5(unsigned long unusedA, unsigned long unusedB,
                                     unsigned long unusedC, unsigned long unusedD) = 0;
    // result is a GunSendResult.
    virtual void __stdcall OnSendComplete(unsigned long result, unsigned long asyncHandle, unsigned long sendTime,
                                          unsigned long headerWord, unsigned long context) = 0;
    // reason is a GunTerminateReason.
    virtual void __stdcall OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                              unsigned long context) = 0;
    virtual void __stdcall OnClockRecord(unsigned long state, const unsigned char* record,
                                         CGunRecordReader* data) = 0;
    virtual void __stdcall OnLatency(unsigned long value) = 0;
};

class CGunDP8Transport
{
public:
    // null without an endpoint.
    virtual CGunEndpoint* __stdcall GetServerEndpoint() = 0;
    virtual HRESULT __stdcall AddEndpoint(CGunEndpoint** endpoint) = 0;
    virtual void __stdcall RemoveEndpoint(CGunEndpoint* endpoint) = 0;
    virtual void* __stdcall GetGlue() const = 0;
    // Always 2.
    virtual unsigned long __stdcall GetKind() const = 0;
    virtual unsigned long __stdcall GetLocalPlayerID() const = 0;
    virtual HRESULT __stdcall Close(unsigned long unused) = 0;
    virtual HRESULT __stdcall GetSendQueueInfo(DWORD* messages, DWORD* bytes, unsigned long priority) = 0;
    virtual HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage const* item, unsigned long context) = 0;
    virtual HRESULT __stdcall CancelEnum(DWORD handle) = 0;
    virtual HRESULT __stdcall Connect(const char* host, GunHostPort hostPort, const GUID* application,
                                      const GUID* instance, DWORD* handleOut) = 0;
    virtual void __stdcall Destroy() = 0;
    virtual HRESULT __stdcall CancelSend(DWORD handle) = 0;
    virtual HRESULT __stdcall CancelConnect(DWORD handle) = 0;
    virtual void __stdcall SetGlue(void* glue) = 0;
    virtual HRESULT __stdcall Init() = 0;
};

class CGunDP8Sender
{
public:
    virtual HRESULT __stdcall SendBuffer(CGunClientEndpoint* endpoint, const _BUFFERDESC* buffer, unsigned long capacity,
                                         unsigned long timeout, unsigned long flags, unsigned long headerWord) = 0;
};

struct GunConnectRequest
{
    const char* Host;
    GUID Application;
    GUID Instance;
    DWORD* HandleOut;              // gets the handle of the connect; may be null
    GunHostPort HostPort;
};

class CGunDP8Client : public CGunDP8Transport, public CGunDP8Sender
{
public:
    // queue must not be null. A null allocator, callbacks or client gives E_INVALIDARG. *client
    // is null after a failure.
    static HRESULT __stdcall Create(CGunDP8Client** client, CGunAllocator* allocator, CGunNetCallbacks* callbacks,
                                    CGunQueue* queue);

    // Takes a reference to allocator and queue.
    CGunDP8Client(CGunAllocator* allocator, CGunNetCallbacks* callbacks, CGunQueue* queue);
    // Closes DirectPlay too.
    ~CGunDP8Client();

    HRESULT DoConnect(GunConnectRequest const* request);
    void OnLatencyProbe(unsigned long value);
    // Stores the id of the local player.
    void OnCreatePlayer(const void* message);
    void OnClockRecord(const GunClockRecord* record);
    CGunQueue* GetQueue() const;

    // Called on DirectPlay's threads.
    static HRESULT WINAPI MessageHandler(void* context, DWORD messageID, void* message);

    CGunEndpoint* __stdcall GetServerEndpoint() override;
    HRESULT __stdcall AddEndpoint(CGunEndpoint** endpoint) override;
    void __stdcall RemoveEndpoint(CGunEndpoint* endpoint) override;
    void* __stdcall GetGlue() const override;
    unsigned long __stdcall GetKind() const override;
    unsigned long __stdcall GetLocalPlayerID() const override;
    HRESULT __stdcall Close(unsigned long unused) override;
    HRESULT __stdcall GetSendQueueInfo(DWORD* messages, DWORD* bytes, unsigned long priority) override;
    HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage const* item, unsigned long context) override;
    HRESULT __stdcall CancelEnum(DWORD handle) override;
    HRESULT __stdcall Connect(const char* host, GunHostPort hostPort, const GUID* application, const GUID* instance,
                              DWORD* handleOut) override;
    void __stdcall Destroy() override;
    HRESULT __stdcall CancelSend(DWORD handle) override;
    HRESULT __stdcall CancelConnect(DWORD handle) override;
    void __stdcall SetGlue(void* glue) override;
    HRESULT __stdcall Init() override;
    HRESULT __stdcall SendBuffer(CGunClientEndpoint* endpoint, const _BUFFERDESC* buffer, unsigned long capacity,
                                 unsigned long timeout, unsigned long flags, unsigned long headerWord) override;

private:
    void HandleReceive(const void* body, unsigned long context);
    void HandleConnectComplete(void* body, unsigned long context);
    void HandleSendComplete(const void* body, unsigned long context);
    void HandleTerminateSession(const void* body, unsigned long context);
    // null for size 0.
    std::unique_ptr<CGunRecordReader> CreateReader(const void* data, unsigned long size);
    HRESULT StartConnect(GunConnectRequest const& request, IDirectPlay8Address* hostAddress,
                         IDirectPlay8Address* deviceAddress);

    IDirectPlay8Client* m_DirectPlay;
    CGunAllocator* m_Allocator;
    CGunNetCallbacks* m_Callbacks;
    CGunQueue* m_Queue;
    GunEndpointList m_Endpoints;
    unsigned long m_RoundTrip;               // averaged, in ms
    void* m_Glue;
    GunRecordContext m_RecordContext;
    unsigned long m_LocalPlayerID;
};
