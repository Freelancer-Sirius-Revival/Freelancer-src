// The collision surfaces that do not come from a .sur file: a pyramid and a box.

#pragma once

class IVP_Compact_Surface;
class Vector;

namespace CmnPhySys
{
    // The caller frees the surfaces with ivp_free_aligned.

    // One metre long, wide and high, with the centre of its bounding box at 0 and its tip at z = -0.5.
    IVP_Compact_Surface* CreatePyramidSurface();
    // halfExtents is half the size of the box. All sides must be greater than 0.
    IVP_Compact_Surface* CreateBoxSurface(const Vector& halfExtents);
}
