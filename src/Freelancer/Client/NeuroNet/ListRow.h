// A row that the player can select in the list of a window, for example of the job board.
// Decomp-only: no retail counterpart.

#pragma once

#include "Interface/WinControl.h"

// The frame of the icon and that of the text react to the mouse as one button.
struct ListRow
{
    CWinControl* IconFrame = nullptr;
    CWinControl* Box = nullptr;

    bool HasFrame(CWinControl const* control) const { return control == IconFrame || control == Box; }

    void SetLit(bool lit)
    {
        IconFrame->SetLit(lit);
        Box->SetLit(lit);
    }

    // The frame under the mouse highlights itself.
    void HighlightOther(CWinControl const* underMouse, bool on)
    {
        CWinControl* const other = underMouse == IconFrame ? Box : IconFrame;
        other->SetHighlighted(on);
    }

    void SetDrawLayer(unsigned layer)
    {
        IconFrame->DrawLayer = layer;
        Box->DrawLayer = layer;
    }
};
