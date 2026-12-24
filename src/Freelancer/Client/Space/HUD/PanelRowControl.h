// The place of a small control on the target panel and on the status panel.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Math/Math3D.h"

class CWinControl;

// The lower border of the screen.
constexpr float PANEL_ROW_LOWERED_Y = -0.4f;

// A control in the row of the closed panel. It moves down to the lower border before the panel
// grows, and back up after the panel has shrunk. On the open panel it has another place.
struct PanelRowControl
{
    CWinControl* Control;
    Vector Closed;
    Vector Open;

    Vector Lowered() const { return {Closed.x, PANEL_ROW_LOWERED_Y, Closed.z}; }
};
