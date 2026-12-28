// The document of the XML reader: the tree of elements that the messages read.
//
// A received message is one element. Names (converted to ANSI) and values (with their entities
// replaced) stay in the received text, which the document owns; every text of the tree points
// into it. The functions take a node or null for the root element.
//
// Retail: gundll.dll, the XML document.

#pragma once

#include "GunMemory.h"

#include <windows.h>

#include <memory>
#include <string>

// Name, Text and the texts of the two arrays point into the text of the document. The arrays end
// with a null entry.
struct XMLNode
{
    // Deletes everything below the node too.
    ~XMLNode();

    char* Name = nullptr;
    wchar_t* Text = nullptr;               // the last text of the element
    unsigned long AttrCount = 0;
    GunBlockPtr<char*[]> Names;            // null without attributes
    GunBlockPtr<wchar_t*[]> Values;        // null without attributes
    XMLNode* Next = nullptr;               // the next sibling
    XMLNode* FirstChild = nullptr;
    XMLNode* Parent = nullptr;
};

class CXMLDocument
{
public:
    char* GetName(const XMLNode* node) const;
    unsigned long GetAttrCount(const XMLNode* node) const;
    // GUN_E_XML_BADINDEX when index is too large.
    HRESULT GetAttrAt(const XMLNode* node, unsigned long index, char** name, wchar_t** value) const;
    // Compares without regard to case. GUN_E_ATTRIBUTENOTFOUND without the attribute.
    HRESULT GetAttr(const XMLNode* node, const char* name, wchar_t** value) const;
    // Reads a decimal number.
    HRESULT GetAttrInt(const XMLNode* node, const char* name, int* value) const;
    // Reads a hexadecimal number.
    HRESULT GetAttrHex(const XMLNode* node, const char* name, unsigned long* value) const;
    // null without a text.
    wchar_t* GetText(const XMLNode* node) const;
    unsigned long GetChildCount(const XMLNode* node) const;
    // GUN_E_XML_BADINDEX when index is too large.
    HRESULT GetChild(const XMLNode* node, unsigned long index, const XMLNode** child) const;
    // The first child with this name, without regard to case. GUN_E_XML_NOTFOUND without one.
    HRESULT GetChildByName(const XMLNode* node, const char* name, const XMLNode** child) const;
    // Appends the whole document to out. Texts of elements are left out, attributes are kept.
    void Serialize(std::wstring& out) const;

    // The document owns text from now on.
    void SetText(wchar_t* text);
    // Adds an element below the current one and makes it the current one. E_INVALIDARG for a second
    // root element.
    HRESULT OpenElement(char* name, unsigned long attrCount, GunBlockPtr<char*[]> names,
                        GunBlockPtr<wchar_t*[]> values);
    // Makes the parent the current element.
    void CloseElement();
    // Sets the text of the current element.
    void SetNodeText(wchar_t* text);

private:
    std::unique_ptr<XMLNode> m_Root;
    XMLNode* m_Current = nullptr;          // the open element while parsing
    GunBlockPtr<wchar_t> m_TextBuffer;     // the received text

    const XMLNode* NodeOrRoot(const XMLNode* node) const { return node != nullptr ? node : m_Root.get(); }
    // Appends node and its following siblings.
    static void WriteNodes(const XMLNode* node, std::wstring& out);
};
