// The messages of the host session and of the server list: HostData, HostDataRes, Page and
// PageRes.
//
// Retail: gundll.dll, the host table and server list message classes.

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

// Constants local to this file.
namespace
{
    const char ELEMENT_HOST_DATA[] = "HostData";
    const char ELEMENT_HOST_DATA_RES[] = "HostDataRes";
    const char ELEMENT_PAGE[] = "Page";
    const char ELEMENT_PAGE_RES[] = "PageRes";
} // namespace

// HostData and HostDataRes

// Retail: 0x10019250
CGunHostDataMsg::CGunHostDataMsg()
    : CGunMessageCx(GUN_TYPE_HOST_DATA)
{
    m_HostData = nullptr;
}

// Retail: 0x10019290
CGunHostDataMsg::CGunHostDataMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_HOST_DATA, documentIn)
{
    m_HostData = nullptr;
}

// Retail: 0x100193e0
CGunHostDataMsg::~CGunHostDataMsg()
{
    GunFreeHostData(GetDocument() != nullptr, m_HostData);
}

// Retail: 0x100192c0
HRESULT __stdcall CGunHostDataMsg::Init(unsigned long cxIn, const GunHostData* data)
{
    GunHostData* copy = nullptr;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCx(cxIn);
    if (result >= 0)
    {
        result = GunCopyHostData(&copy, data);
        if (result >= 0)
        {
            m_HostData = copy;
            m_Ready = 1;
            return result;
        }
    }
    if (copy != nullptr)
        GunFreeHostData(GetDocument() != nullptr, copy);
    return result;
}

// Retail: 0x10019340
HRESULT __stdcall CGunHostDataMsg::Parse()
{
    GunHostData* value = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = GunReadHostData(GetDocument(), ROOT_NODE, GUN_ATTR_HOST_DATA, &value);
        if (result == GUN_E_ATTRIBUTENOTFOUND)
        {
            m_HostData = value;
            return S_OK;
        }
        if (result >= 0)
        {
            m_HostData = value;
            return result;
        }
    }
    if (value != nullptr)
        GunFreeHostData(GetDocument() != nullptr, value);
    return result;
}

// Retail: 0x10019440
void __stdcall CGunHostDataMsg::Serialize(std::wstring& out)
{
    WriteCxOpenTag(out, ELEMENT_HOST_DATA);
    out += XML_TAG_END;
    GunWriteHostData(out, GUN_ATTR_HOST_DATA, m_HostData);
    GunXMLAppendClose(out, ELEMENT_HOST_DATA);
}

// Retail: 0x100194f0
CGunHostDataResMsg::CGunHostDataResMsg()
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES)
{
}

// Retail: 0x10019530
CGunHostDataResMsg::CGunHostDataResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES, documentIn)
{
}

// Retail: 0x100195b0
CGunHostDataResMsg::~CGunHostDataResMsg()
{
}

// Retail: 0x10019550
HRESULT __stdcall CGunHostDataResMsg::Init(unsigned long cxIn, HRESULT hrIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// Retail: 0x10019590
HRESULT __stdcall CGunHostDataResMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

// Retail: 0x100195c0
void __stdcall CGunHostDataResMsg::Serialize(std::wstring& out)
{
    WriteCxHrOpenTag(out, ELEMENT_HOST_DATA_RES);
    out += XML_EMPTY_END;
}

// Page and PageRes

// Retail: 0x10019900
CGunPageMsg::CGunPageMsg()
    : CGunMessageCx(GUN_TYPE_PAGE)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// Retail: 0x10019950
CGunPageMsg::CGunPageMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_PAGE, documentIn)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// Retail: 0x10019b20
CGunPageMsg::~CGunPageMsg()
{
    if (GetDocument() == nullptr)
        GunFree(m_Str);
}

// Retail: 0x10019980
HRESULT __stdcall CGunPageMsg::Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCx(cxIn);
    if (result < 0)
        return result;
    wchar_t* const copy = GunStrDupW(strIn);
    if (copy == nullptr && strIn != nullptr)
        return E_OUTOFMEMORY;
    m_Vid = vidIn;
    m_PageNo = pageNoIn;
    m_Str = copy;
    m_Ready = 1;
    m_Num = numIn;
    return S_OK;
}

// Numbers that are missing are 0. Str points into the document.
// Retail: 0x100199f0
HRESULT __stdcall CGunPageMsg::Parse()
{
    int vidValue = 0;
    int pageValue = 0;
    int numValue = 0;
    wchar_t* strValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_VID, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        return result;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_PAGE_NO, &pageValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        return result;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_NUM, &numValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        return result;
    result = GetDocument()->GetAttr(ROOT_NODE, GUN_ATTR_STR, &strValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        return result;
    m_Vid = vidValue;
    m_Str = strValue;
    m_PageNo = pageValue;
    m_Num = numValue;
    return result;
}

// Retail: 0x10019b80
void __stdcall CGunPageMsg::Serialize(std::wstring& out)
{
    WriteCxOpenTag(out, ELEMENT_PAGE);
    GunXMLAppendAttr(out, GUN_ATTR_VID, m_Vid);
    GunXMLAppendAttr(out, GUN_ATTR_PAGE_NO, m_PageNo);
    GunXMLAppendAttr(out, GUN_ATTR_NUM, m_Num);
    GunXMLAppendAttr(out, GUN_ATTR_STR, m_Str);
    out += XML_EMPTY_END;
}

// Retail: 0x1001a520
CGunPageResMsg::CGunPageResMsg()
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// Retail: 0x1001a570
CGunPageResMsg::CGunPageResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES, documentIn)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// Retail: 0x1001a790
CGunPageResMsg::~CGunPageResMsg()
{
    GunFreeRowList(GetDocument() != nullptr, m_Rows, m_RowCount);
}

// Retail: 0x1001a5a0
HRESULT __stdcall CGunPageResMsg::Init(unsigned long cxIn, HRESULT hrIn, unsigned long rowCountIn,
                                       GunRow* const* rowsIn, int vidIn, int vIdxIn, int vTotalIn)
{
    GunRow** copy = nullptr;
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        result = GunCopyRowList(&copy, rowsIn, rowCountIn);
        if (result >= 0)
        {
            m_Rows = copy;
            m_VIdx = vIdxIn;
            m_RowCount = rowCountIn;
            m_Ready = 1;
            m_Vid = vidIn;
            m_VTotal = vTotalIn;
            return result;
        }
    }
    if (copy != nullptr)
        GunFreeRowList(GetDocument() != nullptr, copy, rowCountIn);
    return result;
}

// The rows are counted; the attribute Cnt is ignored.
// Retail: 0x1001a640
HRESULT __stdcall CGunPageResMsg::Parse()
{
    GunRow** rowsValue = nullptr;
    unsigned long countValue = 0;
    int vidValue = 0;
    int vIdxValue = 0;
    int vTotalValue = 0;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = GunReadRowList(GetDocument(), ROOT_NODE, GUN_ATTR_ROW, &rowsValue, &countValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_VID, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_V_IDX, &vIdxValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(ROOT_NODE, GUN_ATTR_V_TOTAL, &vTotalValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_RowCount = countValue;
    m_Rows = rowsValue;
    m_VIdx = vIdxValue;
    m_Vid = vidValue;
    m_VTotal = vTotalValue;
    return result;

Failed:
    if (rowsValue != nullptr)
        GunFreeRowList(GetDocument() != nullptr, rowsValue, countValue);
    return result;
}

// Retail: 0x1001a7f0
void __stdcall CGunPageResMsg::Serialize(std::wstring& out)
{
    WriteCxHrOpenTag(out, ELEMENT_PAGE_RES);
    GunXMLAppendAttr(out, GUN_ATTR_CNT, (int)m_RowCount);
    GunXMLAppendAttr(out, GUN_ATTR_VID, m_Vid);
    GunXMLAppendAttr(out, GUN_ATTR_V_IDX, m_VIdx);
    GunXMLAppendAttr(out, GUN_ATTR_V_TOTAL, m_VTotal);
    out += XML_TAG_END;
    GunWriteRowList(out, GUN_ATTR_ROW, m_Rows, m_RowCount);
    GunXMLAppendClose(out, ELEMENT_PAGE_RES);
}
