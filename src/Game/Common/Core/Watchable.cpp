// CWatchable, the head of a BaseWatcher chain, BaseWatcher, one link of that chain (the safe
// reference by which the AI and other code hold an object that may be destroyed), and
// CCommReferrable, the holder of a message id prefix.
//
// CWatchable's destructor and Unwatch detach every watcher still pointing at the object.
// All three are declared in Watchable.h.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#include "Common/INIReader.h"
#include "Common/IObjInspectImpl.h"

// ===========================================================================
// CWatchable
// ===========================================================================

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
    // The count is discarded.
    Unwatch();
}

CWatchable& CWatchable::operator=(const CWatchable&)
{
    // Each CWatchable keeps its own watcher chain.
    return *this;
}

// Detaches every node and returns how many there were.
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

// ===========================================================================
// CCommReferrable
// ===========================================================================

// Retail: 0x06261060
CCommReferrable::CCommReferrable()
{
    m_MsgIDPrefix.Length = 0;
    m_MsgIDPrefix.Data[0] = '\0';
}

// The whole FixedString<64> block-copied.
// Retail: 0x06261080
CCommReferrable::CCommReferrable(const CCommReferrable& other)
{
    m_MsgIDPrefix = other.m_MsgIDPrefix;
}

// FixedString<64>::operator=(other.m_MsgIDPrefix.Data); no self check.
// Retail: 0x062610a0
CCommReferrable& CCommReferrable::operator=(const CCommReferrable& other)
{
    m_MsgIDPrefix = other.m_MsgIDPrefix.Data;
    return *this;
}

// Consumes only the message prefix and leaves other keys for the caller.
// Retail: 0x0632e7b0
bool CCommReferrable::ReadCommINIData(INIReader& reader)
{
    if (!reader.IsValue("msg_id_prefix"))
        return false;

    m_MsgIDPrefix = reader.GetValueString();
    return true;
}

// Retail: 0x0632e7a0
FixedString<64> const& CCommReferrable::GetMsgIDPrefix() const
{
    return m_MsgIDPrefix;
}

// Retail: 0x0629d860
bool CCommReferrable::HasVoiceInfo() const
{
    return m_MsgIDPrefix.Length != 0;
}

// ---------------------------------------------------------------------------
// BaseWatcher
// ---------------------------------------------------------------------------

BaseWatcher::BaseWatcher()
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
}

BaseWatcher::BaseWatcher(BaseWatcher const& other)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    Set(other.m_Watched);
}

// Retail: 0x062c2920
BaseWatcher::BaseWatcher(IObjRW* target)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    if (target != nullptr)
    {
        CWatchable* watchedObj = target;   // IObjRW -> its CWatchable base
        SetPointer(watchedObj);
    }
}

// Dereferences src once (no adjustment, unlike the IObjRW* overload above) and watches the
// value only when it names an object (the null test on the downcast).
// Retail: 0x062ed070
BaseWatcher::BaseWatcher(CWatchable* const* src)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    CWatchable* target = *src;
    if (IsLiveWatchable(target))
        SetPointer(target);
}

// Retail: 0x062881d0
BaseWatcher::~BaseWatcher()
{
    Set(nullptr);
}

// Links into other's watched chain through Set so both chains stay valid.
// Retail: 0x06280ee0
BaseWatcher& BaseWatcher::operator=(BaseWatcher const& other)
{
    Set(other.m_Watched);
    return *this;
}

// Keeps the current place in the chain when the target is unchanged.
// Retail: 0x06280b40
void BaseWatcher::Set(CWatchable const* target)
{
    if (target != m_Watched)
        SetPointer(target);
}

// Unlinks `this` from its current chain, which is rooted at m_Watched->Head (not
// this->m_Next): walks the slot that holds `this` from &m_Watched->Head.
// Retail: 0x06341610
void BaseWatcher::SetPointer(CWatchable const* target)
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
        // Link into target's watcher chain
        m_Next = target->Head;
        const_cast<CWatchable*>(target)->Head = this;
    }
    m_Watched = target;
}

// The CWatchable -> IObjRW downcast of m_Watched, then the owner's GetID().
// Retail: 0x062c2ab0
unsigned int BaseWatcher::GetWatchedID() const
{
    IObjRW* const owner = ObjRwFromWatchable(m_Watched);
    if (owner == nullptr)
        return 0;
    return owner->GetID();
}
