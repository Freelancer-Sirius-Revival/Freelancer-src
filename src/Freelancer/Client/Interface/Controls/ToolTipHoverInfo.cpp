// ToolTipHoverInfo.
//
// Retail: freelancer.exe, the ToolTip hover record.

#include "ToolTipHoverInfo.h"

#include <wchar.h>

// Retail: 0x00444ee0
ToolTipHoverInfo::~ToolTipHoverInfo()
{
    Caption.Free();
}

// Keeps the buffer of the caption.
// Retail: 0x004963a0
void ToolTipHoverInfo::Reset()
{
    IDsAlt = 0;
    IDs = -1;
    CommandID = 0;
    Caption.Clear();
    Live = false;
}

void ToolTipHoverInfo::SetCaption(wchar_t const* text)
{
    Caption.Assign(text, (unsigned)wcslen(text));
}

void ToolTipHoverInfo::PlaceAt(Vector const& position, Vector const& halfExtents)
{
    WorldPos = position;
    HalfExtents = halfExtents;
    Live = true;
}
