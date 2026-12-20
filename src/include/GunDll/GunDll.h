// The COM surface of gundll.dll as its callers see it: the class id, the three interfaces the
// game uses, the reader interface the caller implements, and the queue item and message bodies a
// reader receives.
//
// Every interface starts with QueryInterface, AddRef and Release of the one object, which all
// interfaces share.
//
// Retail: gundll.dll, COM class and interfaces.

#pragma once

#include <windows.h>
#include <unknwn.h>

#include <cstddef>

// Class "GUN 2.0 API Object", threading model "Both".
inline constexpr GUID CLSID_GunConnection = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};

// Interface ids {EEEEEExx-85EA-40F7-8157-CD07A138B49F}; QueryInterface maps each one to the
// matching interface of the one object.
inline constexpr GUID IID_IGunConnection = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
inline constexpr GUID IID_IGunHost = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
inline constexpr GUID IID_IGunBrowser = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};

namespace Gun2
{
    // A message object as a reader sees it. The library owns it and deletes it, through its
    // deleting destructor, after the reader returns.
    struct GUNMessage
    {
        const void* const* VTable;     // {Serialize, deleting destructor, Parse}
        // 1 once filled by an Init function or by Parse; 1 for every message a reader
        // receives
        unsigned char Ready;
        unsigned long Type;            // type code (Protocol.h), e.g. GUN_TYPE_PAGE_RES
        // Parsed document of a received message; a message that has one is also sent
        // from it
        void* Document;
        char* Text;                    // UTF-8 text cached on the first send
        unsigned long TextCapacity;    // bytes allocated for Text
        unsigned long TextLength;      // bytes of Text, the terminating NUL included
    };

    // A response: the request's correlation value and the result (both parsed as
    // hexadecimal).
    struct GUNResponse : GUNMessage
    {
        unsigned long Cx;              // correlation value of the request
        HRESULT Hr;                    // result
    };

    // One row of a page as Freelancer reads it. The library builds a row from the attributes
    // of a <Row> element in document order (the column count, then one text per column).
    // CLoginMgr::Read skips incomplete rows.
    struct GUNServerRow
    {
        unsigned long ColumnCount;     // CLoginMgr::Read requires at least six columns
        const wchar_t* RowID;          // column 0; not read by freelancer.exe
        const wchar_t* Name;           // column 1, the host's GName
        const wchar_t* Description;    // column 2, GameDesc
        const wchar_t* Version;        // column 3, GameV, read with MsvcrtWtoi
        const wchar_t* GameOpts;       // column 4, "ports:max:pw:pvp:new:sig:id"
        const wchar_t* Address;        // column 5, dotted IPv4 text
    };

    // PageRes (GUN_TYPE_PAGE_RES), the answer to IGunBrowser::RequestPage.
    struct GUNPageRes : GUNResponse
    {
        unsigned long RowCount;        // number of <Row> children (Cnt is not read)
        GUNServerRow** Rows;           // RowCount rows; null when RowCount is 0
        unsigned long ViewID;          // Vid, 0 when absent
        unsigned long ViewIndex;       // VIdx, 0 when absent
        unsigned long ViewTotal;       // VTotal, 0 when absent
    };

    // The queue item passed to IGUNQueueRead::Read: the reader's copy of the item the
    // library posted to its event queue (a message is posted as {4, 1, 0, 0, message}).
    struct GUNQueueMessage
    {
        // 4 in every item passed to a reader. Bit 0 queues an item at the front.
        unsigned long Flags;
        // 1 for a message (0 transport event, 2 host data flush; those two never reach a
        // reader)
        unsigned long Kind;
        // the DirectPlay message id of a transport item; 0 in every item a reader gets
        unsigned long MessageID;
        unsigned long Size;            // added to the queue's byte count; 0
        GUNMessage* Body;              // the message, owned by the library
    };

    static_assert(sizeof(GUNMessage) == 0x1c, "message base footprint");
    static_assert(offsetof(GUNMessage, Type) == 0x08, "message type code");
    static_assert(offsetof(GUNResponse, Cx) == 0x1c && offsetof(GUNResponse, Hr) == 0x20, "Cx, HR");
    static_assert(offsetof(GUNPageRes, RowCount) == 0x24 && offsetof(GUNPageRes, Rows) == 0x28, "rows");
    static_assert(offsetof(GUNPageRes, ViewTotal) == 0x34 && sizeof(GUNPageRes) == 0x38, "PageRes");
    static_assert(offsetof(GUNServerRow, Name) == 0x08 && offsetof(GUNServerRow, Address) == 0x18, "row");
}

namespace Gun2
{
    // Implemented by the caller (DALib CGunWrapper, freelancer.exe CLoginMgr). Read runs on the
    // thread that calls IGunConnection::DispatchQueue.
    struct IGUNQueueRead
    {
        // A negative result counts as a failed item: DispatchQueue then returns S_FALSE.
        virtual long __stdcall Read(GUNQueueMessage* message) = 0;
    };
}

// {EEEEEE21}, the object's primary interface.
struct IGunConnection : public IUnknown
{
    // Status written by GetStatus: STATUS_NONE before the first Connect.
    enum ConnectStatus
    {
        STATUS_NONE = 0,
        STATUS_CONNECTING = 1,   // Connect returned E_PENDING; DirectPlay connect or handshake runs
        STATUS_CONNECTED = 2,    // ConInfoRes received
        STATUS_DISCONNECTED = 3, // Disconnect, or the session ended
        STATUS_FAILED = 4,       // connect or handshake failed; GetLastError has the result
    };

    // appGUID is the DirectPlay application, gameVersion the "GameV" text a host reports,
    // locale its "Locale" number, keyName the text sent encrypted in ConInfo.
    // GUN_E_ALREADYINITIALIZED on a second call.
    virtual long __stdcall Initialize(GUID* appGUID, const wchar_t* gameVersion, unsigned long locale,
                                      const wchar_t* keyName) = 0;
    // GUN_E_NOTINITIALIZED before Initialize; E_PENDING when the DirectPlay connect started
    // (STATUS_CONNECTING).
    virtual long __stdcall Connect(const char* host, unsigned short port) = 0;
    // GUN_E_CLOSED when not connected; STATUS_DISCONNECTED.
    virtual long __stdcall Disconnect() = 0;
    virtual long __stdcall GetStatus(ConnectStatus* status) = 0;
    // The failure result in STATUS_FAILED, else 0.
    virtual long __stdcall GetLastError() = 0;
    // Runs the transport and the event queue on the calling thread; every message for the
    // caller goes to reader->Read. 0 when the queue is empty; S_FALSE when the handling of an
    // item failed (a negative result of reader->Read included): the items behind it wait for the
    // next call. GUN_E_NOTINITIALIZED before Initialize.
    virtual long __stdcall DispatchQueue(Gun2::IGUNQueueRead* reader) = 0;
    // The object's deleting destructor, called by Release, is not part of the interface.
};

// {EEEEEE26}. The host session the list server lists: item 0 is the session. Changes share one
// pending flush until DispatchQueue runs.
struct IGunHost : public IUnknown
{
    // In this order: GUN_E_NOTINITIALIZED before IGunConnection::Initialize, E_INVALIDARG for a
    // null or empty name, GUN_E_ALREADYINITIALIZED while a session exists.
    virtual long __stdcall CreateSession(const wchar_t* sessionName) = 0;
    // itemID 0 is the session. GUN_E_NOTINITIALIZED before IGunConnection::Initialize and also
    // while no session exists; then E_INVALIDARG for a null or empty key or a null value;
    // GUN_E_READONLYATTRIBUTE for a read-only key of item 0; GUN_E_NOPLAYER for an unknown item.
    virtual long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) = 0;
};

// {EEEEEE27}. The server list request; GUN_E_NOTCONNECTED when not connected. The answer
// arrives at the reader with the same cx.
struct IGunBrowser : public IUnknown
{
    // Page -> PageRes. A null str is sent as "".
    virtual long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num,
                                       const wchar_t* str, unsigned long cx) = 0;
};
