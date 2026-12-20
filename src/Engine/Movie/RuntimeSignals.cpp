// The runtime's per-thread data and the unhandled exception filter with its .CRT$XID initialiser.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter = nullptr;

// Variables local to this file.
namespace
{
    DWORD s_MovieTlsIndex = TLS_OUT_OF_INDEXES;
} // namespace

// The block DllMain stores in the runtime's TLS slot. Nothing reads it; the load fails when it
// cannot be created.
struct MovieThreadData
{
    uint32_t ThreadID;              // GetCurrentThreadId
    uint32_t ThreadHandle;          // 0xFFFFFFFF
};

// TlsAlloc, then the first per-thread block. 0 if either step fails.
// Retail: 0x06ad12fc
int MovieInitThreadData()
{
    MovieInitStaticLocks();
    DWORD index = TlsAlloc();
    s_MovieTlsIndex = index;
    if (index == TLS_OUT_OF_INDEXES)
    {
        return 0;
    }
    MovieThreadData* ptd = (MovieThreadData*)MovieCrtCalloc(1, sizeof(MovieThreadData));
    if (ptd == nullptr)
    {
        return 0;
    }
    if (TlsSetValue(s_MovieTlsIndex, ptd) == 0)
    {
        return 0;
    }
    ptd->ThreadHandle = ptd->ThreadHandle | 0xFFFFFFFF;
    ptd->ThreadID = GetCurrentThreadId();
    return 1;
}

// Helpers local to this file.
namespace
{
    // Reports abnormal termination and exits with code 3, as raise(SIGABRT) does without a
    // handler.
    // Retail: 0x06ad089c
    void MovieCppTerminate()
    {
        MovieRuntimeError(0x0A);
        MovieExit(3);
    }

    // 1 when IsBadCodePtr says the pointer is code.
    // Retail: 0x06ad5373
    int MovieFilterIsCode(void* pointer)
    {
        if (IsBadCodePtr((FARPROC)pointer) != 0)
        {
            return 0;
        }
        return 1;
    }

    // A C++ exception (0xE06D7363, magic 0x19930520) goes to MovieCppTerminate; anything else
    // goes to the saved filter when it is code.
    // Retail: 0x06ad52d7
    LONG WINAPI MovieUnhandledFilter(EXCEPTION_POINTERS* pointers)
    {
        EXCEPTION_RECORD* record = pointers->ExceptionRecord;
        if (record->ExceptionCode == 0xE06D7363
            && record->NumberParameters == 3
            && record->ExceptionInformation[0] == 0x19930520)
        {
            MovieCppTerminate();
            return 0;
        }
        if (g_MovieSavedFilter != nullptr && MovieFilterIsCode((void*)g_MovieSavedFilter) != 0)
        {
            return g_MovieSavedFilter(pointers);
        }
        return 0;
    }

    // Install the filter and keep whatever was there before.
    // .CRT$XI initializers are int(*)() and a nonzero return aborts DLL load.
    // Retail: 0x06ad531d
    int __cdecl MovieInstallExceptionFilter()
    {
        g_MovieSavedFilter = SetUnhandledExceptionFilter(MovieUnhandledFilter);
        return 0;
    }
} // namespace

#pragma section(".CRT$XID", long, read)
extern "C" __declspec(allocate(".CRT$XID")) int (__cdecl* g_MovieFilterCrtInit)() = MovieInstallExceptionFilter;
#pragma comment(linker, "/include:_g_MovieFilterCrtInit")
