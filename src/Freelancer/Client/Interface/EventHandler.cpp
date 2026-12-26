// Sending of commands to their handlers, the input focus and the cancel stack.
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

namespace
{
    HUDCmdRecord s_HUDCmdRecord = {};

    // The handler with the input focus, or null.
    CEventHandler* s_HUDCmdMode1Filter = nullptr;

    // The handlers that had the focus before.
    std::list<CEventHandler*>* s_HUDCmdFocusStack = nullptr;

    // The cancel stack. It is a pointer because handlers can be destroyed after it at exit; they
    // then find the count 0.
    std::list<CEventHandler*>* s_HUDCmdCancelNodes = nullptr;
    int s_HUDCmdCancelCount = 0;

    struct HUDCmdCancelStackLifetime
    {
        HUDCmdCancelStackLifetime()
        {
            s_HUDCmdCancelNodes = new std::list<CEventHandler*>();
            s_HUDCmdCancelCount = 0;
        }
        ~HUDCmdCancelStackLifetime()
        {
            delete s_HUDCmdCancelNodes;
            s_HUDCmdCancelNodes = nullptr;
            s_HUDCmdCancelCount = 0;
        }
    };
    HUDCmdCancelStackLifetime s_HUDCmdCancelStackLifetime;

    // Sorted by MsgID, equal ids in the order of registration.
    struct HUDCmdRegEntry
    {
        unsigned MsgID;
        CEventHandler* Handler;
    };

    // Allocated on first use, because static constructors register handlers.
    std::vector<HUDCmdRegEntry>* s_HUDCmdRegistryPtr = nullptr;

    void EnsureHUDCmdRegistry()
    {
        if (s_HUDCmdRegistryPtr == nullptr)
            s_HUDCmdRegistryPtr = new std::vector<HUDCmdRegEntry>();
    }

    void EraseAllRegistrations(const CEventHandler* handler)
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
        if (registry.empty())
        {
            delete s_HUDCmdRegistryPtr;
            s_HUDCmdRegistryPtr = nullptr;
        }
    }
} // namespace

// Retail: 0x005760d0
void CEventHandler::RegisterEvent(unsigned msgID)
{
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

// Retail: 0x005760f0
void CEventHandler::UnregisterEvent(unsigned msgID)
{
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

// Collects the handlers first, because a call can change the registry.
// Retail: 0x00576410
bool HUDDispatchCommand(unsigned msgID, HUDDispatchMode mode)
{
    if (s_HUDCmdRegistryPtr == nullptr)
        return false;
    const std::vector<HUDCmdRegEntry>& registry = *s_HUDCmdRegistryPtr;

    s_HUDCmdRecord.MsgID = msgID;

    // More than 32 handlers of a command are ignored.
    CEventHandler* collected[32];
    int count = 0;
    for (const HUDCmdRegEntry& entry : registry)
    {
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

    // The newest first.
    for (int index = count - 1; index >= 0; --index)
    {
        CEventHandler* handler = collected[index];
        const bool handled = handler->OnEvent(msgID);
        if (handled)
            return true;
    }

    if (mode != HUD_DISPATCH_KEY || msgID != USER_CANCEL)
        return false;
    if (!s_HUDCmdRecord.KeyDown)
        return false;
    if (s_HUDCmdCancelCount <= 0)
        return false;

    // The answer of the handler is ignored.
    CEventHandler* const cancelled = s_HUDCmdCancelNodes->back();
    s_HUDCmdCancelNodes->pop_back();
    --s_HUDCmdCancelCount;
    cancelled->OnEvent(USER_STACKABLE_CANCEL);
    return true;
}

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
        if (s_HUDCmdFocusStack == nullptr)
            s_HUDCmdFocusStack = new std::list<CEventHandler*>();
        s_HUDCmdFocusStack->push_back(s_HUDCmdMode1Filter);
    }
    s_HUDCmdMode1Filter = handler;
}

// Retail: 0x00577c30
void HUDPopInputFocus(const CEventHandler* handler)
{
    if (s_HUDCmdMode1Filter == handler)
    {
        if (s_HUDCmdFocusStack == nullptr)
        {
            s_HUDCmdMode1Filter = nullptr;
            return;
        }
        s_HUDCmdMode1Filter = s_HUDCmdFocusStack->back();
        s_HUDCmdFocusStack->pop_back();
    }
    else
    {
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

