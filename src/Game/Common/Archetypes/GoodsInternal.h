// Helpers shared by the goods translation units (namespace CmnGoods); internal to Common.dll,
// nothing here is exported.
//
// AssignCostume is the Costume assignment the original inlines; MallocCopy is the malloc-string copy used
// for room, placement and character property strings.
//
// This header exists only in the decomp.

#pragma once

#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

namespace CmnGoods
{
    // Costume's inline operator=, as the original expands it wherever a Costume is assigned
    // (CCostumeHint::operator=, the character properties' Init / operator= / Unmarshal): only
    // AccessoryCount accessory ids are copied, the count cut to the slots (Costume::CopyFrom);
    // ids past the count keep their old values.
    inline void AssignCostume(Costume& dest, Costume const& src)
    {
        dest.CopyFrom(&src);
    }

    const unsigned PATH_CHARS = MAX_PATH;

    // Every room / setpoint / placement / hotspot / character-property string is written with
    // MallocStrcpy(&field, text) and released with MallocStrfree, never StringAlloc.
    // MallocStrcpy is _strdup: a null source gives null, "" a fresh "". It never frees the
    // previous value.
    inline char const* MallocCopy(char const* text)
    {
        char* copy = nullptr;
        MallocStrcpy(&copy, text);
        return copy;
    }
}
