// Texts with a style for the rich text windows.
//
// Decomp-only: no retail counterpart.

#include "TextPane.h"

#include "Common/Fonts/IDsRdl.h"
#include "Interface/Controls/RichDisplay.h"
#include "TextStyles.h"

#include <wchar.h>

void SetPaneContent(CRichTextWin* pane, RenderDisplayList const& content)
{
    pane->ClearContent();
    pane->AppendContent(content);
    pane->SetScrollOrigin(0, 0);
}

void SetPaneText(CRichTextWin* pane, wchar_t const* text)
{
    RenderDisplayList content;
    content.Append(CStyleNode(TEXT_STYLE_BODY));
    AppendTextMaybeXMLRdl(text, (unsigned)wcslen(text), content, false);
    SetPaneContent(pane, content);
}

void SetPaneTextIDs(CRichTextWin* pane, unsigned ids)
{
    RenderDisplayList content;
    content.Append(CStyleNode(TEXT_STYLE_BODY));
    LoadIDsIntoRdl(ids, content);
    SetPaneContent(pane, content);
}
