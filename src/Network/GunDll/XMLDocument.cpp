// The document of the XML reader: the element tree, the functions that read it and the tree
// writer.
//
// Retail: gundll.dll, the XML document.

#include "XMLDocument.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

// Nodes and the document

// Retail: 0x1001d100
FXMLNode::FXMLNode(FXMLNode* parentIn)
{
    Name = nullptr;
    Text = nullptr;
    AttrCount = 0;
    Names = nullptr;
    Values = nullptr;
    Next = nullptr;
    FirstChild = nullptr;
    Magic = GUN_XML_NODE_MAGIC;
    Parent = parentIn;
}

// Retail: 0x1001d130
void FXMLNode::Free()
{
    Magic = GUN_XML_NODE_FREED;
    GunFree(Names);
    GunFree(Values);
}

// Retail: 0x1001d150
CXmlDocument::CXmlDocument()
{
    m_Root = nullptr;
    m_Current = nullptr;
    m_TextBuffer = nullptr;
}

// Retail: 0x1001d170
CXmlDocument::~CXmlDocument()
{
    GunFree(m_TextBuffer);
    if (m_Root == nullptr)
        return;

    if (m_Root->FirstChild != nullptr)
        FreeTree(this, m_Root->FirstChild);
    m_Root->Free();
    GunFree(m_Root);
}

// Retail: 0x1001cca0
HRESULT __stdcall GunXMLRelease(CXmlDocument* document)
{
    if (document != nullptr)
    {
        document->~CXmlDocument();
        GunFree(document);
    }
    return S_OK;
}

// Retail: 0x1001d210
void __stdcall CXmlDocument::FreeTree(CXmlDocument* document, FXMLNode* node)
{
    while (node != nullptr)
    {
        if (node->FirstChild != nullptr)
            FreeTree(document, node->FirstChild);
        FXMLNode* const next = node->Next;
        node->Free();
        GunFree(node);
        node = next;
    }
}

// Retail: 0x1001d260
HRESULT __stdcall CXmlDocument::GetName(const FXMLNode* node, char** name) const
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *name = node->Name;
    return S_OK;
}

// Retail: 0x1001d590
HRESULT __stdcall CXmlDocument::GetAttrCount(const FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *count = node->AttrCount;
    return S_OK;
}

// Retail: 0x1001d5c0
HRESULT __stdcall CXmlDocument::GetAttrAt(const FXMLNode* node, unsigned long index, char** name, wchar_t** value) const
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (index >= node->AttrCount)
        return GUN_E_XML_BADINDEX;
    *name = node->Names[index];
    *value = node->Values[index];
    return S_OK;
}

// Retail: 0x1001d290
HRESULT __stdcall CXmlDocument::GetAttrStr(const FXMLNode* node, const char* name, wchar_t** value)
{
    return GetAttr(node, name, value);
}

// Retail: 0x1001d2a0
HRESULT __stdcall CXmlDocument::GetAttr(const FXMLNode* node, const char* name, wchar_t** value)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (node->Names == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    for (unsigned long index = 0; index < node->AttrCount; ++index)
    {
        if (GunStrICmp(name, node->Names[index]) != 0)
            continue;

        wchar_t* const found = node->Values[index];
        if (found == nullptr)
            return GUN_E_ATTRIBUTENOTFOUND;
        *value = found;
        return S_OK;
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// Retail: 0x1001d340
HRESULT __stdcall CXmlDocument::GetAttrInt(const FXMLNode* node, const char* name, int* value)
{
    wchar_t* text;
    HRESULT result = GetAttr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseDecimalW(text, &number);
    if (result >= 0)
        *value = number;
    return result;
}

// guid is never written; only the result tells whether the text is a GUID.
// Retail: 0x1001d380
HRESULT __stdcall CXmlDocument::GetAttrGUID(const FXMLNode* node, const char* name, GUID* guid)
{
    (void)guid;
    wchar_t* text;
    HRESULT result = GetAttr(node, name, &text);
    if (result < 0)
        return result;
    GUID local;
    return CLSIDFromString(text, &local);
}

// Retail: 0x1001d3c0
HRESULT __stdcall CXmlDocument::GetAttrHex(const FXMLNode* node, const char* name, unsigned long* value)
{
    wchar_t* text;
    HRESULT result = GetAttrStr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseHexW(text, &number);
    if (result >= 0)
        *value = (unsigned long)number;
    return result;
}

// Retail: 0x1001d400
HRESULT __stdcall CXmlDocument::GetAttrHex2(const FXMLNode* node, const char* name, HRESULT* value)
{
    wchar_t* text;
    HRESULT result = GetAttrStr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseHexW(text, &number);
    if (result >= 0)
        *value = number;
    return result;
}

// Retail: 0x1001d440
HRESULT __stdcall CXmlDocument::GetText(const FXMLNode* node, wchar_t** text) const
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *text = node->Text;
    return S_OK;
}

// Retail: 0x1001d470
HRESULT __stdcall CXmlDocument::GetChildCount(const FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    unsigned long number = 0;
    for (const FXMLNode* child = node->FirstChild; child != nullptr; child = child->Next)
        ++number;
    *count = number;
    return S_OK;
}

// Retail: 0x1001d4c0
HRESULT __stdcall CXmlDocument::GetChild(const FXMLNode* node, unsigned long index, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    FXMLNode* found = node->FirstChild;
    for (unsigned long step = 0; step < index; ++step)
    {
        found = found->Next;
        if (found == nullptr)
            return GUN_E_XML_BADINDEX;
    }
    if (found == nullptr)
        return GUN_E_XML_BADINDEX;
    *child = found;
    return S_OK;
}

// Retail: 0x1001d520
HRESULT __stdcall CXmlDocument::GetChildByName(const FXMLNode* node, const char* name, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    for (FXMLNode* found = node->FirstChild; found != nullptr; found = found->Next)
    {
        if (GunStrICmp(name, found->Name) == 0)
        {
            *child = found;
            return S_OK;
        }
    }
    return GUN_E_XML_NOTFOUND;
}

// Retail: 0x1001d620
void __stdcall CXmlDocument::Serialize(std::wstring& out)
{
    WriteNode(m_Root, out);
}

// Retail: 0x1001d740
void CXmlDocument::WriteNode(const FXMLNode* node, std::wstring& out)
{
    GunXMLAppendOpen(out, node->Name);
    for (unsigned long index = 0; index < node->AttrCount; ++index)
        GunXMLAppendAttr(out, node->Names[index], node->Values[index]);
    if (node->FirstChild == nullptr)
    {
        out += XML_EMPTY_END;
    }
    else
    {
        out += XML_TAG_END;
        WriteNode(node->FirstChild, out);
        GunXMLAppend(out, L"</%hs>", node->Name);
    }
    if (node->Next != nullptr)
        WriteNode(node->Next, out);
}

// Retail: 0x1001d970
HRESULT __stdcall CXmlDocument::SetText(CXmlDocument* document, wchar_t* text)
{
    document->m_TextBuffer = text;
    return S_OK;
}

// Children keep their order in the document.
// Retail: 0x1001d980
HRESULT __stdcall CXmlDocument::AddNode(CXmlDocument* document, FXMLNode** nodeOut, FXMLNode* parent, char* name,
                                        unsigned long attrCount, char** names, wchar_t** values)
{
    FXMLNode* const node = new (std::nothrow) FXMLNode(parent);
    if (node == nullptr)
        return E_OUTOFMEMORY;
    node->Name = name;
    node->AttrCount = attrCount;
    node->Names = names;
    node->Values = values;
    if (document->m_Root == nullptr)
    {
        if (parent == nullptr)
        {
            document->m_Root = node;
            *nodeOut = node;
            return S_OK;
        }
    }
    else if (parent != nullptr)
    {
        if (parent->FirstChild == nullptr)
        {
            parent->FirstChild = node;
        }
        else
        {
            FXMLNode* last = parent->FirstChild;
            while (last->Next != nullptr)
                last = last->Next;
            last->Next = node;
        }
        *nodeOut = node;
        return S_OK;
    }
    // A second root element or a parent without a root. The reader accepts only one element, so
    // this does not happen.
    node->Free();
    GunFree(node);
    return E_INVALIDARG;
}

// Retail: 0x1001da50
HRESULT __stdcall CXmlDocument::OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                            char** names, wchar_t** values)
{
    FXMLNode* node = nullptr;
    const HRESULT result = AddNode(document, &node, document->m_Current, name, attrCount, names, values);
    if (result >= 0)
        document->m_Current = node;
    return result;
}

// Retail: 0x1001daa0
HRESULT __stdcall CXmlDocument::CloseElement(CXmlDocument* document)
{
    document->m_Current = document->m_Current->Parent;
    return S_OK;
}

// Retail: 0x1001dac0
HRESULT __stdcall CXmlDocument::SetNodeText(CXmlDocument* document, wchar_t* text)
{
    document->m_Current->Text = text;
    return S_OK;
}
