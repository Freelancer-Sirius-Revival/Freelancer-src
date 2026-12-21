// CWatchable, the head of a chain of watchers, BaseWatcher, one link of that chain, and
// CCommReferrable, the holder of a message id prefix.
//
// Implemented in Core/Watchable.cpp.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#pragma once

#include "Exports.h"
#include "Reputation.h" // FixedString<N> (used by CCommReferrable::GetMsgIDPrefix)

#include <cstddef>

class INIReader;       // INIReader.h

// ---------------------------------------------------------------------------
// CWatchable — the head of an intrusive chain of watchers
// ---------------------------------------------------------------------------

struct BaseWatcher; // defined below

struct COMMON_API CWatchable  // retail: Watchable
{
    // First BaseWatcher of the chain watching this object (linked by BaseWatcher::m_Next).
    BaseWatcher* Head;

    CWatchable();
    CWatchable(const CWatchable& other);
    ~CWatchable();
    CWatchable& operator=(const CWatchable& other);
    // Detaches every watcher and returns how many there were.
    unsigned int Unwatch();  // retail: unwatch
};

// ---------------------------------------------------------------------------
// CCommReferrable - holder of a voice "msg_id_prefix" (a base of Archetype::Ship and of
// CGoodInfo). The virtual functions are HasVoiceInfo, GetMsgIDPrefix and ReadCommINIData; there
// is no virtual destructor, and no destructor is exported at all.
// ---------------------------------------------------------------------------

struct COMMON_API CCommReferrable  // retail: CommReferrable
{
    CCommReferrable();
    CCommReferrable(const CCommReferrable& other);
    CCommReferrable& operator=(const CCommReferrable& other);

    // True when m_MsgIDPrefix is not empty.
    virtual bool HasVoiceInfo() const;

    virtual FixedString<64> const& GetMsgIDPrefix() const;  // retail: GetMsgIdPrefix

    // "msg_id_prefix" -> m_MsgIDPrefix; false for any other key.
    virtual bool ReadCommINIData(INIReader& reader);  // retail: read_comm_ini_data

    // Non-virtual reads of the member (GetMsgIDPrefix is the virtual one).
    FixedString<64> const& GetStoredMsgIDPrefix() const { return m_MsgIDPrefix; }
    void SetMsgIDPrefix(char const* prefix) { m_MsgIDPrefix = prefix; }

private:
    FixedString<64> m_MsgIDPrefix;
};

struct IObjRW;

// ---------------------------------------------------------------------------
// BaseWatcher — intrusive watcher node for CWatchable objects
// ---------------------------------------------------------------------------
// Exported at function level so the unexported overloads and inline accessors stay out of
// Common.dll's export table.
struct BaseWatcher
{
    COMMON_API BaseWatcher();
    COMMON_API BaseWatcher(BaseWatcher const& other);
    // Watches target's CWatchable at once. ScanList's BaseWatcher[256] array uses it with a
    // null target.
    explicit BaseWatcher(IObjRW* target);
    // Zeroes both fields, then watches *src when it names a live CWatchable (no adjustment).
    explicit BaseWatcher(CWatchable* const* src);
    COMMON_API ~BaseWatcher();
    COMMON_API BaseWatcher& operator=(BaseWatcher const& other);

    COMMON_API void Set(CWatchable const* target);  // retail: set
    CWatchable const* Target() const { return m_Watched; }
    // 0 if nothing watched, else the watched IObjRW's unique id (GetID).
    unsigned int GetWatchedID() const;

protected:
    COMMON_API void SetPointer(CWatchable const* target);  // retail: set_pointer

private:
    // CWatchable::Unwatch walks the chain and clears both fields of every node.
    friend struct CWatchable;

    CWatchable const* m_Watched;
    BaseWatcher* m_Next;          // next in watcher chain
};

struct CSimple;  // SimpleWatcher's owner

// Typed intrusive watcher for an owner T derived from CWatchable (IObjRW publicly, CSimple
// protectedly via friendship). Adds no fields or vtable over BaseWatcher; its copy constructor
// links independently through BaseWatcher(other), and assignment is deleted so mismatched
// typed watchers cannot assign through BaseWatcher::operator=.
template <class T>
struct Watcher : public BaseWatcher
{
    Watcher()
    {
    }

    explicit Watcher(T* object)
    {
        if (object != nullptr)
            SetPointer(WatchableOf(object));
    }

    Watcher(Watcher const& other)
        : BaseWatcher(other)
    {
    }

    Watcher& operator=(Watcher const&) = delete;

    T* Get() const
    {
        return static_cast<T*>(const_cast<CWatchable*>(Target()));
    }

    // Watches object's CWatchable (null for a null object); Set skips the relink when that is
    // already the watched one.
    void Watch(T* object)
    {
        Set(WatchableOf(object));
    }

    static CWatchable const* WatchableOf(T* object)
    {
        return static_cast<CWatchable const*>(object);
    }
};

using ObjRWWatcher = Watcher<IObjRW>;
using SimpleWatcher = Watcher<CSimple>;
