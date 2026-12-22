// Reading of RDLX, the XML form of a display list.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <vector>
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <comdef.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

// The names of the TRA attribute color.
struct RdlxNamedColor
{
    wchar_t const* Name;
    unsigned long Value; // COLORREF
};
// Types and helpers local to this file.
namespace
{
    int const RDLX_NAMED_COLOR_COUNT = 8;
    const RdlxNamedColor RDLX_NAMED_COLORS[RDLX_NAMED_COLOR_COUNT] = {
        {L"gray", 0x00808080},   {L"blue", 0x00E04848},  {L"green", 0x001DBF3B},
        {L"aqua", 0x00E0C387},   {L"red", 0x001D1DBF},    {L"fuchsia", 0x00C20088},
        {L"yellow", 0x0052EAF5}, {L"white", 0x00FFFFFF},
    };
    const unsigned int RDLX_DEFAULT_COLOR = 0x00FFFFFF;
    const int RDLX_HEX_COLOR_LENGTH = 7;


    // The interfaces of the MSXML SAX2 reader, because the toolchain has no sax2.h.
    const CLSID CLSID_SAXXMLReader_Rdlx =
        { 0x079aa557, 0x4a18, 0x424a, { 0x8e, 0xee, 0xe3, 0x9f, 0x0a, 0x8d, 0x41, 0xb9 } };
    const IID IID_ISAXXMLReader_Rdlx =
        { 0xa4f96ed0, 0xf829, 0x476e, { 0x81, 0xc0, 0xcd, 0xc7, 0xbd, 0x2a, 0x08, 0x02 } };

    struct ISAXAttributesRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE getLength(int* pnLength) = 0;
        virtual HRESULT STDMETHODCALLTYPE getURI(int nIndex, const wchar_t** ppwchUri, int* pcchUri) = 0;
        virtual HRESULT STDMETHODCALLTYPE getLocalName(int nIndex, const wchar_t** ppwchLocalName,
                                                       int* pcchLocalName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getQName(int nIndex, const wchar_t** ppwchQName, int* pcchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getName(int nIndex, const wchar_t** ppwchUri, int* pcchUri,
                                                  const wchar_t** ppwchLocalName, int* pcchLocalName,
                                                  const wchar_t** ppwchQName, int* pcchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getIndexFromName(const wchar_t* pwchUri, int cchUri,
                                                           const wchar_t* pwchLocalName, int cchLocalName,
                                                           int* pnIndex) = 0;
        virtual HRESULT STDMETHODCALLTYPE getIndexFromQName(const wchar_t* pwchQName, int cchQName,
                                                            int* pnIndex) = 0;
        virtual HRESULT STDMETHODCALLTYPE getType(int nIndex, const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getTypeFromName(const wchar_t* pwchUri, int cchUri,
                                                          const wchar_t* pwchLocalName, int cchLocalName,
                                                          const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getTypeFromQName(const wchar_t* pwchQName, int cchQName,
                                                           const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValue(int nIndex, const wchar_t** ppwchValue, int* pcchValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValueFromName(const wchar_t* pwchUri, int cchUri,
                                                           const wchar_t* pwchLocalName, int cchLocalName,
                                                           const wchar_t** ppwchValue, int* pcchValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValueFromQName(const wchar_t* pwchQName, int cchQName,
                                                            const wchar_t** ppwchValue, int* pcchValue) = 0;
    };

    struct ISAXContentHandlerRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE putDocumentLocator(IUnknown* pLocator) = 0;
        virtual HRESULT STDMETHODCALLTYPE startDocument() = 0;
        virtual HRESULT STDMETHODCALLTYPE endDocument() = 0;
        virtual HRESULT STDMETHODCALLTYPE startPrefixMapping(const wchar_t* pwchPrefix, int cchPrefix,
                                                              const wchar_t* pwchUri, int cchUri) = 0;
        virtual HRESULT STDMETHODCALLTYPE endPrefixMapping(const wchar_t* pwchPrefix, int cchPrefix) = 0;
        virtual HRESULT STDMETHODCALLTYPE startElement(const wchar_t* pwchNamespaceUri, int cchNamespaceUri,
                                                       const wchar_t* pwchLocalName, int cchLocalName,
                                                       const wchar_t* pwchQName, int cchQName,
                                                       ISAXAttributesRdlx* pAttributes) = 0;
        virtual HRESULT STDMETHODCALLTYPE endElement(const wchar_t* pwchNamespaceUri, int cchNamespaceUri,
                                                     const wchar_t* pwchLocalName, int cchLocalName,
                                                     const wchar_t* pwchQName, int cchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE characters(const wchar_t* pwchChars, int cchChars) = 0;
        virtual HRESULT STDMETHODCALLTYPE ignorableWhitespace(const wchar_t* pwchChars, int cchChars) = 0;
        virtual HRESULT STDMETHODCALLTYPE processingInstruction(const wchar_t* pwchTarget, int cchTarget,
                                                                 const wchar_t* pwchData, int cchData) = 0;
        virtual HRESULT STDMETHODCALLTYPE skippedEntity(const wchar_t* pwchName, int cchName) = 0;
    };

    // The types of unused handlers are given as IUnknown.
    struct ISAXXMLReaderRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE getFeature(const wchar_t* pwchName, VARIANT_BOOL* pvfValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE putFeature(const wchar_t* pwchName, VARIANT_BOOL vfValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getProperty(const wchar_t* pwchName, VARIANT* pvarValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE putProperty(const wchar_t* pwchName, VARIANT varValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getEntityResolver(IUnknown** ppResolver) = 0;
        virtual HRESULT STDMETHODCALLTYPE putEntityResolver(IUnknown* pResolver) = 0;
        virtual HRESULT STDMETHODCALLTYPE getContentHandler(ISAXContentHandlerRdlx** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putContentHandler(ISAXContentHandlerRdlx* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getDTDHandler(IUnknown** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putDTDHandler(IUnknown* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getErrorHandler(IUnknown** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putErrorHandler(IUnknown* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getBaseURL(const wchar_t** ppwchBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE putBaseURL(const wchar_t* pwchBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE getSecureBaseURL(const wchar_t** ppwchSecureBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE putSecureBaseURL(const wchar_t* pwchSecureBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE parse(VARIANT varInput) = 0;
        virtual HRESULT STDMETHODCALLTYPE parseURL(const wchar_t* pwchUrl) = 0;
    };
} // namespace

struct RdlxParseContext
{
    ISAXXMLReaderRdlx* Reader;    // owned
    RenderDisplayList* Rdl;
    // A TEXT tag has added its node and has not ended.
    bool TextNodeOpen;
};

// Helpers local to this file.
namespace
{
    // PUSH, POP and the other tags append one node each. RDL and unknown tags append nothing.
    void __cdecl ParseRdlxTag(RdlxParseContext& ctx, wchar_t const* tagName,
                              unsigned int tagNameLen, ISAXAttributesRdlx* attributes);

    void __cdecl ParseRdlxEndElement(RdlxParseContext& ctx, wchar_t const* tagName,
                                     unsigned int tagNameLen);

    void __cdecl ParseRdlxCharacters(RdlxParseContext& ctx, wchar_t const* text,
                                     unsigned int len);
} // namespace

namespace CmnText
{
    void RdlxAppendNode(RenderDisplayList& rdl, CRDLNode const& node)
    {
        CRDLNode* firstClone = node.Clone();
        InsertRdlCloneBefore(rdl, rdl.GetNodeList(), firstClone);
        delete firstClone;
    }
}

// Helpers local to this file.
namespace
{
    // 0 for any other character.
    // Retail: 0x0632bd10
    unsigned int RdlxHexNibble(wchar_t ch)
    {
        if (iswdigit(ch)) return (unsigned int)ch - L'0';
        if (ch >= L'A' && ch <= L'F') return (unsigned int)ch - L'A' + 10;
        if (ch >= L'a' && ch <= L'f') return (unsigned int)ch - L'a' + 10;
        return 0;
    }

    // Reads one character more than len, the closing quote. "0x" must be lower case.
    // Retail: 0x0632bd50
    unsigned long ParseRdlxNumber(wchar_t const* value, int len)
    {
        std::wstring temp(value, (std::wstring::size_type)len + 1);
        if (len > 2 && temp[0] == L'0' && temp[1] == L'x')
        {
            return wcstoul(temp.c_str(), nullptr, 16);
        }
        return (unsigned long)wcstol(temp.c_str(), nullptr, 10);
    }

    bool ParseRdlxBool(wchar_t const* value, int len)
    {
        if (wcsncmp(value, L"true", len) == 0)
        {
            return true;
        }
        if (wcsncmp(value, L"false", len) != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__,
                  "Invalid boolean in RDLX file. Assuming false.\n");
        }
        return false;
    }

    // "#RRGGBB", a name, or a number that is one more than the colour. White with a warning for
    // anything else.
    unsigned int ParseRdlxColor(wchar_t const* value, int len)
    {
        if (value[0] == L'#')
        {
            if (len != RDLX_HEX_COLOR_LENGTH)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      __FILE__, __LINE__,
                      "Invalid color name in RDLX file. Assuming white.\n");
                return RDLX_DEFAULT_COLOR;
            }

            // The two digits of each channel are swapped: #1F0000 gives red 0xF1.
            unsigned int r2 = RdlxHexNibble(value[2]);
            unsigned int r1 = RdlxHexNibble(value[1]);
            unsigned int g2 = RdlxHexNibble(value[4]);
            unsigned int g1 = RdlxHexNibble(value[3]);
            unsigned int b2 = RdlxHexNibble(value[6]);
            unsigned int b1 = RdlxHexNibble(value[5]);
            unsigned int swappedR = r2 * 0x10 + r1;
            unsigned int swappedG = g2 * 0x10 + g1;
            unsigned int swappedB = b2 * 0x10 + b1;
            return swappedR | (swappedG << 8) | (swappedB << 16);
        }

        if (iswdigit(value[0]))
        {
            return ParseRdlxNumber(value, len) - 1;
        }

        for (int index = 0; index < RDLX_NAMED_COLOR_COUNT; ++index)
        {
            if (wcsncmp(value, RDLX_NAMED_COLORS[index].Name, len) == 0)
            {
                return RDLX_NAMED_COLORS[index].Value;
            }
        }
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__,
              "Invalid color name in RDLX file. Assuming white.\n");
        return RDLX_DEFAULT_COLOR;
    }

    template <typename VisitorType>
    void ForEachAttribute(ISAXAttributesRdlx* attributes, VisitorType visit)
    {
        int attrCount = 0;
        attributes->getLength(&attrCount);
        for (int i = 0; i < attrCount; ++i)
        {
            wchar_t const* name = nullptr; int nameLen = 0;
            wchar_t const* value = nullptr; int valueLen = 0;
            attributes->getLocalName(i, &name, &nameLen);
            attributes->getValue(i, &value, &valueLen);
            visit(name, nameLen, value, valueLen);
        }
    }

    void ParseTraTag(RenderDisplayList* rdl, ISAXAttributesRdlx* attributes)
    {
        unsigned int mask = 0;    // the bits the node sets
        unsigned int defBits = 0; // those of them that come from the context
        unsigned int attrsIn = 0;
                                  // bold/italic/underline in bits 0-7)

        auto applyDefaultBit = [&](unsigned int bit)
        {
            mask |= bit;
            defBits |= bit;
        };

        ForEachAttribute(attributes, [&](wchar_t const* name, int nameLen, wchar_t const* value, int valueLen)
        {
            bool explicitValue = (wcsncmp(value, L"default", valueLen) != 0);

            auto applyStyleBit = [&](unsigned int bit)
            {
                if (!explicitValue)
                {
                    applyDefaultBit(bit);
                    return;
                }
                attrsIn = ParseRdlxBool(value, valueLen) ? (attrsIn | bit) : (attrsIn & ~bit);
                mask |= bit;
            };

            if (wcsncmp(name, L"mask", nameLen) == 0)
            {
                mask = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"def", nameLen) == 0)
            {
                defBits = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"data", nameLen) == 0)
            {
                attrsIn = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"color", nameLen) == 0)
            {
                if (explicitValue || value[0] == L'#')
                {
                    unsigned int const colorValue = ParseRdlxColor(value, valueLen);
                    attrsIn = (attrsIn & TEXT_ATTR_FONT_BYTE) | (colorValue << TEXT_ATTR_COLOR_SHIFT);
                    mask |= TEXT_ATTR_COLOR_MASK;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_COLOR_MASK);
                }
            }
            else if (wcsncmp(name, L"font", nameLen) == 0)
            {
                if (explicitValue)
                {
                    // The font number starts at 1. A number outside 1 to 32 wraps and does not
                    // reach the colour.
                    unsigned char const fontByte = (unsigned char)ParseRdlxNumber(value, valueLen);
                    unsigned char const oldByte0 = (unsigned char)(attrsIn & TEXT_ATTR_FONT_BYTE);
                    unsigned char const byte0 = (unsigned char)(
                        (unsigned char)((fontByte << TEXT_ATTR_FONT_SHIFT) - 1) ^
                        (~oldByte0 & TEXT_ATTR_STYLE_MASK));
                    attrsIn = (attrsIn & ~TEXT_ATTR_FONT_BYTE) | byte0;

                    mask |= TEXT_ATTR_FONT_MASK;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_FONT_MASK);
                }
            }
            else if (wcsncmp(name, L"bold", nameLen) == 0)
            {
                applyStyleBit(TEXT_ATTR_BOLD);
            }
            else if (wcsncmp(name, L"italic", nameLen) == 0)
            {
                applyStyleBit(TEXT_ATTR_ITALIC);
            }
            else if (wcsncmp(name, L"underline", nameLen) == 0)
            {
                applyStyleBit(TEXT_ATTR_UNDERLINE);
            }
        });

        TextRenderAttributes rawAttrs;
        rawAttrs.Packed = attrsIn;
        CTRANode temp(rawAttrs, mask, defBits);
        RdlxAppendNode(*rdl, temp);
    }

    void ParsePosTag(RenderDisplayList* rdl, ISAXAttributesRdlx* attributes)
    {
        CPositionNode temp;
        float posH = 0.0f, posV = 0.0f;
        ForEachAttribute(attributes, [&](wchar_t const* name, int nameLen, wchar_t const* value, int valueLen)
        {
            // Decimal only, unlike the other numbers.
            if (wcsncmp(name, L"v", nameLen) == 0)
            {
                posV = (float)wcstol(value, nullptr, 10);
            }
            else if (wcsncmp(name, L"h", nameLen) == 0)
            {
                posH = (float)wcstol(value, nullptr, 10);
            }
            else if (wcsncmp(name, L"relV", nameLen) == 0)
            {
                temp.SetRelV(ParseRdlxBool(value, valueLen));
            }
            else if (wcsncmp(name, L"relH", nameLen) == 0)
            {
                temp.SetRelH(ParseRdlxBool(value, valueLen));
            }
        });
        temp.SetPos(posH, posV);
        RdlxAppendNode(*rdl, temp);
    }

    void ParseStyleTag(RenderDisplayList* rdl, ISAXAttributesRdlx* attributes)
    {
        CStyleNode temp;
        unsigned short styleID = 0;
        ForEachAttribute(attributes, [&](wchar_t const* name, int nameLen, wchar_t const* value, int valueLen)
        {
            if (wcsncmp(name, L"id", nameLen) == 0)
            {
                styleID = (unsigned short)ParseRdlxNumber(value, valueLen);
            }
        });
        temp.SetStyleID(styleID);
        RdlxAppendNode(*rdl, temp);
    }

    // The first character counts: C centre, R right, anything else left.
    void ParseJustTag(RenderDisplayList* rdl, ISAXAttributesRdlx* attributes)
    {
        TextJustify mode = TEXT_JUSTIFY_LEFT;
        ForEachAttribute(attributes, [&](wchar_t const* name, int nameLen, wchar_t const* value, int valueLen)
        {
            (void)valueLen;
            if (wcsncmp(name, L"loc", nameLen) != 0)
                return;

            wchar_t c = value[0];
            if (c == L'C' || c == L'c') mode = TEXT_JUSTIFY_CENTER;
            else if (c == L'R' || c == L'r') mode = TEXT_JUSTIFY_RIGHT;
            else mode = TEXT_JUSTIFY_LEFT;
        });
        CJustifyNode temp(mode);
        RdlxAppendNode(*rdl, temp);
    }

    // Retail: 0x0632b020
    void __cdecl ParseRdlxTag(RdlxParseContext& ctx, wchar_t const* tagName, unsigned int tagNameLen,
                              ISAXAttributesRdlx* attributes)
    {
        if (wcsncmp(tagName, L"RDL", tagNameLen) == 0)
        {
            return;
        }

        RenderDisplayList* rdl = ctx.Rdl;

        if (wcsncmp(tagName, L"TRA", tagNameLen) == 0)
        {
            ParseTraTag(rdl, attributes);
            return;
        }

        if (wcsncmp(tagName, L"TEXT", tagNameLen) == 0)
        {
            if (!ctx.TextNodeOpen)
            {
                CTextNode temp;
                RdlxAppendNode(*rdl, temp);
                ctx.TextNodeOpen = true;
            }
            return;
        }

        if (wcsncmp(tagName, L"PARA", tagNameLen) == 0)
        {
            CParagraphNode temp;
            RdlxAppendNode(*rdl, temp);
            return;
        }

        if (wcsncmp(tagName, L"POS", tagNameLen) == 0)
        {
            ParsePosTag(rdl, attributes);
            return;
        }

        if (wcsncmp(tagName, L"STYLE", tagNameLen) == 0)
        {
            ParseStyleTag(rdl, attributes);
            return;
        }

        if (wcsncmp(tagName, L"JUST", tagNameLen) == 0)
        {
            ParseJustTag(rdl, attributes);
            return;
        }

        if (wcsncmp(tagName, L"PUSH", tagNameLen) == 0)
        {
            CAttribStackNode temp(CAttribStackNode::OP_PUSH);
            RdlxAppendNode(*rdl, temp);
            return;
        }

        if (wcsncmp(tagName, L"POP", tagNameLen) == 0)
        {
            CAttribStackNode temp(CAttribStackNode::OP_POP);
            RdlxAppendNode(*rdl, temp);
            return;
        }
    }

    // wcsncmp with tagNameLen also matches the start of a name, so RDL and TRA are tested first: a
    // tag "T" does not end the text.
    // Retail: 0x0632bdd0
    void __cdecl ParseRdlxEndElement(RdlxParseContext& ctx, wchar_t const* tagName, unsigned int tagNameLen)
    {
        if (wcsncmp(tagName, L"RDL", tagNameLen) == 0)
            return;
        if (wcsncmp(tagName, L"TRA", tagNameLen) == 0)
            return;
        if (wcsncmp(tagName, L"TEXT", tagNameLen) == 0)
        {
            ctx.TextNodeOpen = false;
        }
    }

    // Retail: 0x0632be60
    void __cdecl ParseRdlxCharacters(RdlxParseContext& ctx, wchar_t const* text, unsigned int len)
    {
        RenderDisplayList* rdl = ctx.Rdl;
        if (rdl->GetCount() == 0 || !ctx.TextNodeOpen)
        {
            return;
        }

        CRDLNode* lastNode = rdl->GetNodeList()->Prev->Node;

        CTextNode* asText = lastNode->operator CTextNode*();
        if (asText == nullptr)
        {
            return;
        }

        asText->AppendText(text, (int)len);
    }
} // namespace

CXMLReader::CXMLReader() {}

// Types and helpers local to this file.
namespace
{
    // Does nothing for any event. There is no reference count, because the object lives on the
    // stack.
    class CContentHandler : public ISAXContentHandlerRdlx  // retail: ContentHandler
    {
    public:
        virtual ~CContentHandler() {}

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return 0; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 0; }
        ULONG STDMETHODCALLTYPE Release() override { return 0; }
        HRESULT STDMETHODCALLTYPE putDocumentLocator(IUnknown*) override { return 0; }
        HRESULT STDMETHODCALLTYPE startDocument() override { return 0; }
        HRESULT STDMETHODCALLTYPE endDocument() override { return 0; }
        HRESULT STDMETHODCALLTYPE startPrefixMapping(const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE endPrefixMapping(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE startElement(const wchar_t*, int, const wchar_t*, int, const wchar_t*, int,
                                               ISAXAttributesRdlx*) override { return 0; }
        HRESULT STDMETHODCALLTYPE endElement(const wchar_t*, int, const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE characters(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE ignorableWhitespace(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE processingInstruction(const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE skippedEntity(const wchar_t*, int) override { return 0; }
    };

    class CRDLXParser : public CContentHandler  // retail: RDLXParser
    {
    private:
        friend class ::CXMLReader;

        RdlxParseContext m_Ctx;

    public:
        explicit CRDLXParser(RenderDisplayList& rdl)
        {
            m_Ctx.Reader = nullptr;
            m_Ctx.Rdl = &rdl;
            m_Ctx.TextNodeOpen = false;
        }

        // Retail: 0x0632afb0
        virtual ~CRDLXParser()
        {
            if (m_Ctx.Reader != nullptr)
            {
                m_Ctx.Reader->Release();
            }
        }

        HRESULT STDMETHODCALLTYPE startElement(const wchar_t*, int, const wchar_t* pwchLocalName,
                                               int cchLocalName, const wchar_t*, int,
                                               ISAXAttributesRdlx* attributes) override
        {
            ParseRdlxTag(m_Ctx, pwchLocalName, (unsigned int)cchLocalName, attributes);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE endElement(const wchar_t*, int, const wchar_t* pwchLocalName,
                                             int cchLocalName, const wchar_t*, int) override
        {
            ParseRdlxEndElement(m_Ctx, pwchLocalName, (unsigned int)cchLocalName);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE characters(const wchar_t* pwchChars, int cchChars) override
        {
            ParseRdlxCharacters(m_Ctx, pwchChars, (unsigned int)cchChars);
            return S_OK;
        }
    };
} // namespace

// Retail: 0x0632bf80
bool CXMLReader::ReadFile(RenderDisplayList& rdl, const char* filename)
{
    CRDLXParser handler(rdl);
    HRESULT hr = CoCreateInstance(CLSID_SAXXMLReader_Rdlx, nullptr,
                                  CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                  IID_ISAXXMLReader_Rdlx, reinterpret_cast<void**>(&handler.m_Ctx.Reader));
    if (hr < 0)
    {
        return false;
    }

    if (handler.m_Ctx.Reader->putContentHandler(&handler) != S_OK)
    {
        return false;
    }

    constexpr int FILENAME_CAPACITY = 1000;
    wchar_t wideFilename[FILENAME_CAPACITY];
    mbstowcs(wideFilename, filename, FILENAME_CAPACITY - 1);
    wideFilename[FILENAME_CAPACITY - 1] = L'\0';

    return handler.m_Ctx.Reader->parseURL(wideFilename) == S_OK;
}

// Retail: 0x0632c0a0
bool CXMLReader::ExtractTextFromBuffer(wchar_t* /*Dest*/, unsigned int /*MaxSize*/,
                                         unsigned int& /*OutSize*/,
                                         const char* /*Buffer*/, unsigned int /*Size*/)
{
    return false;
}

// Retail: 0x0632ac30
bool CXMLReader::ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size)
{
    CRDLXParser handler(rdl);
    HRESULT hr = CoCreateInstance(CLSID_SAXXMLReader_Rdlx, nullptr,
                                  CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                  IID_ISAXXMLReader_Rdlx, reinterpret_cast<void**>(&handler.m_Ctx.Reader));
    if (hr < 0)
    {
        return false;
    }

    if (handler.m_Ctx.Reader->putContentHandler(&handler) != S_OK)
    {
        return false;
    }

    _bstr_t raw(SysAllocStringByteLen(buffer, size), false);

    VARIANT input;
    memset(&input, 0, sizeof(input));
    input.vt = VT_BSTR;
    wchar_t* rawChars = raw;
    input.bstrVal = SysAllocStringByteLen(reinterpret_cast<const char*>(rawChars), SysStringByteLen(rawChars));
    if (input.bstrVal == nullptr)
    {
        _com_issue_error(E_OUTOFMEMORY);
    }

    HRESULT parseHr = handler.m_Ctx.Reader->parse(input);

    HRESULT clearHr = VariantClear(&input);
    if (clearHr < 0)
    {
        _com_issue_error(clearHr);
    }

    return parseHr == S_OK;
}

CXMLWriter::CXMLWriter() {}

// Retail: 0x0632c0b0
bool CXMLWriter::WriteBuffer(const RenderDisplayList&, char*, unsigned int, unsigned int&)
{
    return false;
}

// Retail: 0x0632c0c0
bool CXMLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}
