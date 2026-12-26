// Work items. They run at once on the calling thread.
//
// Retail: Common.dll, namespace Async.

#pragma once

#include "Exports.h"

#include <cstddef>
#include <windows.h>

namespace Async
{
    // With deleteWhenDone AddWork deletes the item after Run. Else it signals the event, which the
    // item owns.
    struct COMMON_API CAction  // retail: Action
    {
    public:
        CAction(bool deleteWhenDone = false);
        CAction(const CAction&) = delete;
        CAction& operator=(const CAction&) = delete;

        virtual void Run() = 0;
        virtual ~CAction();

        static void* operator new(size_t size);
        static void operator delete(void* ptr);

    public:
        bool IsDeleteWhenDone() const { return m_DeleteWhenDone; }
        HANDLE GetEvent() const { return m_Event; }
        void SetEvent(HANDLE value) { m_Event = value; }

    private:
        bool m_DeleteWhenDone;
        HANDLE m_Event;
    };

    // Runs the item. An item that is not deleted gets a new event each time. Always true.
    COMMON_API bool __cdecl AddWork(CAction* work);
}
