// Texts with a style for the rich text windows.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/RenderDisplayList.h"

class CRichTextWin;

// styleID is a TextStyle (TextStyles.h).
void RdlAppendStyle(RenderDisplayList& text, unsigned short styleID);

// These replace the content of the pane and scroll to its start. The text can be XML (RDL) and
// starts with TEXT_STYLE_BODY.
void SetPaneContent(CRichTextWin* pane, RenderDisplayList const& content);
void SetPaneText(CRichTextWin* pane, wchar_t const* text);
void SetPaneTextIDs(CRichTextWin* pane, unsigned ids);
