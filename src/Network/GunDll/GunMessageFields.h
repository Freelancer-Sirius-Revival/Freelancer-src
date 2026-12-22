// The encodings that the messages share: blobs, rows of texts, lists of numbers and the host
// data.
//
// Readers get the document and a node (null: the root element). Their texts point into the
// document unless a copy is mentioned. Writers get a buffer of maxChars characters and return the
// characters written in *length.
//
// Retail: gundll.dll, rows, the host data object and the field helpers.

#pragma once

#include "GunAttributes.h"

#include <windows.h>

class CXmlDocument;
struct FXMLNode;
struct GunBlob;

// Blobs: <Name Val="..."/>

// A null blob gives Val="". When the text does not fit, *length is -1 and the result still S_OK.
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob);
// Reads the first attribute of the child childName, whatever its name. GUN_E_XML_NOTFOUND without
// the child, GUN_E_XML_BADINDEX without an attribute. The caller frees *blob.
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob);
// null gives null.
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob);
// fromDocument has no effect.
HRESULT __stdcall GunFreeBlob(bool fromDocument, GunBlob* blob);

// Rows. A row is one block: the count, the column pointers, a GunRowTail and the texts.

// Behind the column pointers.
struct GunRowTail
{
    unsigned long Magic;
    unsigned long Size;
};

// The game reads the count and the columns directly. A column can be null.
struct GunRow
{
    unsigned long ColumnCount;
    wchar_t* Columns[1];         // ColumnCount entries

    GunRowTail* Tail()
    {
        return reinterpret_cast<GunRowTail*>(Columns + ColumnCount);
    }

    const GunRowTail* Tail() const
    {
        return reinterpret_cast<const GunRowTail*>(Columns + ColumnCount);
    }
};

constexpr unsigned long GUN_ROW_MAGIC = 0x454e4f5a;   // 'ZONE'

// Copies the texts; a null column stays null.
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row);
// Tests the tag behind the columns. false for null.
bool __stdcall GunIsRow(const GunRow* row);
// E_INVALIDARG for anything but a row.
HRESULT __stdcall GunFreeRow(GunRow* row);
// E_INVALIDARG for anything but a row and for a null copy.
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy);

// The attributes of node in their order become the columns; their names do not matter. Without
// attributes *row is null.
HRESULT __stdcall GunReadRow(CXmlDocument* document, FXMLNode* node, GunRow** row);
// One row per child childName. Without one *rows is null and *count 0.
HRESULT __stdcall GunReadRowList(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count);
// Frees the array too. fromDocument has no effect.
HRESULT __stdcall GunFreeRowList(bool fromDocument, GunRow** rows, unsigned long count);
// null for no rows.
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count);
// <childName A="..." A="..." .../>; nothing for a null row.
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row);
HRESULT __stdcall GunWriteRowList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  GunRow* const* rows, unsigned long count);

// Number lists: <Name Num="%d" />

HRESULT __stdcall GunWriteNumList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  const int* numbers, unsigned long count);
// One number per child childName; its attribute Num is required. Without a child *numbers is null
// and *count 0.
HRESULT __stdcall GunReadNumList(CXmlDocument* document, FXMLNode* parent, const char* childName, int** numbers,
                                 unsigned long* count);
// null for no numbers. Without memory the result is S_OK and *copy is not written.
HRESULT __stdcall GunCopyNumList(int** copy, const int* numbers, unsigned long count);
// fromDocument and count have no effect.
HRESULT __stdcall GunFreeNumList(bool fromDocument, int* numbers, unsigned long count);

// Host data

// What has changed in the host session since the last report.
struct GunHostData
{
    void Clear();
    void Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn);
    // Frees the contents, not the object itself.
    void Free();
    // Makes empty lists and room for delCapacity ids. DelCount is not set.
    HRESULT Allocate(unsigned long delCapacity);
    // Computes the difference between the items that were sent last (old) and those of now
    // (current); each can be null. NewItems gets the new items with all properties, Mod the added
    // and changed properties and, with an empty value, the removed ones, Del the ids of removed
    // items. The object must be empty before. A list without entries is null afterwards.
    // E_OUTOFMEMORY or E_FAIL without memory.
    HRESULT Compute(GunItemList* old, GunItemList* current);

    GunItemList* NewItems;        // null when empty
    GunItemList* Mod;        // null when empty
    int* Del;
    unsigned long DelCount;
};

// <childName ><New >items</New> <Mod >items</Mod> <Del >ids</Del> </childName> . hostData must
// not be null.
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData);
// <childName >items</childName> ; items can be null.
HRESULT __stdcall GunWriteHostItemTable(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                        GunItemList* items);
// The children New, Mod and Del are required.
HRESULT __stdcall GunReadHostData(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                  GunHostData** hostData);
// Reads the children Item of node. ItemId is required; every other attribute becomes a property.
// Without an item *items is null.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items);
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData);
// null gives null.
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items);
// hostData can be null. fromDocument has no effect.
HRESULT __stdcall GunFreeHostData(bool fromDocument, GunHostData* hostData);
