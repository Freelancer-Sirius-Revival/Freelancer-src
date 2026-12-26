// The content of the rich text windows.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/RenderDisplayList.h"

class CRichTextWin;

// These replace the content of the pane and scroll to its start. The text can be XML (RDL) and
// starts with TEXT_STYLE_BODY.
void SetPaneContent(CRichTextWin* pane, const RenderDisplayList& content);
void SetPaneText(CRichTextWin* pane, const wchar_t* text);
void SetPaneTextIDs(CRichTextWin* pane, unsigned ids);
