// fl_probe.cpp -- In-game DACOM [Libraries] probe DLL for automated rendering,
// wireframe toggling, in-process virtual mouse/keyboard input, PNG screenshot
// capture, Media Foundation MP4 video capture, a game-event trace of Content.dll's
// Server.dll calls, JSONL logging, and clean exit.
//
// Built as a 32-bit x86 DLL matching Freelancer's DACOM/IRenderPipeline/DirectInput8
// ABI without depending on src/ headers or modifying any game binaries.
//
// This file: the JSONL event logger, the shared hook state, IAT patching, the fault log,
// startup and DllMain. The other sources of the probe are in probe/.

#include "probe/probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Structured JSONL event logger
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_Lock;
FILE* g_LogFile = nullptr;
std::string g_LogPath;
std::string g_ScenarioPath;
std::string g_OutDir;
ProbeConfig g_Config;
ULONGLONG g_AttachTickMs = 0;
// Gameplay trace (trace = true): FL_PROBE_TRACE, one JSON object per line.
std::string g_TracePath;
FILE* g_TraceFile = nullptr;

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned int>(c));
                out += hex;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

double ElapsedSec() {
    const ULONGLONG now = GetTickCount64();
    return static_cast<double>(now - g_AttachTickMs) / 1000.0;
}

void WriteLogLine(const std::string& jsonBody) {
    EnterCriticalSection(&g_Lock);
    if (!g_LogFile && !g_LogPath.empty()) {
        EnsureParentDirectories(g_LogPath);
        g_LogFile = std::fopen(g_LogPath.c_str(), "ab");
    }
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), jsonBody.c_str());
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// ---------------------------------------------------------------------------
// Global hook & state machine tracking
// ---------------------------------------------------------------------------

HMODULE g_SelfModule = nullptr;
uintptr_t g_SelfBase = 0;
uintptr_t g_SelfEnd = 0;
uintptr_t g_Rp9Base = 0;
uintptr_t g_Rp9End = 0;
std::string g_ScenarioRelPath;

IComponentFactory* g_OrigDirectX9Factory = nullptr;
bool g_VtableHooked = false;
bool g_SubVtablesHooked = false;
void** g_HookedVtable = nullptr;
void* g_PipelineSelf = nullptr;
ptrdiff_t g_RpDrawOffset = 0;
ptrdiff_t g_RpVbOffset = 0;

FnGetPipelineState g_OrigGetPipelineState = nullptr;
FnCreateBuffers g_OrigCreateBuffers = nullptr;
FnDestroyGpuResources g_OrigDestroyGpuResources = nullptr;
FnClearBuffers g_OrigClearBuffers = nullptr;
FnSwapBuffers g_OrigSwapBuffers = nullptr;
FnLockBuffer g_OrigLockBuffer = nullptr;
FnUnlockBuffer g_OrigUnlockBuffer = nullptr;
FnSetViewportRect g_OrigSetViewportRect = nullptr;
FnGetViewportRect g_OrigGetViewportRect = nullptr;
FnSetDepthRange g_OrigSetDepthRange = nullptr;
FnGetDepthRange g_OrigGetDepthRange = nullptr;
FnSetWorld g_OrigSetWorld = nullptr;
FnGetWorld g_OrigGetWorld = nullptr;
FnSetView g_OrigSetView = nullptr;
FnGetView g_OrigGetView = nullptr;
FnSetModelview g_OrigSetModelview = nullptr;
FnSetProjection g_OrigSetProjection = nullptr;
FnGetProjection g_OrigGetProjection = nullptr;
FnSetLookat g_OrigSetLookat = nullptr;
FnSetOrtho g_OrigSetOrtho = nullptr;
FnSetPerspective g_OrigSetPerspective = nullptr;
FnDestroyTexture g_OrigDestroyTexture = nullptr;
FnGetTextureFormat g_OrigGetTextureFormat = nullptr;
FnGetTextureDim g_OrigGetTextureDim = nullptr;
FnBeginScene g_OrigBeginScene = nullptr;
FnEndScene g_OrigEndScene = nullptr;
FnResetRenderStates g_OrigResetRenderStates = nullptr;
FnSetRenderState g_OrigSetRenderState = nullptr;
FnGetRenderState g_OrigGetRenderState = nullptr;
FnSetTextureStageState g_OrigSetTextureStageState = nullptr;
FnGetTextureStageState g_OrigGetTextureStageState = nullptr;
FnSetTextureStageTexture g_OrigSetTextureStageTexture = nullptr;
FnGetTextureStageTexture g_OrigGetTextureStageTexture = nullptr;
FnDrawPrimitive g_OrigDrawPrimitive = nullptr;
FnDrawIndexedPrimitiveUp g_OrigDrawIndexedPrimitiveUp = nullptr;
FnDrawPrimitiveVB g_OrigDrawPrimitiveVB = nullptr;
FnDrawIndexedPrimitiveVB g_OrigDrawIndexedPrimitiveVB = nullptr;
FnSetWorldN g_OrigSetWorldN = nullptr;

FnRpDraw_DrawIndexedPrimitive g_OrigRpDraw_DrawIndexedPrimitive = nullptr;
FnRpVb_CreateVB g_OrigRpVb_CreateVB = nullptr;
FnRpVb_DestroyVB g_OrigRpVb_DestroyVB = nullptr;
FnRpVb_CopyVertices g_OrigRpVb_CopyVertices = nullptr;
FnRpVb_SelectVB g_OrigRpVb_SelectVB = nullptr;
FnRpVb_GetVBInfo g_OrigRpVb_GetVBInfo = nullptr;

void* g_SelectedVb = nullptr;
unsigned int g_SelectedVbFvf = 0;
bool g_EverSetWorld = false;
bool g_EverSetView = false;
bool g_EverSetProjection = false;

HWND g_Hwnd = nullptr;
int g_ClientWidth = 1600;
int g_ClientHeight = 900;
HANDLE g_WatchdogThread = nullptr;
volatile LONG g_ShutdownRequested = 0;
// Virtual input (input steps, virtual_input, or input_isolation): the game reads the probe's
// key state, cursor and DirectInput mouse.
bool g_VirtualInputActive = false;
// Set by a `window` step with do = deactivate: from then on the game sees its real activation
// (WM_ACTIVATEAPP, WM_KILLFOCUS and the foreground, focus and active window) although virtual
// input is on.
bool g_RealActivation = false;

bool g_InScene = false;
bool g_DrewPerspectiveThisFrame = false;
int g_TotalFrames = 0;
int g_SceneFrames = 0;
int g_CurrentFillMode = kD3dFillSolid;

size_t g_StepIndex = 0;
bool g_StepTimerStarted = false;
ULONGLONG g_StepStartMs = 0;
int g_StepFrames = 0;
int g_StepSceneFrames = 0;
bool g_StepPhaseInitialized = false;
int g_StepSubPhase = 0;
int g_StepStartMouseX = 0;
int g_StepStartMouseY = 0;
bool g_QuitPosted = false;
// Real time (GetTickCount64) of the quit and the frame it came in; the watchdog ends a process
// that has not exited quit_grace seconds later.
volatile LONGLONG g_QuitRequestedMs = 0;
int g_QuitFrame = 0;
// Set when the probe is unloaded: the watchdog thread ends.
volatile LONG g_ProbeDetaching = 0;

// The session has no D3D9 display adapter and RP9.dll renders on nulld3d9 (null_d3d9.h):
// the game runs, but there is no picture to capture.
bool g_NullRenderDevice = false;

// ---------------------------------------------------------------------------
// Generic PE IAT patching helper
// ---------------------------------------------------------------------------

bool PatchModuleIat(HMODULE mod, const char* dllName, const char* procName, void* replacement,
                    void** outOrig) {
    if (!mod) {
        return false;
    }
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) {
        return false;
    }
    auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        const char* modName = reinterpret_cast<const char*>(base + imp->Name);
        if (dllName && _stricmp(modName, dllName) != 0) {
            continue;
        }
        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if ((origThunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32) != 0) {
                continue;
            }
            auto* ibn =
                reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (!IsSameExport(procName, reinterpret_cast<const char*>(ibn->Name))) {
                continue;
            }
            void* currentFn = reinterpret_cast<void*>(static_cast<uintptr_t>(iatThunk->u1.Function));
            if (currentFn == replacement) {
                return true;
            }
            if (outOrig && !*outOrig) {
                *outOrig = currentFn;
            }
            DWORD oldProt = 0;
            if (!VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProt)) {
                return false;
            }
            iatThunk->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(replacement));
            DWORD dummy = 0;
            VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), oldProt, &dummy);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Fault log (fault_log) and heap checks (heap_check)
// ---------------------------------------------------------------------------
//
// The fault handler can run while the heap is already damaged, so it formats into stack
// buffers and writes the exception and a stack scan before it asks DbgHelp (which allocates)
// for the symbolised stack.

namespace {

PVOID g_FaultHandler = nullptr;

volatile LONG g_FaultCount = 0;

volatile LONG g_FaultLogClosed = 0;

HANDLE g_FaultProcess = nullptr;

bool g_FaultSymbolsLoaded = false;

char g_FaultExeDir[MAX_PATH] = {};

bool g_HeapCorruptLogged = false;

int g_HeapLastGoodFrame = -1;

void WriteLogLineRaw(const char* body) {
    if (InterlockedCompareExchange(&g_FaultLogClosed, 0, 0) != 0) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), body);
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// "<module>+0x<offset>" without heap use; false when the address lies in no module.
bool DescribeCodeAddress(uintptr_t address, char* out, size_t outSize) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(address), &mod) ||
        mod == nullptr) {
        std::snprintf(out, outSize, "0x%08lx", static_cast<unsigned long>(address));
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    const char* name = std::strrchr(path, '\\');
    name = name != nullptr ? name + 1 : path;
    std::snprintf(out, outSize, "%s+0x%lx", name,
                  static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(mod)));
    return true;
}

// A stack value that points just behind a call instruction in a module of the game folder.
bool LooksLikeGameReturnAddress(uintptr_t value) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(value), &mod) ||
        mod == nullptr || mod == g_SelfModule) {
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    if (_strnicmp(path, g_FaultExeDir, std::strlen(g_FaultExeDir)) != 0) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(reinterpret_cast<void*>(value - 6), &mbi, sizeof(mbi)) == 0 ||
        (mbi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE | PAGE_EXECUTE_READWRITE)) == 0) {
        return false;
    }
    const auto* code = reinterpret_cast<const unsigned char*>(value);
    if (code[-5] == 0xE8) {
        return true;  // call rel32
    }
    if (code[-6] == 0xFF && (code[-5] & 0x38) == 0x10) {
        return true;  // call [disp32] / [reg+disp32]
    }
    if (code[-3] == 0xFF && (code[-2] & 0x38) == 0x10) {
        return true;  // call [reg+disp8]
    }
    return code[-2] == 0xFF && (code[-1] & 0x38) == 0x10;  // call reg / [reg]
}

void LogFaultSymbols(LONG faultIndex, const CONTEXT& context) {
    if (!g_FaultSymbolsLoaded) {
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        g_FaultSymbolsLoaded = SymInitialize(g_FaultProcess, g_FaultExeDir, TRUE) != FALSE;
    } else {
        SymRefreshModuleList(g_FaultProcess);
    }
    if (!g_FaultSymbolsLoaded) {
        WriteLogLineRaw("\"event\":\"fault_symbols\",\"ok\":false");
        return;
    }
    CONTEXT ctx = context;
    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = ctx.Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    alignas(SYMBOL_INFO) unsigned char symBuffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer);
    for (int depth = 0; depth < 40; ++depth) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_I386, g_FaultProcess, GetCurrentThread(), &frame, &ctx,
                         nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            frame.AddrPC.Offset == 0) {
            break;
        }
        const uintptr_t pc = static_cast<uintptr_t>(frame.AddrPC.Offset);
        char where[160];
        DescribeCodeAddress(pc, where, sizeof(where));
        char function[200] = "?";
        std::memset(symBuffer, 0, sizeof(symBuffer));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 displacement = 0;
        if (SymFromAddr(g_FaultProcess, frame.AddrPC.Offset, &displacement, sym)) {
            std::snprintf(function, sizeof(function), "%s+0x%llx", sym->Name,
                          static_cast<unsigned long long>(displacement));
        }
        char file[200] = "";
        IMAGEHLP_LINE64 line = {};
        line.SizeOfStruct = sizeof(line);
        DWORD lineDisplacement = 0;
        if (SymGetLineFromAddr64(g_FaultProcess, frame.AddrPC.Offset, &lineDisplacement, &line) &&
            line.FileName != nullptr) {
            const char* src = std::strstr(line.FileName, "\\src\\");
            std::snprintf(file, sizeof(file), "%s:%lu", src != nullptr ? src + 1 : line.FileName,
                          static_cast<unsigned long>(line.LineNumber));
        }
        for (char* p = file; *p != '\0'; ++p) {
            if (*p == '\\') *p = '/';
        }
        char msg[700];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"fault_frame\",\"fault\":%ld,\"depth\":%d,\"address\":\"%s\","
                      "\"function\":\"%s\",\"source\":\"%s\"",
                      faultIndex, depth, where, function, file);
        WriteLogLineRaw(msg);
    }
}

bool IsFatalExceptionCode(DWORD code) {
    switch (code) {
    case 0xC0000374:  // STATUS_HEAP_CORRUPTION
    case 0xC0000409:  // STATUS_STACK_BUFFER_OVERRUN
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
        return true;
    default:
        return false;
    }
}

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (!IsFatalExceptionCode(code)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const LONG index = InterlockedIncrement(&g_FaultCount);
    if (index > 4) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const uintptr_t address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    char where[160];
    DescribeCodeAddress(address, where, sizeof(where));
    char access[96] = "";
    if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        std::snprintf(access, sizeof(access), ",\"access\":%lu,\"target\":\"0x%08lx\"",
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[0]),
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[1]));
    }
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"fault\",\"fault\":%ld,\"frame\":%d,\"code\":\"0x%08lX\","
                  "\"address\":\"%s\",\"thread\":%lu,\"quit_posted\":%s%s",
                  index, g_TotalFrames, static_cast<unsigned long>(code), where,
                  static_cast<unsigned long>(GetCurrentThreadId()), g_QuitPosted ? "true" : "false",
                  access);
    WriteLogLineRaw(msg);

    // Stack scan: return addresses into game modules between ESP and ESP + 8 KB.
    const CONTEXT& ctx = *info->ContextRecord;
    char scan[1800];
    size_t used = static_cast<size_t>(
        std::snprintf(scan, sizeof(scan), "\"event\":\"fault_stack_scan\",\"fault\":%ld,\"addresses\":[",
                      index));
    int found = 0;
    const auto* stack = reinterpret_cast<const uintptr_t*>(static_cast<uintptr_t>(ctx.Esp));
    for (int i = 0; i < 2048 && found < 32; ++i) {
        MEMORY_BASIC_INFORMATION mbi = {};
        if (VirtualQuery(stack + i, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT) {
            break;
        }
        const uintptr_t value = stack[i];
        if (!LooksLikeGameReturnAddress(value)) {
            continue;
        }
        char entry[160];
        DescribeCodeAddress(value, entry, sizeof(entry));
        const int n = std::snprintf(scan + used, sizeof(scan) - used, "%s\"%s\"", found ? "," : "", entry);
        if (n < 0 || used + static_cast<size_t>(n) + 4 >= sizeof(scan)) {
            break;
        }
        used += static_cast<size_t>(n);
        ++found;
    }
    std::snprintf(scan + used, sizeof(scan) - used, "]");
    WriteLogLineRaw(scan);

    LogFaultSymbols(index, ctx);
    return EXCEPTION_CONTINUE_SEARCH;
}

void InstallFaultHandler() {
    GetModuleFileNameA(nullptr, g_FaultExeDir, MAX_PATH);
    char* slash = std::strrchr(g_FaultExeDir, '\\');
    if (slash != nullptr) {
        slash[1] = '\0';
    }
    // A handle of its own gives DbgHelp a session apart from the frame dissection's.
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &g_FaultProcess, 0,
                    FALSE, DUPLICATE_SAME_ACCESS);
    g_FaultHandler = AddVectoredExceptionHandler(1, FaultHandler);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"fault_log\",\"installed\":%s",
                  g_FaultHandler != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

void InitializeProbe() {
    g_AttachTickMs = GetTickCount64();
    InitializeCriticalSection(&g_Lock);
    InitializeCriticalSection(&g_InputLock);
    g_InputLockInitialized = true;
    InitializeCriticalSection(&g_VideoLock);
    g_VideoLockInitialized = true;

    const std::string exeDir = GetExeDir();
    g_ScenarioPath = GetEnvString("FL_PROBE_SCENARIO");
    if (g_ScenarioPath.empty()) {
        g_ScenarioPath = JoinPath(exeDir, "fl_probe.ini");
    }
    g_ScenarioRelPath = GetEnvString("FL_PROBE_SCENARIO_REL");
    if (g_ScenarioRelPath.empty()) {
        g_ScenarioRelPath = NormalizeScenarioRelPath(g_ScenarioPath);
    }
    g_LogPath = GetEnvString("FL_PROBE_LOG");
    if (g_LogPath.empty()) {
        g_LogPath = JoinPath(exeDir, "fl_probe.log");
    }
    g_OutDir = GetEnvString("FL_PROBE_OUT_DIR");
    g_TracePath = GetEnvString("FL_PROBE_TRACE");

    g_Config = LoadScenario(g_ScenarioPath);
    g_ProbeRole = ToLower(GetEnvString("FL_PROBE_ROLE"));
    if (g_ProbeRole.empty() && ToLower(ModuleNameOfAddress(GetModuleHandleA(nullptr))) == "flserver.exe") {
        g_ProbeRole = "server";
    }
    // Input isolation applies to the game; the server has no game input.
    g_InputIsolation = g_Config.valid && g_Config.inputIsolation && g_ProbeRole != "server";
    g_VirtualInputActive = g_Config.valid && (g_Config.virtualInput || g_InputIsolation);

    char initMsg[1024];
    std::snprintf(
        initMsg, sizeof(initMsg),
        "\"event\":\"dll_attach\",\"scenario\":\"%s\",\"valid\":%s,\"steps\":%u,\"max_seconds\":%.2f,\"virtual_input\":%s,"
        "\"input_isolation\":%s,\"skip_animations\":%s",
        JsonEscape(g_ScenarioRelPath).c_str(), g_Config.valid ? "true" : "false",
        static_cast<unsigned int>(g_Config.steps.size()), g_Config.maxSeconds,
        g_VirtualInputActive ? "true" : "false", g_InputIsolation ? "true" : "false",
        g_Config.skipAnimations ? "true" : "false");
    WriteLogLine(initMsg);
    // The network modules loaded before the guard goes in (none: nothing in the process could
    // reach the network before it).
    std::string netModulesBefore;
    for (const char* name : {"ws2_32.dll", "wsock32.dll", "mswsock.dll", "dpnet.dll", "dpnathlp.dll"}) {
        if (GetModuleHandleA(name) != nullptr) {
            netModulesBefore += std::string(netModulesBefore.empty() ? "" : ",") + "\"" + name + "\"";
        }
    }
    WriteLogLine("\"event\":\"net_modules_before_guard\",\"modules\":[" + netModulesBefore + "]");
    if (!InstallNetworkGuard()) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"network guard incomplete, process ended\"");
        TerminateProcess(GetCurrentProcess(), kNetGuardFailedExitCode);
    }
    // The probe stays loaded until the process ends: the guard lasts as long, and the watchdog
    // thread, which ends a run whose game does not exit after the quit, runs to the end.
    {
        HMODULE pinned = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCSTR>(&InitializeProbe), &pinned);
    }
    if (!CheckOriginalClient()) {
        TerminateProcess(GetCurrentProcess(), kNetGuardFailedExitCode);
    }
    InstallDirectPlayHostHook();
    g_UserDirRoot = GetEnvString("FL_PROBE_USER_DIR");
    if (g_ProbeRole == "server") {
        g_FreelancerIniRedirect = GetEnvString("FL_PROBE_FREELANCER_INI");
    }
    if (g_ProbeRole == "client" || g_ProbeRole == "server") {
        StartVirtualRegistry();
        if (g_ProbeRole == "server") {
            // FLServer's MFC settings: the decomp's server uses MFC 14, the original MFC 4.2.
            PatchRegistryImports(GetModuleHandleA("mfc140.dll"));
            PatchRegistryImports(GetModuleHandleA("mfc42.dll"));
        }
    }

    if (!g_Config.valid) {
        return;
    }

    InstallModalDialogHooks();
    if (g_ProbeRole != "server") {
        InstallMovieHooks();
    }
    if (g_Config.faultLog) {
        InstallFaultHandler();
    }
    if (g_ProbeRole == "server") {
        // The server runs on the real clock, ticks in ServerTick and has no render pipeline.
        g_Config.virtualClockFps = 0.0;
        StartVirtualClock();
        return;
    }
    InstallVirtualInputHooks();
    StartVirtualClock();
    g_StepIndex = 0;
    BeginCurrentStep();

    if (g_OriginalClient) {
        // DACOM and RP8.dll have not started yet: HookLoadLibraryA registers the factory.
        if (!GetEnvString("FL_PROBE_CHECK_ONLY").empty()) {
            WriteLogLine("\"event\":\"check_only\",\"detail\":\"process ended before the game's code\"");
            TerminateProcess(GetCurrentProcess(), 0);
        }
        return;
    }
    RegisterProbePipeline();
}

void ShutdownProbe(bool processTerminating) {
    InterlockedExchange(&g_ShutdownRequested, 1);
    InterlockedExchange(&g_ProbeDetaching, 1);
    if (g_FaultHandler != nullptr) {
        RemoveVectoredExceptionHandler(g_FaultHandler);
        g_FaultHandler = nullptr;
    }
    InterlockedExchange(&g_FaultLogClosed, 1);
    ClearAllVirtualInputs();
    if (!processTerminating && g_WatchdogThread) {
        WaitForSingleObject(g_WatchdogThread, 1000);
    }
    if (g_WatchdogThread) {
        CloseHandle(g_WatchdogThread);
        g_WatchdogThread = nullptr;
    }

    if (!processTerminating) {
        StopVideoCaptureIfActive("dll_detach", -1);
        if (g_DissectWicFactory) {
            g_DissectWicFactory->Release();
            g_DissectWicFactory = nullptr;
        }
        if (g_MfStarted) {
            MFShutdown();
            g_MfStarted = false;
        }
        if (g_ComInitializedByProbe) {
            CoUninitialize();
            g_ComInitializedByProbe = false;
        }
    }

    LogNetGuardSummary();
    char msg[160];
    if (!processTerminating) {
        RemoveNetworkGuard();
    }
    if (g_VirtualPollAdvances != 0) {
        std::snprintf(msg, sizeof(msg), "\"event\":\"virtual_clock_poll_advances\",\"count\":%d,\"ms_each\":1",
                      g_VirtualPollAdvances);
        WriteLogLine(msg);
    }
    const ULONGLONG quitAt = static_cast<ULONGLONG>(g_QuitRequestedMs);
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"quit_to_exit_ms\":%lld",
                  g_TotalFrames, g_SceneFrames,
                  quitAt != 0 ? static_cast<long long>(GetTickCount64() - quitAt) : -1LL);
    WriteLogLine(msg);

    if (!processTerminating && g_OrigDirectX9Factory) {
        g_OrigDirectX9Factory->Release();
    }
    g_OrigDirectX9Factory = nullptr;

    if (g_VideoLockInitialized) {
        DeleteCriticalSection(&g_VideoLock);
        g_VideoLockInitialized = false;
    }
    if (g_InputLockInitialized) {
        DeleteCriticalSection(&g_InputLock);
        g_InputLockInitialized = false;
    }

    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    LeaveCriticalSection(&g_Lock);
    DeleteCriticalSection(&g_Lock);
}

}  // namespace

// Registers the probe's factory of the render pipeline (once), when the pipeline's DLL is loaded.
void RegisterProbePipeline() {
    static bool s_Registered = false;
    if (s_Registered || (g_OriginalClient && GetModuleHandleA("RP8.dll") == nullptr)) {
        return;
    }
    s_Registered = true;
    const char* const component = g_OriginalClient ? "DirectX8" : "DirectX9";
    HMODULE dacomMod = GetModuleHandleA("dacom.dll");
    if (!dacomMod) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"dacom.dll not loaded\"");
        return;
    }
    auto pfnAcquire = reinterpret_cast<DacomAcquireFn>(GetProcAddress(dacomMod, "DACOM_Acquire"));
    if (!pfnAcquire) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire missing\"");
        return;
    }
    ICOManager* dacom = pfnAcquire();
    if (!dacom) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire returned null\"");
        return;
    }

    dacom->EnumerateComponents(component, FindOriginalDirectX9Cb, nullptr);
    if (!g_OrigDirectX9Factory) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"render pipeline factory not registered\"");
        return;
    }

    // Sort ahead of RP9.dll's 0x40000000 priority.
    constexpr unsigned long PROBE_PRIORITY = 0x50000000;
    const Genresult regGr = dacom->RegisterComponent(&g_ProbeFactory, component, PROBE_PRIORITY);
    char regMsg[128];
    std::snprintf(regMsg, sizeof(regMsg), "\"event\":\"factory_registered\",\"gr\":%ld", regGr);
    WriteLogLine(regMsg);
}

// HeapValidate on every heap of the process. Logs the first failure (with the last frame that
// passed) once; `where` names the check point.
bool ValidateProcessHeaps(const char* where) {
    HANDLE heaps[64];
    const DWORD count = GetProcessHeaps(64, heaps);
    const HANDLE processHeap = GetProcessHeap();
    for (DWORD i = 0; i < count && i < 64; ++i) {
        if (HeapValidate(heaps[i], 0, nullptr)) {
            continue;
        }
        if (!g_HeapCorruptLogged) {
            g_HeapCorruptLogged = true;
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"heap_check\",\"ok\":false,\"where\":\"%s\",\"frame\":%d,"
                          "\"last_good_frame\":%d,\"heap\":%lu,\"process_heap\":%s",
                          where, g_TotalFrames, g_HeapLastGoodFrame, static_cast<unsigned long>(i),
                          heaps[i] == processHeap ? "true" : "false");
            WriteLogLineRaw(msg);
        }
        return false;
    }
    g_HeapLastGoodFrame = g_TotalFrames;
    return true;
}

void MaybeCheckHeaps() {
    if (g_Config.heapCheckFrames <= 0 || g_HeapCorruptLogged ||
        g_TotalFrames % g_Config.heapCheckFrames != 0) {
        return;
    }
    ValidateProcessHeaps("frame");
}

}  // namespace probe

using namespace probe;

// Named by the import table of the original client's copy, which so loads the probe.
extern "C" __declspec(dllexport) void __cdecl FlProbeImport() {}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_SelfModule = module;
        DisableThreadLibraryCalls(module);
        InitializeProbe();
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownProbe(reserved != nullptr);
    }
    return TRUE;
}
