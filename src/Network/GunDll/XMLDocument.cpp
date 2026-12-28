// The document of the XML reader: the element tree, the functions that read it and the tree
// writer.
//
// Retail: gundll.dll, the XML document.

#include "XMLDocument.h"

#include "Text.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <new>
#include <utility>

// Retail: 0x1001d130
XMLNode::~XMLNode()
{
    XMLNode* child = FirstChild;
    while (child != nullptr)
    {
        XMLNode* const next = child->Next;
        delete child;
        child = next;
    }
}

// Retail: 0x1001d260
char* CXMLDocument::GetName(const XMLNode* node) const
{
    return NodeOrRoot(node)->Name;
}

// Retail: 0x1001d590
unsigned long CXMLDocument::GetAttrCount(const XMLNode* node) const
{
    return NodeOrRoot(node)->AttrCount;
}

// Retail: 0x1001d5c0
HRESULT CXMLDocument::GetAttrAt(const XMLNode* node, unsigned long index, char** name, wchar_t** value) const
{
    node = NodeOrRoot(node);
    if (index >= node->AttrCount)
        return GUN_E_XML_BADINDEX;
    *name = node->Names[index];
    *value = node->Values[index];
    return S_OK;
}

// Retail: 0x1001d2a0
HRESULT CXMLDocument::GetAttr(const XMLNode* node, const char* name, wchar_t** value) const
{
    node = NodeOrRoot(node);
    for (unsigned long index = 0; index < node->AttrCount; ++index)
    {
        if (GunStrICmp(name, node->Names[index]) == 0)
        {
            *value = node->Values[index];
            return S_OK;
        }
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// Retail: 0x1001d340
HRESULT CXMLDocument::GetAttrInt(const XMLNode* node, const char* name, int* value) const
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

// Retail: 0x1001d3c0
HRESULT CXMLDocument::GetAttrHex(const XMLNode* node, const char* name, unsigned long* value) const
{
    wchar_t* text;
    HRESULT result = GetAttr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseHexW(text, &number);
    if (result >= 0)
        *value = (unsigned long)number;
    return result;
}

// Retail: 0x1001d440
wchar_t* CXMLDocument::GetText(const XMLNode* node) const
{
    return NodeOrRoot(node)->Text;
}

// Retail: 0x1001d470
unsigned long CXMLDocument::GetChildCount(const XMLNode* node) const
{
    unsigned long count = 0;
    for (const XMLNode* child = NodeOrRoot(node)->FirstChild; child != nullptr; child = child->Next)
        ++count;
    return count;
}

// Retail: 0x1001d4c0
HRESULT CXMLDocument::GetChild(const XMLNode* node, unsigned long index, const XMLNode** child) const
{
    const XMLNode* found = NodeOrRoot(node)->FirstChild;
    for (unsigned long step = 0; found != nullptr && step < index; ++step)
        found = found->Next;
    if (found == nullptr)
        return GUN_E_XML_BADINDEX;
    *child = found;
    return S_OK;
}

// Retail: 0x1001d520
HRESULT CXMLDocument::GetChildByName(const XMLNode* node, const char* name, const XMLNode** child) const
{
    for (const XMLNode* found = NodeOrRoot(node)->FirstChild; found != nullptr; found = found->Next)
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
void CXMLDocument::Serialize(std::wstring& out) const
{
    WriteNodes(m_Root.get(), out);
}

// Retail: 0x1001d740
void CXMLDocument::WriteNodes(const XMLNode* node, std::wstring& out)
{
    for (; node != nullptr; node = node->Next)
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
            WriteNodes(node->FirstChild, out);
            GunXMLAppend(out, L"</%hs>", node->Name);
        }
    }
}

// Retail: 0x1001d970
void CXMLDocument::SetText(wchar_t* text)
{
    m_TextBuffer.reset(text);
}

// Children keep their order in the document.
// Retail: 0x1001da50
HRESULT CXMLDocument::OpenElement(char* name, unsigned long attrCount, GunBlockPtr<char*[]> names,
                                  GunBlockPtr<wchar_t*[]> values)
{
    XMLNode* const node = new (std::nothrow) XMLNode;
    if (node == nullptr)
        return E_OUTOFMEMORY;
    node->Name = name;
    node->AttrCount = attrCount;
    node->Names = std::move(names);
    node->Values = std::move(values);
    node->Parent = m_Current;
    if (m_Current != nullptr)
    {
        XMLNode** link = &m_Current->FirstChild;
        while (*link != nullptr)
            link = &(*link)->Next;
        *link = node;
    }
    else if (m_Root == nullptr)
    {
        m_Root.reset(node);
    }
    else
    {
        delete node;
        return E_INVALIDARG;
    }
    m_Current = node;
    return S_OK;
}

// Retail: 0x1001daa0
void CXMLDocument::CloseElement()
{
    m_Current = m_Current->Parent;
}

// Retail: 0x1001dac0
void CXMLDocument::SetNodeText(wchar_t* text)
{
    m_Current->Text = text;
}
