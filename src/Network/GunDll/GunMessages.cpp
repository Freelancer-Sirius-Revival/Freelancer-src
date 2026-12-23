// The base classes of the messages, the conversion to text and the generic messages. The other
// classes are in GunConnectMessages.cpp and GunHostMessages.cpp.
//
// Retail: gundll.dll, the message base classes.

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Constants and helpers local to this file.
namespace
{
    // The longest text of a message in characters.
    const size_t MESSAGE_MAX_CHARS = 0xffff;

    const char* ElementOf(unsigned long type)
    {
        const GunMessageClass* const gunMessageClass = GunFindMessageClass(type);
        return gunMessageClass != nullptr ? gunMessageClass->Element : "";
    }
} // namespace

// Base classes

// Retail: 0x1001c3f0
CGunMessage::CGunMessage(unsigned long typeIn)
{
    m_Ready = 0;
    m_Type = typeIn;
    m_Document = nullptr;
    m_Text = nullptr;
    m_TextCapacity = 0;
    m_TextLength = 0;
}

// Retail: 0x1001c3a0
CGunMessage::CGunMessage(unsigned long typeIn, CXmlDocument* documentIn)
{
    m_Type = typeIn;
    m_Ready = 0;
    m_Document = documentIn;
    m_Text = nullptr;
    m_TextCapacity = 0;
    m_TextLength = 0;
}

// Retail: 0x1001c420
CGunMessage::~CGunMessage()
{
    if (m_Document != nullptr)
        GunXMLRelease(m_Document);
    if (m_Text != nullptr)
        GunFree(m_Text);
}

// The derived classes read their fields afterwards.
// Retail: 0x1001c460
HRESULT __stdcall CGunMessage::Parse()
{
    m_Ready = 1;
    return S_OK;
}

// Retail: 0x1001c490
HRESULT __stdcall CGunMessage::Render()
{
    std::wstring text;
    if (m_Document != nullptr)
        m_Document->Serialize(text);
    else
        Serialize(text);
    if (text.size() > MESSAGE_MAX_CHARS)
        return GUN_E_STRINGTOOLONG;
    int length = 0;
    const HRESULT result = GunWideToUTF8Alloc(text.c_str(), &m_Text, &length);
    if (result < 0)
        return result;
    m_TextCapacity = length;
    m_TextLength = length;
    return S_OK;
}

// The text is kept, also when the buffer is too small.
// Retail: 0x1001c600
HRESULT __stdcall CGunMessage::GetBytes(char* buffer, unsigned long size, unsigned long* length)
{
    HRESULT result = S_OK;
    if (m_Ready == 0)
        return GUN_E_NOTINITIALIZED;
    if (m_Text == nullptr)
    {
        result = Render();
        if (result < 0)
            return result;
    }
    if (size < m_TextLength)
        return GUN_E_BUFFERTOOSMALL;
    memcpy(buffer, m_Text, m_TextLength);
    *length = m_TextLength;
    return result;
}

// Retail: 0x1001c9a0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn)
    : CGunMessage(typeIn)
{
}

// Retail: 0x1001c9e0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
}

// Retail: 0x1001ca00
CGunMessageEvent::~CGunMessageEvent()
{
}

// Retail: 0x1001ca20
HRESULT __stdcall CGunMessageEvent::Parse()
{
    return CGunMessage::Parse();
}

// Retail: 0x1001c6e0
CGunMessageCx::CGunMessageCx(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
}

// Retail: 0x1001c720
CGunMessageCx::CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
}

// Retail: 0x1001c750
CGunMessageCx::~CGunMessageCx()
{
}

// Retail: 0x1001c770
HRESULT __stdcall CGunMessageCx::Parse()
{
    const HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    return GetDocument()->GetAttrHex(ROOT_NODE, GUN_ATTR_CX, &m_Cx);
}

// Retail: 0x1001c760
HRESULT __stdcall CGunMessageCx::SetCx(unsigned long cxIn)
{
    m_Cx = cxIn;
    return S_OK;
}

// Retail: 0x1001c7a0
void __stdcall CGunMessageCx::WriteCxOpenTag(std::wstring& out, const char* name)
{
    GunXMLAppendOpen(out, name);
    GunXMLAppend(out, L"%hs=\"0x%x\" ", GUN_ATTR_CX, m_Cx);
}

// Retail: 0x1001c820
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// Retail: 0x1001c870
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// Retail: 0x1001c8a0
CGunMessageCxHr::~CGunMessageCxHr()
{
}

// Retail: 0x1001c8d0
HRESULT __stdcall CGunMessageCxHr::Parse()
{
    HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrHex(ROOT_NODE, GUN_ATTR_CX, &m_Cx);
    if (result < 0)
        return result;
    return GetDocument()->GetAttrHex2(ROOT_NODE, GUN_ATTR_HR, &m_HR);
}

// Retail: 0x1001c8b0
HRESULT __stdcall CGunMessageCxHr::SetCxHr(unsigned long cxIn, HRESULT hrIn)
{
    m_Cx = cxIn;
    m_HR = hrIn;
    return S_OK;
}

// Retail: 0x1001c920
void __stdcall CGunMessageCxHr::WriteCxHrOpenTag(std::wstring& out, const char* name)
{
    GunXMLAppendOpen(out, name);
    GunXMLAppend(out, L"%hs=\"0x%x\" %hs=\"0x%x\" ", GUN_ATTR_CX, m_Cx, GUN_ATTR_HR, m_HR);
}

// Generic messages. Parse and Serialize know only the header; Render writes the whole received
// document.

CGunGenericEventMsg::CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageEvent(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericEventMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

void __stdcall CGunGenericEventMsg::Serialize(std::wstring& out)
{
    GunXMLAppendOpen(out, ElementOf(GetType()));
    out += XML_EMPTY_END;
}

CGunGenericCxMsg::CGunGenericCxMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageCx(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericCxMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCx::Parse();
}

void __stdcall CGunGenericCxMsg::Serialize(std::wstring& out)
{
    WriteCxOpenTag(out, ElementOf(GetType()));
    out += XML_EMPTY_END;
}

CGunGenericCxHrMsg::CGunGenericCxHrMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageCxHr(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericCxHrMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

void __stdcall CGunGenericCxHrMsg::Serialize(std::wstring& out)
{
    WriteCxHrOpenTag(out, ElementOf(GetType()));
    out += XML_EMPTY_END;
}
