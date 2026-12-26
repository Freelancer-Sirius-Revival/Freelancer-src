// GetINIPlace: the file of a reader and the line of its current value, for a log line.

#pragma once

#include "Common/INIReader.h"

#include <string>

// "file line 12", or only "file" for a BINI file, which has no lines.
inline std::string GetINIPlace(const INIReader& reader)
{
    std::string place = reader.GetFileName();
    const int line = reader.GetLineNum();
    if (line > 0)
        place += " line " + std::to_string(line);
    return place;
}
