// Pointers that become null when their object is deleted, and the holder of a message id prefix.
// See Watchable.h.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#include "Common/INIReader.h"
#include "Common/IObjInspectImpl.h"

CWatchable::CWatchable()
    : Head(nullptr)
{
}

CWatchable::CWatchable(const CWatchable&)
    : Head(nullptr)
{
}

// Retail: 0x06280b30
CWatchable::~CWatchable()
{
    Unwatch();
}

CWatchable& CWatchable::operator=(const CWatchable&)
{
    // Watchers stay with their object.
    return *this;
}

// Retail: 0x063415e0
unsigned int CWatchable::Unwatch()
{
    unsigned int count = 0;
    BaseWatcher* node = Head;
    while (node != nullptr)
    {
        BaseWatcher* const next = node->m_Next;
        count++;
        node->m_Watched = nullptr;
        node->m_Next = nullptr;
        node = next;
    }
    Head = nullptr;
    return count;
}

// Retail: 0x06261060
CCommReferrable::CCommReferrable()
{
    m_MsgIDPrefix.Length = 0;
    m_MsgIDPrefix.Data[0] = '\0';
}

// Retail: 0x0632e7b0
bool CCommReferrable::ReadCommINIData(INIReader& reader)
{
    if (!reader.IsValue("msg_id_prefix"))
        return false;

    m_MsgIDPrefix = reader.GetValueString();
    return true;
}

// Retail: 0x0632e7a0
const FixedString<64>& CCommReferrable::GetMsgIDPrefix() const
{
    return m_MsgIDPrefix;
}

// Retail: 0x0629d860
bool CCommReferrable::HasVoiceInfo() const
{
    return m_MsgIDPrefix.Length != 0;
}

BaseWatcher::BaseWatcher()
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
}

BaseWatcher::BaseWatcher(const BaseWatcher& other)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    Set(other.m_Watched);
}

// Retail: 0x062c2920
BaseWatcher::BaseWatcher(const IObjRW* target)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    if (target != nullptr)
    {
        const CWatchable* watchedObj = target;
        SetPointer(watchedObj);
    }
}

// Retail: 0x062ed070
BaseWatcher::BaseWatcher(CWatchable* const* src)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    const CWatchable* target = *src;
    if (IsLiveWatchable(target))
        SetPointer(target);
}

// Retail: 0x062881d0
BaseWatcher::~BaseWatcher()
{
    Set(nullptr);
}

// Retail: 0x06280ee0
BaseWatcher& BaseWatcher::operator=(const BaseWatcher& other)
{
    Set(other.m_Watched);
    return *this;
}

// Retail: 0x06280b40
void BaseWatcher::Set(const CWatchable* target)
{
    if (target != m_Watched)
        SetPointer(target);
}

// Retail: 0x06341610
void BaseWatcher::SetPointer(const CWatchable* target)
{
    if (m_Watched != nullptr)
    {
        BaseWatcher** slot = &const_cast<CWatchable*>(m_Watched)->Head;
        while (*slot != this)
            slot = &(*slot)->m_Next;
        *slot = m_Next;
        m_Next = nullptr;
    }

    if (target != nullptr)
    {
        m_Next = target->Head;
        const_cast<CWatchable*>(target)->Head = this;
    }
    m_Watched = target;
}

// Retail: 0x062c2ab0
WorldObjectID BaseWatcher::GetWatchedID() const
{
    const IObjRW* const owner = ObjRwFromWatchable(m_Watched);
    if (owner == nullptr)
        return NO_OBJECT_ID;
    return owner->GetID();
}
