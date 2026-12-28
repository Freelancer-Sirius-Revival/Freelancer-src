// The messages of gundll.dll: the base classes for the three kinds of header, the classes that
// Freelancer uses and generic messages for all other types.
//
// A message is made locally (constructor, then Init) or from a received document (constructor,
// then Parse). The texts of a received message point into its document; a local one has copies.
//
// Retail: gundll.dll, the message base classes and the message classes.

#pragma once

#include "GunMessageFields.h"
#include "GunMessageTable.h"
#include "GunDll/GunDll.h"
#include "GunDll/Protocol.h"

#include <windows.h>

#include <cstddef>
#include <string>

class CXmlDocument;
struct FXMLNode;

// Stands for the root element.
inline FXMLNode* const ROOT_NODE = nullptr;

// The result of reading an attribute or a child that the message may leave out. The value then keeps
// its start value.
inline HRESULT GunOptional(HRESULT result)
{
    return result == GUN_E_ATTRIBUTENOTFOUND ? S_OK : result;
}

class CGunMessage
{
public:
    // For a local message.
    explicit CGunMessage(unsigned long typeIn);
    // For a received message. The message owns the document.
    CGunMessage(unsigned long typeIn, CXmlDocument* documentIn);

    // Appends the element to out.
    virtual void __stdcall Serialize(std::wstring& out) = 0;
    virtual ~CGunMessage();
    virtual HRESULT __stdcall Parse();

    // Keeps the message as UTF-8 text. A received message is written from its document.
    // GUN_E_STRINGTOOLONG for a text of more than 0xffff characters.
    HRESULT __stdcall Render();
    // Copies the UTF-8 text with its terminator; size and *length are in bytes.
    // GUN_E_NOTINITIALIZED before the message is ready.
    HRESULT __stdcall GetBytes(char* buffer, unsigned long size, unsigned long* length);

    bool IsReady() const { return m_Ready; }
    unsigned long GetType() const { return m_Type; }
    CXmlDocument* GetDocument() const { return m_Document; }

    struct LayoutCheck;

protected:
    bool m_Ready = false;

private:
    unsigned long m_Type;
    CXmlDocument* m_Document = nullptr; // null for a local message
    char* m_Text = nullptr;             // UTF-8, made by Render
    unsigned long m_TextCapacity = 0;   // in bytes
    unsigned long m_TextLength = 0;     // in bytes, with the terminator
};

// A message without a header.
class CGunMessageEvent : public CGunMessage
{
public:
    explicit CGunMessageEvent(unsigned long typeIn);
    CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageEvent() override;
    HRESULT __stdcall Parse() override;
};

// A message with the header attribute Cx.
class CGunMessageCx : public CGunMessage
{
public:
    explicit CGunMessageCx(unsigned long typeIn);
    CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageCx() override;
    // Cx is required.
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall SetCx(unsigned long cxIn);
    // "<Name Cx="0x%x" "
    void __stdcall WriteCxOpenTag(std::wstring& out, const char* name);

private:
    unsigned long m_Cx;
};

// A message with the header attributes Cx and HR.
class CGunMessageCxHr : public CGunMessage
{
public:
    explicit CGunMessageCxHr(unsigned long typeIn);
    CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageCxHr() override;
    // Cx and HR are required.
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall SetCxHr(unsigned long cxIn, HRESULT hrIn);
    // "<Name Cx="0x%x" HR="0x%x" "
    void __stdcall WriteCxHrOpenTag(std::wstring& out, const char* name);

    unsigned long GetCx() const { return m_Cx; }
    HRESULT GetHR() const { return m_HR; }

    struct LayoutCheck;

private:
    unsigned long m_Cx;
    HRESULT m_HR;
};

// <Connect Cx="0x%x" ProtoVer="%ls" />
class CGunConnectMsg : public CGunMessageCx
{
public:
    CGunConnectMsg();
    explicit CGunConnectMsg(CXmlDocument* documentIn);
    ~CGunConnectMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies the text.
    HRESULT __stdcall Init(unsigned long cxIn, const wchar_t* protoVerIn);

private:
    wchar_t* m_ProtoVer = nullptr;
};

// <ConInfo Cx="0x%x" Locale="%d" AppGuid="%ls" ><CdKey Val=""/><Random Val=""/></ConInfo>
class CGunConInfoMsg : public CGunMessageCx
{
public:
    CGunConInfoMsg();
    explicit CGunConInfoMsg(CXmlDocument* documentIn);
    ~CGunConInfoMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies the blobs and the text.
    HRESULT __stdcall Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn, const wchar_t* appGUIDIn,
                           const GunBlob* randomIn);

private:
    int m_Locale = 0;
    GunBlob* m_CDKey = nullptr;
    wchar_t* m_AppGUID = nullptr;
    GunBlob* m_Random = nullptr;
};

// <ConnectRes Cx="0x%x" HR="0x%x" Random="%d" ><RSAKey Val=""/></ConnectRes>
class CGunConnectResMsg : public CGunMessageCxHr
{
public:
    CGunConnectResMsg();
    explicit CGunConnectResMsg(CXmlDocument* documentIn);
    ~CGunConnectResMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies the key.
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn);

    int GetRandom() const { return m_Random; }
    GunBlob* GetRsaKey() const { return m_RsaKey; }

private:
    int m_Random = 0;
    GunBlob* m_RsaKey = nullptr;
};

// <ConInfoRes Cx="0x%x" HR="0x%x" Time="%d" />
class CGunConInfoResMsg : public CGunMessageCxHr
{
public:
    CGunConInfoResMsg();
    explicit CGunConInfoResMsg(CXmlDocument* documentIn);
    ~CGunConInfoResMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int timeIn);

    int GetTime() const { return m_Time; }

private:
    int m_Time = 0;
};

// <ConnectEv Time="%d" />
class CGunConnectEvMsg : public CGunMessageEvent
{
public:
    CGunConnectEvMsg();
    explicit CGunConnectEvMsg(CXmlDocument* documentIn);
    ~CGunConnectEvMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused, int timeIn);

private:
    int m_Time = 0;
};

// <DisconnectEv />
class CGunDisconnectEvMsg : public CGunMessageEvent
{
public:
    CGunDisconnectEvMsg();
    explicit CGunDisconnectEvMsg(CXmlDocument* documentIn);
    ~CGunDisconnectEvMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused);
};

// <ConnectFailedEv />
class CGunConnectFailedEvMsg : public CGunMessageEvent
{
public:
    CGunConnectFailedEvMsg();
    explicit CGunConnectFailedEvMsg(CXmlDocument* documentIn);
    ~CGunConnectFailedEvMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused);
};

// <HostData Cx="0x%x" ><HostData >...</HostData> </HostData>
class CGunHostDataMsg : public CGunMessageCx
{
public:
    CGunHostDataMsg();
    explicit CGunHostDataMsg(CXmlDocument* documentIn);
    ~CGunHostDataMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies data.
    HRESULT __stdcall Init(unsigned long cxIn, const GunHostData* data);

private:
    GunHostData* m_HostData = nullptr;
};

// <HostDataRes Cx="0x%x" HR="0x%x" />
class CGunHostDataResMsg : public CGunMessageCxHr
{
public:
    CGunHostDataResMsg();
    explicit CGunHostDataResMsg(CXmlDocument* documentIn);
    ~CGunHostDataResMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn);
};

// <Page Cx="0x%x" Vid="%d" PageNo="%d" Num="%d" Str="%ls" />
class CGunPageMsg : public CGunMessageCx
{
public:
    CGunPageMsg();
    explicit CGunPageMsg(CXmlDocument* documentIn);
    ~CGunPageMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies the text.
    HRESULT __stdcall Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn);

private:
    int m_Vid = 0;
    int m_PageNo = 0;
    int m_Num = 0;
    wchar_t* m_Str = nullptr;
};

// <PageRes Cx="0x%x" HR="0x%x" Cnt="%d" Vid="%d" VIdx="%d" VTotal="%d" ><Row A=""...
// />...</PageRes>
class CGunPageResMsg : public CGunMessageCxHr
{
public:
    CGunPageResMsg();
    explicit CGunPageResMsg(CXmlDocument* documentIn);
    ~CGunPageResMsg() override;
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;
    // Copies the rows.
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, unsigned long rowCountIn, GunRow* const* rowsIn,
                           int vidIn, int vIdxIn, int vTotalIn);

    struct LayoutCheck;

private:
    // Vid, VIdx and VTotal; each can be missing. On a failure the members keep their values.
    HRESULT ParseView();

    unsigned long m_RowCount = 0;
    GunRow** m_Rows = nullptr;
    int m_Vid = 0;
    int m_VIdx = 0;
    int m_VTotal = 0;
};

// The game reads the messages through the structures of GunDll.h, so the offsets must agree.
struct CGunMessage::LayoutCheck
{
    static_assert(offsetof(CGunMessage, m_Ready) == offsetof(Gun2::GUNMessage, Ready), "message ready flag");
    static_assert(offsetof(CGunMessage, m_Type) == offsetof(Gun2::GUNMessage, Type), "message type");
};
struct CGunMessageCxHr::LayoutCheck
{
    static_assert(offsetof(CGunMessageCxHr, m_Cx) == offsetof(Gun2::GUNResponse, Cx) &&
                      offsetof(CGunMessageCxHr, m_HR) == offsetof(Gun2::GUNResponse, Hr),
                  "response header");
};
struct CGunPageResMsg::LayoutCheck
{
    static_assert(offsetof(CGunPageResMsg, m_RowCount) == offsetof(Gun2::GUNPageRes, RowCount) &&
                      offsetof(CGunPageResMsg, m_Rows) == offsetof(Gun2::GUNPageRes, Rows),
                  "page rows");
    static_assert(offsetof(CGunPageResMsg, m_Vid) == offsetof(Gun2::GUNPageRes, ViewID) &&
                      offsetof(CGunPageResMsg, m_VTotal) == offsetof(Gun2::GUNPageRes, ViewTotal) &&
                      sizeof(CGunPageResMsg) == sizeof(Gun2::GUNPageRes),
                  "page header");
};
static_assert(offsetof(GunRow, ColumnCount) == offsetof(Gun2::GUNServerRow, ColumnCount) &&
                  offsetof(GunRow, Columns) == offsetof(Gun2::GUNServerRow, RowID),
              "row block");

// Decomp-only: a received message of a type that Freelancer does not use. It has the type and the
// header; everything behind the header is 0. Serialize writes only the header.
class CGunGenericEventMsg : public CGunMessageEvent
{
public:
    CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn);
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[8];       // 0
};

class CGunGenericCxMsg : public CGunMessageCx
{
public:
    CGunGenericCxMsg(unsigned long typeIn, CXmlDocument* documentIn);
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[7];       // 0
};

class CGunGenericCxHrMsg : public CGunMessageCxHr
{
public:
    CGunGenericCxHrMsg(unsigned long typeIn, CXmlDocument* documentIn);
    void __stdcall Serialize(std::wstring& out) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[6];       // 0
};

