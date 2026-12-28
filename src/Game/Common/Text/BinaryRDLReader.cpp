// Reading and writing of display lists as binary records, the format of the chat packets.
// RenderDisplayList.h describes the format.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"

#include <cstring>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    struct RdlRecordHeader
    {
        int Type;               // +0x00, RdlRecordType
        unsigned int Length;    // +0x04, of the payload
    };
    static_assert(sizeof(RdlRecordHeader) == 8, "RdlRecordHeader must be 8 bytes");


#pragma pack(push, 1)
    struct RdlTraRecord        // length 8
    {
        RdlRecordHeader Header;
        unsigned long Attrs;    // +0x08
        unsigned int Mask;      // +0x0c
    };
    struct RdlPositionRecord   // length 9
    {
        RdlRecordHeader Header;
        unsigned char Flags;    // +0x08, POSITION_REL_H, POSITION_REL_V
        float PosV;             // +0x09
        float PosH;             // +0x0d
    };
    struct RdlStyleRecord      // length 2
    {
        RdlRecordHeader Header;
        unsigned short StyleID; // +0x08
    };
#pragma pack(pop)
    static_assert(sizeof(RdlTraRecord) == 0x10, "TRA record is 0x10 bytes");
    static_assert(sizeof(RdlPositionRecord) == 0x11, "position record is 0x11 bytes");
    static_assert(sizeof(RdlStyleRecord) == 0xa, "style record is 0xa bytes");

    const unsigned char POSITION_REL_H = 1;
    const unsigned char POSITION_REL_V = 2;
} // namespace

// Retail: 0x06325ee0
CBinaryRDLReader::CBinaryRDLReader() {}

// An unknown record is skipped and makes the result false. Records of length 0 are skipped.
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
        // The data can come from another player: a record that does not fit, that is too short for
        // its type or a text without a terminator ends the reading.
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
                rdl.Append(node);
                break;
            }
            case RDL_RECORD_TEXT:
            {
                if (wmemchr(reinterpret_cast<const wchar_t*>(payload), L'\0', length / sizeof(wchar_t)) == nullptr)
                    return false;
                CTextNode node;
                node.SetText(reinterpret_cast<const wchar_t*>(payload), TEXT_TO_TERMINATOR);
                rdl.Append(node);
                break;
            }
            case RDL_RECORD_POSITION:
            {
                if (length < sizeof(RdlPositionRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlPositionRecord* const pos = reinterpret_cast<const RdlPositionRecord*>(cur);
                CPositionNode node;
                node.SetRelH((pos->Flags & POSITION_REL_H) != 0);
                node.SetRelV((pos->Flags & POSITION_REL_V) != 0);
                node.SetPos(pos->PosH, pos->PosV);
                rdl.Append(node);
                break;
            }
            case RDL_RECORD_PARAGRAPH:
            {
                CParagraphNode node;
                rdl.Append(node);
                break;
            }
            case RDL_RECORD_STYLE:
            {
                if (length < sizeof(RdlStyleRecord) - sizeof(RdlRecordHeader))
                    return false;
                CStyleNode node(reinterpret_cast<const RdlStyleRecord*>(cur)->StyleID);
                rdl.Append(node);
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

// Retail: 0x0632c0c0
bool CBinaryRDLReader::ReadFile(RenderDisplayList&, const char*)
{
    return false;
}

// Cuts the text at maxSize characters with the terminator. A style record makes the result false,
// although the text is complete.
// Retail: 0x0632a8a0
bool CBinaryRDLReader::ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize,
                                               unsigned int& /*OutSize*/,
                                               const char* buffer, unsigned int size)
{
    wchar_t* outBuf = dest;
    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    unsigned int written = 0;
    bool ok = true;

    if (size == 0)
    {
        outBuf[0] = 0;
        return true;
    }

    while (size != 0 && written < maxSize)
    {
        // As in ReadBuffer. The text before the bad record is kept.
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

// Nodes other than attributes, position, text, list reference, paragraph and style are left out.
// Retail: 0x0632a970
bool CBinaryRDLWriter::WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                                   unsigned int& outSize)
{
    unsigned int written = 0;

    for (std::unique_ptr<CRDLNode> const& node : rdl.GetNodes())
    {
        char* rec = dest + written;
        RdlRecordHeader* const header = reinterpret_cast<RdlRecordHeader*>(rec);

        auto const* const asTra = dynamic_cast<CTRANode const*>(node.get());
        auto const* const asPos = dynamic_cast<CPositionNode const*>(node.get());
        auto const* const asText = dynamic_cast<CTextNode const*>(node.get());
        auto const* const asRef = dynamic_cast<CRDLRefNode const*>(node.get());
        auto const* const asPara = dynamic_cast<CParagraphNode const*>(node.get());
        auto const* const asStyle = dynamic_cast<CStyleNode const*>(node.get());
        auto const* const asTextPtr = dynamic_cast<CTextPtrNode const*>(node.get());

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
            tra->Attrs = asTra->GetAttributes().Packed;
            tra->Mask = asTra->GetMask();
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
            pos->Flags = (asPos->IsRelV() ? POSITION_REL_V : 0) | (asPos->IsRelH() ? POSITION_REL_H : 0);
            pos->PosV = asPos->GetPosV();
            pos->PosH = asPos->GetPosH();
            written += sizeof(RdlPositionRecord);
        }
        else if (asTextPtr != nullptr)
        {
            const unsigned int recLen = (asTextPtr->GetTextLength() + 1) * sizeof(wchar_t);
            if (recLen + written + sizeof(RdlRecordHeader) > maxSize)
            {
                outSize = written;
                return false;
            }
            header->Length = recLen;
            header->Type = RDL_RECORD_TEXT;
            memcpy(rec + sizeof(RdlRecordHeader), asTextPtr->GetText(), recLen - sizeof(wchar_t));
            *reinterpret_cast<wchar_t*>(rec + sizeof(RdlRecordHeader) + recLen - sizeof(wchar_t)) = 0;
            written += recLen + sizeof(RdlRecordHeader);
        }
        else if (asText != nullptr)
        {
            const unsigned int recLen = ((unsigned int)asText->GetText().size() + 1) * sizeof(wchar_t);
            if (recLen + written + sizeof(RdlRecordHeader) > maxSize)
            {
                outSize = written;
                return false;
            }
            header->Type = RDL_RECORD_TEXT;
            header->Length = recLen;
            const wchar_t* src = asText->GetText().c_str();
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
            if (!WriteBuffer(asRef->GetList(), rec, maxSize - written, subSize))
            {
                outSize = subSize + written;
                return false;
            }
            written += subSize;
        }
    }

    outSize = written;
    return true;
}

// Retail: 0x0632c0c0
bool CBinaryRDLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}
