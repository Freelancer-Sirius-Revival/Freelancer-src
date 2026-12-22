// MPCritSec, a Win32 critical section created on first lock; lock and unlock do nothing in
// single player.
//
// The class is declared in MarshalBuffer.h.
//
// Retail: Common.dll, class MPCritSec.

#include "Common/MarshalBuffer.h"
#include "Common/CmnMisc.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>

// ===========================================================================
// MPCritSec
// ===========================================================================

// The section bytes start zeroed.
// Retail: 0x06304750
MPCritSec::MPCritSec()
    : m_Initialized(false)
{
    memset(&m_CriticalSection, 0, sizeof(m_CriticalSection));
}

// Retail: 0x06304760
MPCritSec::~MPCritSec()
{
    if (m_Initialized)
    {
        m_Initialized = false;
        DeleteCriticalSection(&m_CriticalSection);
    }
}

// A no-op in single player.
// Retail: 0x06304780
void MPCritSec::Lock()
{
    if (g_SinglePlayer)
        return;
    if (!m_Initialized)
    {
        InitializeCriticalSection(&m_CriticalSection);
        m_Initialized = true;
    }
    EnterCriticalSection(&m_CriticalSection);
}

// No m_Initialized check.
// Retail: 0x063047b0
void MPCritSec::Unlock()
{
    if (g_SinglePlayer)
        return;
    LeaveCriticalSection(&m_CriticalSection);
}
