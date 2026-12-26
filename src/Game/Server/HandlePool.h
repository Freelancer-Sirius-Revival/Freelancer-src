// The free and used handles of one kind of record.
//
// Retail: Server.dll.

#pragma once

#include <bitset>

// Gives out numbers below CAPACITY, each to one owner at a time.
class HandlePool
{
public:
    static constexpr unsigned int CAPACITY = 4096;
    static constexpr unsigned int NO_HANDLE = 0xffffffff;

    // The search starts after the last handle given out, so that a freed handle is not used again
    // soon. NO_HANDLE when all handles are in use.
    unsigned int Allocate()
    {
        for (unsigned int step = 1; step <= CAPACITY; ++step)
        {
            const unsigned int handle = (m_Last + step) % CAPACITY;
            if (!m_InUse[handle])
            {
                m_InUse[handle] = true;
                m_Last = handle;
                return handle;
            }
        }
        return NO_HANDLE;
    }

    // Throws std::out_of_range for a handle outside the pool.
    void Free(unsigned int handle) { m_InUse.reset(handle); }

private:
    std::bitset<CAPACITY> m_InUse;
    unsigned int m_Last = 0;
};
