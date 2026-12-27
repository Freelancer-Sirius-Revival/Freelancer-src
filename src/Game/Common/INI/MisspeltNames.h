// Names with a typing error in the files of the original game that more than one reader takes like
// the right name.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/INIReader.h"

// The infocard of an [Object] in a system file, instead of ids_info (CB-292).
inline bool IsMisspeltInfocardKey(INIReader const& reader)
{
    return reader.IsValue("info_ids") ||
           reader.IsValue("info_card_ids") ||
           reader.IsValue("info_card");
}
