// The runtime's lock: the critical section that guards exit.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

// Variables local to this file.
namespace
{
    CRITICAL_SECTION s_MovieLockOnexit;
    int s_MovieLocksReady = 0;
} // namespace

// Retail: 0x06ad22e5
void MovieInitStaticLocks()
{
    if (s_MovieLocksReady != 0)
    {
        return;
    }
    InitializeCriticalSection(&s_MovieLockOnexit);
    s_MovieLocksReady = 1;
}

// Retail: 0x06ad157a
void MovieLockOnexit()
{
    EnterCriticalSection(&s_MovieLockOnexit);
}
