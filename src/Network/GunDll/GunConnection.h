// The connection object of gundll.dll ("GUN 2.0 API Object"): the COM object with its
// three interfaces and the internal sink of its event queue, the connection handshake with the
// list server, the host session and the server list requests. Everything runs on the thread
// that calls the methods; the reader's Read is called from DispatchQueue.
//
// Handshake: when the transport reports the DirectPlay connection up, the client sends
// <Connect Cx="this" ProtoVer="3.3"/>; the server's ConnectRes brings its RSA public key and a
// 32-bit value; the client derives an RC4 session key from four random bytes of its own and that
// value, and answers with ConInfo (the key name encrypted with the session key, the session key
// wrapped under the server's key); the server's ConInfoRes makes the status "connected" and
// queues a ConnectEv for the reader. The server is not authenticated.
//
// Retail: gundll.dll, CGunConnection.

#pragma once

#include "GunEventQueue.h"
#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CryptContext;
class CryptKey;
class CGunAllocator;
class GunAttributeTable;
class CGunConInfoResMsg;
class CGunConnectResMsg;
class CGunEventQueue;
class GunItemList;
class CGunMessage;
class CNetSinkBase;
struct GunBlob;
struct GunComInit;
struct GunTransportEvent;

// The ProtoVer of Connect.
extern const wchar_t GUN_PROTOCOL_VERSION[];

// The internal sink is not handed out.
class CGunConnection : public IGunConnection,
                       public IGunHost,
                       public IGunBrowser,
                       public CGunQueueHandler   // the internal sink
{
public:
    // The class table's create function: a new object, handed out as its IUnknown
    // with one reference. E_OUTOFMEMORY when it cannot be allocated.
    static HRESULT __stdcall CreateInstance(IUnknown** object);

    // Reference count 1, everything else empty.
    CGunConnection();
    // Disconnect, then the queue (the sinks of its release events deleted first), the
    // allocator, the COM init object, the sink, the strings, the crypto context, the session key,
    // the host tables and the lock.
    virtual ~CGunConnection();

    // IUnknown and the three interface ids; E_INVALIDARG for a null object,
    // E_NOINTERFACE (object not written) for any other id.
    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    // The count read back after the increment.
    ULONG __stdcall AddRef() override;
    // The object is deleted at zero.
    ULONG __stdcall Release() override;

    // IGunConnection (GunDll.h).
    long __stdcall Initialize(GUID* appGUIDIn, const wchar_t* gameVersionIn, unsigned long localeIn,
                              const wchar_t* keyNameIn) override;
    long __stdcall Connect(const char* host, unsigned short port) override;
    long __stdcall Disconnect() override;
    long __stdcall GetStatus(ConnectStatus* statusOut) override;
    long __stdcall GetLastError() override;
    long __stdcall DispatchQueue(Gun2::IGUNQueueRead* readerIn) override;

    // IGunHost (GunHost.cpp, GunDll.h).
    long __stdcall CreateSession(const wchar_t* sessionName) override;
    long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) override;

    // IGunBrowser (GunBrowser.cpp, GunDll.h).
    long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num, const wchar_t* str,
                               unsigned long cx) override;

    // The internal sink: an item of the event queue by its kind: a transport event
    // (OnTransportEvent with the event), a message (OnMessage), the HostData flush
    // (OnHostDataFlush); any other kind S_OK. The result goes back to the queue's Pop.
    HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override;

    // The allocator and the event queue. On a failure both are
    // freed without their destructors and the members are left as they were.
    HRESULT __stdcall CreateQueue();
    // The COM init object, kept only when it starts.
    HRESULT __stdcall InitCom();
    // A received message: ConnectRes and ConInfoRes go to their handlers, HostDataRes
    // is dropped, every other type goes to the reader (dropped when there is none). The message
    // is deleted afterwards; the result is the handler's or the reader's.
    HRESULT __stdcall OnMessage(Gun2::GUNQueueMessage* item);
    // Clears the posted flag and sends the host data when it changed. S_OK.
    HRESULT __stdcall OnHostDataFlush();
    // Frees the host data last sent (m_LastSentItems).
    void FreeLastSentHostData();
    // In STATUS_CONNECTED the host data is copied (CopyHostTables), compared with the copy
    // last sent and the difference sent as HostData; the new copy is then kept as the last sent
    // and the changed flag cleared. In any other status the last sent copy is freed. Nothing is
    // sent while there was and is no session.
    HRESULT __stdcall SendHostData();
    // A copy of the session's items in which item 0 also carries the connection's
    // properties and NumP (the number of players). S_OK and *copy untouched without a session.
    HRESULT __stdcall CopyHostTables(GunItemList** copy);

    // The message's UTF-8 text sent through the sink, one transport message.
    HRESULT __stdcall SendGunMessage(CGunMessage* message);
    // text as UTF-8 with its NUL, encrypted with the session key, in a new blob.
    // GUN_E_NOTCONNECTED without a session key.
    HRESULT __stdcall EncryptString(GunBlob** blob, const wchar_t* text);
    // Marks the host data changed and posts one flush item unless one is
    // pending. Returns S_OK.
    HRESULT __stdcall ScheduleHostDataFlush();

    // A transport event. Connected: sends Connect. Connect failed / disconnected: deletes the
    // sink when it is the current one, posts ConnectFailedEv / DisconnectEv and sets
    // STATUS_FAILED (with the event's result as the last error) / STATUS_DISCONNECTED. Sink
    // released (posted by Disconnect): deletes the closed sink.
    // Other kinds: nothing.
    HRESULT __stdcall OnTransportEvent(const GunTransportEvent* event);
    // ConnectRes. HR < 0: STATUS_FAILED with HR as the last error. Otherwise the key
    // exchange and the ConInfo reply; a failing step leaves the status as it is.
    HRESULT __stdcall OnConnectRes(CGunConnectResMsg* message);
    // ConInfoRes. HR < 0: STATUS_FAILED with HR as the last error. Otherwise posts
    // ConnectEv (Time) and sets STATUS_CONNECTED (STATUS_FAILED when the post fails), then
    // schedules a HostData flush when a host session exists.
    HRESULT __stdcall OnConInfoRes(CGunConInfoResMsg* message);

private:
    volatile long m_RefCount;                      // 1 after construction
    unsigned char m_Initialized;                  // set by Initialize
    CGunAllocator* m_Allocator;                    // the event queue's allocator
    CGunEventQueue* m_EventQueue;
    Gun2::IGUNQueueRead* m_Reader;                 // during DispatchQueue
    GunComInit* m_ComInit;                        // COM initialisation object
    // Sink of the current DirectPlay connection; kept after a failed Connect.
    CNetSinkBase* m_Sink;
    IGunConnection::ConnectStatus m_Status;
    HRESULT m_LastError;                           // the failure in STATUS_FAILED
    GUID m_AppGUID;                                // Initialize argument 1
    wchar_t* m_GameVersion;                        // Initialize argument 2, a copy
    wchar_t* m_AppGUIDText;                        // "{...}" of m_AppGUID, sent in ConInfo
    unsigned long m_Locale;                        // Initialize argument 3, sent in ConInfo
    wchar_t* m_KeyName;                            // Initialize argument 4, sent encrypted
    CryptContext* m_CryptContext;                 // created by the first ConnectRes
    CryptKey* m_SessionKey;                       // the RC4 key of the last key exchange
    CRITICAL_SECTION m_Lock;
    unsigned char m_HostDataDirty;
    unsigned char m_FlushPosted;
    GunAttributeTable* m_ConnectionAttributes;    // GameV and Locale (CreateSession)
    GunItemList* m_SessionItems;                  // the host session; null without one
    // The copy of the session last sent; freed by Disconnect.
    GunItemList* m_LastSentItems;
    // The original's HTTP busy flag (IGunHttp) is not kept.
};
