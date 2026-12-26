// The allocator of the event queues, the DirectPlay client and the send buffers, on the process
// heap. The whole library uses one object.
//
// The methods are the first ones of IMalloc, but QueryInterface does not answer IID_IMalloc.
//
// Retail: gundll.dll, class CAllocator.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator
{
public:
    // E_INVALIDARG for a null allocator, E_OUTOFMEMORY without memory.
    static HRESULT __stdcall Create(CGunAllocator** allocator);

    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object);
    virtual ULONG __stdcall AddRef();
    virtual ULONG __stdcall Release();
    virtual void* __stdcall Alloc(SIZE_T size);
    // Moves the block to a new one, which must not be smaller. null, with the old block kept,
    // without memory.
    virtual void* __stdcall Realloc(void* block, SIZE_T size);
    virtual void __stdcall Free(void* block);
    virtual SIZE_T __stdcall GetSize(const void* block) const;

private:
    HANDLE m_Heap;               // the process heap
    volatile long m_RefCount;
};

// Created once and never released.
extern CGunAllocator* g_GunAllocator;

// Creates g_GunAllocator on the first call. null without memory.
CGunAllocator* GunCreateGlobalAllocator();
