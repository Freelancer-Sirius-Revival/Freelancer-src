// The event queue of gundll.dll: takes items from any thread and hands them one at a time to a
// handler on the thread that calls Pop. The connection has one for the events of its reader, the
// transport one for DirectPlay's messages. A spin lock protects the list.
//
// Post copies the item (Gun2::GUNQueueMessage, GunDll.h), so it can be on the caller's stack. The
// flags say what happens to the body; without a flag its Size bytes are copied.
//
// Retail: gundll.dll, class CEventQueue.

#pragma once

#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CGunAllocator;

constexpr unsigned long GUN_QUEUE_FLAG_FRONT = 1;     // put in front of the other items
constexpr unsigned long GUN_QUEUE_FLAG_COM_BODY = 2;   // a COM object; the queue holds a reference
constexpr unsigned long GUN_QUEUE_FLAG_KEEP_BODY = 4;  // only the pointer is kept; the handler frees the
                                                       // body

// The kinds in the connection's event queue. For the transport queue see GunDP8Client.h.
enum GunQueueItemKind : unsigned long
{
    GUN_QUEUE_ITEM_TRANSPORT_EVENT = 0, // a GunTransportEvent
    GUN_QUEUE_ITEM_MESSAGE = 1,         // a message, deleted by OnMessage
    GUN_QUEUE_ITEM_HOST_DATA_FLUSH = 2, // no body
};

inline Gun2::GUNQueueMessage GunQueueItem(unsigned long flags, unsigned long kind, unsigned long messageID,
                                          unsigned long size, void* body)
{
    Gun2::GUNQueueMessage item;
    item.Flags = flags;
    item.Kind = kind;
    item.MessageID = messageID;
    item.Size = size;
    item.Body = static_cast<Gun2::GUNMessage*>(body);
    return item;
}

class CGunQueueHandler
{
public:
    virtual HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage const* item) = 0;
};

class CGunEventQueue
{
public:
    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object) = 0;
    virtual ULONG __stdcall AddRef() = 0;
    virtual ULONG __stdcall Release() = 0;
    // E_OUTOFMEMORY without memory; a body with GUN_QUEUE_FLAG_KEEP_BODY then stays with the
    // caller.
    virtual HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) = 0;
    // E_PENDING for an empty queue, S_FALSE when the handler failed.
    virtual HRESULT __stdcall Pop(CGunQueueHandler* handler) = 0;
    // Whether the event is set while items wait.
    virtual HRESULT __stdcall SetSignalMode(bool signal) = 0;
    // A manual-reset event.
    virtual HANDLE __stdcall GetEvent() const = 0;
    // stats[0] is the number of items, stats[1] the sum of their sizes.
    virtual HRESULT __stdcall GetStats(unsigned long* stats) = 0;
};

class CGunQueue : public CGunEventQueue
{
public:
    // From the shared pool GunQueueLinkPool.
    struct FLink
    {
        FLink* Next;
        FLink* Prev;
        Gun2::GUNQueueMessage* Item;
    };

    static HRESULT __stdcall Create(CGunQueue** queue, CGunAllocator* allocator);

    CGunQueue();
    ~CGunQueue();
    // Creates the event and takes a reference to allocator.
    HRESULT Init(CGunAllocator* allocator);

    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    ULONG __stdcall AddRef() override;
    ULONG __stdcall Release() override;
    HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) override;
    HRESULT __stdcall Pop(CGunQueueHandler* handler) override;
    HRESULT __stdcall SetSignalMode(bool signal) override;
    HANDLE __stdcall GetEvent() const override;
    HRESULT __stdcall GetStats(unsigned long* stats) override;

    // null without memory.
    Gun2::GUNQueueMessage* CopyItem(const Gun2::GUNQueueMessage* item);
    // Frees the copy and, depending on its flags, the body.
    void FreeItem(Gun2::GUNQueueMessage* item);

private:
    volatile long m_SpinLock;            // 1 while a thread uses the list
    CGunAllocator* m_Allocator;
    volatile long m_RefCount;
    bool m_Signal;                      // the event is set while items wait
    HANDLE m_Event;                      // manual reset
    FLink m_Head;                        // its Item is not used
    unsigned long m_Count;               // items in the list
    volatile long m_Bytes;               // the sum of the sizes of the items
    volatile long m_Items;               // items that are not handled yet
};
