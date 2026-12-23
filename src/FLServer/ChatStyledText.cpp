// The rich text of the chat dialogs.

#include "StdAfx.h"
#include "ChatStyledText.h"

void AppendChatStyledText(RenderDisplayList& rdl, unsigned short styleID, const wchar_t* text)
{
    rdl.Append(CStyleNode(styleID));
    rdl.Append(CTextNode(text, -1));
}
