// The Async work-item service: AddWork runs an Action on the calling thread at once, so the
// "asynchronous" queue never holds anything.
//
// Without m_DeleteWhenDone the Action keeps an event that AddWork signals after the run, for a
// caller that waits on it. The declarations are in Async.h.
//
// Retail: Common.dll, namespace Async.

#include "Common/Async.h"

#include <cstdlib>
#include <windows.h>

namespace Async
{
    // Retail: 0x062fd400
    CAction::CAction(bool deleteWhenDone)
    {
        m_DeleteWhenDone = deleteWhenDone;
        m_Event = nullptr;
    }

    // Copies both fields, the event handle included.
    // Retail: 0x062fd420
    CAction::CAction(CAction const& other)
    {
        m_DeleteWhenDone = other.m_DeleteWhenDone;
        m_Event = other.m_Event;
    }

    // Retail: 0x062fd540
    CAction::~CAction()
    {
        if (m_Event != nullptr)
            CloseHandle(m_Event);
    }

    // Retail: 0x062fd560
    void* CAction::operator new(size_t size)
    {
        return malloc(size);
    }

    // Retail: 0x062fd570
    void CAction::operator delete(void* ptr)
    {
        free(ptr);
    }

    // Runs the action here, then deletes it or signals its completion event.
    // Retail: 0x062fd580
    bool __cdecl AddWork(CAction* work)
    {
        if (!work->IsDeleteWhenDone())
            work->SetEvent(CreateEventA(nullptr, FALSE, FALSE, nullptr));

        work->Run();

        if (work->IsDeleteWhenDone())
        {
            delete work;
            return true;
        }

        SetEvent(work->GetEvent());
        return true;
    }
}
