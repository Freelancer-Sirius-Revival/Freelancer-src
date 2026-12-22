// The document of the XML reader: the tree of elements that the messages read.
//
// A received message is one element. Names (converted to ANSI) and values (with their entities
// replaced) stay in the received text, which the document owns; every text of the tree points
// into it. The functions take a node or null for the root element.
//
// Retail: gundll.dll, the XML document.

#pragma once

#include <windows.h>

// Name, Names and Values point into the text of the document. The two arrays end with a null
// entry.
struct FXMLNode
{
    explicit FXMLNode(FXMLNode* parentIn);
    // Frees the two arrays, not the node itself.
    void Free();

    unsigned long Magic;        // GUN_XML_NODE_MAGIC, GUN_XML_NODE_FREED after Free
    char* Name;
    wchar_t* Text;              // the last text of the element
    unsigned long AttrCount;
    char** Names;               // null without attributes
    wchar_t** Values;           // null without attributes
    FXMLNode* Next;             // the next sibling
    FXMLNode* FirstChild;
    FXMLNode* Parent;
};

constexpr unsigned long GUN_XML_NODE_MAGIC = 0x584d4c54;     // 'TLMX'
constexpr unsigned long GUN_XML_NODE_FREED = 0x44584d4c;     // 'LMXD'

class CXmlDocument
{
public:
    CXmlDocument();
    // Not virtual; use GunXMLRelease.
    ~CXmlDocument();

    virtual HRESULT __stdcall GetName(FXMLNode* node, char** name);
    virtual HRESULT __stdcall GetAttrCount(FXMLNode* node, unsigned long* count);
    // GUN_E_XML_BADINDEX when index is too large.
    virtual HRESULT __stdcall GetAttrAt(FXMLNode* node, unsigned long index, char** name, wchar_t** value);
    // The same as GetAttr.
    virtual HRESULT __stdcall GetAttrStr(FXMLNode* node, const char* name, wchar_t** value);
    // Compares without regard to case. GUN_E_ATTRIBUTENOTFOUND without the attribute.
    virtual HRESULT __stdcall GetAttr(FXMLNode* node, const char* name, wchar_t** value);
    // Reads a decimal number.
    virtual HRESULT __stdcall GetAttrInt(FXMLNode* node, const char* name, int* value);
    // Only tests the text; guid is not written.
    virtual HRESULT __stdcall GetAttrGUID(FXMLNode* node, const char* name, GUID* guid);
    // Reads a hexadecimal number.
    virtual HRESULT __stdcall GetAttrHex(FXMLNode* node, const char* name, unsigned long* value);
    // Reads a hexadecimal number.
    virtual HRESULT __stdcall GetAttrHex2(FXMLNode* node, const char* name, HRESULT* value);
    virtual HRESULT __stdcall GetText(FXMLNode* node, wchar_t** text);
    virtual HRESULT __stdcall GetChildCount(FXMLNode* node, unsigned long* count);
    // index must be below GetChildCount. GUN_E_XML_BADINDEX when it is not, but a node without
    // children is then read through a null pointer.
    virtual HRESULT __stdcall GetChild(FXMLNode* node, unsigned long index, FXMLNode** child);
    // The first child with this name, without regard to case. GUN_E_XML_NOTFOUND without one.
    virtual HRESULT __stdcall GetChildByName(FXMLNode* node, const char* name, FXMLNode** child);
    // With a null buffer only *length is computed.
    virtual HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length);

    // The document owns text from now on.
    static HRESULT __stdcall SetText(CXmlDocument* document, wchar_t* text);
    // Adds an element below the current one and makes it the current one.
    static HRESULT __stdcall OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                         char** names, wchar_t** values);
    // Makes the parent the current element.
    static HRESULT __stdcall CloseElement(CXmlDocument* document);
    // Sets the text of the current element.
    static HRESULT __stdcall SetNodeText(CXmlDocument* document, wchar_t* text);

private:
    FXMLNode* m_Root;
    FXMLNode* m_Current;   // the open element while parsing
    wchar_t* m_TextBuffer; // the received text; owned

    // Frees node, its siblings and everything below them.
    static void __stdcall FreeTree(CXmlDocument* document, FXMLNode* node);
    // Adds a node as the root (parent null) or as the last child of parent. On E_INVALIDARG the
    // two arrays are freed.
    static HRESULT __stdcall AddNode(CXmlDocument* document, FXMLNode** node, FXMLNode* parent, char* name,
                                     unsigned long attrCount, char** names, wchar_t** values);
    // In characters, for node and its following siblings.
    static int __stdcall MeasureNode(CXmlDocument* document, FXMLNode* node);
    // Writes node and its following siblings.
    static HRESULT __stdcall WriteNode(CXmlDocument* document, FXMLNode* node, wchar_t* buffer, int maxChars,
                                       int* length);
};

// document can be null. Always S_OK.
HRESULT __stdcall GunXMLRelease(CXmlDocument* document);
