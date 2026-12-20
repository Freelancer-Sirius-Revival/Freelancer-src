// The binary RDL streams: CBinaryRDLReader turns a stream of records into a
// RenderDisplayList, CBinaryRDLWriter writes one back. The record format is documented on
// CBinaryRDLReader in Common/RenderDisplayList.h.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"

#include <cstring>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    // Every binary RDL record starts with this 8-byte header; Length payload bytes follow.
    struct RdlRecordHeader
    {
        int Type;               // +0x00  RdlRecordType
        unsigned int Length;    // +0x04  payload bytes after the header
    };
    static_assert(sizeof(RdlRecordHeader) == 8, "RdlRecordHeader must be 8 bytes");


    // The fixed-size records. RDL_RECORD_TEXT is a header plus Length bytes of NUL-terminated
    // UTF-16; RDL_RECORD_PARAGRAPH is a bare header.
#pragma pack(push, 1)
    struct RdlTraRecord        // RDL_RECORD_TRA, Length 8
    {
        RdlRecordHeader Header;
        unsigned long Attrs;    // +0x08  CTRANode::m_Attrs
        unsigned int Mask;      // +0x0c  CTRANode::m_Mask
    };
    struct RdlPositionRecord   // RDL_RECORD_POSITION, Length 9
    {
        RdlRecordHeader Header;
        unsigned char Flags;    // +0x08  POSITION_REL_H, POSITION_REL_V
        float PosV;             // +0x09  CPositionNode::m_PosV
        float PosH;             // +0x0d  CPositionNode::m_PosH
    };
    struct RdlStyleRecord      // RDL_RECORD_STYLE, Length 2
    {
        RdlRecordHeader Header;
        unsigned short StyleID; // +0x08  CStyleNode::m_StyleID
    };
#pragma pack(pop)
    static_assert(sizeof(RdlTraRecord) == 0x10, "TRA record is 0x10 bytes");
    static_assert(sizeof(RdlPositionRecord) == 0x11, "position record is 0x11 bytes");
    static_assert(sizeof(RdlStyleRecord) == 0xa, "style record is 0xa bytes");

    // The bits of RdlPositionRecord::Flags.
    const unsigned char POSITION_REL_H = 1;
    const unsigned char POSITION_REL_V = 2;
} // namespace

// Retail: 0x06325ee0
CBinaryRDLReader::CBinaryRDLReader() {}
// Retail: 0x06325ef0
CBinaryRDLReader::CBinaryRDLReader(const CBinaryRDLReader&) {}

// Record types 0, 3 and anything above RDL_RECORD_STYLE clear ok; parsing continues. A record
// with Length 0 is skipped, including a paragraph emitted by WriteBuffer.
// Retail: 0x0632a560
bool CBinaryRDLReader::ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size)
{
    bool ok = true;
    if (size == 0)
    {
        return ok;
    }

    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    do
    {
        // Decomp-only: the read returns false at a record that does not fit in the bytes left, a
        // fixed record shorter than its fields, or a text record without a terminator. The
        // original read on without these tests.
        if (size < sizeof(RdlRecordHeader))
            return false;
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        const unsigned int length = header->Length;
        if (length > size - sizeof(RdlRecordHeader))
            return false;
        if (length != 0)
        {
            const unsigned char* payload = cur + sizeof(RdlRecordHeader);
            switch (header->Type)
            {
            case RDL_RECORD_TRA:
            {
                if (length < sizeof(RdlTraRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlTraRecord* const tra = reinterpret_cast<const RdlTraRecord*>(cur);
                TextRenderAttributes attrs;
                attrs.Packed = tra->Attrs;
                CTRANode node;
                node.SetAttributes(attrs, tra->Mask);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_TEXT:
            {
                if (wmemchr(reinterpret_cast<const wchar_t*>(payload), L'\0', length / sizeof(wchar_t)) == nullptr)
                    return false;
                CTextNode node;
                node.SetText(reinterpret_cast<const wchar_t*>(payload), TEXT_TO_TERMINATOR);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_POSITION:
            {
                if (length < sizeof(RdlPositionRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlPositionRecord* const pos = reinterpret_cast<const RdlPositionRecord*>(cur);
                CPositionNode node;
                node.m_RelH = (pos->Flags & POSITION_REL_H) != 0;
                node.m_RelV = (pos->Flags & POSITION_REL_V) != 0;
                node.m_PosV = pos->PosV; // a float load / store, not a raw copy
                node.m_PosH = pos->PosH;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_PARAGRAPH:
            {
                CParagraphNode node;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_STYLE:
            {
                if (length < sizeof(RdlStyleRecord) - sizeof(RdlRecordHeader))
                    return false;
                CStyleNode node(reinterpret_cast<const RdlStyleRecord*>(cur)->StyleID);
                RdlxAppendNode(rdl, node);
                break;
            }
            default:
                ok = false;
                break;
            }
        }
        cur += length + sizeof(RdlRecordHeader);
        size -= length + sizeof(RdlRecordHeader);
    } while (size != 0);

    return ok;
}

// Always false.
// Retail: 0x0632c0c0
bool CBinaryRDLReader::ReadFile(RenderDisplayList&, const char*)
{
    return false;
}

// Concatenates the text of every RDL_RECORD_TEXT record into dest, truncating to maxSize wide
// characters and always NUL-terminating. Every record type outside 1..5, including
// RDL_RECORD_STYLE, the record the writer emits, clears the success flag, so a styled message
// extracts its full text and still returns false. The third parameter is never touched.
// Retail: 0x0632a8a0
bool CBinaryRDLReader::ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize,
                                               unsigned int& /*OutSize*/,
                                               const char* buffer, unsigned int size)
{
    wchar_t* outBuf = dest;
    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    unsigned int written = 0;
    bool ok = true;

    // The early-out checks the input size, not the output capacity maxSize: an empty input
    // just yields an empty output string.
    if (size == 0)
    {
        outBuf[0] = 0;
        return true;
    }

    while (size != 0 && written < maxSize)
    {
        // Decomp-only: the walk ends (false, the text so far kept) at a record that does not fit
        // in the bytes left or a text record without a terminator. The original read on without
        // these tests.
        if (size < sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        int type = header->Type;
        unsigned int length = header->Length;
        if (length > size - sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        if (length != 0)
        {
            if (type == RDL_RECORD_TEXT)
            {
                const wchar_t* src = reinterpret_cast<const wchar_t*>((cur + sizeof(RdlRecordHeader)));
                if (wmemchr(src, L'\0', length / sizeof(wchar_t)) == nullptr)
                {
                    ok = false;
                    break;
                }
                size_t srcLen = wcslen(src);
                unsigned int count = (unsigned int)(srcLen + 1);
                if (maxSize - written < count)
                {
                    count = maxSize - written;
                }
                wcsncpy(outBuf + written, src, count);
                written = written + count - 1;
            }
            else if (type != RDL_RECORD_TRA && type != 3 && type != RDL_RECORD_POSITION && type != RDL_RECORD_PARAGRAPH)
            {
                ok = false;
            }
        }
        cur += length + sizeof(RdlRecordHeader);
        size -= (length + sizeof(RdlRecordHeader));
    }

    outBuf[written] = 0;
    return ok;
}

// Retail: 0x06325f00
CBinaryRDLWriter::CBinaryRDLWriter() {}
// Retail: 0x06325f10
CBinaryRDLWriter::CBinaryRDLWriter(const CBinaryRDLWriter&) {}

// Per node, all seven type queries are made before any test, in this order: CTRANode,
// CPositionNode, CTextNode, CRDLRefNode, CParagraphNode, CStyleNode, CTextPtrNode; the first
// match in test order wins, and CNullNode/CJustifyNode/CClipNode/CImageNode/CAttribStackNode are
// skipped without a record. A CRDLRefNode recurses through the virtual WriteBuffer. On overflow
// outSize holds the bytes of the records already written. All size arithmetic is 32-bit
// unsigned.
// Retail: 0x0632a970
bool CBinaryRDLWriter::WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                                   unsigned int& outSize)
{
    RdlListNode* cur = rdl.GetNodeList()->Next;
    unsigned int written = 0;
    if (cur == rdl.GetNodeList())
    {
        outSize = written;
        return true;
    }

    do
    {
        CRDLNode* node = cur->Node;
        char* rec = dest + written;
        RdlRecordHeader* const header = reinterpret_cast<RdlRecordHeader*>(rec);

        CTRANode* asTra = node->operator CTRANode*();
        CPositionNode* asPos = node->operator CPositionNode*();
        CTextNode* asText = node->operator CTextNode*();
        CRDLRefNode* asRef = node->operator CRDLRefNode*();
        CParagraphNode* asPara = node->operator CParagraphNode*();
        CStyleNode* asStyle = node->operator CStyleNode*();
        CTextPtrNode* asTextPtr = node->operator CTextPtrNode*();

        if (asTra != nullptr)
        {
            if (written + sizeof(RdlTraRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlTraRecord* const tra = reinterpret_cast<RdlTraRecord*>(rec);
            tra->Header.Type = RDL_RECORD_TRA;
            tra->Header.Length = sizeof(RdlTraRecord) - sizeof(RdlRecordHeader);
            tra->Attrs = asTra->m_Attrs.Packed;
            tra->Mask = asTra->m_Mask;
            written += sizeof(RdlTraRecord);
        }
        else if (asPos != nullptr)
        {
            if (written + sizeof(RdlPositionRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlPositionRecord* const pos = reinterpret_cast<RdlPositionRecord*>(rec);
            pos->Header.Type = RDL_RECORD_POSITION;
            pos->Header.Length = sizeof(RdlPositionRecord) - sizeof(RdlRecordHeader);
            pos->Flags = (asPos->m_RelV ? POSITION_REL_V : 0) | (asPos->m_RelH ? POSITION_REL_H : 0);
            pos->PosV = asPos->m_PosV;
            pos->PosH = asPos->m_PosH;
            written += sizeof(RdlPositionRecord);
        }
        else if (asTextPtr != nullptr)
        {
            // The text and its terminator.
            const unsigned int recLen = (asTextPtr->m_TextLen + 1) * sizeof(wchar_t);
            if (recLen + written + sizeof(RdlRecordHeader) > maxSize)
            {
                outSize = written;
                return false;
            }
            header->Length = recLen;
            header->Type = RDL_RECORD_TEXT;
            memcpy(rec + sizeof(RdlRecordHeader), asTextPtr->m_TextPtr, recLen - sizeof(wchar_t));
            *reinterpret_cast<wchar_t*>(rec + sizeof(RdlRecordHeader) + recLen - sizeof(wchar_t)) = 0;
            written += recLen + sizeof(RdlRecordHeader);
        }
        else if (asText != nullptr)
        {
            const unsigned int recLen = ((unsigned int)asText->m_Text.size() + 1) * sizeof(wchar_t);
            if (recLen + written + sizeof(RdlRecordHeader) > maxSize)
            {
                outSize = written;
                return false;
            }
            header->Type = RDL_RECORD_TEXT;
            header->Length = recLen;
            // The string's terminator is copied too (recLen includes it).
            const wchar_t* src = asText->m_Text.c_str();
            memcpy(rec + sizeof(RdlRecordHeader), src, recLen);
            written += recLen + sizeof(RdlRecordHeader);
        }
        else if (asPara != nullptr)
        {
            if (written + sizeof(RdlRecordHeader) > maxSize)
            {
                outSize = written;
                return false;
            }
            header->Type = RDL_RECORD_PARAGRAPH;
            header->Length = 0;
            written += sizeof(RdlRecordHeader);
        }
        else if (asStyle != nullptr)
        {
            if (written + sizeof(RdlStyleRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlStyleRecord* const styleRec = reinterpret_cast<RdlStyleRecord*>(rec);
            styleRec->Header.Length = sizeof(RdlStyleRecord) - sizeof(RdlRecordHeader);

            styleRec->Header.Type = RDL_RECORD_STYLE;
            styleRec->StyleID = asStyle->GetStyleID();
            written += sizeof(RdlStyleRecord);
        }
        else if (asRef != nullptr)
        {
            unsigned int subSize = 0;
            if (!WriteBuffer(asRef->m_List, rec, maxSize - written, subSize))
            {
                outSize = subSize + written;
                return false;
            }
            written += subSize;
        }

        cur = cur->Next;
    } while (cur != rdl.GetNodeList());

    outSize = written;
    return true;
}

// Always false.
// Retail: 0x0632c0c0
bool CBinaryRDLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}
