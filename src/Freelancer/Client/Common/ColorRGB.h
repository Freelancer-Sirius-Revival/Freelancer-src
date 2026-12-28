// A colour as three floats, each 0 to 1 when it goes to the renderer. Values read from ini files
// and sums of lights can be larger.
//
// Decomp-only: no retail counterpart.

#pragma once

struct ColorRGB
{
    float r;
    float g;
    float b;
};

inline ColorRGB operator+(ColorRGB const& a, ColorRGB const& b)
{
    return {a.r + b.r, a.g + b.g, a.b + b.b};
}

inline ColorRGB& operator+=(ColorRGB& a, ColorRGB const& b)
{
    a = a + b;
    return a;
}

inline ColorRGB operator*(ColorRGB const& a, ColorRGB const& b)
{
    return {a.r * b.r, a.g * b.g, a.b * b.b};
}

inline ColorRGB operator*(ColorRGB const& color, float s)
{
    return {color.r * s, color.g * s, color.b * s};
}

// The colour and an alpha, each 0 to 1, as a D3DCOLOR.
inline unsigned PackD3DColor(ColorRGB const& color, float alpha)
{
    unsigned const a = (unsigned)(int)(alpha * 255.0f) & 0xff;
    unsigned const r = (unsigned)(int)(color.r * 255.0f) & 0xff;
    unsigned const g = (unsigned)(int)(color.g * 255.0f) & 0xff;
    unsigned const b = (unsigned)(int)(color.b * 255.0f) & 0xff;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// Every channel at most 1. Nothing is limited from below.
inline ColorRGB CapAtOne(ColorRGB const& color)
{
    return {color.r < 1.0f ? color.r : 1.0f, color.g < 1.0f ? color.g : 1.0f,
            color.b < 1.0f ? color.b : 1.0f};
}
