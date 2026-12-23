// The encodings of blobs, rows, number lists and the host data.
//
// Retail: gundll.dll, rows, the host data object and the field helpers.

#include "GunMessageFields.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    constexpr unsigned long BLOB_TEXT_CHARS_PER_BYTE = 2;
    constexpr unsigned long BLOB_TEXT_SLACK = 4;
    const wchar_t FORMAT_LIST_OPEN[] = L"<%hs >";

    // Name="value"
    // Retail: 0x1002d890
    bool __stdcall WriteHostProperty(GunAttribute* attribute, GunAttributeTable::Node* node, void* outIn)
    {
        (void)node;
        GunXMLAppendAttr(*static_cast<std::wstring*>(outIn), attribute->Name, attribute->Value);
        return true;
    }

    // <Item ItemId="id" properties.../>
    // Retail: 0x1002d790
    bool __stdcall WriteHostItem(GunAttributeTable* item, GunItemList::Node* node, void* outIn)
    {
        (void)node;
        std::wstring& out = *static_cast<std::wstring*>(outIn);
        GunXMLAppendOpen(out, GUN_ATTR_ITEM);
        GunXMLAppendAttr(out, GUN_ATTR_ITEM_ID, (int)item->ID);
        item->ForEach(WriteHostProperty, &out);
        out += XML_EMPTY_END;
        return true;
    }
} // namespace

// Blobs

// Retail: 0x1002e090
void __stdcall GunWriteBlob(std::wstring& out, const char* childName, const GunBlob* blob)
{
    std::string coded;
    if (blob != nullptr)
    {
        coded.resize(blob->Length * BLOB_TEXT_CHARS_PER_BYTE + BLOB_TEXT_SLACK);
        GunEncodeText(&coded[0], (int)coded.size(), blob->Bytes, blob->Length);
    }
    GunXMLAppend(out, L"<%hs %hs=\"%hs\"/>", childName, GUN_ATTR_VAL, coded.c_str());
}

// Decoded on the heap, because a server can send a value that is too large for the stack.
// Retail: 0x1002e100
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob)
{
    FXMLNode* child = nullptr;
    HRESULT result = document->GetChildByName(node, childName, &child);
    if (result < 0)
        return result;

    char* name;
    wchar_t* value;
    result = document->GetAttrAt(child, 0, &name, &value);
    if (result < 0)
        return result;

    const int size = (int)wcslen(value);
    unsigned char* const bytes = static_cast<unsigned char*>(GunAlloc(size));
    if (bytes == nullptr)
        return E_OUTOFMEMORY;

    int written = 0;
    GunBlob* created = nullptr;
    result = GunDecodeText(value, bytes, size, &written);
    if (result >= 0)
        result = GunCreateBlob(&created, written, bytes);
    GunFree(bytes);
    if (result < 0)
        return result;

    *blob = created;
    return result;
}

// Retail: 0x1002e1c0
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob)
{
    GunBlob* created = nullptr;
    HRESULT result = S_OK;
    if (blob != nullptr)
    {
        result = GunCreateBlob(&created, blob->Length, blob->Bytes);
        if (result < 0)
        {
            GunFree(created);
            return result;
        }
    }
    *copy = created;
    return result;
}

// Retail: 0x1002e220
HRESULT __stdcall GunFreeBlob(bool fromDocument, GunBlob* blob)
{
    (void)fromDocument;
    GunFree(blob);
    return S_OK;
}

// Rows

// The texts are copied into the block of the row.
// Retail: 0x1001c190
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row)
{
    unsigned long characters = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (columns[index] != nullptr)
            characters += (unsigned long)wcslen(columns[index]) + 1;
    }
    const unsigned long size = offsetof(GunRow, Columns) + count * sizeof(wchar_t*) +
                               sizeof(GunRowTail) + characters * sizeof(wchar_t);
    GunRow* const created = static_cast<GunRow*>(GunAlloc(size));
    if (created == nullptr)
        return E_OUTOFMEMORY;
    created->ColumnCount = count;
    GunRowTail* const tail = created->Tail();
    tail->Size = size;
    tail->Magic = GUN_ROW_MAGIC;
    wchar_t* text = reinterpret_cast<wchar_t*>(tail + 1);
    for (unsigned long index = 0; index < count; ++index)
    {
        const wchar_t* const column = columns[index];
        if (column == nullptr)
        {
            created->Columns[index] = nullptr;
            continue;
        }
        const size_t bytes = (wcslen(column) + 1) * sizeof(wchar_t);
        memcpy(text, column, bytes);
        created->Columns[index] = text;
        text += bytes / sizeof(wchar_t);
    }
    *row = created;
    return S_OK;
}

// Retail: 0x1001c280
bool __stdcall GunIsRow(const GunRow* row)
{
    return row != nullptr && row->Tail()->Magic == GUN_ROW_MAGIC;
}

// Retail: 0x1001c2a0
HRESULT __stdcall GunFreeRow(GunRow* row)
{
    if (!GunIsRow(row))
        return E_INVALIDARG;
    GunFree(row);
    return S_OK;
}

// Retail: 0x1001c2d0
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy)
{
    GunRow* created = nullptr;
    if (!GunIsRow(row))
        return E_INVALIDARG;
    if (copy == nullptr)
        return E_INVALIDARG;
    const HRESULT result = GunCreateRow(row->ColumnCount, row->Columns, &created);
    if (result >= 0)
    {
        *copy = created;
        return result;
    }
    if (created != nullptr)
        GunFreeRow(created);
    return result;
}

// Retail: 0x1002d980
HRESULT __stdcall GunReadRow(CXmlDocument* document, FXMLNode* node, GunRow** row)
{
    unsigned long count = 0;
    GunRow* created = nullptr;
    HRESULT result = S_OK;
    document->GetAttrCount(node, &count);
    if (count == 0)
    {
        *row = nullptr;
        return result;
    }
    wchar_t** const values = static_cast<wchar_t**>(GunAlloc(count * sizeof(wchar_t*)));
    if (values == nullptr)
        return E_OUTOFMEMORY;
    for (unsigned long index = 0; index < count; ++index)
    {
        char* name;
        result = document->GetAttrAt(node, index, &name, &values[index]);
        if (result < 0)
        {
            GunFree(values);
            return result;
        }
    }
    result = GunCreateRow(count, values, &created);
    if (result < 0)
    {
        GunFree(values);
        if (created != nullptr)
            GunFreeRow(created);
        return result;
    }
    GunFree(values);
    *row = created;
    return result;
}

// A child without attributes becomes a null row, which counts.
// Retail: 0x1002da70
HRESULT __stdcall GunReadRowList(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count)
{
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(parent, &children);
    if (result < 0)
        return result;
    if (children == 0)
    {
        *rows = nullptr;
        *count = 0;
        return result;
    }
    GunRow** array = static_cast<GunRow**>(GunAlloc(children * sizeof(GunRow*)));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, children * sizeof(GunRow*));
    unsigned long found = 0;
    GunRow** cursor = array;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(parent, index, &child);
        if (result < 0)
            goto Failed;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto Failed;
        if (GunStrICmp(name, childName) == 0)
        {
            result = GunReadRow(document, child, cursor);
            if (result < 0)
                goto Failed;
            ++found;
            ++cursor;
        }
    }
    if (found == 0)
    {
        GunFree(array);
        array = nullptr;
    }
    *rows = array;
    *count = found;
    return result;

Failed:
    for (unsigned long index = 0; index < children; ++index)
    {
        if (array[index] != nullptr)
            GunFreeRow(array[index]);
    }
    GunFree(array);
    return result;
}

// Retail: 0x1002dcb0
HRESULT __stdcall GunFreeRowList(bool fromDocument, GunRow** rows, unsigned long count)
{
    (void)fromDocument;
    if (rows == nullptr)
        return S_OK;

    for (unsigned long index = 0; index < count; ++index)
    {
        if (rows[index] != nullptr)
            GunFreeRow(rows[index]);
    }
    GunFree(rows);
    return S_OK;
}

// A null row gives E_INVALIDARG.
// Retail: 0x1002dbe0
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count)
{
    HRESULT result = S_OK;
    if (count == 0)
    {
        *copy = nullptr;
        return result;
    }
    GunRow** const array = static_cast<GunRow**>(GunAlloc(count * sizeof(GunRow*)));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, count * sizeof(GunRow*));
    for (unsigned long index = 0; index < count; ++index)
    {
        GunRow* created = nullptr;
        result = GunCopyRow(rows[index], &created);
        if (result < 0)
        {
            GunFreeRowList(true, array, count);
            return result;
        }
        array[index] = created;
    }
    *copy = array;
    return result;
}

// All columns have the same attribute name; the reader goes by their order.
// Retail: 0x1002dcf0
void __stdcall GunWriteRow(std::wstring& out, const char* childName, const GunRow* row)
{
    if (row == nullptr)
        return;
    GunXMLAppendOpen(out, childName);
    for (unsigned long index = 0; index < row->ColumnCount; ++index)
        GunXMLAppendAttr(out, GUN_ATTR_ROW_COLUMN, row->Columns[index]);
    out += XML_EMPTY_END;
}

// Retail: 0x1002d920
void __stdcall GunWriteRowList(std::wstring& out, const char* childName, GunRow* const* rows,
                               unsigned long count)
{
    for (unsigned long index = 0; index < count; ++index)
        GunWriteRow(out, childName, rows[index]);
}

// Number lists

// Retail: 0x1002b470
void __stdcall GunWriteNumList(std::wstring& out, const char* childName, const int* numbers,
                               unsigned long count)
{
    for (unsigned long index = 0; index < count; ++index)
    {
        GunXMLAppendOpen(out, childName);
        GunXMLAppendAttr(out, GUN_ATTR_NUM, numbers[index]);
        out += XML_EMPTY_END;
    }
}

// Retail: 0x1002b4f0
HRESULT __stdcall GunReadNumList(CXmlDocument* document, FXMLNode* parent, const char* childName, int** numbers,
                                 unsigned long* count)
{
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(parent, &children);
    if (result < 0)
        return result;
    if (children == 0)
    {
        *numbers = nullptr;
        *count = 0;
        return result;
    }
    int* array = static_cast<int*>(GunAlloc(children * sizeof(int)));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, children * sizeof(int));
    unsigned long found = 0;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(parent, index, &child);
        if (result < 0)
            goto Failed;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto Failed;
        if (GunStrICmp(name, childName) == 0)
        {
            int number = 0;
            wchar_t* text;
            result = document->GetAttrStr(child, GUN_ATTR_NUM, &text);
            if (result < 0)
                goto Failed;
            result = GunParseDecimalW(text, &number);
            if (result < 0)
                goto Failed;
            array[found++] = number;
        }
    }
    if (found == 0)
    {
        GunFree(array);
        array = nullptr;
    }
    *numbers = array;
    *count = found;
    return result;

Failed:
    GunFree(array);
    return result;
}

// Without memory *copy is not written and the result is still S_OK.
// Retail: 0x1002b670
HRESULT __stdcall GunCopyNumList(int** copy, const int* numbers, unsigned long count)
{
    if (count == 0)
    {
        *copy = nullptr;
        return S_OK;
    }
    int* const array = static_cast<int*>(GunAlloc(count * sizeof(int)));
    if (array != nullptr)
    {
        memcpy(array, numbers, count * sizeof(int));
        *copy = array;
    }
    return S_OK;
}

// Retail: 0x1002b6d0
HRESULT __stdcall GunFreeNumList(bool fromDocument, int* numbers, unsigned long count)
{
    (void)fromDocument;
    (void)count;
    GunFree(numbers);
    return S_OK;
}

// Host data

// Does not free anything.
// Retail: 0x1001b790
void GunHostData::Clear()
{
    NewItems = nullptr;
    Mod = nullptr;
    Del = nullptr;
    DelCount = 0;
}

// Takes over the lists and the ids.
// Retail: 0x1001b7a0
void GunHostData::Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn)
{
    NewItems = newIn;
    Mod = modIn;
    Del = delIn;
    DelCount = delCountIn;
}

// Retail: 0x1001b7c0
void GunHostData::Free()
{
    delete NewItems;
    delete Mod;
    GunFree(Del);
}

// Retail: 0x1002c860
void __stdcall GunWriteHostItemTable(std::wstring& out, const char* childName, GunItemList* items)
{
    GunXMLAppend(out, FORMAT_LIST_OPEN, childName);
    if (items != nullptr)
        items->ForEach(WriteHostItem, &out);
    GunXMLAppendClose(out, childName);
}

// New, Mod and Del are always written, also when they are empty.
// Retail: 0x1002d0b0
void __stdcall GunWriteHostData(std::wstring& out, const char* childName, const GunHostData* hostData)
{
    GunXMLAppend(out, FORMAT_LIST_OPEN, childName);
    GunWriteHostItemTable(out, GUN_ATTR_NEW, hostData->NewItems);
    GunWriteHostItemTable(out, GUN_ATTR_MOD, hostData->Mod);
    GunXMLAppend(out, FORMAT_LIST_OPEN, GUN_ATTR_DEL);
    GunWriteNumList(out, GUN_ATTR_ITEM, hostData->Del, hostData->DelCount);
    GunXMLAppendClose(out, GUN_ATTR_DEL);
    GunXMLAppendClose(out, childName);
}

// ItemId is the id of the item; all other attributes are its properties.
// Retail: 0x1002c970
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items)
{
    GunItemList* list = GunItemList::Create();
    // Out of memory.
    if (list == nullptr)
        return E_OUTOFMEMORY;
    GunAttributeTable* item = nullptr;
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(node, &children);
    if (result < 0)
        goto FreeList;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(node, index, &child);
        if (result < 0)
            goto FreeList;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto FreeList;
        if (GunStrICmp(GUN_ATTR_ITEM, name) != 0)
            continue;
        int itemID;
        result = document->GetAttrInt(child, GUN_ATTR_ITEM_ID, &itemID);
        if (result < 0)
            goto FreeList;
        item = GunAttributeTable::Create((unsigned long)itemID);
        if (item == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto FreeList;
        }
        unsigned long attrCount = 0;
        result = document->GetAttrCount(child, &attrCount);
        if (result < 0)
            goto FreeItem;
        for (unsigned long attr = 0; attr < attrCount; ++attr)
        {
            char* attrName;
            wchar_t* attrValue;
            result = document->GetAttrAt(child, attr, &attrName, &attrValue);
            if (result < 0)
                goto FreeItem;
            if (GunStrICmp(GUN_ATTR_ITEM_ID, attrName) == 0)
                continue;
            result = item->SetAttribute(attrName, attrValue);
            if (result < 0)
                goto FreeItem;
        }
        if (!list->Insert(item))
        {
            result = E_OUTOFMEMORY;
            goto FreeItem;
        }
        item = nullptr;
    }
    if (list->GetCount() == 0)
    {
        delete list;
        list = nullptr;
    }
    *items = list;
    return result;

FreeItem:
    delete item;
FreeList:
    delete list;
    return result;
}

// Retail: 0x1002d200
HRESULT __stdcall GunReadHostData(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                  GunHostData** hostData)
{
    GunItemList* newItems = nullptr;
    GunItemList* mod = nullptr;
    int* del = nullptr;
    unsigned long delCount = 0;
    FXMLNode* data;
    HRESULT result = document->GetChildByName(parent, childName, &data);
    if (result < 0)
        return result;
    FXMLNode* list;
    result = document->GetChildByName(data, GUN_ATTR_NEW, &list);
    if (result < 0)
        return result;
    result = GunReadHostItemTable(document, list, &newItems);
    if (result < 0)
        goto Failed;
    result = document->GetChildByName(data, GUN_ATTR_MOD, &list);
    if (result < 0)
        goto Failed;
    result = GunReadHostItemTable(document, list, &mod);
    if (result < 0)
        goto Failed;
    result = document->GetChildByName(data, GUN_ATTR_DEL, &list);
    if (result < 0)
        goto Failed;
    result = GunReadNumList(document, list, GUN_ATTR_ITEM, &del, &delCount);
    if (result < 0)
        goto Failed;
    if (delCount == 0)
    {
        GunFree(del);
        del = nullptr;
    }
    {
        GunHostData* const created = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
        if (created == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Failed;
        }
        created->Init(newItems, mod, del, delCount);
        *hostData = created;
        return result;
    }

Failed:
    delete newItems;
    delete mod;
    GunFree(del);
    return result;
}

// Without memory the list holds the items that were copied before.
// Retail: 0x1002ce10
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items)
{
    if (items == nullptr)
    {
        *copy = nullptr;
        return S_OK;
    }
    GunItemList* const list = GunItemList::Create();
    if (list == nullptr)
        return E_OUTOFMEMORY;
    items->ForEach(GunItemList::CopyItem, list);
    *copy = list;
    return S_OK;
}

// Retail: 0x1002d510
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData)
{
    GunItemList* newItems = nullptr;
    GunItemList* mod = nullptr;
    int* del = nullptr;
    HRESULT result = GunCopyHostItemTable(&newItems, hostData->NewItems);
    if (result < 0)
        goto Failed;
    result = GunCopyHostItemTable(&mod, hostData->Mod);
    if (result < 0)
        goto Failed;
    result = GunCopyNumList(&del, hostData->Del, hostData->DelCount);
    if (result < 0)
        goto Failed;
    {
        GunHostData* const created = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
        if (created == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Failed;
        }
        created->Init(newItems, mod, del, hostData->DelCount);
        *copy = created;
        return result;
    }

Failed:
    delete newItems;
    delete mod;
    GunFree(del);
    return result;
}

// Retail: 0x1002d770
HRESULT __stdcall GunFreeHostData(bool fromDocument, GunHostData* hostData)
{
    (void)fromDocument;
    if (hostData != nullptr)
    {
        hostData->Free();
        GunFree(hostData);
    }
    return S_OK;
}
