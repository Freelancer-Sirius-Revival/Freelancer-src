// What a control tells the tool tip and the rollover.
//
// Retail: freelancer.exe, the ToolTip hover record.

#pragma once

#include "Common/Fonts/FontString.h"

#include <stddef.h>

struct ToolTipHoverInfo;

struct ToolTipHoverInfo
{
    ToolTipHoverInfo()
        : IDs(0), IDsAlt(0), Caption{}, AuxField(0),
          WorldPos{0.0f, 0.0f, 0.0f}, HalfExtents{0.0f, 0.0f, 0.0f}, Live(false)
    {
    }
    ~ToolTipHoverInfo();
    ToolTipHoverInfo(ToolTipHoverInfo const&) = delete;
    ToolTipHoverInfo& operator=(ToolTipHoverInfo const&) = delete;

    int IDs;                     // identifies the control; often the string id
    int IDsAlt;                  // string id of the text when Caption is empty
    HUDWideText Caption;         // text; null = use IDsAlt
    FontString Text;
    int AuxField;                // command whose key is shown behind the text
    float WorldPos[3];
    float HalfExtents[3];
    bool Live;

    // Leaves WorldPos, HalfExtents and Text.
    void Reset();
};

// Shows the tool tip in this frame. Does nothing before the tool tip exists.
void NNToolTipFeedHover(ToolTipHoverInfo const* info);

