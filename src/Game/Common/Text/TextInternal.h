// Shared by the source files of rich text.

#pragma once

#include "Common/RenderDisplayList.h"

namespace CmnText
{
    // White, no font style.
    static const unsigned long DEFAULT_TEXT_ATTRIBS_PACKED = 0xFFFFFF00;

    // The index into CDeviceTRC::s_Font.
    static const unsigned int TEXT_ATTR_FONT_BYTE = TEXT_ATTR_FONT_MASK | TEXT_ATTR_STYLE_MASK;
    static const int TEXT_ATTR_FONT_SHIFT = 3;
    static const int TEXT_ATTR_COLOR_SHIFT = 8;
    static const unsigned int TEXT_COLOR_RGB_MASK = 0xFFFFFF;

    // Screen height / 600.
    extern float g_RichTextImageScale;

    void InsertRdlCloneBefore(RenderDisplayList& rdl, RdlListNode* where, CRDLNode* const& value);

    // Appends a clone of node.
    void RdlxAppendNode(RenderDisplayList& rdl, CRDLNode const& node);
}

using namespace CmnText;
