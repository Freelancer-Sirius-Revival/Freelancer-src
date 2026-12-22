// A random index.
//
// Retail: Content.dll.

#pragma once

#include <cstdlib>

// 0 .. count - 1, with one call of rand.
inline int RandomIndex(int count)
{
    return (rand() * count) / 32768;
}
