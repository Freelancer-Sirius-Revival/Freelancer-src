// Work items, which run at once on the calling thread.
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

    // Retail: 0x062fd580
    bool __cdecl AddWork(CAction* work)
    {
        if (!work->IsDeleteWhenDone())
        {
            if (work->GetEvent() != nullptr)
                CloseHandle(work->GetEvent());
            work->SetEvent(CreateEventA(nullptr, FALSE, FALSE, nullptr));
        }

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
