// Declarations shared by the rich text translation units (TextRenderContext.cpp,
// RDLNodes.cpp, RenderDisplayList.cpp, XMLReader.cpp and BinaryRDLReader.cpp); internal to
// Common.dll, none of it exported.

#pragma once

#include "Common/RenderDisplayList.h"

namespace CmnText
{
    // Global default text attributes (TextRenderAttributes::Packed layout: byte0 = style
    // index, bytes 1-3 = color). CTextRenderContext, both CDeviceTRC constructors and CTRANode
    // copy it at construction. Only its static initializer writes it, so it is a constant here.
    static const unsigned long DEFAULT_TEXT_ATTRIBS_PACKED = 0xFFFFFF00;

    // The low byte of TextRenderAttributes::Packed: the font style index and the
    // bold/italic/underline switches, the index into CDeviceTRC::s_Font.
    static const unsigned int TEXT_ATTR_FONT_BYTE = TEXT_ATTR_FONT_MASK | TEXT_ATTR_STYLE_MASK;
    // The shifts of the font style index and of the colour in TextRenderAttributes::Packed,
    // and the colour's mask after its shift (a COLORREF).
    static const int TEXT_ATTR_FONT_SHIFT = 3;
    static const int TEXT_ATTR_COLOR_SHIFT = 8;
    static const unsigned int TEXT_COLOR_RGB_MASK = 0xFFFFFF;

    // A text length that means "up to the terminator" (SetText, GetTextVisualSize,
    // GetTextFit, ExecuteText).
    static const int TEXT_TO_TERMINATOR = -1;

    // CRDLNode::SplitAtSize's splitFlags: SPLIT_AT_CHARACTER splits at the last character that
    // fits, SPLIT_AT_WORD scans back to a word boundary first.
    static const unsigned int SPLIT_AT_WORD = 0;
    static const unsigned int SPLIT_AT_CHARACTER = 1;


    // The image scale (screen height / 600) InitializeRichText sets. Defined in
    // TextRenderContext.cpp; CDeviceTRC::ExecuteImage and CImageNode::GetVisualSize
    // (RDLNodes.cpp) scale both image axes by it.
    extern float g_RichTextImageScale;

    // Links a new cell before where and stores value->Clone() in it.
    void InsertRdlCloneBefore(RenderDisplayList& rdl, RdlListNode* where, CRDLNode* const& value);

    // The append sequence of every RDLX tag and binary RDL record (clone, insert a clone of the
    // clone, delete the first clone). Defined in XMLReader.cpp.
    void RdlxAppendNode(RenderDisplayList& rdl, CRDLNode const& node);
}

using namespace CmnText;
