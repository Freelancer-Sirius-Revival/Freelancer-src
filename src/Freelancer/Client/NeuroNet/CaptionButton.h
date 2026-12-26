// A button with a frame of lines and a caption.
// Decomp-only: no retail counterpart.

#pragma once

#include "Interface/WinControl.h"

struct CaptionButtonLook
{
    const char* Name;
    const char* CaptionName;
    Vector Position;            // the middle of the button
    float HalfWidth;
    Vector CaptionPosition;     // the upper left corner of the caption
    float CaptionWidth;         // the text is centred in it
    unsigned CaptionIDs;
    int ToolTipIDs;
};

struct CaptionButton
{
    CWinControl* Button;        // sends WIN_NOTIFY_CLICK
    CWinControl* Caption;
};

CaptionButton CreateCaptionButton(CWinControl* parent, const CaptionButtonLook& look);
