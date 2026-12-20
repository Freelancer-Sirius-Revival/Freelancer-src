// ColorRGB: a colour as three floats, red, green and blue.
//
// Three consecutive floats (12 bytes), so that the code can say Color.r instead of Color[0].
// Channels are 0..1 where the colour goes to the renderer; some intermediate values (ini input,
// sums of lights) are not.

#pragma once

struct ColorRGB
{
    float r;
    float g;
    float b;
};
