// Memory of gundll.dll: heap blocks with tags, the library's operator new and delete, pools of
// equal elements and blobs.
//
// Retail: gundll.dll, operator new / delete, heap blocks and pools, shared pools.

#pragma once

#include <windows.h>

#include <cstddef>
#include <memory>
#include <new>

// The tags are four letters.
constexpr unsigned long GUN_HEAP_TAG_MEM = 0x6d654d5a;   // in front of a used block
constexpr unsigned long GUN_HEAP_TAG_END = 0x646e455a;   // behind the data
constexpr unsigned long GUN_HEAP_TAG_FREE = 0x6572465a;  // in front of a freed block
constexpr unsigned long GUN_POOL_TAG_FREE = 0x45524650;  // in front of a free element
constexpr unsigned long GUN_POOL_TAG_USED = 0x4c4f4f50;  // in front of a used element
constexpr unsigned long GUN_POOL_TAG_END = 0x444e4550;   // behind the data of an element

// The tags of operator new.
constexpr long GUN_ALLOC_TAG_HEAP = -1;    // a used block
constexpr long GUN_ALLOC_TAG_FREED = -3;   // a freed block

// null without memory.
void* GunHeapAlloc(unsigned long size);
// A block without GUN_HEAP_TAG_MEM is left alone.
void GunHeapFree(void* data);

// null without memory. Freed with GunFree.
void* GunAllocBlock(unsigned long size);
// The library's operator new; the same as GunAllocBlock.
void* GunAlloc(size_t size);
// The library's operator delete. null and blocks with an unknown tag are left alone.
void GunFree(void* data);

struct GunFreeDeleter
{
    void operator()(void* data) const { GunFree(data); }
};

// Owns a block of GunAlloc that holds a T or, for T[], an array.
template <typename T>
using GunBlockPtr = std::unique_ptr<T, GunFreeDeleter>;

// Copies length bytes of data into a new blob, which is one block of GunAlloc.
HRESULT GunCreateBlob(struct GunBlob** blob, unsigned long length, const void* data);

// Bytes points to the data behind this header, in the same block.
struct GunBlob
{
    unsigned long Length;
    unsigned char* Bytes;
};

typedef GunBlockPtr<GunBlob> GunBlobPtr;

// A pool of elements of one size. It keeps one freed element outside the lock and the others in a
// list. With guards every element has a tag in front and behind; an element with wrong tags is
// not used and not freed.
class GunPool
{
public:
    // elementSize is rounded up to a multiple of 4, elementsPerBlock so that a block fills whole
    // memory pages. The first block is made later.
    GunPool(unsigned long elementSize, unsigned long elementsPerBlock, bool useGuards);
    // Frees every element. No other thread may use the pool.
    ~GunPool();

    // E_OUTOFMEMORY without memory.
    HRESULT Grow();
    // null without memory or when the tags of the element are wrong.
    void* Alloc();
    // An element with wrong tags is ignored.
    void Free(void* element);
    // The caller holds the lock. false without memory.
    bool AddBlock();

private:
    unsigned long m_BlockSize;          // in bytes
    unsigned long m_ElementsPerBlock;
    unsigned long m_Stride;             // bytes per element with its tags
    unsigned long m_EndTagOffset;       // from the data to the tag behind it; 0 without guards
    bool m_UseGuards;
    void* m_Blocks;                     // linked through their first word
    void* m_FreeList;                   // linked through their first word
    void* volatile m_Cached;            // one freed element, used without the lock
    CRITICAL_SECTION m_Lock;
};

// A pool for all users of one element size: created by the first Acquire, deleted by the last
// Release.
template <unsigned long elementSize>
struct GunSharedPool
{
    // The first user creates the pool while the others wait.
    static void Acquire(unsigned long elementsPerBlock);
    static void Release();

    static inline volatile long s_Users = -1;
    static inline GunPool* volatile s_Pool = nullptr;
    static inline volatile bool s_Ready = false;
};

typedef GunSharedPool<0x0c> GunQueueLinkPool;
typedef GunSharedPool<0x10> GunHashNodePool;

// GunPool raises it until a block fills whole memory pages.
constexpr unsigned long GUN_SHARED_POOL_ELEMENTS_PER_BLOCK = 254;

template <unsigned long elementSize>
void GunSharedPool<elementSize>::Acquire(unsigned long elementsPerBlock)
{
    if (InterlockedIncrement(&s_Users) != 0)
    {
        while (!s_Ready)
            Sleep(0);
        return;
    }
    while (s_Ready)
        Sleep(0);
    GunPool* const newPool = new (std::nothrow) GunPool(elementSize, elementsPerBlock, false);
    if (newPool != nullptr)
    {
        if (newPool->Grow() >= 0)
        {
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&s_Pool), newPool);
            s_Ready = true;
            return;
        }
        delete newPool;
    }
    // Out of memory.
    InterlockedDecrement(&s_Users);
}

template <unsigned long elementSize>
void GunSharedPool<elementSize>::Release()
{
    if (!(InterlockedDecrement(&s_Users) < 0))
        return;

    GunPool* const oldPool = static_cast<GunPool*>(
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&s_Pool), nullptr));
    s_Ready = false;
    delete oldPool;
}
