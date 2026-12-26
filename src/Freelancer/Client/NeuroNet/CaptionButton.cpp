// A button with a frame of lines and a caption.
// Decomp-only: no retail counterpart.

#include "CaptionButton.h"

#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/WireControls.h"

CaptionButton CreateCaptionButton(CWinControl* parent, const CaptionButtonLook& look)
{
    const Vector extents = {look.HalfWidth, 0.026f, 0.0f};
    CaptionButton result;
    result.Button = parent->CreateWireButtonControl(WIRE_FLAGS_NONE, look.Name, "ui_select_item",
                                                    &look.Position, &extents, look.ToolTipIDs,
                                                    NO_COMMAND, WIRE_EDGE_DEFAULT);
    result.Caption = parent->CreateTextControl(look.CaptionName, "ButtonText", &look.CaptionPosition,
                                               nullptr, look.CaptionWidth, 0.03f, look.CaptionIDs,
                                               FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    return result;
}
