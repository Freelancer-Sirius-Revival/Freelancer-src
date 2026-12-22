// Decomp-only: moves the windows in the corners to the edges of a wide screen.

#pragma once

// The interface has a 4:3 layout in the middle of a wide screen (Widescreen.h). The windows keep
// their positions in the world. While a window from a corner is drawn, updated or tested for the
// mouse, the camera of the interface is sheared: every point moves sideways by the same number of
// pixels, whatever its depth. Drawing, text and mouse rays then agree.
//
// To the right: CHUD_Status and the NeuroNet buttons. To the left: CHUDTarget, CHUD_ContactList,
// CHUD_Receiver and the column of the main menu, whose "Version" text goes to the right. The
// captions of the flight modes and "ScaledBackground" stay in the middle.
//
// Each control sets the shift for itself, so this also works for owners that draw their children
// themselves.

#include "Math/Math3D.h"

struct CWin3D;

// In pixels. 0 for all other objects and on a 4:3 screen.
float WidescreenHUDShiftPixelsFor(CWin3D const* object);

// In pixels, 0 without a shift.
float WidescreenHUDCurrentShift();

// Shears a matrix that is used without the camera. False and out unchanged when there is no
// shift.
bool WidescreenHUDShearModelview(Transform const* in, Transform* out);

// Through the camera as it is now.
void WidescreenHUDCursorRay(Vector* outRay);

// Shifts the camera until the end of the scope. draw also draws the parts that are queued, on
// each change.
class WidescreenHUDShiftScope
{
public:
    WidescreenHUDShiftScope(float shiftPx, bool draw);
    ~WidescreenHUDShiftScope();

    WidescreenHUDShiftScope(WidescreenHUDShiftScope const&) = delete;
    WidescreenHUDShiftScope& operator=(WidescreenHUDShiftScope const&) = delete;

private:
    float m_PreviousShift;
    bool m_Draw;
    bool m_Changed;
};
