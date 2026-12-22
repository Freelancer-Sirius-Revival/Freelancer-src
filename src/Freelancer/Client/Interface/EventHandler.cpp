// The HUD command and event dispatch: CEventHandler registration, posting and dispatching
// commands and the input focus stack.
//
// The ids and declarations are in EventHandler.h.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp (HUD / KeyCmd message post and handler
// tree).

#include "EventHandler.h"
#include "KeyMap.h"

#include <algorithm>
#include <list>
#include <string.h>
#include <vector>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // The record of the event being dispatched.
    HUDCmdRecord s_HUDCmdRecord = {};

    // The optional filter for HUD_DISPATCH_KEY (only the matching handler is called). Set by
    // HUDPushInputFocus, restored by HUDPopInputFocus.
    CEventHandler* s_HUDCmdMode1Filter = nullptr;

    // The filters pushed aside by HUDPushInputFocus: a list allocated on the first push and
    // freed by HUDPopInputFocus as soon as it runs empty.
    std::list<CEventHandler*>* s_HUDCmdFocusStack = nullptr;

    // The cancel stack: handlers that PushCancelHandler pushed to receive a USER_CANCEL of
    // HUD_DISPATCH_KEY.
    // The list is built at static initialization and freed at exit, which also zeroes the
    // count, so a handler destroyed later at exit finds RemoveCancelHandler's count test at 0
    // and touches nothing. That is why the node list lives behind a pointer and
    // HUDCmdCancelStackLifetime builds and frees it.
    std::list<CEventHandler*>* s_HUDCmdCancelNodes = nullptr;
    int s_HUDCmdCancelCount = 0;

    struct HUDCmdCancelStackLifetime
    {
        HUDCmdCancelStackLifetime()
        {
            // An empty list, count 0.
            s_HUDCmdCancelNodes = new std::list<CEventHandler*>();
            s_HUDCmdCancelCount = 0;
        }
        ~HUDCmdCancelStackLifetime()
        {
            // Free every node, zero both globals.
            delete s_HUDCmdCancelNodes;
            s_HUDCmdCancelNodes = nullptr;
            s_HUDCmdCancelCount = 0;
        }
    };
    HUDCmdCancelStackLifetime s_HUDCmdCancelStackLifetime;

    // Multimap msgID -> handler: a vector kept sorted by msgID, equal ids in insertion order.
    struct HUDCmdRegEntry
    {
        unsigned MsgID;
        CEventHandler* Handler;
    };

    // A pointer to a registry allocated on the first insert, so handlers can register from
    // static constructors in any translation unit (the Win3D input handler does). It is zero
    // before any dynamic initializer runs, allocated on first use, and freed again (pointer
    // zeroed) when the last registration goes (UnregisterAllEvents / the destructor).
    std::vector<HUDCmdRegEntry>* s_HUDCmdRegistryPtr = nullptr;

    void EnsureHUDCmdRegistry()
    {
        // The lazy allocation on first insert.
        if (s_HUDCmdRegistryPtr == nullptr)
            s_HUDCmdRegistryPtr = new std::vector<HUDCmdRegEntry>();
    }

    // UnregisterAllEvents and the destructor share it: erase every entry whose handler is
    // handler, then free the registry when it is empty.
    void EraseAllRegistrations(CEventHandler* handler)
    {
        if (s_HUDCmdRegistryPtr == nullptr)
            return;
        std::vector<HUDCmdRegEntry>& registry = *s_HUDCmdRegistryPtr;
        std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
        while (it != registry.end())
        {
            if (it->Handler == handler)
                it = registry.erase(it);
            else
                ++it;
        }
        // An empty registry is freed and the pointer zeroed.
        if (registry.empty())
        {
            delete s_HUDCmdRegistryPtr;
            s_HUDCmdRegistryPtr = nullptr;
        }
    }
} // namespace

// Register this handler for msgID (after existing entries with the same id; duplicates
// allowed).
// Retail: 0x005760d0
void CEventHandler::RegisterEvent(unsigned msgID)
{
    // Multimap insert. An equal key goes right, so the new entry lands after every existing
    // entry with the same id. There is no duplicate check: the same handler may be registered
    // twice for one id.
    EnsureHUDCmdRegistry();

    HUDCmdRegEntry entry;
    entry.MsgID = msgID;
    entry.Handler = this;

    std::vector<HUDCmdRegEntry>& registry = *s_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end() && (int)it->MsgID <= (int)msgID)
        ++it;
    registry.insert(it, entry);
}

// Erase this handler's entries for one msgID (the registry is kept even if it empties).
// Retail: 0x005760f0
void CEventHandler::UnregisterEvent(unsigned msgID)
{
    // Erase the entries for msgID whose handler is this one. The registry is not freed here
    // even when it empties.
    if (s_HUDCmdRegistryPtr == nullptr)
        return;
    std::vector<HUDCmdRegEntry>& registry = *s_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end())
    {
        if (it->MsgID == msgID && it->Handler == this)
            it = registry.erase(it);
        else
            ++it;
    }
}

// Erase every entry whose handler is this one; free the registry once it is empty.
// Retail: 0x00576190
void CEventHandler::UnregisterAllEvents()
{
    EraseAllRegistrations(this);
}

// Retail: 0x005762f0
void CEventHandler::RemoveCancelHandler(int skip)
{
    if (s_HUDCmdCancelCount == 0)
        return;
    if (s_HUDCmdCancelNodes->empty())
        return;
    // Skip the first skip nodes holding this handler, unlink every later one.
    std::list<CEventHandler*>::iterator it = s_HUDCmdCancelNodes->begin();
    while (it != s_HUDCmdCancelNodes->end())
    {
        if (*it == this)
        {
            if (skip != 0)
            {
                --skip;
                ++it;
                continue;
            }
            it = s_HUDCmdCancelNodes->erase(it);
            --s_HUDCmdCancelCount;
            continue;
        }
        ++it;
    }
}

// Retail: 0x00576360
void CEventHandler::PushCancelHandler(int skip)
{
    RemoveCancelHandler(skip);
    s_HUDCmdCancelNodes->push_back(this);
    ++s_HUDCmdCancelCount;
}

// Retail: 0x00576010
CEventHandler::~CEventHandler()
{
    HUDPopInputFocus(this);
    EraseAllRegistrations(this);
    RemoveCancelHandler(0);
}

// Collect handlers before callbacks can change the registry. The newest registration gets
// first chance to consume the command.
// Retail: 0x00576410
bool HUDDispatchCommand(unsigned msgID, HUDDispatchMode mode)
{
    // No registry -> false, before the record is touched.
    if (s_HUDCmdRegistryPtr == nullptr)
        return false;
    std::vector<HUDCmdRegEntry>& registry = *s_HUDCmdRegistryPtr;

    s_HUDCmdRecord.MsgID = msgID;

    // equal_range on msgID, with the focus filter. The handlers go into a 32-slot stack
    // buffer; handlers past the 32nd of an id are left out.
    CEventHandler* collected[32];
    int count = 0;
    for (size_t index = 0; index < registry.size(); ++index)
    {
        HUDCmdRegEntry const& entry = registry[index];
        if (entry.MsgID != msgID)
            continue;
        if (mode == HUD_DISPATCH_KEY && s_HUDCmdMode1Filter != nullptr &&
            entry.Handler != s_HUDCmdMode1Filter)
            continue;
        if (count >= (int)_countof(collected))
            break;
        collected[count] = entry.Handler;
        ++count;
    }

    // Called in reverse order; true consumes.
    for (int index = count - 1; index >= 0; --index)
    {
        CEventHandler* handler = collected[index];
        bool const handled = handler->OnEvent(msgID);
        if (handled)
            return true;
    }

    // HUD_DISPATCH_KEY, USER_CANCEL, a key-down event and a non-empty cancel stack.
    if (mode != HUD_DISPATCH_KEY || msgID != USER_CANCEL)
        return false;
    if (!s_HUDCmdRecord.KeyDown)
        return false;
    if (s_HUDCmdCancelCount <= 0)
        return false;

    // The last pushed handler is unlinked and called with USER_STACKABLE_CANCEL; its answer is ignored and the
    // event counts as consumed.
    CEventHandler* const cancelled = s_HUDCmdCancelNodes->back();
    s_HUDCmdCancelNodes->pop_back();
    --s_HUDCmdCancelCount;
    cancelled->OnEvent(USER_STACKABLE_CANCEL);
    return true;
}

// A post bypasses the focus filter. With skipMods set it reuses the current key state.
// Retail: 0x005763b0
bool HUDPostCommand(unsigned msgID, bool skipMods)
{
    if (!skipMods)
    {
        memset(&s_HUDCmdRecord, 0, sizeof(s_HUDCmdRecord));

        unsigned mods = 0;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            mods = mods | KEY_MOD_SHIFT;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
            mods = mods | KEY_MOD_CONTROL;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0)
            mods = mods | KEY_MOD_ALT;

        s_HUDCmdRecord.Modifiers = mods;
        s_HUDCmdRecord.KeyDown = true;
    }

    return HUDDispatchCommand(msgID, HUD_DISPATCH_POSTED);
}

// Retail: 0x00577b40
void HUDPushInputFocus(CEventHandler* handler)
{
    if (s_HUDCmdMode1Filter != nullptr)
    {
        // The stack object is allocated on first use.
        if (s_HUDCmdFocusStack == nullptr)
            s_HUDCmdFocusStack = new std::list<CEventHandler*>();
        s_HUDCmdFocusStack->push_back(s_HUDCmdMode1Filter);
    }
    s_HUDCmdMode1Filter = handler;
}

// Restore the previous focus or remove the first stacked occurrence of an inactive handler.
// Retail: 0x00577c30
void HUDPopInputFocus(CEventHandler* handler)
{
    if (s_HUDCmdMode1Filter == handler)
    {
        if (s_HUDCmdFocusStack == nullptr)
        {
            s_HUDCmdMode1Filter = nullptr;
            return;
        }
        // The last pushed filter comes back.
        s_HUDCmdMode1Filter = s_HUDCmdFocusStack->back();
        s_HUDCmdFocusStack->pop_back();
    }
    else
    {
        // Not the active filter: unlink the first stacked node holding it, if any.
        if (s_HUDCmdFocusStack == nullptr)
            return;
        std::list<CEventHandler*>::iterator it = s_HUDCmdFocusStack->begin();
        for (; it != s_HUDCmdFocusStack->end(); ++it)
        {
            if (*it == handler)
            {
                s_HUDCmdFocusStack->erase(it);
                break;
            }
        }
    }

    // An empty stack is freed and the pointer cleared.
    if (s_HUDCmdFocusStack != nullptr && s_HUDCmdFocusStack->empty())
    {
        delete s_HUDCmdFocusStack;
        s_HUDCmdFocusStack = nullptr;
    }
}

// Retail: 0x00577d50
CEventHandler* HUDGetInputFocus()
{
    return s_HUDCmdMode1Filter;
}

// Retail: 0x00576240
HUDCmdRecord* HUDCommandRecord()
{
    return &s_HUDCmdRecord;
}

