// The rich text of the three chat dialogs (account, star system, universe).

#pragma once

#include "Common/RenderDisplayList.h"

// Appends a style node and a text node to rdl.
void AppendChatStyledText(RenderDisplayList& rdl, unsigned short styleID, const wchar_t* text);
