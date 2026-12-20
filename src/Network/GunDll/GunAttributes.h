// Attribute records and tables of gundll.dll: a name of up to 127 characters with a value of up
// to 127 wide characters, kept in hash tables by name; item lists hold attribute tables by id.
//
// The host keeps the connection's attributes and one table per item (item 0 the session, items
// 1..n the players) in an item list; HostData messages carry copies of these tables.
//
// Retail: gundll.dll, attribute records, attribute tables, name hash and compare functions.

#pragma once

#include "GunHashTable.h"

#include <windows.h>

#include <cstddef>

// The characters of an attribute's name and of its value, the NUL included.
constexpr unsigned long GUN_ATTRIBUTE_CHARS = 0x80;
// The buckets of every table the library creates.
constexpr unsigned short GUN_TABLE_BUCKETS = 8;

// One attribute.
struct GunAttribute
{
    // Empty name and value; ValueLength is not set.
    GunAttribute();
    // Set(other.Name, other.Value).
    GunAttribute(const GunAttribute& other);

    // E_POINTER for a null name or value; GUN_E_STRINGTOOLONG when either needs more than
    // GUN_ATTRIBUTE_CHARS characters with its NUL.
    HRESULT Set(const char* nameIn, const wchar_t* valueIn);
    // GUN_E_STRINGTOOLONG when the value needs more than GUN_ATTRIBUTE_CHARS characters with its
    // NUL.
    HRESULT SetValue(const wchar_t* valueIn);
    // The value with its NUL into buffer (size characters); GUN_E_BUFFERTOOSMALL when size is
    // below ValueLength.
    HRESULT GetValue(wchar_t* buffer, unsigned long size) const;

    char Name[GUN_ATTRIBUTE_CHARS];     // the key, compared case-insensitively
    unsigned long ValueLength;  // characters of Value, the NUL included
    wchar_t Value[GUN_ATTRIBUTE_CHARS];
};

// Hash of the first 16 characters of name, folded to lower case; 0 for null.
unsigned long __stdcall GunHashName(const char* name);
// lstrcmpiA(attribute->Name, name) == 0.
bool __stdcall GunCompareName(GunAttribute* attribute, const char* name);
// The dispose function of attribute tables; deletes the attribute.
void __stdcall GunDeleteAttribute(GunAttribute* attribute, void* context);

// An attribute table. An item of an item list is an attribute table whose ID is the item id.
class GunAttributeTable : public GunTable<GunAttribute, const char*>
{
public:
    // The library creates every table with GunHashName, GunCompareName, no touch function and
    // GUN_TABLE_BUCKETS buckets.
    GunAttributeTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    // Deletes every attribute, then the table.
    ~GunAttributeTable();

    // A new table for item itemID: GunHashName, GunCompareName, no touch function,
    // GUN_TABLE_BUCKETS buckets, Field_0x38 cleared. Null when it cannot be allocated.
    static GunAttributeTable* Create(unsigned long itemID);

    // Replaces the value of name or adds the attribute. When the new value is too long for an
    // existing attribute, the attribute keeps its old value. GUN_E_INTERNAL when no node can be
    // taken from the pool.
    HRESULT SetAttribute(const char* name, const wchar_t* value);
    // *value points at the stored value. E_POINTER for null arguments, GUN_E_ATTRIBUTENOTFOUND
    // when name is not there.
    HRESULT GetAttributePointer(const char* name, const wchar_t** value);
    // The value into buffer (size characters). E_POINTER for a null name or buffer,
    // GUN_E_ATTRIBUTENOTFOUND when name is not there.
    HRESULT GetAttribute(const char* name, wchar_t* buffer, unsigned long size);
    // S_OK when name is there, else GUN_E_ATTRIBUTENOTFOUND; E_POINTER for null.
    HRESULT HasAttribute(const char* name);
    // Deletes name's attribute. E_POINTER for null, GUN_E_ATTRIBUTENOTFOUND when not there.
    HRESULT RemoveAttribute(const char* name);
    // SetAttribute with the decimal text of value.
    HRESULT SetAttributeInt(const char* name, int value);

    // A ForEach visitor that copies attribute into the table destination, replacing
    // an attribute of the same name. False when the copy or its node cannot be allocated,
    // which ends the walk; true otherwise.
    static bool __stdcall CopyAttribute(GunAttribute* attribute, Node* node, void* destination);
    // Copies every attribute of source into this table (CopyAttribute over source). E_FAIL
    // when a copy stops the walk (memory exhausted).
    HRESULT CopyFrom(GunAttributeTable* source);

    // The lookup the attribute functions inline: the first value
    // not removed whose name matches, after the touch function; null when there is none.
    GunAttribute* Find(const char* name);
};

// An item id is its own hash.
unsigned long __stdcall GunHashItemID(unsigned long id);
// item->ID == id.
bool __stdcall GunCompareItemID(GunAttributeTable* item, unsigned long id);
// The dispose function of item lists; deletes the item.
void __stdcall GunDeleteItem(GunAttributeTable* item, void* context);

// A list of items by id (built with GunHashItemID, GunCompareItemID, no touch function,
// GUN_TABLE_BUCKETS buckets).
class GunItemList : public GunTable<GunAttributeTable, unsigned long>
{
public:
    GunItemList(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    // Deletes every item, then the table (the nodes returned, the buckets freed).
    ~GunItemList();

    // A new item list: item ids as their own hash, GUN_TABLE_BUCKETS buckets, id 0, Field_0x38
    // cleared. Null when it cannot be allocated.
    static GunItemList* Create();

    // The lookup of an item: the first item not removed whose id matches, after the touch
    // function; null when there is none.
    GunAttributeTable* Find(unsigned long itemID);
    // The insertion: item at the front of the bucket of its id. False when the pool has no node.
    bool Insert(GunAttributeTable* item);

    // A ForEach visitor of an item list that copies item, all its attributes included, into
    // the list destination, replacing the item of the same id. False when the copy, one of its
    // attributes or a node cannot be allocated, which ends the walk; true otherwise.
    static bool __stdcall CopyItem(GunAttributeTable* item, Node* node, void* destination);
};
