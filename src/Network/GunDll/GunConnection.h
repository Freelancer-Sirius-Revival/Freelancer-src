// The connection object of gundll.dll: the connection to the list server, the host session and
// the requests for the server list. Everything runs on the thread that calls the methods; the
// reader is called from DispatchQueue.
//
// The handshake: the client sends <Connect Cx="this" ProtoVer="3.3"/>. ConnectRes brings the
// server's RSA public key and a 32-bit value. The client derives an RC4 session key from that
// value and four random bytes and sends ConInfo with the key name (encrypted with the session
// key) and the session key (encrypted with the server's key). ConInfoRes ends the handshake; the
// reader gets a ConnectEv. The server is not authenticated.
//
// Retail: gundll.dll, CGunConnection.

#pragma once

#include "GunEventQueue.h"
#include "GunMemory.h"
#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>
#include <memory>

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
struct GunComInit;
struct GunTransportEvent;

// Sent in Connect.
extern const wchar_t GUN_PROTOCOL_VERSION[];

class CGunConnection : public IGunConnection,
                       public IGunHost,
                       public IGunBrowser,
                       public CGunQueueHandler
{
public:
    // Called by the class factory. *object has one reference.
    static HRESULT __stdcall CreateInstance(IUnknown** object);

    CGunConnection();
    // Disconnects first.
    virtual ~CGunConnection();

    // object is not written on a failure.
    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    ULONG __stdcall AddRef() override;
    ULONG __stdcall Release() override;

    // IGunConnection (GunDll.h).
    long __stdcall Initialize(const GUID* appGUIDIn, const wchar_t* gameVersionIn, unsigned long localeIn,
                              const wchar_t* keyNameIn) override;
    long __stdcall Connect(const char* host, unsigned short port) override;
    long __stdcall Disconnect() override;
    long __stdcall GetStatus(ConnectStatus* statusOut) override;
    long __stdcall GetLastError() const override;
    long __stdcall DispatchQueue(Gun2::IGUNQueueRead* readerIn) override;

    // IGunHost (GunHost.cpp).
    long __stdcall CreateSession(const wchar_t* sessionName) override;
    long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) override;

    // IGunBrowser (GunBrowser.cpp).
    long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num, const wchar_t* str,
                               unsigned long cx) override;

    // Handles one item of the event queue. DispatchQueue stops when the result is a failure.
    HRESULT __stdcall OnQueueItem(const Gun2::GUNQueueMessage* item) override;

    // On a failure the members keep their values.
    HRESULT __stdcall CreateQueue();
    // Keeps the object only when COM starts.
    HRESULT __stdcall InitCom();
    // ConnectRes and ConInfoRes are handled here, HostDataRes is dropped, every other message
    // goes to the reader. The message is deleted afterwards.
    HRESULT __stdcall OnMessage(const Gun2::GUNQueueMessage* item);
    HRESULT __stdcall OnHostDataFlush();
    void FreeLastSentHostData();
    // Sends what has changed since the last HostData. While not connected it only forgets what
    // was sent last, so that the next HostData reports every item as new.
    HRESULT __stdcall SendHostData();
    // A copy of the session's items; item 0 also gets the attributes of the connection and NumP,
    // the number of players. Without a session *copy is not written.
    HRESULT __stdcall CopyHostTables(std::unique_ptr<GunItemList>* copy);

    // Sends the text of the message as UTF-8, one transport message.
    HRESULT __stdcall SendGunMessage(CGunMessage* message);
    // text in UTF-8 with its terminator, encrypted with the session key. GUN_E_NOTCONNECTED
    // without a session key.
    HRESULT __stdcall EncryptString(GunBlobPtr* blob, const wchar_t* text);
    // Posts a flush item unless one is waiting. Always S_OK.
    HRESULT __stdcall ScheduleHostDataFlush();

    // Connected: sends Connect. Failed or disconnected: deletes the sink if it is the current
    // one, sets the status and posts an event for the reader. Released: deletes the sink of a
    // closed connection.
    HRESULT __stdcall OnTransportEvent(const GunTransportEvent* event);
    // A negative HR sets STATUS_FAILED. Otherwise exchanges the keys and answers with ConInfo; a
    // failing step leaves the status as it is.
    HRESULT __stdcall OnConnectRes(const CGunConnectResMsg* message);
    // A negative HR sets STATUS_FAILED. Otherwise sets STATUS_CONNECTED, posts a ConnectEv and
    // sends the host data of an existing session.
    HRESULT __stdcall OnConInfoRes(const CGunConInfoResMsg* message);

private:
    // Deletes sink if it is the current one.
    void ReleaseSink(CNetSinkBase* sink);
    // Queues message for the reader. Deletes it when the queue refuses it; null is ignored.
    void PostGunMessage(CGunMessage* message);

    volatile long m_RefCount;
    bool m_Initialized;
    CGunAllocator* m_Allocator;                    // of the event queue
    CGunEventQueue* m_EventQueue;
    Gun2::IGUNQueueRead* m_Reader;                 // set only during DispatchQueue
    std::unique_ptr<GunComInit> m_ComInit;
    // The current connection. Kept when Connect fails.
    CNetSinkBase* m_Sink;
    IGunConnection::ConnectStatus m_Status;
    HRESULT m_LastError;                           // valid in STATUS_FAILED
    GUID m_AppGUID;
    wchar_t* m_GameVersion;                        // a copy
    wchar_t* m_AppGUIDText;                        // "{...}", sent in ConInfo
    unsigned long m_Locale;                        // sent in ConInfo
    wchar_t* m_KeyName;                            // a copy, sent encrypted in ConInfo
    // The key is destroyed after its context; that fails without harm.
    std::unique_ptr<CryptKey> m_SessionKey;        // the RC4 key of the last key exchange
    std::unique_ptr<CryptContext> m_CryptContext;  // created by the first ConnectRes
    CRITICAL_SECTION m_Lock;
    bool m_HostDataDirty;
    bool m_FlushPosted;
    std::unique_ptr<GunAttributeTable> m_ConnectionAttributes;  // GameV and Locale
    std::unique_ptr<GunItemList> m_SessionItems;   // the host session; null without one
    // The items as last sent.
    std::unique_ptr<GunItemList> m_LastSentItems;
};
