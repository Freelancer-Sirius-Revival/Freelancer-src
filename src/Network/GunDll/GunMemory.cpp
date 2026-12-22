// Heap blocks with tags, the library's operator new and delete, pools and blobs.
//
// Retail: gundll.dll, operator new / delete, heap blocks and pools.

#include "GunMemory.h"

#include <string.h>

// Types and constants local to this file.
namespace
{
    // In front of the data; GUN_HEAP_TAG_END follows it.
    struct GunHeapHeader
    {
        unsigned long Tag;      // GUN_HEAP_TAG_*
        unsigned long Size;     // of the data, in bytes
    };

    // In front of the data of operator new.
    struct GunAllocHeader
    {
        long Tag;               // GUN_ALLOC_TAG_*
        long Unused;            // keeps the data 8-byte aligned
    };

    constexpr unsigned long POOL_LINK_SIZE = sizeof(void*);
    // The link word and 12 bytes that stay unused.
    constexpr unsigned long POOL_BLOCK_OVERHEAD = 0x10;
} // namespace

// Retail: 0x1000c1b0
void* GunHeapAlloc(unsigned long size)
{
    GunHeapHeader* const header = static_cast<GunHeapHeader*>(
        HeapAlloc(GetProcessHeap(), 0, sizeof(GunHeapHeader) + size + sizeof(GUN_HEAP_TAG_END)));
    if (header == nullptr)
        return nullptr;
    header->Size = size;
    header->Tag = GUN_HEAP_TAG_MEM;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(header) + size + sizeof(GunHeapHeader)) =
        GUN_HEAP_TAG_END;
    return header + 1;
}

// Retail: 0x1000c290
void GunHeapFree(void* data)
{
    if (data == nullptr)
        return;
    GunHeapHeader* const header = static_cast<GunHeapHeader*>(data) - 1;
    if (header->Tag != GUN_HEAP_TAG_MEM)
        return;
    header->Tag = GUN_HEAP_TAG_FREE;
    *reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(header) + header->Size + sizeof(GunHeapHeader)) = 0;
    HeapFree(GetProcessHeap(), 0, header);
}

// Retail: 0x10001d20
void* GunAllocBlock(unsigned long size)
{
    GunAllocHeader* const header = static_cast<GunAllocHeader*>(GunHeapAlloc(sizeof(GunAllocHeader) + size));
    if (header == nullptr)
        return nullptr;
    header->Tag = GUN_ALLOC_TAG_HEAP;
    return header + 1;
}

// Retail: 0x10001d50
void* GunAlloc(size_t size)
{
    return GunAllocBlock((unsigned long)size);
}

// A block with an unknown tag is left alone.
// Retail: 0x10001d60
void GunFree(void* data)
{
    if (data == nullptr)
        return;
    GunAllocHeader* const header = static_cast<GunAllocHeader*>(data) - 1;
    if (header->Tag == GUN_ALLOC_TAG_HEAP)
    {
        header->Tag = GUN_ALLOC_TAG_FREED;
        GunHeapFree(header);
    }
}

// operator new and delete for the whole library. The library's own objects use the nothrow form.
void* __cdecl operator new(size_t size)
{
    void* const data = GunAlloc(size);
    if (data == nullptr)
        throw std::bad_alloc();
    return data;
}

void* __cdecl operator new[](size_t size)
{
    return operator new(size);
}

void* __cdecl operator new(size_t size, const std::nothrow_t&) noexcept
{
    return GunAlloc(size);
}

void* __cdecl operator new[](size_t size, const std::nothrow_t&) noexcept
{
    return GunAlloc(size);
}

void __cdecl operator delete(void* data) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data) noexcept
{
    GunFree(data);
}

void __cdecl operator delete(void* data, size_t) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data, size_t) noexcept
{
    GunFree(data);
}

void __cdecl operator delete(void* data, const std::nothrow_t&) noexcept
{
    GunFree(data);
}

void __cdecl operator delete[](void* data, const std::nothrow_t&) noexcept
{
    GunFree(data);
}

// Retail: 0x1000c140
HRESULT GunCreateBlob(GunBlob** blob, unsigned long length, const void* data)
{
    GunBlob* const newBlob = static_cast<GunBlob*>(GunAlloc(sizeof(GunBlob) + length));
    if (newBlob == nullptr)
        return E_OUTOFMEMORY;
    newBlob->Bytes = reinterpret_cast<unsigned char*>(newBlob + 1);
    newBlob->Length = length;
    memcpy(newBlob + 1, data, length);
    *blob = newBlob;
    return S_OK;
}

// A block fills whole memory pages and holds as many elements as fit.
// Retail: 0x1000c2e0
GunPool::GunPool(unsigned long elementSize, unsigned long elementsPerBlockIn, bool useGuardsIn)
{
    if (elementSize < POOL_LINK_SIZE)
        elementSize = POOL_LINK_SIZE;
    if (elementsPerBlockIn == 0)
        elementsPerBlockIn = 1;
    const unsigned long alignedSize = (elementSize + POOL_LINK_SIZE - 1) & ~(POOL_LINK_SIZE - 1);
    m_Blocks = nullptr;
    m_Cached = nullptr;
    m_FreeList = nullptr;
    m_UseGuards = useGuardsIn;
    if (!useGuardsIn)
    {
        m_Stride = alignedSize;
        m_EndTagOffset = 0;
    }
    else
    {
        m_Stride = alignedSize + 8;
        m_EndTagOffset = alignedSize;
    }
    InitializeCriticalSection(&m_Lock);

    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const unsigned long needed = m_Stride * elementsPerBlockIn + POOL_BLOCK_OVERHEAD;
    unsigned long pages = needed / info.dwPageSize;
    for (unsigned long bytes = info.dwPageSize * pages; bytes < needed; bytes += info.dwPageSize)
        ++pages;
    m_ElementsPerBlock = (info.dwPageSize * pages - POOL_BLOCK_OVERHEAD) / m_Stride;
    m_BlockSize = m_ElementsPerBlock * m_Stride + POOL_BLOCK_OVERHEAD;
}

// Retail: 0x1000c3a0
GunPool::~GunPool()
{
    EnterCriticalSection(&m_Lock);
    void* block = m_Blocks;
    while (block != nullptr)
    {
        void* const next = *static_cast<void**>(block);
        GunHeapFree(block);
        block = next;
    }
    DeleteCriticalSection(&m_Lock);
}

// Retail: 0x1000c3d0
HRESULT GunPool::Grow()
{
    EnterCriticalSection(&m_Lock);
    if (!AddBlock())
    {
        LeaveCriticalSection(&m_Lock);
        return E_OUTOFMEMORY;
    }
    LeaveCriticalSection(&m_Lock);
    return S_OK;
}

// Retail: 0x1000c410
void* GunPool::Alloc()
{
    unsigned long* element =
        static_cast<unsigned long*>(InterlockedExchangePointer(&m_Cached, nullptr));
    if (element == nullptr)
    {
        EnterCriticalSection(&m_Lock);
        if (m_FreeList == nullptr && !AddBlock())
        {
            LeaveCriticalSection(&m_Lock);
            return nullptr;
        }
        element = static_cast<unsigned long*>(m_FreeList);
        m_FreeList = *reinterpret_cast<void**>(element);
        LeaveCriticalSection(&m_Lock);
    }
    if (!m_UseGuards)
        return element;

    unsigned long* const endTag =
        reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(element) + m_EndTagOffset);
    if (element[-1] != GUN_POOL_TAG_FREE)
        return nullptr;
    if (*endTag != GUN_POOL_TAG_END)
        return nullptr;
    element[-1] = GUN_POOL_TAG_USED;
    *endTag = GUN_POOL_TAG_END;
    return element;
}

// The element goes into the cache; the one that was there goes onto the free list.
// Retail: 0x1000c4c0
void GunPool::Free(void* elementIn)
{
    unsigned long* const element = static_cast<unsigned long*>(elementIn);
    if (m_UseGuards)
    {
        if (element[-1] != GUN_POOL_TAG_USED)
            return;
        if (*reinterpret_cast<unsigned long*>(reinterpret_cast<unsigned char*>(element) + m_EndTagOffset) !=
            GUN_POOL_TAG_END)
            return;
        element[-1] = GUN_POOL_TAG_FREE;
    }
    void* const displaced = InterlockedExchangePointer(&m_Cached, element);
    if (displaced != nullptr)
    {
        EnterCriticalSection(&m_Lock);
        *static_cast<void**>(displaced) = m_FreeList;
        m_FreeList = displaced;
        LeaveCriticalSection(&m_Lock);
    }
}

// Retail: 0x1000c590
bool GunPool::AddBlock()
{
    unsigned char* const block = static_cast<unsigned char*>(GunHeapAlloc(m_BlockSize));
    if (block == nullptr)
        return false;
    *reinterpret_cast<void**>(block) = m_Blocks;
    m_Blocks = block;
    unsigned char* element = block + POOL_LINK_SIZE;
    if (!m_UseGuards)
    {
        for (unsigned long index = 0; index < m_ElementsPerBlock; ++index)
        {
            *reinterpret_cast<void**>(element) = m_FreeList;
            m_FreeList = element;
            element += m_Stride;
        }
    }
    else
    {
        for (unsigned long index = 0; index < m_ElementsPerBlock; ++index)
        {
            reinterpret_cast<unsigned long*>(element)[0] = GUN_POOL_TAG_FREE;
            *reinterpret_cast<unsigned long*>(element + m_EndTagOffset + 4) = GUN_POOL_TAG_END;
            reinterpret_cast<void**>(element)[1] = m_FreeList;
            m_FreeList = element + 4;
            element += m_Stride;
        }
    }
    return true;
}
