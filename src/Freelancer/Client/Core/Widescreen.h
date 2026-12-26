// Decomp-only: support for surfaces wider than 4:3. The original keeps the horizontal angle of a
// camera, so a wide surface loses picture at the top and bottom. Here the stored angle is the one
// of a 4:3 surface with the same height, and the camera shows more at the sides ("Hor+"). See
// docs/deviations.md, "Widescreen".

#pragma once

#include "RenderMgr.h"

#include <windows.h>
#include <string.h>

// How much wider the view is than on 4:3: 1 for a surface of 4:3 or narrower and for a viewport
// that does not span the surface, such as the target view. The bars of a cut scene do not change
// it.
inline double WidescreenHorPlusScale(long long viewportWidth)
{
    const long long surfaceWidth = (long long)g_RenderSurfaceWidth;
    const long long surfaceHeight = (long long)g_RenderSurfaceHeight;
    if (surfaceHeight <= 0 || viewportWidth != surfaceWidth)
        return 1.0;
    if (surfaceWidth * 3 <= surfaceHeight * 4)
        return 1.0;
    return (surfaceWidth * 3.0) / (surfaceHeight * 4.0);
}

// The width of a 4:3 surface with the same height.
inline double WidescreenEquivalentSurfaceWidth()
{
    return g_RenderSurfaceWidth / WidescreenHorPlusScale((long long)g_RenderSurfaceWidth);
}

// The desktop's own mode, even while the game uses another one.
inline bool WidescreenGetDesktopSize(int* outWidth, int* outHeight)
{
    DEVMODEA desktop;
    memset(&desktop, 0, sizeof(desktop));
    desktop.dmSize = sizeof(desktop);
    if (!EnumDisplaySettingsA(nullptr, ENUM_REGISTRY_SETTINGS, &desktop))
        return false;
    if (desktop.dmPelsWidth == 0 || desktop.dmPelsHeight == 0)
        return false;
    *outWidth = (int)desktop.dmPelsWidth;
    *outHeight = (int)desktop.dmPelsHeight;
    return true;
}

struct PrefVideoMode;

// The resolutions of the options page. The list has, in this order:
// 1. every resolution of the device from 800 x 600 on that has the shape of the desktop, smallest
// first; none for an unknown desktop or one narrower than 4:3;
// 2. the five resolutions of the original;
// 3. the current resolution.
// The smallest ones of the first group are left out when the list gets longer than
// PREF_VIDEO_RESOLUTION_COUNT. In the borderless window the list has only the size of the monitor.
// The first PREF_VIDEO_RESOLUTION_COUNT entries are for 16 bits, the next ones for 32 bits. With
// 32-bit modes the only 16-bit entry is the current mode. An unused entry has the width -1.
void BuildWidescreenModeTable(PrefVideoMode* modes);
