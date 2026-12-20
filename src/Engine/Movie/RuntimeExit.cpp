// Runtime errors and exit: the R60xx message box, exit and _amsg_exit, the onexit table and its
// .CRT$XIC initialiser.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <string.h>

// Variables local to this file.
namespace
{
    int s_MovieExitInProgress = 0;

    void (__cdecl** g_MovieOnexitBegin)() = nullptr;
    void (__cdecl** g_MovieOnexitEnd)() = nullptr;
} // namespace

struct MovieRuntimeErrorEntry
{
    uint32_t Code;
    const char* Text;
};

// Helpers local to this file.
namespace
{
    const MovieRuntimeErrorEntry MOVIE_RUNTIME_ERRORS[] = {
        { 0x0A, "\r\nabnormal program termination\r\n" },
        { 0x18, "R6024\r\n- not enough space for _onexit/atexit table\r\n" },
    };

    // Load user32 MessageBoxA / GetActiveWindow / GetLastActivePopup.
    // Retail: 0x06ad6790
    int MovieRuntimeMessageBox(const char* text, const char* caption, unsigned int flags)
    {
        static int (WINAPI* gMessageBoxA)(HWND, LPCSTR, LPCSTR, UINT) = nullptr;
        static HWND (WINAPI* gGetActiveWindow)() = nullptr;
        static HWND (WINAPI* gGetLastActivePopup)(HWND) = nullptr;
        if (gMessageBoxA == nullptr)
        {
            HMODULE user = LoadLibraryA("user32.dll");
            if (user == nullptr)
            {
                return 0;
            }
            gMessageBoxA = (int (WINAPI*)(HWND, LPCSTR, LPCSTR, UINT))GetProcAddress(user, "MessageBoxA");
            if (gMessageBoxA == nullptr)
            {
                return 0;
            }
            gGetActiveWindow = (HWND (WINAPI*)())GetProcAddress(user, "GetActiveWindow");
            gGetLastActivePopup = (HWND (WINAPI*)(HWND))GetProcAddress(user, "GetLastActivePopup");
        }
        HWND owner = nullptr;
        if (gGetActiveWindow != nullptr)
        {
            owner = gGetActiveWindow();
            if (owner != nullptr && gGetLastActivePopup != nullptr)
            {
                owner = gGetLastActivePopup(owner);
            }
        }
        return gMessageBoxA(owner, text, caption, flags);
    }
} // namespace

// The "Microsoft Visual C++ Runtime Library" message box with the program's name and the text of
// the code.
// Retail: 0x06ad2df1
void MovieRuntimeError(unsigned int code)
{
    int count = (int)(sizeof(MOVIE_RUNTIME_ERRORS) / sizeof(MOVIE_RUNTIME_ERRORS[0]));
    int index = 0;
    while (index < count && MOVIE_RUNTIME_ERRORS[index].Code != code)
    {
        ++index;
    }
    if (index >= count)
    {
        return;
    }
    const char* text = MOVIE_RUNTIME_ERRORS[index].Text;
    char name[MAX_PATH];
    if (GetModuleFileNameA(nullptr, name, MAX_PATH) == 0)
    {
        strcpy(name, "<program name unknown>");
    }
    if (strlen(name) + 1 > 0x3Cu)
    {
        char* tail = name + strlen(name) - 0x3B;
        strncpy(tail, "...", 3);
    }
    char message[0xA4];
    strcpy(message, "Runtime Error!\n\nProgram: ");
    strcat(message, name);
    strcat(message, "\n\n");
    strcat(message, text);
    MovieRuntimeMessageBox(message, "Microsoft Visual C++ Runtime Library", 0x12010);
}

// Helpers local to this file.
namespace
{
    // SetUnhandledExceptionFilter(saved).
    // Retail: 0x06ad532e
    void MovieRestoreUnhandledFilter()
    {
        SetUnhandledExceptionFilter(g_MovieSavedFilter);
    }
} // namespace

// __exit: restores the unhandled exception filter and ends the process. A second exit while
// the first runs terminates the process.
// Retail: 0x06ad14b5
void MovieExit(int code)
{
    MovieLockOnexit();
    if (s_MovieExitInProgress == 1)
    {
        TerminateProcess(GetCurrentProcess(), (unsigned int)code);
    }
    MovieRestoreUnhandledFilter();
    s_MovieExitInProgress = 1;
    ExitProcess((unsigned int)code);
}

// Report the runtime error and exit with status 255.
// Retail: 0x06acff18
void MovieAmsgExit(int runtimeError)
{
    MovieRuntimeError((unsigned int)runtimeError);
    MovieExit(0xFF);
}

// Helpers local to this file.
namespace
{
    // malloc(0x80). Failure is __amsg_exit(0x18). Nothing calls the table's entries.
    // Returns 0: the UCRT treats a nonzero result as a failed .CRT$XI initializer.
    // Retail: 0x06acf888
    int __cdecl MovieInitOnexitTable()
    {
        MovieInitStaticLocks();
        if (g_MovieCrtHeap == nullptr)
        {
            MovieHeapInit();
        }
        void* block = MovieNhMalloc(0x80);
        g_MovieOnexitBegin = (void (__cdecl**)())block;
        if (block == nullptr)
        {
            MovieAmsgExit(0x18);
        }
        g_MovieOnexitBegin[0] = nullptr;
        g_MovieOnexitEnd = g_MovieOnexitBegin;
        return 0;
    }
} // namespace

#pragma section(".CRT$XIC", long, read)
extern "C" __declspec(allocate(".CRT$XIC")) int (__cdecl* g_MovieOnexitCrtInit)() = MovieInitOnexitTable;
#pragma comment(linker, "/include:_g_MovieOnexitCrtInit")
