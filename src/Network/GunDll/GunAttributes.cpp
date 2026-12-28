// Attributes, attribute tables and item lists.
//
// Retail: gundll.dll, attribute records, attribute tables, name hash and compare functions.

#include "GunAttributes.h"

#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <utility>

// Constants local to this file.
namespace
{
    constexpr int HASH_NAME_CHARS = 16;
    constexpr unsigned long HASH_MULTIPLIER = 17;
} // namespace

// Retail: 0x1001b150
GunAttribute::GunAttribute()
{
    Name[0] = '\0';
    Value[0] = L'\0';
}

// Retail: 0x1001b160
GunAttribute::GunAttribute(const GunAttribute& other)
{
    Set(other.Name, other.Value);
}

// Retail: 0x1001b180
HRESULT GunAttribute::Set(const char* nameIn, const wchar_t* valueIn)
{
    if (nameIn == nullptr || valueIn == nullptr)
        return E_POINTER;
    const unsigned long nameSize = lstrlenA(nameIn) + 1;
    const unsigned long valueSize = (unsigned long)wcslen(valueIn) + 1;
    if (nameSize > GUN_ATTRIBUTE_CHARS || valueSize > GUN_ATTRIBUTE_CHARS)
        return GUN_E_STRINGTOOLONG;
    strncpy(Name, nameIn, nameSize);
    wcsncpy(Value, valueIn, valueSize);
    ValueLength = valueSize;
    return S_OK;
}

// Retail: 0x1001b200
HRESULT GunAttribute::SetValue(const wchar_t* valueIn)
{
    const unsigned long valueSize = (unsigned long)wcslen(valueIn) + 1;
    if (valueSize > GUN_ATTRIBUTE_CHARS)
        return GUN_E_STRINGTOOLONG;
    wcsncpy(Value, valueIn, valueSize);
    ValueLength = valueSize;
    return S_OK;
}

// Retail: 0x1001b250
HRESULT GunAttribute::GetValue(wchar_t* buffer, unsigned long size) const
{
    if (size < ValueLength)
        return GUN_E_BUFFERTOOSMALL;
    wcsncpy(buffer, Value, ValueLength);
    return S_OK;
}

// Only A-Z are folded to lower case. Characters above 0x7f count as negative numbers.
// Retail: 0x1001b030
unsigned long __stdcall GunHashName(const char* name)
{
    unsigned long hash = 0;
    if (name == nullptr)
        return 0;
    for (int index = 0; name[index] != '\0' && index < HASH_NAME_CHARS; ++index)
    {
        int character = (signed char)name[index];
        if (character >= 'A' && character <= 'Z')
            character += 'a' - 'A';
        hash = hash * HASH_MULTIPLIER + (unsigned long)character;
    }
    return hash;
}

// Retail: 0x10004af0
bool __stdcall GunCompareName(GunAttribute* attribute, const char* name)
{
    return lstrcmpiA(attribute->Name, name) == 0;
}

// Retail: 0x100069f0
GunAttributeTable::GunAttributeTable(unsigned long itemID)
    : GunHashTable<GunAttribute, const char*>(GunHashName, GunCompareName), ID(itemID)
{
}

GunAttributeTable* GunAttributeTable::Create(unsigned long itemID)
{
    return new (std::nothrow) GunAttributeTable(itemID);
}

// Retail: 0x1001b280
HRESULT GunAttributeTable::SetAttribute(const char* name, const wchar_t* value)
{
    GunAttribute* attribute = Find(name);
    HRESULT result;
    if (attribute != nullptr)
    {
        // A value that is too long leaves the old value.
        return attribute->SetValue(value);
    }

    attribute = new (std::nothrow) GunAttribute;
    if (attribute == nullptr)
        return E_OUTOFMEMORY;
    result = attribute->Set(name, value);
    if (result >= 0)
    {
        if (LinkFront(attribute, attribute->Name))
            return result;
        result = GUN_E_INTERNAL;
    }
    delete attribute;
    return result;
}

// Retail: 0x1001b3d0
HRESULT GunAttributeTable::GetAttributePointer(const char* name, const wchar_t** value)
{
    if (name == nullptr || value == nullptr)
        return E_POINTER;
    GunAttribute const* const attribute = Find(name);
    if (attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    *value = attribute->Value;
    return S_OK;
}

// Retail: 0x1001b480
HRESULT GunAttributeTable::GetAttribute(const char* name, wchar_t* buffer, unsigned long size)
{
    if (name == nullptr || buffer == nullptr)
        return E_POINTER;
    GunAttribute const* const attribute = Find(name);
    if (attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return attribute->GetValue(buffer, size);
}

// Retail: 0x1001b540
HRESULT GunAttributeTable::HasAttribute(const char* name)
{
    if (name == nullptr)
        return E_POINTER;
    if (Find(name) == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return S_OK;
}

// Retail: 0x1001b5e0
HRESULT GunAttributeTable::RemoveAttribute(const char* name)
{
    if (name == nullptr)
        return E_POINTER;
    GunAttribute const* const attribute = Remove(name);
    if (attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    delete attribute;
    return S_OK;
}

// Retail: 0x1001b700
HRESULT GunAttributeTable::SetAttributeInt(const char* name, int value)
{
    wchar_t text[0x20];
    swprintf(text, _countof(text), L"%d", value);
    return SetAttribute(name, text);
}

// Retail: 0x10006570
bool GunAttributeTable::InsertCopy(const GunAttribute& attribute)
{
    std::unique_ptr<GunAttribute> copy(new (std::nothrow) GunAttribute(attribute));
    if (copy == nullptr)
        return false;
    delete Remove(attribute.Name);
    if (!LinkFront(copy.get(), copy->Name))
        return false;
    copy.release();
    return true;
}

// After a failure the attributes that were copied before stay.
// Retail: 0x1001bef0
bool GunAttributeTable::CopyFrom(GunAttributeTable& source)
{
    return source.ForEach([this](GunAttribute* attribute) { return InsertCopy(*attribute); });
}

// Retail: 0x10004b10
unsigned long __stdcall GunHashItemID(unsigned long id)
{
    return id;
}

// Retail: 0x10004b20
bool __stdcall GunCompareItemID(GunAttributeTable* item, unsigned long id)
{
    return id == item->ID;
}

GunItemList::GunItemList() : GunHashTable<GunAttributeTable, unsigned long>(GunHashItemID, GunCompareItemID)
{
}

GunItemList* GunItemList::Create()
{
    return new (std::nothrow) GunItemList;
}

bool GunItemList::Insert(std::unique_ptr<GunAttributeTable> item)
{
    if (!LinkFront(item.get(), item->ID))
        return false;
    item.release();
    return true;
}

// Retail: 0x10006730
bool GunItemList::InsertCopy(GunAttributeTable& item)
{
    std::unique_ptr<GunAttributeTable> copy(GunAttributeTable::Create(item.ID));
    if (copy == nullptr || !copy->CopyFrom(item))
        return false;
    delete Remove(item.ID);
    return Insert(std::move(copy));
}

// After a failure the items that were copied before stay.
bool GunItemList::CopyFrom(GunItemList& source)
{
    return source.ForEach([this](GunAttributeTable* item) { return InsertCopy(*item); });
}
