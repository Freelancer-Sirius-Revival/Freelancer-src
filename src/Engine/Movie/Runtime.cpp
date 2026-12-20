// DllMain of the C runtime that movie.dll links statically. The runtime itself is in
// RuntimeLocks.cpp, Heap.cpp, RuntimeExit.cpp and RuntimeSignals.cpp, with the shared
// declarations in RuntimeInternal.h.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

// PROCESS_ATTACH calls MovieInitThreadData; a zero result calls MovieHeapShutdown and returns 0.
// Retail: 0x06acfda2
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID Reserved)
{
    (void)module;
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        if (MovieInitThreadData() == 0)
        {
            MovieHeapShutdown();
            return FALSE;
        }
    }
    return TRUE;
}
