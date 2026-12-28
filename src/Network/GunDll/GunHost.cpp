// The host side: the session, its properties and the HostData message.
//
// Item 0 is the session, the others are the players. A change posts one flush item; the next
// DispatchQueue sends a HostData with the difference to the last one: New (new items with every
// property), Mod (changed items with their added and changed properties; a removed one has an
// empty value) and Del (the ids of removed items). Items and properties are in the order of the hash
// table, in each bucket the oldest first.
//
// Retail: gundll.dll, CGunConnection host methods and the HostData difference.

#include "GunConnection.h"
#include "GunMemory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunEventQueue.h"
#include "Text.h"
#include "GunDll/Protocol.h"

#include <memory>
#include <new>
#include <utility>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // Compares without regard to the case of A-Z.
    int GunWideICmp(const wchar_t* left, const wchar_t* right)
    {
        unsigned int leftChar;
        unsigned int rightChar;
        do
        {
            leftChar = (unsigned short)(*left++);
            rightChar = (unsigned short)(*right++);
            if (leftChar >= L'A' && leftChar <= L'Z')
                leftChar += L'a' - L'A';
            if (rightChar >= L'A' && rightChar <= L'Z')
                rightChar += L'a' - L'A';
        } while (leftChar != 0 && leftChar == rightChar);
        return (int)leftChar - (int)rightChar;
    }

    // Puts the added, changed and removed properties of an item into mod. A removed one gets an empty
    // value. false without memory.
    // Retail: 0x1001bc20
    bool AddChangedProperties(GunAttributeTable& old, GunAttributeTable& current, GunItemList& mod)
    {
        std::unique_ptr<GunAttributeTable> changes(GunAttributeTable::Create(current.ID));
        if (changes == nullptr)
            return false;
        // The properties that old does not have, then those that it has.
        bool const added = current.ForEach([&](GunAttribute const* property)
        {
            return old.Find(property->Name) != nullptr ||
                   changes->SetAttribute(property->Name, property->Value) >= 0;
        });
        bool const changed = old.ForEach([&](GunAttribute const* property)
        {
            GunAttribute const* const now = current.Find(property->Name);
            if (now == nullptr)
                return changes->SetAttribute(property->Name, L"") >= 0;
            return GunWideICmp(property->Value, now->Value) == 0 ||
                   changes->SetAttribute(now->Name, now->Value) >= 0;
        });
        if (!added || !changed)
            return false;
        return changes->GetCount() == 0 || mod.Insert(std::move(changes));
    }
} // namespace

// Retail: 0x1001ba60
HRESULT GunHostData::Compute(GunItemList* old, GunItemList* current)
{
    std::unique_ptr<GunItemList> newItems(GunItemList::Create());
    std::unique_ptr<GunItemList> mod(GunItemList::Create());
    if (newItems == nullptr || mod == nullptr)
        return E_OUTOFMEMORY;
    if (current != nullptr)
    {
        bool const complete = current->ForEach([&](GunAttributeTable* item)
        {
            return (old != nullptr && old->Find(item->ID) != nullptr) || newItems->InsertCopy(*item);
        });
        if (!complete)
            return E_FAIL;
    }
    std::vector<int> removed;
    if (old != nullptr)
    {
        try
        {
            removed.reserve((size_t)old->GetCount());
        }
        catch (std::bad_alloc const&)
        {
            return E_OUTOFMEMORY;
        }
        bool const complete = old->ForEach([&](GunAttributeTable* item)
        {
            GunAttributeTable* const now = current != nullptr ? current->Find(item->ID) : nullptr;
            if (now != nullptr)
                return AddChangedProperties(*item, *now, *mod);
            removed.push_back((int)item->ID);
            return true;
        });
        if (!complete)
            return E_FAIL;
    }
    NewItems = std::move(newItems);
    Mod = std::move(mod);
    Del = std::move(removed);
    return S_OK;
}

// Retail: 0x10004790
long __stdcall CGunConnection::CreateSession(const wchar_t* sessionName)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (sessionName == nullptr || sessionName[0] == L'\0')
        return E_INVALIDARG;
    if (m_SessionItems != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    std::unique_ptr<GunItemList> items(GunItemList::Create());
    if (items == nullptr)
        return E_OUTOFMEMORY;
    std::unique_ptr<GunAttributeTable> session(GunAttributeTable::Create(0));
    if (session == nullptr)
        return E_OUTOFMEMORY;
    std::unique_ptr<GunAttributeTable> connection(GunAttributeTable::Create(0));
    if (connection == nullptr)
        return E_OUTOFMEMORY;
    HRESULT result = connection->SetAttribute(GUN_PROP_GAME_V, m_GameVersion);
    if (result >= 0)
        result = connection->SetAttributeInt(GUN_PROP_LOCALE, (int)m_Locale);
    if (result >= 0)
        result = session->SetAttribute(GUN_PROP_G_NAME, sessionName);
    if (result < 0)
        return result;
    if (!items->Insert(std::move(session)))
        return E_OUTOFMEMORY;
    m_SessionItems = std::move(items);
    m_ConnectionAttributes = std::move(connection);
    ScheduleHostDataFlush();
    return result;
}

// The connection's GameV and Locale are read-only. A value that differs only in the case of A-Z
// changes nothing.
// Retail: 0x100053a0
long __stdcall CGunConnection::SetProperty(unsigned long itemID, const char* key, const wchar_t* value)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (key == nullptr || value == nullptr || key[0] == '\0')
        return E_INVALIDARG;
    if (itemID == 0 && m_ConnectionAttributes->HasAttribute(key) >= 0)
        return GUN_E_READONLYATTRIBUTE;
    GunAttributeTable* const item = m_SessionItems->Find(itemID);
    if (item == nullptr)
        return GUN_E_NOPLAYER;
    const wchar_t* current = nullptr;
    item->GetAttributePointer(key, &current);
    if (current != nullptr && GunWideICmp(current, value) == 0)
        return S_OK;
    const HRESULT result = item->SetAttribute(key, value);
    if (result < 0)
        return result;
    ScheduleHostDataFlush();
    return result;
}

// Retail: 0x10005a90
void CGunConnection::FreeLastSentHostData()
{
    m_LastSentItems.reset();
}

// After a failure the data stays marked as changed, but it is sent only after the next change.
// Retail: 0x10005ac0
HRESULT __stdcall CGunConnection::SendHostData()
{
    if (m_Status != IGunConnection::STATUS_CONNECTED)
    {
        FreeLastSentHostData();
        return S_OK;
    }
    std::unique_ptr<GunItemList> snapshot;
    HRESULT result = CopyHostTables(&snapshot);
    if (result < 0)
        return result;
    if (m_LastSentItems == nullptr && snapshot == nullptr)
        return result;
    GunHostData data;
    result = data.Compute(m_LastSentItems.get(), snapshot.get());
    if (result < 0)
        return result;
    CGunHostDataMsg message;
    result = message.Init(0, std::move(data));
    if (result >= 0)
        result = SendGunMessage(&message);
    if (result < 0)
        return result;
    m_LastSentItems = std::move(snapshot);
    m_HostDataDirty = false;
    return result;
}

// GUN_E_INTERNAL when the session has no item 0.
// Retail: 0x10005d90
HRESULT __stdcall CGunConnection::CopyHostTables(std::unique_ptr<GunItemList>* copy)
{
    if (m_SessionItems == nullptr)
        return S_OK;
    std::unique_ptr<GunItemList> items(GunItemList::Create());
    if (items == nullptr)
        return E_OUTOFMEMORY;
    if (!items->CopyFrom(*m_SessionItems))
        return E_FAIL;
    GunAttributeTable* const session = items->Find(0);
    if (session == nullptr)
        return GUN_E_INTERNAL;
    if (!session->CopyFrom(*m_ConnectionAttributes))
        return E_FAIL;
    const HRESULT result = session->SetAttributeInt(GUN_PROP_NUM_P, items->GetCount() - 1);
    if (result < 0)
        return result;
    *copy = std::move(items);
    return result;
}

// Several changes share one flush. If the post fails, no other flush is posted any more.
// Retail: 0x10005a40
HRESULT __stdcall CGunConnection::ScheduleHostDataFlush()
{
    if (m_FlushPosted)
        return S_OK;

    const Gun2::GUNQueueMessage item = GunQueueItem(0, GUN_QUEUE_ITEM_HOST_DATA_FLUSH, 0, 0, nullptr);
    m_HostDataDirty = true;
    m_FlushPosted = true;
    m_EventQueue->Post(&item);
    return S_OK;
}
