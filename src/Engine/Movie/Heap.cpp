// The runtime's heap: a private Win32 heap with malloc, calloc and free on top of it.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

HANDLE g_MovieCrtHeap = nullptr;

// Creates the private heap; 0 when that fails.
// Retail: 0x06ad2cad
int MovieHeapInit()
{
    HANDLE heap = HeapCreate(0, 0x1000, 0);
    g_MovieCrtHeap = heap;
    if (heap == nullptr)
    {
        return 0;
    }
    return 1;
}

// Retail: 0x06ad2d0a
void MovieHeapShutdown()
{
    HeapDestroy(g_MovieCrtHeap);
}

// Helpers local to this file.
namespace
{
    // Round up to a multiple of 16 bytes, with a minimum allocation of 16.
    unsigned int MovieRoundHeapSize(unsigned int size)
    {
        if (size == 0)
        {
            size = 1;
        }
        size = size + 0x0F;
        size = (size & 0xFFFFFF00) | (size & 0xF0);
        return size;
    }

    // Retail: 0x06ad0991
    void* MovieHeapAlloc(unsigned int size)
    {
        size = MovieRoundHeapSize(size);
        return HeapAlloc(g_MovieCrtHeap, 0, size);
    }
} // namespace

// A zeroed block of count * size bytes; null when the heap has no room.
// Retail: 0x06ad5414
void* MovieCrtCalloc(unsigned int count, unsigned int size)
{
    unsigned int product = count * size;
    unsigned int ask = product;
    if (product <= 0xFFFFFFE0)
    {
        if (ask == 0)
        {
            ask = 1;
        }
        ask = (ask + 0x0F) & 0xFFFFFFF0;
    }
    if (ask > 0xFFFFFFE0)
    {
        return nullptr;
    }
    return HeapAlloc(g_MovieCrtHeap, HEAP_ZERO_MEMORY, ask);
}

// Null for a size above 0xFFFFFFE0 or when the heap has no room; the runtime has no new handler.
// Retail: 0x06ad0965
void* MovieNhMalloc(unsigned int size)
{
    if (size > 0xFFFFFFE0)
    {
        return nullptr;
    }
    return MovieHeapAlloc(size);
}

// Retail: 0x06ad07b3
void MovieHeapFree(void* block)
{
    if (block == nullptr)
    {
        return;
    }
    HeapFree(g_MovieCrtHeap, 0, block);
}
