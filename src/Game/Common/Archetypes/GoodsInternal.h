// Shared by the goods and base files, not exported.

#pragma once

#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

namespace CmnGoods
{
    inline void AssignCostume(Costume& dest, Costume const& src)
    {
        dest.CopyFrom(&src);
    }

    const unsigned PATH_CHARS = MAX_PATH;

    // A copy from malloc, or null for null. MallocStrfree releases it.
    inline char const* MallocCopy(char const* text)
    {
        char* copy = nullptr;
        MallocStrcpy(&copy, text);
        return copy;
    }
}
