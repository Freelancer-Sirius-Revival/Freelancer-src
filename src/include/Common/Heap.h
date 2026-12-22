// Heap, a store of freed memory blocks of one size.
//
// Retail: Common.dll, class Heap.

#pragma once

#include "Common/Exports.h"

class Heap
{
public:
    COMMON_API Heap(unsigned int elementSize, int maxFreeCount);

    COMMON_API void* Malloc();
    COMMON_API void Free(void* ptr);
    COMMON_API void Shrink();

private:
    struct FreeBlock
    {
        FreeBlock* Next;
    };

    unsigned int m_ElementSize; // in bytes
    FreeBlock* m_FreeList;
    int m_MaxFreeCount;         // blocks above this number go back to malloc; negative: no limit
    int m_CurrentFreeCount;
};
