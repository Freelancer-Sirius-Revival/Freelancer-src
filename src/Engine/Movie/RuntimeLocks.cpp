// The runtime's locks: the static lock table, the four locks created at start-up and the
// ones created on first use.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

// Helpers local to this file.
namespace
{
    const int MOVIE_LOCK_COUNT = 0x30;
    CRITICAL_SECTION* s_MovieLockTable[MOVIE_LOCK_COUNT];
    CRITICAL_SECTION s_MovieLockIo;
    CRITICAL_SECTION s_MovieLockHeap;
    CRITICAL_SECTION s_MovieLockOnexit;
    CRITICAL_SECTION s_MovieLockAlloc;
    int s_MovieLocksReady = 0;
} // namespace

// InitializeCriticalSection on the four static lock objects, in table slots 1, 9, 0xD and 0x11.
// Retail: 0x06ad22e5
void MovieInitStaticLocks()
{
    if (s_MovieLocksReady != 0)
    {
        return;
    }
    s_MovieLockTable[1] = &s_MovieLockIo;
    s_MovieLockTable[9] = &s_MovieLockHeap;
    s_MovieLockTable[0x0D] = &s_MovieLockOnexit;
    s_MovieLockTable[0x11] = &s_MovieLockAlloc;
    InitializeCriticalSection(s_MovieLockTable[0x11]);
    InitializeCriticalSection(s_MovieLockTable[0x0D]);
    InitializeCriticalSection(s_MovieLockTable[9]);
    InitializeCriticalSection(s_MovieLockTable[1]);
    s_MovieLocksReady = 1;
}

// LeaveCriticalSection(table[index]).
// Retail: 0x06ad23db
void MovieUnlock(int index)
{
    LeaveCriticalSection(s_MovieLockTable[index]);
}

// Create the CRITICAL_SECTION on first use, then enter it.
// Retail: 0x06ad237a
void MovieLock(int index)
{
    CRITICAL_SECTION** slot = &s_MovieLockTable[index];
    if (*slot == nullptr)
    {
        CRITICAL_SECTION* created = (CRITICAL_SECTION*)MovieNhMalloc(sizeof(CRITICAL_SECTION), 0);
        if (created == nullptr)
        {
            MovieAmsgExit(0x11);
        }
        MovieLock(0x11);
        if (*slot == nullptr)
        {
            InitializeCriticalSection(created);
            *slot = created;
        }
        else
        {
            MovieHeapFree(created);
        }
        MovieUnlock(0x11);
    }
    EnterCriticalSection(*slot);
}

// _lock(0xD).
// Retail: 0x06ad157a
void MovieLockOnexit()
{
    MovieLock(0x0D);
}

// _unlock(0xD).
// Retail: 0x06ad1583
void MovieUnlockOnexit()
{
    MovieUnlock(0x0D);
}
