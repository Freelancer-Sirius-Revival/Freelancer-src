// The messages of the connection: Connect, ConInfo, ConnectRes, ConInfoRes and the events
// ConnectEv, DisconnectEv and ConnectFailedEv.
//
// Retail: gundll.dll, the connection's message classes.

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

// Constants local to this file.
namespace
{
    const char ELEMENT_CONNECT[] = "Connect";
    const char ELEMENT_CONNECT_RES[] = "ConnectRes";
    const char ELEMENT_CON_INFO[] = "ConInfo";
    const char ELEMENT_CON_INFO_RES[] = "ConInfoRes";
    const char ELEMENT_CONNECT_EV[] = "ConnectEv";
    const char ELEMENT_DISCONNECT_EV[] = "DisconnectEv";
    const char ELEMENT_CONNECT_FAILED_EV[] = "ConnectFailedEv";
} // namespace

// Connect

// Retail: 0x1000cba0
CGunConnectMsg::CGunConnectMsg()
    : CGunMessageCx(GUN_TYPE_CONNECT)
{
    m_ProtoVer = nullptr;
}

// Retail: 0x1000cbe0
CGunConnectMsg::CGunConnectMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CONNECT, documentIn)
{
    m_ProtoVer = nullptr;
}

// Retail: 0x1000cd00
CGunConnectMsg::~CGunConnectMsg()
{
    if (GetDocument() == nullptr)
        GunFree(m_ProtoVer);
}

// Retail: 0x1000cc10
HRESULT __stdcall CGunConnectMsg::Init(unsigned long cxIn, const wchar_t* protoVerIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCx(cxIn);
    if (result < 0)
        return result;
    wchar_t* const copy = GunStrDupW(protoVerIn);
    if (copy == nullptr && protoVerIn != nullptr)
        return E_OUTOFMEMORY;
    m_ProtoVer = copy;
    m_Ready = 1;
    return S_OK;
}

// Without ProtoVer the version is null. The text belongs to the document.
// Retail: 0x1000cc70
HRESULT __stdcall CGunConnectMsg::Parse()
{
    wchar_t* value = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = GetDocument()->GetAttr(ROOT_NODE, GUN_ATTR_PROTO_VER, &value);
        if (result == GUN_E_ATTRIBUTENOTFOUND)
        {
            m_ProtoVer = value;
            return S_OK;
        }
        if (result >= 0)
        {
            m_ProtoVer = value;
            return result;
        }
    }
    return result;
}

// Retail: 0x1000cd60
void __stdcall CGunConnectMsg::Serialize(std::wstring& out)
{
    WriteCxOpenTag(out, ELEMENT_CONNECT);
    GunXMLAppendAttr(out, GUN_ATTR_PROTO_VER, m_ProtoVer);
    out += XML_EMPTY_END;
}

// ConInfo

// Retail: 0x1000d110
CGunConInfoMsg::CGunConInfoMsg()
    : CGunMessageCx(GUN_TYPE_CON_INFO)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// Retail: 0x1000d160
CGunConInfoMsg::CGunConInfoMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CON_INFO, documentIn)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// Retail: 0x1000d3e0
CGunConInfoMsg::~CGunConInfoMsg()
{
    GunFreeBlob(GetDocument() != nullptr, m_CDKey);
    GunFreeBlob(GetDocument() != nullptr, m_Random);
    if (GetDocument() == nullptr)
        GunFree(m_AppGUID);
}

// Retail: 0x1000d190
HRESULT __stdcall CGunConInfoMsg::Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn,
                                       const wchar_t* appGUIDIn, const GunBlob* randomIn)
{
    GunBlob* keyCopy = nullptr;
    GunBlob* randomCopy = nullptr;
    wchar_t* guidCopy = nullptr;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCx(cxIn);
    if (result < 0)
        goto Failed;
    result = GunCopyBlob(&keyCopy, cdKeyIn);
    if (result < 0)
        goto Failed;
    guidCopy = GunStrDupW(appGUIDIn);
    if (guidCopy == nullptr && appGUIDIn != nullptr)
    {
        result = E_OUTOFMEMORY;
        goto Failed;
    }
    result = GunCopyBlob(&randomCopy, randomIn);
    if (result < 0)
        goto Failed;
    m_CDKey = keyCopy;
    m_AppGUID = guidCopy;
    m_Ready = 1;
    m_Locale = localeIn;
    m_Random = randomCopy;
    return result;

Failed:
    if (keyCopy != nullptr)
        GunFreeBlob(GetDocument() != nullptr, keyCopy);
    if (guidCopy != nullptr)
        GunFree(guidCopy);
    if (randomCopy != nullptr)
        GunFreeBlob(GetDocument() != nullptr, randomCopy);
    return result;
}

// AppGUID points into the document; the blobs belong to the message.
// Retail: 0x1000d280
HRESULT __stdcall CGunConInfoMsg::Parse()
{
    int localeValue = 0;
    GunBlob* keyValue = nullptr;
    wchar_t* guidValue = nullptr;
    GunBlob* randomValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_LOCALE, &localeValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), ROOT_NODE, GUN_ATTR_CD_KEY, &keyValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttr(ROOT_NODE, GUN_ATTR_APP_GUID, &guidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), ROOT_NODE, GUN_ATTR_RANDOM, &randomValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Locale = localeValue;
    m_Random = randomValue;
    m_CDKey = keyValue;
    m_AppGUID = guidValue;
    return result;

Failed:
    if (keyValue != nullptr)
        GunFreeBlob(GetDocument() != nullptr, keyValue);
    if (randomValue != nullptr)
        GunFreeBlob(GetDocument() != nullptr, randomValue);
    return result;
}

// Retail: 0x1000d470
void __stdcall CGunConInfoMsg::Serialize(std::wstring& out)
{
    WriteCxOpenTag(out, ELEMENT_CON_INFO);
    GunXMLAppendAttr(out, GUN_ATTR_LOCALE, m_Locale);
    GunXMLAppendAttr(out, GUN_ATTR_APP_GUID, m_AppGUID);
    out += XML_TAG_END;
    GunWriteBlob(out, GUN_ATTR_CD_KEY, m_CDKey);
    GunWriteBlob(out, GUN_ATTR_RANDOM, m_Random);
    GunXMLAppendClose(out, ELEMENT_CON_INFO);
}

// ConnectRes

// Retail: 0x1000ce10
CGunConnectResMsg::CGunConnectResMsg()
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// Retail: 0x1000ce50
CGunConnectResMsg::CGunConnectResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES, documentIn)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// Retail: 0x1000cff0
CGunConnectResMsg::~CGunConnectResMsg()
{
    GunFreeBlob(GetDocument() != nullptr, m_RsaKey);
}

// Retail: 0x1000ce80
HRESULT __stdcall CGunConnectResMsg::Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn)
{
    GunBlob* keyCopy = nullptr;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        result = GunCopyBlob(&keyCopy, rsaKeyIn);
        if (result >= 0)
        {
            m_Ready = 1;
            m_Random = randomIn;
            m_RsaKey = keyCopy;
            return result;
        }
    }
    if (keyCopy != nullptr)
        GunFreeBlob(GetDocument() != nullptr, keyCopy);
    return result;
}

// Retail: 0x1000cf10
HRESULT __stdcall CGunConnectResMsg::Parse()
{
    int randomValue = 0;
    GunBlob* keyValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_RANDOM, &randomValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), ROOT_NODE, GUN_ATTR_RSA_KEY, &keyValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Random = randomValue;
    m_RsaKey = keyValue;
    return result;

Failed:
    if (keyValue != nullptr)
        GunFreeBlob(GetDocument() != nullptr, keyValue);
    return result;
}

// Retail: 0x1000d050
void __stdcall CGunConnectResMsg::Serialize(std::wstring& out)
{
    WriteCxHrOpenTag(out, ELEMENT_CONNECT_RES);
    GunXMLAppendAttr(out, GUN_ATTR_RANDOM, m_Random);
    out += XML_TAG_END;
    GunWriteBlob(out, GUN_ATTR_RSA_KEY, m_RsaKey);
    GunXMLAppendClose(out, ELEMENT_CONNECT_RES);
}

// ConInfoRes

// Retail: 0x1000d5c0
CGunConInfoResMsg::CGunConInfoResMsg()
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES)
{
    m_Time = 0;
}

// Retail: 0x1000d600
CGunConInfoResMsg::CGunConInfoResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES, documentIn)
{
    m_Time = 0;
}

// Retail: 0x1000d6e0
CGunConInfoResMsg::~CGunConInfoResMsg()
{
}

// Retail: 0x1000d630
HRESULT __stdcall CGunConInfoResMsg::Init(unsigned long cxIn, HRESULT hrIn, int timeIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        m_Ready = 1;
        m_Time = timeIn;
    }
    return result;
}

// Without Time the time is 0.
// Retail: 0x1000d670
HRESULT __stdcall CGunConInfoResMsg::Parse()
{
    int value = 0;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_TIME, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// Retail: 0x1000d6f0
void __stdcall CGunConInfoResMsg::Serialize(std::wstring& out)
{
    WriteCxHrOpenTag(out, ELEMENT_CON_INFO_RES);
    GunXMLAppendAttr(out, GUN_ATTR_TIME, m_Time);
    out += XML_EMPTY_END;
}

// ConnectEv, DisconnectEv and ConnectFailedEv

// Retail: 0x1000d760
CGunConnectEvMsg::CGunConnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV)
{
    m_Time = 0;
}

// Retail: 0x1000d7a0
CGunConnectEvMsg::CGunConnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV, documentIn)
{
    m_Time = 0;
}

// Retail: 0x1000d880
CGunConnectEvMsg::~CGunConnectEvMsg()
{
}

// Retail: 0x1000d7d0
HRESULT __stdcall CGunConnectEvMsg::Init(unsigned long unused, int timeIn)
{
    (void)unused;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    m_Ready = 1;
    m_Time = timeIn;
    return S_OK;
}

// Retail: 0x1000d810
HRESULT __stdcall CGunConnectEvMsg::Parse()
{
    int value = 0;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageEvent::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_TIME, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// Retail: 0x1000d890
void __stdcall CGunConnectEvMsg::Serialize(std::wstring& out)
{
    GunXMLAppendOpen(out, ELEMENT_CONNECT_EV);
    GunXMLAppendAttr(out, GUN_ATTR_TIME, m_Time);
    out += XML_EMPTY_END;
}

// Retail: 0x1000d900
CGunDisconnectEvMsg::CGunDisconnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV)
{
}

// Retail: 0x1000d940
CGunDisconnectEvMsg::CGunDisconnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV, documentIn)
{
}

// Retail: 0x1000d9b0
CGunDisconnectEvMsg::~CGunDisconnectEvMsg()
{
}

// Retail: 0x1000d960
HRESULT __stdcall CGunDisconnectEvMsg::Init(unsigned long unused)
{
    (void)unused;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    m_Ready = 1;
    return S_OK;
}

// Retail: 0x1000d990
HRESULT __stdcall CGunDisconnectEvMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// Retail: 0x1000d9c0
void __stdcall CGunDisconnectEvMsg::Serialize(std::wstring& out)
{
    GunXMLAppendOpen(out, ELEMENT_DISCONNECT_EV);
    out += XML_EMPTY_END;
}

// Retail: 0x1000da30
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV)
{
}

// Retail: 0x1000da70
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV, documentIn)
{
}

// Retail: 0x1000dae0
CGunConnectFailedEvMsg::~CGunConnectFailedEvMsg()
{
}

// Retail: 0x1000da90
HRESULT __stdcall CGunConnectFailedEvMsg::Init(unsigned long unused)
{
    (void)unused;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    m_Ready = 1;
    return S_OK;
}

// Retail: 0x1000dac0
HRESULT __stdcall CGunConnectFailedEvMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// Retail: 0x1000daf0
void __stdcall CGunConnectFailedEvMsg::Serialize(std::wstring& out)
{
    GunXMLAppendOpen(out, ELEMENT_CONNECT_FAILED_EV);
    out += XML_EMPTY_END;
}
