// The connection object: its lifetime, the methods of IGunConnection, the handling of the event
// queue and the handshake with the list server.
//
// Retail: gundll.dll, CGunConnection and the COM init object.

#include "GunConnection.h"

#include "Crypto.h"
#include "GunMemory.h"
#include "MessageFactory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunAllocator.h"
#include "NetGlue.h"
#include "GunEventQueue.h"
#include "Text.h"
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <new>
#include <string.h>
#include <wchar.h>

const wchar_t GUN_PROTOCOL_VERSION[] = L"3.3";

// Retail: 0x10008070
GunComInit::GunComInit()
{
    m_AllocatorReady = false;
    m_ComInitialized = false;
}

// Retail: 0x10008080
GunComInit::~GunComInit()
{
    if (m_ComInitialized)
        CoUninitialize();
}

// A failed CoInitializeEx, for example in a single-threaded apartment, is not an error; COM is
// then not uninitialised either.
// Retail: 0x10008090
HRESULT GunComInit::Start()
{
    if (CoInitializeEx(nullptr, COINIT_MULTITHREADED) >= 0)
        m_ComInitialized = true;
    if (GunCreateGlobalAllocator() == nullptr)
        return E_OUTOFMEMORY;
    m_AllocatorReady = true;
    return S_OK;
}

// Types, constants and helpers local to this file.
namespace
{
    constexpr int ENCRYPT_BYTES_PER_CHARACTER = 4;
    constexpr int ENCRYPT_BUFFER_SLACK = 0xc;

    // Deletes the sinks of the release events that are still in the queue.
    class CSinkReleaseDrain : public CGunQueueHandler
    {
    public:
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override
        {
            const GunTransportEvent* const event = reinterpret_cast<const GunTransportEvent*>(item->Body);
            if (item->Kind == GUN_QUEUE_ITEM_TRANSPORT_EVENT && event->Kind == GUN_TRANSPORT_SINK_RELEASED)
                delete event->Sink;
            return S_OK;
        }
    };
} // namespace

// Retail: 0x10001560
HRESULT __stdcall CGunConnection::CreateInstance(IUnknown** object)
{
    IUnknown* interfaceObject = nullptr;
    CGunConnection* const connection = new (std::nothrow) CGunConnection;
    if (connection == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = connection->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&interfaceObject));
    if (result < 0)
        return result;
    connection->Release();
    *object = interfaceObject;
    return S_OK;
}

// m_AppGUID stays uninitialised.
// Retail: 0x100015c0
CGunConnection::CGunConnection()
{
    m_RefCount = 1;
    m_Initialized = false;
    m_Allocator = nullptr;
    m_EventQueue = nullptr;
    m_Reader = nullptr;
    m_ComInit = nullptr;
    m_Sink = nullptr;
    m_Status = IGunConnection::STATUS_NONE;
    m_LastError = S_OK;
    m_GameVersion = nullptr;
    m_AppGUIDText = nullptr;
    m_Locale = 0;
    m_KeyName = nullptr;
    m_CryptContext = nullptr;
    m_SessionKey = nullptr;
    InitializeCriticalSection(&m_Lock);
    m_HostDataDirty = false;
    m_FlushPosted = false;
    m_ConnectionAttributes = nullptr;
    m_SessionItems = nullptr;
    m_LastSentItems = nullptr;
}

// Destroying the session key after its context fails without harm.
// Retail: 0x100016c0
CGunConnection::~CGunConnection()
{
    Disconnect();
    if (m_EventQueue != nullptr)
    {
        // The queue is freed without handling its items, so their sinks are deleted first.
        CSinkReleaseDrain drain;
        while (m_EventQueue->Pop(&drain) != E_PENDING)
        {
        }
        m_EventQueue->Release();
    }
    if (m_Allocator != nullptr)
        m_Allocator->Release();
    delete m_ComInit;
    delete m_Sink;
    GunFree(m_GameVersion);
    GunFree(m_AppGUIDText);
    GunFree(m_KeyName);
    delete m_CryptContext;
    delete m_SessionKey;
    delete m_SessionItems;
    delete m_ConnectionAttributes;
    DeleteCriticalSection(&m_Lock);
}

// Retail: 0x10001810
HRESULT __stdcall CGunConnection::QueryInterface(REFIID iid, void** object)
{
    if (object == nullptr)
        return E_INVALIDARG;
    IUnknown* interfaceObject;
    if (iid == IID_IUnknown)
        interfaceObject = static_cast<IGunConnection*>(this);
    else if (iid == IID_IGunConnection)
        interfaceObject = static_cast<IGunConnection*>(this);
    else if (iid == IID_IGunHost)
        interfaceObject = static_cast<IGunHost*>(this);
    else if (iid == IID_IGunBrowser)
        interfaceObject = static_cast<IGunBrowser*>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    *object = interfaceObject;
    return S_OK;
}

// Retail: 0x100017c0
ULONG __stdcall CGunConnection::AddRef()
{
    InterlockedIncrement(&m_RefCount);
    return m_RefCount;
}

// Retail: 0x100017e0
ULONG __stdcall CGunConnection::Release()
{
    const long count = InterlockedDecrement(&m_RefCount);
    if (count == 0)
        delete this;
    return count;
}

// Retail: 0x100019e0
HRESULT __stdcall CGunConnection::CreateQueue()
{
    CGunAllocator* newAllocator = nullptr;
    CGunQueue* newQueue = nullptr;
    HRESULT result = CGunAllocator::Create(&newAllocator);
    if (result >= 0)
    {
        result = CGunQueue::Create(&newQueue, newAllocator);
        if (result >= 0)
        {
            m_Allocator = newAllocator;
            m_EventQueue = newQueue;
            return result;
        }
    }
    if (newAllocator != nullptr)
        GunFree(newAllocator);
    if (newQueue != nullptr)
        GunFree(newQueue);
    return result;
}

// Retail: 0x10001a70
HRESULT __stdcall CGunConnection::InitCom()
{
    GunComInit* const newComInit = new (std::nothrow) GunComInit;
    if (newComInit == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = newComInit->Start();
    if (result >= 0)
        m_ComInit = newComInit;
    else
        delete newComInit;
    return result;
}

// appGUIDIn must not be null. After a failure the queue and the COM object stay.
// Retail: 0x10002880
long __stdcall CGunConnection::Initialize(GUID* appGUIDIn, const wchar_t* gameVersionIn, unsigned long localeIn,
                                          const wchar_t* keyNameIn)
{
    wchar_t* guidText = nullptr;
    if (m_Initialized)
        return GUN_E_ALREADYINITIALIZED;
    if (gameVersionIn == nullptr || keyNameIn == nullptr)
        return E_INVALIDARG;
    HRESULT result = CreateQueue();
    if (result >= 0)
        result = InitCom();
    if (result >= 0)
        result = GunGUIDToWideAlloc(appGUIDIn, &guidText);
    if (result >= 0)
    {
        wchar_t* const versionCopy = GunStrDupW(gameVersionIn);
        wchar_t* const keyNameCopy = versionCopy != nullptr ? GunStrDupW(keyNameIn) : nullptr;
        if (keyNameCopy != nullptr)
        {
            m_Initialized = true;
            m_AppGUID = *appGUIDIn;
            m_GameVersion = versionCopy;
            m_KeyName = keyNameCopy;
            m_AppGUIDText = guidText;
            m_Locale = localeIn;
            return result;
        }
        result = E_OUTOFMEMORY;
        GunFree(versionCopy);
    }
    GunFree(guidText);
    return result;
}

// A running connection is closed first, even when host is null. Its end arrives with the next
// DispatchQueue and then sets STATUS_DISCONNECTED while the new connection is already under way.
// The new sink is kept even when its transport cannot be created. A connect that fails later is
// reported as an event.
// Retail: 0x10002980
long __stdcall CGunConnection::Connect(const char* host, unsigned short port)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (m_Sink != nullptr)
        Disconnect();
    if (host == nullptr)
        return E_INVALIDARG;
    CNetSink* const newSink = new (std::nothrow) CNetSink(m_EventQueue);
    HRESULT result;
    if (newSink == nullptr)
    {
        result = E_OUTOFMEMORY;
        m_Status = IGunConnection::STATUS_FAILED;
        m_LastError = result;
    }
    else
    {
        result = CNetClientGlue::Create(m_ComInit, host, port, m_AppGUID, newSink);
        if (result < 0)
        {
            m_Status = IGunConnection::STATUS_FAILED;
            m_LastError = result;
        }
        else
        {
            m_Status = IGunConnection::STATUS_CONNECTING;
            result = E_PENDING;
        }
    }
    m_Sink = newSink;
    return result;
}

// Closes the connection at once. Its last messages and its end are still in the event queue and
// refer to the sink by its address, so the sink is deleted later, by the release event posted
// here. Handling the end sets STATUS_DISCONNECTED again and posts a DisconnectEv.
// The host session stays. The next HostData reports every item as new.
// Retail: 0x10002aa0
long __stdcall CGunConnection::Disconnect()
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (m_Sink == nullptr)
        return GUN_E_CLOSED;
    m_Sink->Close();
    // Usually cleared by the end event, which can be missing without memory.
    m_Sink->ClearTransport();
    GunPostTransportEvent(m_EventQueue, GUN_TRANSPORT_SINK_RELEASED, m_Sink, S_OK);
    m_Sink = nullptr;
    FreeLastSentHostData();
    m_Status = IGunConnection::STATUS_DISCONNECTED;
    return S_OK;
}

// Retail: 0x10002af0
long __stdcall CGunConnection::GetStatus(ConnectStatus* statusOut)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (statusOut == nullptr)
        return E_INVALIDARG;
    *statusOut = m_Status;
    return S_OK;
}

// Retail: 0x10002b20
long __stdcall CGunConnection::GetLastError()
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    return m_Status == IGunConnection::STATUS_FAILED ? m_LastError : S_OK;
}

// Stops at the first item that fails or when the queue is empty.
// Retail: 0x10002b50
long __stdcall CGunConnection::DispatchQueue(Gun2::IGUNQueueRead* readerIn)
{
    if (!m_Initialized)
    {
        m_Reader = nullptr;
        return GUN_E_NOTINITIALIZED;
    }
    m_Reader = readerIn;
    if (m_Sink != nullptr)
        m_Sink->Pump();
    HRESULT result;
    do
    {
        result = m_EventQueue->Pop(static_cast<CGunQueueHandler*>(this));
    } while (result == S_OK);
    if (result == E_PENDING)
        result = S_OK;
    m_Reader = nullptr;
    return result;
}

// Retail: 0x10006e90
HRESULT __stdcall CGunConnection::OnQueueItem(Gun2::GUNQueueMessage* item)
{
    switch (item->Kind)
    {
    case GUN_QUEUE_ITEM_TRANSPORT_EVENT:
        return OnTransportEvent(reinterpret_cast<const GunTransportEvent*>(item->Body));
    case GUN_QUEUE_ITEM_MESSAGE:
        return OnMessage(item);
    case GUN_QUEUE_ITEM_HOST_DATA_FLUSH:
        return OnHostDataFlush();
    default:
        return S_OK;
    }
}

// ConnectRes and ConInfoRes are handled in any status: a repeated ConnectRes exchanges the keys
// again, and a ConInfoRes alone gives STATUS_CONNECTED.
// Retail: 0x100073d0
HRESULT __stdcall CGunConnection::OnMessage(Gun2::GUNQueueMessage* item)
{
    CGunMessage* const message = reinterpret_cast<CGunMessage*>(item->Body);
    HRESULT result = S_OK;
    switch (message->GetType())
    {
    case GUN_TYPE_CONNECT_RES:
        result = OnConnectRes(static_cast<CGunConnectResMsg*>(message));
        break;
    case GUN_TYPE_CON_INFO_RES:
        result = OnConInfoRes(static_cast<CGunConInfoResMsg*>(message));
        break;
    case GUN_TYPE_HOST_DATA_RES:
        break;
    default:
        if (m_Reader != nullptr)
            result = m_Reader->Read(item);
        break;
    }
    delete message;
    return result;
}

// Retail: 0x10007450
HRESULT __stdcall CGunConnection::OnHostDataFlush()
{
    m_FlushPosted = false;
    if (m_HostDataDirty)
        SendHostData();
    return S_OK;
}

// Retail: 0x10001970
HRESULT __stdcall CGunConnection::SendGunMessage(CGunMessage* message)
{
    char* bytes = nullptr;
    unsigned long length = 0;
    HRESULT result = GunSerializeMessage(message, &bytes, &length);
    if (result >= 0)
        result = m_Sink->Send(bytes, length);
    if (bytes != nullptr)
        GunFree(bytes);
    return result;
}

// The buffer is on the stack; four bytes per character are always enough for UTF-8. If the
// encryption fails with the last error 0, the plain text is sent.
// Retail: 0x10001b10
HRESULT __stdcall CGunConnection::EncryptString(GunBlob** blob, const wchar_t* text)
{
    GunBlob* newBlob = nullptr;
    const int size = (int)wcslen(text) * ENCRYPT_BYTES_PER_CHARACTER + ENCRYPT_BUFFER_SLACK;
    BYTE* const buffer = static_cast<BYTE*>(_alloca(size));
    HRESULT result;
    if (buffer == nullptr)
    {
        result = E_OUTOFMEMORY;
    }
    else
    {
        int length = 0;
        result = GunWideToUTF8(text, reinterpret_cast<char*>(buffer), size, &length);
        if (result >= 0)
        {
            if (m_SessionKey == nullptr)
            {
                result = GUN_E_NOTCONNECTED;
            }
            else
            {
                DWORD written = (DWORD)length;
                result = m_SessionKey->Encrypt(buffer, written, (DWORD)size, &written);
                if (result >= 0)
                {
                    result = GunCreateBlob(&newBlob, written, buffer);
                    if (result >= 0)
                    {
                        *blob = newBlob;
                        newBlob = nullptr;
                    }
                }
            }
        }
    }
    GunFree(newBlob);
    return result;
}

// The Cx of Connect is the address of this object.
// Retail: 0x10006ee0
HRESULT __stdcall CGunConnection::OnTransportEvent(const GunTransportEvent* event)
{
    CGunConnectMsg request;
    CNetSinkBase* const eventSink = event->Sink;
    switch (event->Kind)
    {
    case GUN_TRANSPORT_CONNECTED:
    {
        HRESULT result = request.Init((unsigned long)reinterpret_cast<uintptr_t>(this), GUN_PROTOCOL_VERSION);
        if (result < 0)
            return result;
        result = SendGunMessage(&request);
        if (result < 0)
            return result;
        break;
    }
    case GUN_TRANSPORT_CONNECT_FAILED:
    {
        // Without memory only the status records the failure.
        CGunConnectFailedEvMsg* const failed = new (std::nothrow) CGunConnectFailedEvMsg;
        if (failed != nullptr)
            failed->Init(0);
        if (m_Sink != nullptr && eventSink == m_Sink)
        {
            delete eventSink;
            m_Sink = nullptr;
        }
        if (failed != nullptr)
        {
            const Gun2::GUNQueueMessage item = GunQueueItem(GUN_QUEUE_FLAG_KEEP_BODY, GUN_QUEUE_ITEM_MESSAGE, 0, 0, failed);
            if (m_EventQueue->Post(&item) < 0)
                delete failed;
        }
        m_LastError = event->Result;
        m_Status = IGunConnection::STATUS_FAILED;
        break;
    }
    case GUN_TRANSPORT_DISCONNECTED:
    {
        // Without memory only the status records the end.
        CGunDisconnectEvMsg* const disconnected = new (std::nothrow) CGunDisconnectEvMsg;
        if (disconnected != nullptr)
            disconnected->Init(0);
        if (m_Sink != nullptr && eventSink == m_Sink)
        {
            delete eventSink;
            m_Sink = nullptr;
        }
        if (disconnected != nullptr)
        {
            const Gun2::GUNQueueMessage item = GunQueueItem(GUN_QUEUE_FLAG_KEEP_BODY, GUN_QUEUE_ITEM_MESSAGE, 0, 0, disconnected);
            if (m_EventQueue->Post(&item) < 0)
                delete disconnected;
        }
        m_Status = IGunConnection::STATUS_DISCONNECTED;
        break;
    }
    case GUN_TRANSPORT_SINK_RELEASED:
        // The sink of a connection closed by Disconnect. Nothing refers to it any more.
        delete eventSink;
        break;
    default:
        break;
    }
    return S_OK;
}

// The key exchange. The client adds four random bytes to the server's Random (both
// little-endian), derives the RC4 session key from the MD5 hash of the eight bytes and answers
// with ConInfo: the Cx of ConnectRes, the locale, the key name encrypted with the session key
// (CdKey), the application's GUID and the session key wrapped with the server's RSA key (Random).
// A failing step ends the handshake and leaves the status as it is.
// Retail: 0x100070b0
HRESULT __stdcall CGunConnection::OnConnectRes(CGunConnectResMsg* message)
{
    CGunConInfoMsg reply;
    DWORD clientRandom = 0;
    GunBlob* wrappedKey = nullptr;
    GunBlob* cdKey = nullptr;
    CryptKey* newKey = nullptr;
    HRESULT result;
    if (!message->IsReady())
    {
        result = GUN_E_NOTINITIALIZED;
        goto Done;
    }
    {
        result = message->GetHR();
        const unsigned long cx = message->GetCx();
        const DWORD serverRandom = (DWORD)message->GetRandom();
        const GunBlob* const serverKey = message->GetRsaKey();
        if (result < 0)
        {
            m_Status = IGunConnection::STATUS_FAILED;
            m_LastError = result;
            goto Done;
        }
        if (m_CryptContext == nullptr)
        {
            m_CryptContext = new (std::nothrow) CryptContext;
            if (m_CryptContext == nullptr)
            {
                result = E_OUTOFMEMORY;
                goto failed;
            }
            result = m_CryptContext->SetContainer(GUN_CRYPT_CONTAINER_NAME, true);
            if (result < 0)
                goto failed;
        }
        result = m_CryptContext->ImportPublicKey(serverKey);
        if (result < 0)
            goto failed;
        result = m_CryptContext->GenRandom(sizeof(clientRandom), reinterpret_cast<BYTE*>(&clientRandom));
        if (result < 0)
            goto failed;
        result = m_CryptContext->DeriveSessionKey(&newKey, clientRandom, serverRandom);
        if (result < 0)
            goto failed;
        // The key of an earlier ConnectRes.
        if (m_SessionKey != nullptr)
        {
            delete m_SessionKey;
            m_SessionKey = nullptr;
        }
        result = newKey->ExportSimpleBlob(&wrappedKey);
        if (result < 0)
            goto failed;
        m_SessionKey = newKey;
        result = EncryptString(&cdKey, m_KeyName);
        if (result < 0)
            goto failed;
        result = reply.Init(cx, (int)m_Locale, cdKey, m_AppGUIDText, wrappedKey);
        if (result < 0)
            goto failed;
        result = SendGunMessage(&reply);
        if (result < 0)
            goto failed;
        newKey = nullptr;
        goto Done;
    }
failed:
    if (newKey != nullptr)
    {
        m_SessionKey = nullptr;
        delete newKey;
    }
Done:
    GunFree(wrappedKey);
    GunFree(cdKey);
    return result;
}

// Retail: 0x100072b0
HRESULT __stdcall CGunConnection::OnConInfoRes(CGunConInfoResMsg* message)
{
    if (!message->IsReady())
        return GUN_E_NOTINITIALIZED;
    HRESULT result = message->GetHR();
    const int time = message->GetTime();
    if (result < 0)
    {
        m_Status = IGunConnection::STATUS_FAILED;
        m_LastError = result;
        return result;
    }
    CGunConnectEvMsg* const connected = new (std::nothrow) CGunConnectEvMsg;
    // Out of memory: the handshake fails.
    if (connected == nullptr)
    {
        m_Status = IGunConnection::STATUS_FAILED;
        return E_OUTOFMEMORY;
    }
    connected->Init(0, time);
    const Gun2::GUNQueueMessage item = GunQueueItem(GUN_QUEUE_FLAG_KEEP_BODY, GUN_QUEUE_ITEM_MESSAGE, 0, 0, connected);
    result = m_EventQueue->Post(&item);
    if (result < 0)
    {
        delete connected;
        m_Status = IGunConnection::STATUS_FAILED;
    }
    else
    {
        m_Status = IGunConnection::STATUS_CONNECTED;
        if (m_SessionItems != nullptr)
            ScheduleHostDataFlush();
    }
    return result;
}
