// The function every function of the coverage build calls first (compiler option /Gh). It marks the
// caller in a file that is mapped into memory, so the marks stay when the process is ended from outside.
//
// The file is %FL_COVERAGE_DIR%\<exe>.<process id>.<module>.hits: one byte for every 16 bytes of the module's
// image. Functions start at a multiple of 16 bytes, so no two share a byte. Without the variable the marks go to
// memory of the process only.
#include <windows.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

static unsigned char* s_Hits = nullptr;

static const char* FileNameOf(const char* const path)
{
    const char* name = path;
    for (const char* c = path; *c != '\0'; ++c)
    {
        if (*c == '\\' || *c == '/')
        {
            name = c + 1;
        }
    }
    return name;
}

static void AppendNumber(char* const text, const DWORD number)
{
    char digits[11];
    int at = sizeof(digits) - 1;
    digits[at] = '\0';
    DWORD rest = number;
    do
    {
        digits[--at] = (char)('0' + rest % 10);
        rest /= 10;
    } while (rest != 0);
    lstrcatA(text, digits + at);
}

static unsigned char* MapHitFile(const DWORD size)
{
    static char path[4 * MAX_PATH];
    const DWORD length = GetEnvironmentVariableA("FL_COVERAGE_DIR", path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return nullptr;
    }
    static char module[MAX_PATH];
    GetModuleFileNameA(nullptr, module, MAX_PATH - 1);
    lstrcatA(path, "\\");
    lstrcatA(path, FileNameOf(module));
    lstrcatA(path, ".");
    AppendNumber(path, GetCurrentProcessId());
    lstrcatA(path, ".");
    GetModuleFileNameA((HMODULE)&__ImageBase, module, MAX_PATH - 1);
    lstrcatA(path, FileNameOf(module));
    lstrcatA(path, ".hits");

    // OPEN_ALWAYS: a DLL that is loaded a second time adds to its marks.
    const HANDLE file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return nullptr;
    }
    const HANDLE mapping = CreateFileMappingA(file, nullptr, PAGE_READWRITE, 0, size, nullptr);
    CloseHandle(file);
    if (mapping == nullptr)
    {
        return nullptr;
    }
    void* const view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, size);
    CloseHandle(mapping);
    return static_cast<unsigned char*>(view);
}

static void __cdecl OpenHits()
{
    const DWORD error = GetLastError();
    const IMAGE_NT_HEADERS* const headers = (const IMAGE_NT_HEADERS*)((const char*)&__ImageBase + __ImageBase.e_lfanew);
    const DWORD size = headers->OptionalHeader.SizeOfImage / 16 + 1;
    unsigned char* hits = MapHitFile(size);
    if (hits == nullptr)
    {
        hits = static_cast<unsigned char*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    s_Hits = hits;
    SetLastError(error);
}

extern "C" __declspec(naked) void __cdecl _penter()
{
    __asm
    {
        push eax
        push ecx
    mark:
        mov ecx, s_Hits
        test ecx, ecx
        jz open
        mov eax, [esp + 8]
        sub eax, offset __ImageBase
        shr eax, 4
        mov byte ptr [ecx + eax], 1
        pop ecx
        pop eax
        ret
    open:
        push edx
        call OpenHits
        pop edx
        jmp mark
    }
}
