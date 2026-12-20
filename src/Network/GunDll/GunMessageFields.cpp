// Field encodings of the message classes: binary values, rows, number lists and host data.
//
// Retail: gundll.dll, rows, the host data object and the field helpers.

#include "GunMessageFields.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    const wchar_t FORMAT_BLOB[] = L"<%hs %hs=\"%hs\"/>";

    // The coded text's buffer of a blob: characters per byte, and the characters added.
    constexpr unsigned long BLOB_TEXT_CHARS_PER_BYTE = 2;
    constexpr unsigned long BLOB_TEXT_SLACK = 4;
    // The words of a row's block besides its column pointers: the count, 'ZONE' and the size.
    constexpr unsigned long ROW_FIXED_WORDS = 3;
    const wchar_t FORMAT_LIST_OPEN[] = L"<%hs >";
    const wchar_t FORMAT_ITEM_OPEN[] = L"<%hs %hs=\"%d\" ";
    const wchar_t FORMAT_NUM[] = L"<%hs %hs=\"%d\" />";
    const char EMPTY_CODED[] = "";

    // The writer state the host data visitors share (a local of GunWriteHostItemTable).
    struct WriteContext
    {
        int MaxChars;       // characters left
        int Written;        // characters written
        wchar_t* Buffer;    // null after a failure
    };

    // Name="value" for one property.
    // Retail: 0x1002d890
    bool __stdcall WriteHostProperty(GunAttribute* attribute, GunAttributeTable::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        wchar_t* escaped = nullptr;
        if (GunXMLEscape(attribute->Value, &escaped) < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        const int written = _snwprintf(context->Buffer, context->MaxChars, XML_FORMAT_STRING_ATTR, attribute->Name, escaped);
        if (attribute->Value != escaped)
            GunFree(escaped);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        return true;
    }

    // <Item ItemId="id" properties.../>
    // Retail: 0x1002d790
    bool __stdcall WriteHostItem(GunAttributeTable* item, GunItemList::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        int written = _snwprintf(context->Buffer, context->MaxChars, FORMAT_ITEM_OPEN, GUN_ATTR_ITEM, GUN_ATTR_ITEM_ID,
                                 item->ID);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        item->ForEach(WriteHostProperty, context);
        if (context->Buffer == nullptr)
        {
            context->Buffer = nullptr;
            return false;
        }
        written = _snwprintf(context->Buffer, context->MaxChars, XML_FORMAT_EMPTY_END);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        return true;
    }
} // namespace

// ---------------------------------------------------------------------------------------------
// Binary values
// ---------------------------------------------------------------------------------------------

// Retail: 0x1002e090
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob)
{
    HRESULT result = S_OK;
    const char* coded = EMPTY_CODED;
    if (blob != nullptr)
    {
        const unsigned long byteCount = blob->Length;
        const int size = (int)(byteCount * BLOB_TEXT_CHARS_PER_BYTE + BLOB_TEXT_SLACK);
        // The stack block rounded up to whole 4-byte words.
        char* const text = static_cast<char*>(_alloca((size + 3) & ~3));
        result = GunEncodeText(text, size, blob->Bytes, byteCount);
        if (result < 0)
            return result;
        coded = text;
    }
    *length = _snwprintf(buffer, maxChars, FORMAT_BLOB, childName, GUN_ATTR_VAL, coded);
    return result;
}

// The value is decoded into a heap buffer of the value's length. The original's stack buffer
// (_alloca) overflows for a value of about a million characters from a server.
// Retail: 0x1002e100
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob)
{
    GunBlob* created = nullptr;
    FXMLNode* child = nullptr;
    HRESULT result = document->GetChildByName(node, childName, &child);
    if (result >= 0)
    {
        char* name;
        wchar_t* value;
        result = document->GetAttrAt(child, 0, &name, &value);
        if (result >= 0)
        {
            const int size = (int)wcslen(value);
            unsigned char* const bytes = static_cast<unsigned char*>(GunAlloc(size));
            if (bytes == nullptr)
            {
                result = E_OUTOFMEMORY;
            }
            else
            {
                int written = 0;
                result = GunDecodeText(value, bytes, size, &written);
                if (result >= 0)
                {
                    result = GunCreateBlob(&created, written, bytes);
                    if (result >= 0)
                    {
                        *blob = created;
                        created = nullptr;
                    }
                }
                GunFree(bytes);
            }
        }
    }
    GunFree(created);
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
HRESULT __stdcall GunFreeBlob(BOOL fromDocument, GunBlob* blob)
{
    (void)fromDocument;
    GunFree(blob);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------------------------

// The column pointers refer to copies of the strings in the same allocation as the row.
// Retail: 0x1001c190
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row)
{
    unsigned long characters = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (columns[index] != nullptr)
            characters += (unsigned long)wcslen(columns[index]) + 1;
    }
    const unsigned long size = (count + ROW_FIXED_WORDS) * sizeof(unsigned long) + characters * sizeof(wchar_t);
    unsigned long* const block = static_cast<unsigned long*>(GunAlloc(size));
    if (block == nullptr)
        return E_OUTOFMEMORY;
    // Behind the count and the column pointers: 'ZONE', the size, then the texts.
    block[1 + count + 1] = size;
    block[1 + count] = GUN_ROW_MAGIC;
    wchar_t* text = reinterpret_cast<wchar_t*>(block + count + ROW_FIXED_WORDS);
    block[0] = count;
    for (unsigned long index = 0; index < count; ++index)
    {
        const wchar_t* const column = columns[index];
        if (column == nullptr)
        {
            block[index + 1] = 0;
            continue;
        }
        const size_t bytes = (wcslen(column) + 1) * sizeof(wchar_t);
        memcpy(text, column, bytes);
        block[index + 1] = reinterpret_cast<unsigned long>(text);
        text += bytes / sizeof(wchar_t);
    }
    *row = reinterpret_cast<GunRow*>(block);
    return S_OK;
}

// Retail: 0x1001c280
bool __stdcall GunIsRow(const GunRow* row)
{
    if (row == nullptr)
        return false;
    // The word behind the column pointers.
    return *reinterpret_cast<const unsigned long*>(row->Columns + row->ColumnCount) == GUN_ROW_MAGIC;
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

// The result of GetAttrCount is not tested.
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

// A child without attributes gives a null row that is counted.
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
HRESULT __stdcall GunFreeRowList(BOOL fromDocument, GunRow** rows, unsigned long count)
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

// A null row cannot be copied (E_INVALIDARG from GunCopyRow).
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
            GunFreeRowList(TRUE, array, count);
            return result;
        }
        array[index] = created;
    }
    *copy = array;
    return result;
}

// All columns use the same attribute name. Their order identifies them to the reader.
// Retail: 0x1002dcf0
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row)
{
    HRESULT result = S_OK;
    if (row == nullptr)
    {
        *length = 0;
        return result;
    }
    int written = _snwprintf(buffer, maxChars, XML_FORMAT_OPEN, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    int total = written;
    buffer += written;
    for (unsigned long index = 0; index < row->ColumnCount; ++index)
    {
        wchar_t* escaped = nullptr;
        result = GunXMLEscape(row->Columns[index], &escaped);
        if (result < 0)
            return result;
        written = _snwprintf(buffer, maxChars, XML_FORMAT_STRING_ATTR, GUN_ATTR_ROW_COLUMN, escaped);
        if (row->Columns[index] != escaped)
            GunFree(escaped);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    written = _snwprintf(buffer, maxChars, XML_FORMAT_EMPTY_END);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// Retail: 0x1002d920
HRESULT __stdcall GunWriteRowList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  GunRow* const* rows, unsigned long count)
{
    HRESULT result = S_OK;
    int total = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        int written = 0;
        result = GunWriteRow(buffer, maxChars, &written, childName, rows[index]);
        if (result < 0)
            return result;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    *length = total;
    return result;
}

// ---------------------------------------------------------------------------------------------
// Number lists
// ---------------------------------------------------------------------------------------------

// Retail: 0x1002b470
HRESULT __stdcall GunWriteNumList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  const int* numbers, unsigned long count)
{
    int total = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        const int written = _snwprintf(buffer, maxChars, FORMAT_NUM, childName, GUN_ATTR_NUM, numbers[index]);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    *length = total;
    return S_OK;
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

// An allocation failure leaves *copy untouched and still returns S_OK.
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
HRESULT __stdcall GunFreeNumList(BOOL fromDocument, int* numbers, unsigned long count)
{
    (void)fromDocument;
    (void)count;
    GunFree(numbers);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// Initialises an empty record without releasing any lists.
// Retail: 0x1001b790
void GunHostData::Clear()
{
    NewItems = nullptr;
    Mod = nullptr;
    Del = nullptr;
    DelCount = 0;
}

// Takes ownership of both lists and the array of deleted IDs.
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
HRESULT __stdcall GunWriteHostItemTable(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                        GunItemList* items)
{
    const int written = _snwprintf(buffer, maxChars, FORMAT_LIST_OPEN, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    WriteContext context = {maxChars - written, written, buffer + written};
    if (items != nullptr)
    {
        items->ForEach(WriteHostItem, &context);
        if (context.Buffer == nullptr)
            return GUN_E_BUFFERTOOSMALL;
    }
    const int closing = _snwprintf(context.Buffer, context.MaxChars, XML_FORMAT_CLOSE, childName);
    if (closing < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = context.Written + closing;
    return S_OK;
}

// Always emits New, Mod and Del in that order, even for empty lists.
// Retail: 0x1002d0b0
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData)
{
    int written = _snwprintf(buffer, maxChars, FORMAT_LIST_OPEN, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    wchar_t* out = buffer + written;
    maxChars -= written;
    int total = written;
    HRESULT result = GunWriteHostItemTable(out, maxChars, &written, GUN_ATTR_NEW, hostData->NewItems);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    result = GunWriteHostItemTable(out, maxChars, &written, GUN_ATTR_MOD, hostData->Mod);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, FORMAT_LIST_OPEN, GUN_ATTR_DEL);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    out += written;
    total += written;
    result = GunWriteNumList(out, maxChars, &written, GUN_ATTR_ITEM, hostData->Del, hostData->DelCount);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, XML_FORMAT_CLOSE, GUN_ATTR_DEL);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, XML_FORMAT_CLOSE, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// ItemId selects the key. All other attributes become properties of the item.
// Retail: 0x1002c970
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items)
{
    GunItemList* list = GunItemList::Create();
    // The list and its items are null when memory is exhausted; the read then fails with
    // E_OUTOFMEMORY, as a full list does.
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

// The HostData child is looked up from parent, the three lists from it.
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

// ForEach with GunItemList::CopyItem: each item is copied (the table, then its attributes with
// GunAttributeTable::CopyAttribute), an item of the same id is replaced. When an item cannot
// be copied the walk stops and the list holds the items copied before it.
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
HRESULT __stdcall GunFreeHostData(BOOL fromDocument, GunHostData* hostData)
{
    (void)fromDocument;
    if (hostData != nullptr)
    {
        hostData->Free();
        GunFree(hostData);
    }
    return S_OK;
}
