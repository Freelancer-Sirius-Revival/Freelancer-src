// The encodings that the messages share: blobs, rows of texts, lists of numbers and the host
// data.
//
// Readers get the document and a node (null: the root element). Their texts point into the
// document unless a copy is mentioned. Writers append to out.
//
// Retail: gundll.dll, rows, the host data object and the field helpers.

#pragma once

#include "GunAttributes.h"
#include "GunMemory.h"

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

class CXMLDocument;
struct XMLNode;

// Blobs: <Name Val="..."/>

// A null blob gives Val="".
void __stdcall GunWriteBlob(std::wstring& out, const char* childName, const GunBlob* blob);
// Reads the first attribute of the child childName, whatever its name. GUN_E_XML_NOTFOUND without
// the child, GUN_E_XML_BADINDEX without an attribute.
HRESULT __stdcall GunReadBlob(const CXMLDocument* document, const XMLNode* node, const char* childName, GunBlobPtr* blob);
// null gives null.
HRESULT __stdcall GunCopyBlob(GunBlobPtr* copy, const GunBlob* blob);
HRESULT __stdcall GunFreeBlob(GunBlob* blob);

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
HRESULT __stdcall GunReadRow(const CXMLDocument* document, const XMLNode* node, GunRow** row);
// One row per child childName. Without one *rows is null and *count 0.
HRESULT __stdcall GunReadRowList(const CXMLDocument* document, const XMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count);
// Frees the array too.
HRESULT __stdcall GunFreeRowList(GunRow** rows, unsigned long count);
// null for no rows.
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count);
// <childName A="..." A="..." .../>; nothing for a null row.
void __stdcall GunWriteRow(std::wstring& out, const char* childName, const GunRow* row);
void __stdcall GunWriteRowList(std::wstring& out, const char* childName, GunRow* const* rows,
                               unsigned long count);

// Number lists: <Name Num="%d" />

void __stdcall GunWriteNumList(std::wstring& out, const char* childName, const std::vector<int>& numbers);
// One number per child childName; its attribute Num is required. numbers is written only without an
// error.
HRESULT __stdcall GunReadNumList(const CXMLDocument* document, const XMLNode* parent, const char* childName,
                                 std::vector<int>* numbers);

// Host data

// What has changed in the host session since the last report.
struct GunHostData
{
    // Computes the difference between the items that were sent last (old) and those of now
    // (current); each can be null. E_OUTOFMEMORY or E_FAIL without memory; the object then stays as it
    // was.
    HRESULT Compute(GunItemList* old, GunItemList* current);

    // The new items with all properties. null like an empty list.
    std::unique_ptr<GunItemList> NewItems;
    // The added and changed properties of the other items and, with an empty value, the removed ones.
    // null like an empty list.
    std::unique_ptr<GunItemList> Mod;
    // The ids of the removed items.
    std::vector<int> Del;
};

// <childName ><New >items</New> <Mod >items</Mod> <Del >ids</Del> </childName>
void __stdcall GunWriteHostData(std::wstring& out, const char* childName, const GunHostData& hostData);
// <childName >items</childName> ; items can be null.
void __stdcall GunWriteHostItemTable(std::wstring& out, const char* childName, GunItemList* items);
// The children New, Mod and Del are required. hostData is written only without an error.
HRESULT __stdcall GunReadHostData(const CXMLDocument* document, const XMLNode* parent, const char* childName,
                                  GunHostData* hostData);
// Reads the children Item of node. ItemId is required; every other attribute becomes a property.
HRESULT __stdcall GunReadHostItemTable(const CXMLDocument* document, const XMLNode* node,
                                       std::unique_ptr<GunItemList>* items);
