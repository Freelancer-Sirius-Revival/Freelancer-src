// Reading a colour from the current line of an ini file: three values, red, green and blue.
//
// Exists only in the decomp.

#pragma once

#include "Common/ColorRGB.h"
#include "Common/INIReader.h"

// The values first, first + 1 and first + 2, unscaled.
inline ColorRGB ReadColor(INIReader& reader, unsigned int first = 0)
{
    Vector const values = reader.GetVector(first);
    return {values.x, values.y, values.z};
}

// The values 0, 1 and 2, given as 0 to 255 and scaled to 0 to 1.
inline ColorRGB ReadColor255(INIReader& reader)
{
    ColorRGB const color = ReadColor(reader);
    float const scale = 1.0f / 255.0f;
    return {color.r * scale, color.g * scale, color.b * scale};
}
