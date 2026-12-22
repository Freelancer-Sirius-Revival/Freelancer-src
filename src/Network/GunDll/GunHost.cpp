// The host side: the session, its properties and the HostData message.
//
// Item 0 is the session, the others are the players. A change posts one flush item; the next
// DispatchQueue sends a HostData with the difference to the last one: New (new items with every
// property), Mod (changed items with their added and changed properties; a removed one has an
// empty value) and Del (the ids of removed items). Their order is that of the hash table.
//
// Retail: gundll.dll, CGunConnection host methods and the HostData difference.

#include "GunConnection.h"
#include "GunMemory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunEventQueue.h"
#include "Text.h"
#include "GunDll/Protocol.h"

#include <new>

// Types and helpers local to this file.
namespace
{
    // The argument of GunMatchAttribute and GunMatchItem.
    template <class ValueType>
    struct GunDiffPass
    {
        typedef bool(__stdcall* Callback)(ValueType* old, ValueType* current, void* context);

        void* Other;           // the other table; null: no value has a match
        // false: only values without a match are reported, as (null, value). true: all values, as
        // (value, match or null).
        bool Second;
        Callback DiffCallback;
        void* Context;
    };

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

    // For a session that is gone: puts the id into Del.
    // Retail: 0x1001bc00
    bool __stdcall GunCollectDeletedID(GunAttributeTable* item, GunItemList::Node* node, void* dataIn)
    {
        (void)node;
        GunHostData* const data = static_cast<GunHostData*>(dataIn);
        data->Del[data->DelCount] = (int)item->ID;
        ++data->DelCount;
        return true;
    }

    // Puts an added, changed or removed property into the Mod table. A removed one gets an empty
    // value.
    // Retail: 0x1001be80
    bool __stdcall GunDiffAttribute(GunAttribute* old, GunAttribute* current, void* modIn)
    {
        GunAttributeTable* const mod = static_cast<GunAttributeTable*>(modIn);
        HRESULT result;
        if (old == nullptr)
            result = mod->SetAttribute(current->Name, current->Value);
        else if (current == nullptr)
            result = mod->SetAttribute(old->Name, L"");
        else if (GunWideICmp(old->Value, current->Value) == 0)
            return true;
        else
            result = mod->SetAttribute(current->Name, current->Value);
        return result >= 0;
    }

    // Retail: 0x1001c000
    bool __stdcall GunMatchAttribute(GunAttribute* attribute, GunAttributeTable::Node* node, void* passIn)
    {
        (void)node;
        GunDiffPass<GunAttribute>* const pass = static_cast<GunDiffPass<GunAttribute>*>(passIn);
        GunAttributeTable* const other = static_cast<GunAttributeTable*>(pass->Other);
        GunAttribute* const match = other != nullptr ? other->Find(attribute->Name) : nullptr;
        if (pass->Second)
            pass->DiffCallback(attribute, match, pass->Context);
        else if (match == nullptr)
            pass->DiffCallback(nullptr, attribute, pass->Context);
        return true;
    }

    // Puts a new item into NewItems, a removed one into Del and the changed properties of an item
    // into Mod. false without memory.
    // Retail: 0x1001bc20
    bool __stdcall GunDiffItem(GunAttributeTable* old, GunAttributeTable* current, void* dataIn)
    {
        GunHostData* const data = static_cast<GunHostData*>(dataIn);
        if (old == nullptr)
        {
            GunAttributeTable* const copy = new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, GUN_TABLE_BUCKETS);
            if (copy == nullptr)
                return false;
            if (copy->CopyFrom(current) < 0)
            {
                delete copy;
                return false;
            }
            copy->ID = current->ID;
            if (data->NewItems->Insert(copy))
                return true;
            delete copy;
            return false;
        }
        if (current == nullptr)
        {
            data->Del[data->DelCount] = (int)old->ID;
            ++data->DelCount;
            return true;
        }
        GunAttributeTable* const mod = GunAttributeTable::Create(current->ID);
        if (mod == nullptr)
            return false;
        GunDiffPass<GunAttribute> pass;
        pass.DiffCallback = &GunDiffAttribute;
        pass.Context = mod;
        pass.Other = old;
        pass.Second = false;
        current->ForEach(GunMatchAttribute, &pass);
        pass.Other = current;
        pass.Second = true;
        old->ForEach(GunMatchAttribute, &pass);
        if (mod->GetCount() == 0)
        {
            delete mod;
            return true;
        }
        if (data->Mod->Insert(mod))
            return true;
        delete mod;
        return false;
    }

    // Retail: 0x1001c0c0
    bool __stdcall GunMatchItem(GunAttributeTable* item, GunItemList::Node* node, void* passIn)
    {
        (void)node;
        GunDiffPass<GunAttributeTable>* const pass = static_cast<GunDiffPass<GunAttributeTable>*>(passIn);
        GunItemList* const other = static_cast<GunItemList*>(pass->Other);
        GunAttributeTable* const match = other != nullptr ? other->Find(item->ID) : nullptr;
        if (pass->Second)
            pass->DiffCallback(item, match, pass->Context);
        else if (match == nullptr)
            pass->DiffCallback(nullptr, item, pass->Context);
        return true;
    }
} // namespace

// delCapacity must cover every old item. DelCount is not set.
// Retail: 0x1001b800
HRESULT GunHostData::Allocate(unsigned long delCapacity)
{
    GunItemList* const newList = GunItemList::Create();
    if (newList == nullptr)
        return E_OUTOFMEMORY;
    GunItemList* const modList = GunItemList::Create();
    if (modList != nullptr)
    {
        int* const delList = static_cast<int*>(GunAlloc((delCapacity + 1) * sizeof(int)));
        if (delList != nullptr)
        {
            Del = delList;
            NewItems = newList;
            Mod = modList;
            return S_OK;
        }
    }
    delete newList;
    delete modList;
    return E_OUTOFMEMORY;
}

// Lists that stay empty are freed and set to null.
// Retail: 0x1001ba60
HRESULT GunHostData::Compute(GunItemList* old, GunItemList* current)
{
    HRESULT result = Allocate(old != nullptr ? (unsigned long)old->GetCount() : 0);
    if (result < 0)
        return result;
    if (old == nullptr)
    {
        if (current != nullptr)
        {
            if (!current->ForEach(GunItemList::CopyItem, NewItems))
                return E_FAIL;
            result = S_OK;
        }
    }
    else if (current == nullptr)
    {
        old->ForEach(GunCollectDeletedID, this);
    }
    else
    {
        GunDiffPass<GunAttributeTable> pass;
        pass.DiffCallback = &GunDiffItem;
        pass.Context = this;
        pass.Other = old;
        pass.Second = false;
        current->ForEach(GunMatchItem, &pass);
        pass.Other = current;
        pass.Second = true;
        old->ForEach(GunMatchItem, &pass);
        result = S_OK;
    }
    if (NewItems->GetCount() == 0)
    {
        delete NewItems;
        NewItems = nullptr;
    }
    if (Mod->GetCount() == 0)
    {
        delete Mod;
        Mod = nullptr;
    }
    if (DelCount == 0)
    {
        GunFree(Del);
        Del = nullptr;
    }
    return result;
}

// When a later step fails, m_ConnectionAttributes stays set.
// Retail: 0x10004790
long __stdcall CGunConnection::CreateSession(const wchar_t* sessionName)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (sessionName == nullptr || sessionName[0] == L'\0')
        return E_INVALIDARG;
    if (m_SessionItems != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    GunItemList* const items = GunItemList::Create();
    if (items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT result = E_OUTOFMEMORY;
    GunAttributeTable* const session = GunAttributeTable::Create(0);
    GunAttributeTable* connection = nullptr;
    if (session != nullptr)
    {
        connection = GunAttributeTable::Create(0);
        if (connection != nullptr)
        {
            result = connection->SetAttribute(GUN_PROP_GAME_V, m_GameVersion);
            if (result >= 0)
                result = connection->SetAttributeInt(GUN_PROP_LOCALE, (int)m_Locale);
            if (result >= 0)
                result = session->SetAttribute(GUN_PROP_G_NAME, sessionName);
            if (result >= 0)
            {
                if (items->Insert(session))
                {
                    m_SessionItems = items;
                    m_ConnectionAttributes = connection;
                    ScheduleHostDataFlush();
                    return result;
                }
                result = E_OUTOFMEMORY;
            }
        }
    }
    delete items;
    delete session;
    delete connection;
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
    if (m_LastSentItems != nullptr)
    {
        delete m_LastSentItems;
        m_LastSentItems = nullptr;
    }
}

// After a failure the data stays marked as changed, but it is sent only after the next change.
// Retail: 0x10005ac0
HRESULT __stdcall CGunConnection::SendHostData()
{
    CGunHostDataMsg message;
    GunHostData* data = nullptr;
    GunItemList* snapshot = nullptr;
    HRESULT result = S_OK;
    if (m_Status == IGunConnection::STATUS_CONNECTED)
    {
        result = CopyHostTables(&snapshot);
        if (result >= 0)
        {
            if (m_LastSentItems == nullptr && snapshot == nullptr)
                return result;
            data = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
            if (data == nullptr)
            {
                result = E_OUTOFMEMORY;
            }
            else
            {
                data->Clear();
                data->Compute(m_LastSentItems, snapshot);
                result = message.Init(0, data);
                if (result >= 0)
                    result = SendGunMessage(&message);
                if (result >= 0)
                {
                    delete m_LastSentItems;
                    m_LastSentItems = snapshot;
                    snapshot = nullptr;
                    m_HostDataDirty = false;
                }
            }
        }
    }
    else
    {
        FreeLastSentHostData();
    }
    delete snapshot;
    if (data != nullptr)
    {
        data->Free();
        GunFree(data);
    }
    return result;
}

// GUN_E_INTERNAL when the session has no item 0.
// Retail: 0x10005d90
HRESULT __stdcall CGunConnection::CopyHostTables(GunItemList** copy)
{
    if (m_SessionItems == nullptr)
        return S_OK;
    GunItemList* const items = GunItemList::Create();
    if (items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT result;
    if (!m_SessionItems->ForEach(GunItemList::CopyItem, items))
    {
        result = E_FAIL;
    }
    else
    {
        GunAttributeTable* const session = items->Find(0);
        if (session == nullptr)
        {
            result = GUN_E_INTERNAL;
        }
        else
        {
            result = m_ConnectionAttributes->ForEach(GunAttributeTable::CopyAttribute, session) ? S_OK : E_FAIL;
            if (result >= 0)
                result = session->SetAttributeInt(GUN_PROP_NUM_P, items->GetCount() - 1);
            if (result >= 0)
            {
                *copy = items;
                return result;
            }
        }
    }
    delete items;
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
