// Heap, a small pool allocator that hands out fixed-size blocks from a free list.
//
// The class is declared in Heap.h.
//
// Retail: Common.dll, class Heap.

#include "Common/CmnMisc.h"
#include "Common/Heap.h"

#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    // The byte a block on the free list is filled with.
    const int FREED_BLOCK_FILL = 0xCD;
} // namespace

// ============================================================================
// Heap
// ============================================================================

// Retail: 0x062ad450
Heap::Heap(unsigned int elementSize, int maxFreeCount)
    : m_ElementSize(elementSize), m_FreeList(nullptr), m_MaxFreeCount(maxFreeCount), m_CurrentFreeCount(0)
{
}

// Retail: 0x0630e580
void* Heap::Malloc()
{
    if (m_FreeList != nullptr)
    {
        FreeBlock* block = m_FreeList;
        m_FreeList = block->Next;
        --m_CurrentFreeCount;
        return block;
    }
    return malloc(m_ElementSize);
}

// Keeps blocks for reuse up to the free list limit. A negative limit is unlimited.
// Retail: 0x0630e5a0
void Heap::Free(void* ptr)
{
    if (m_MaxFreeCount <= m_CurrentFreeCount && m_MaxFreeCount >= 0)
    {
        free(ptr);
        return;
    }

    memset(ptr, FREED_BLOCK_FILL, m_ElementSize);


    ++m_CurrentFreeCount;
    FreeBlock* const block = static_cast<FreeBlock*>(ptr);
    block->Next = m_FreeList;
    m_FreeList = block;
}

// Returns every pooled block to the CRT. Outstanding allocations stay valid.
// Retail: 0x0630e600
void Heap::Shrink()
{
    FreeBlock* node = m_FreeList;
    while (node != nullptr)
    {
        FreeBlock* const next = node->Next;
        free(node);
        node = next;
    }
    m_CurrentFreeCount = 0;
    m_FreeList = nullptr;
}
