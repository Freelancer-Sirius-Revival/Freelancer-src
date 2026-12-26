// Reads a colour from the current line of an ini file.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/ColorRGB.h"
#include "Common/INIReader.h"

// Three values from first on, as they are in the file.
inline ColorRGB ReadColor(INIReader& reader, unsigned int first = 0)
{
    const Vector values = reader.GetVector(first);
    return {values.x, values.y, values.z};
}

// The file has 0 to 255, the result is 0 to 1.
inline ColorRGB ReadColor255(INIReader& reader)
{
    const ColorRGB color = ReadColor(reader);
    const float scale = 1.0f / 255.0f;
    return {color.r * scale, color.g * scale, color.b * scale};
}
