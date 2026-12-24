// The attribute tables of the host data: a name with a wide text as its value, in a hash table by
// name. An item list holds the tables of a session by id: item 0 is the session, the other items
// are the players.
//
// Retail: gundll.dll, attribute records, attribute tables, name hash and compare functions.

#pragma once

#include "GunHashTable.h"

#include <windows.h>

#include <cstddef>
#include <memory>

// With the terminator.
constexpr unsigned long GUN_ATTRIBUTE_CHARS = 0x80;
constexpr unsigned short GUN_TABLE_BUCKETS = 8;

struct GunAttribute
{
    // ValueLength is not set.
    GunAttribute();
    GunAttribute(const GunAttribute& other);

    // E_POINTER for a null argument, GUN_E_STRINGTOOLONG when a text does not fit.
    HRESULT Set(const char* nameIn, const wchar_t* valueIn);
    // GUN_E_STRINGTOOLONG when the text does not fit; the old value stays.
    HRESULT SetValue(const wchar_t* valueIn);
    // size is in characters. GUN_E_BUFFERTOOSMALL when the value does not fit.
    HRESULT GetValue(wchar_t* buffer, unsigned long size) const;

    char Name[GUN_ATTRIBUTE_CHARS];     // compared without regard to case
    unsigned long ValueLength;  // in characters, with the terminator
    wchar_t Value[GUN_ATTRIBUTE_CHARS];
};

// Only the first 16 characters count, without regard to case. 0 for null.
unsigned long __stdcall GunHashName(const char* name);
// Compares without regard to case.
bool __stdcall GunCompareName(GunAttribute* attribute, const char* name);
void __stdcall GunDeleteAttribute(GunAttribute* attribute, void* context);

// The attributes of one item; ID is the item's id.
class GunAttributeTable : public GunTable<GunAttribute, const char*>
{
public:
    GunAttributeTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    ~GunAttributeTable();

    // null without memory.
    static GunAttributeTable* Create(unsigned long itemID);

    // Adds the attribute or replaces its value. A value that is too long leaves the old value.
    // GUN_E_INTERNAL without memory for a node.
    HRESULT SetAttribute(const char* name, const wchar_t* value);
    // *value points into the table. E_POINTER for null, GUN_E_ATTRIBUTENOTFOUND without the
    // attribute.
    HRESULT GetAttributePointer(const char* name, const wchar_t** value);
    // size is in characters. Errors as for GetAttributePointer.
    HRESULT GetAttribute(const char* name, wchar_t* buffer, unsigned long size);
    // S_OK or GUN_E_ATTRIBUTENOTFOUND; E_POINTER for null.
    HRESULT HasAttribute(const char* name);
    // Errors as for HasAttribute.
    HRESULT RemoveAttribute(const char* name);
    // The value is stored as decimal text.
    HRESULT SetAttributeInt(const char* name, int value);

    // Copies attribute into the table destination and replaces one of the same name. false
    // without memory.
    static bool __stdcall CopyAttribute(GunAttribute* attribute, Node* node, void* destination);
    // Copies every attribute of source. E_FAIL without memory.
    HRESULT CopyFrom(GunAttributeTable* source);

    // null without the attribute.
    GunAttribute* Find(const char* name);
};

unsigned long __stdcall GunHashItemID(unsigned long id);
bool __stdcall GunCompareItemID(GunAttributeTable* item, unsigned long id);
void __stdcall GunDeleteItem(GunAttributeTable* item, void* context);

// The items of a session by id. The list owns them.
class GunItemList : public GunTable<GunAttributeTable, unsigned long>
{
public:
    GunItemList(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    ~GunItemList();

    // null without memory.
    static GunItemList* Create();

    // null without the item.
    GunAttributeTable* Find(unsigned long itemID);
    // false without memory for a node; item is then deleted.
    bool Insert(std::unique_ptr<GunAttributeTable> item);

    // Copies item with its attributes into the list destination and replaces one of the same id.
    // false without memory.
    static bool __stdcall CopyItem(GunAttributeTable* item, Node* node, void* destination);
};
