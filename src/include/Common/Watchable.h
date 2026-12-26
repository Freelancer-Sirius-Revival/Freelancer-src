// Pointers that become null when their object is deleted (CWatchable, Watcher), and the holder of a
// message id prefix.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#pragma once

#include "Exports.h"
#include "Reputation.h"

#include <cstddef>

class INIReader;

// An object that can be watched. Its watchers form a list.

struct BaseWatcher;

struct COMMON_API CWatchable  // retail: Watchable
{
    BaseWatcher* Head;

    CWatchable();
    CWatchable(const CWatchable& other);
    ~CWatchable();
    CWatchable& operator=(const CWatchable& other);
    // Clears all watchers. Returns their number.
    unsigned int Unwatch();  // retail: unwatch
};

// The key msg_id_prefix of ships and goods, for the voice messages about them.

struct COMMON_API CCommReferrable  // retail: CommReferrable
{
    CCommReferrable();

    virtual bool HasVoiceInfo() const;

    virtual const FixedString<64>& GetMsgIDPrefix() const;  // retail: GetMsgIdPrefix

    // False for any other key.
    virtual bool ReadCommINIData(INIReader& reader);  // retail: read_comm_ini_data

    const FixedString<64>& GetStoredMsgIDPrefix() const { return m_MsgIDPrefix; }
    void SetMsgIDPrefix(const char* prefix) { m_MsgIDPrefix = prefix; }

private:
    FixedString<64> m_MsgIDPrefix;
};

struct IObjRW;

// A pointer to an object, cleared when the object is deleted. It does not keep the object alive.
struct BaseWatcher
{
    COMMON_API BaseWatcher();
    COMMON_API BaseWatcher(const BaseWatcher& other);
    explicit BaseWatcher(const IObjRW* target);
    explicit BaseWatcher(CWatchable* const* src);
    COMMON_API ~BaseWatcher();
    COMMON_API BaseWatcher& operator=(const BaseWatcher& other);

    COMMON_API void Set(const CWatchable* target);  // retail: set
    const CWatchable* Target() const { return m_Watched; }
    // 0 without an object.
    WorldObjectID GetWatchedID() const;

protected:
    COMMON_API void SetPointer(const CWatchable* target);  // retail: set_pointer

private:
    friend struct CWatchable;

    const CWatchable* m_Watched;
    BaseWatcher* m_Next;
};

struct CSimple;

// A BaseWatcher for one class.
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

    Watcher& operator=(const Watcher&) = delete;

    T* Get() const
    {
        return static_cast<T*>(const_cast<CWatchable*>(Target()));
    }

    void Watch(T* object)
    {
        Set(WatchableOf(object));
    }

    static const CWatchable* WatchableOf(T* object)
    {
        return static_cast<const CWatchable*>(object);
    }
};

using ObjRWWatcher = Watcher<IObjRW>;
using SimpleWatcher = Watcher<CSimple>;
