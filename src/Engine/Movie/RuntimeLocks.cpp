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
    CRITICAL_SECTION s_MovieLockSignal;
    CRITICAL_SECTION s_MovieLockHeap;
    CRITICAL_SECTION s_MovieLockOnexit;
    CRITICAL_SECTION s_MovieLockTableGuard;
    int s_MovieLocksReady = 0;
} // namespace

// The remaining locks are created on first use under MOVIE_LOCK_TABLE.
// Retail: 0x06ad22e5
void MovieInitStaticLocks()
{
    if (s_MovieLocksReady != 0)
    {
        return;
    }
    s_MovieLockTable[MOVIE_LOCK_SIGNAL] = &s_MovieLockSignal;
    s_MovieLockTable[MOVIE_LOCK_HEAP] = &s_MovieLockHeap;
    s_MovieLockTable[MOVIE_LOCK_ONEXIT] = &s_MovieLockOnexit;
    s_MovieLockTable[MOVIE_LOCK_TABLE] = &s_MovieLockTableGuard;
    InitializeCriticalSection(s_MovieLockTable[MOVIE_LOCK_TABLE]);
    InitializeCriticalSection(s_MovieLockTable[MOVIE_LOCK_ONEXIT]);
    InitializeCriticalSection(s_MovieLockTable[MOVIE_LOCK_HEAP]);
    InitializeCriticalSection(s_MovieLockTable[MOVIE_LOCK_SIGNAL]);
    s_MovieLocksReady = 1;
}

// LeaveCriticalSection(table[index]).
// Retail: 0x06ad23db
void MovieUnlock(int index)
{
    LeaveCriticalSection(s_MovieLockTable[index]);
}

// Allocate before locking the table, then check whether another thread filled the slot.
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
        MovieLock(MOVIE_LOCK_TABLE);
        if (*slot == nullptr)
        {
            InitializeCriticalSection(created);
            *slot = created;
        }
        else
        {
            MovieHeapFree(created);
        }
        MovieUnlock(MOVIE_LOCK_TABLE);
    }
    EnterCriticalSection(*slot);
}

// Retail: 0x06ad157a
void MovieLockOnexit()
{
    MovieLock(MOVIE_LOCK_ONEXIT);
}

// Retail: 0x06ad1583
void MovieUnlockOnexit()
{
    MovieUnlock(MOVIE_LOCK_ONEXIT);
}
