// What a control tells the tool tip and the rollover.
//
// Retail: freelancer.exe, the ToolTip hover record.

#pragma once

#include "Common/Fonts/FontString.h"
#include "Math/Math3D.h"

struct ToolTipHoverInfo
{
    ToolTipHoverInfo() = default;
    ~ToolTipHoverInfo();
    ToolTipHoverInfo(ToolTipHoverInfo const&) = delete;
    ToolTipHoverInfo& operator=(ToolTipHoverInfo const&) = delete;

    int IDs = 0;                 // identifies the control; often the string id
    int IDsAlt = 0;              // string id of the text when Caption is empty
    HUDWideText Caption = {};    // text; null = use IDsAlt
    FontString Text;
    int CommandID = 0;           // command whose key is shown behind the text
    Vector WorldPos = {0.0f, 0.0f, 0.0f};
    Vector HalfExtents = {0.0f, 0.0f, 0.0f};
    bool Live = false;           // WorldPos and HalfExtents are set; otherwise the mouse counts

    // Leaves WorldPos, HalfExtents and Text.
    void Reset();

    void SetCaption(wchar_t const* text);

    // The tool tip appears below a control of this size at this place.
    void PlaceAt(Vector const& position, Vector const& halfExtents);
};

// Shows the tool tip in this frame. Does nothing before the tool tip exists.
void NNToolTipFeedHover(ToolTipHoverInfo const* info);

