// virtual_clock.cpp -- Repeatable runs: virtual clock, fixed seed, rand counter.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Repeatable runs: virtual clock, fixed seed, rand counter
// ---------------------------------------------------------------------------
//
// With virtual_clock = <fps>, every module of the game folder (the staged bin/, without
// fl_probe.dll) reads QueryPerformanceCounter, GetTickCount and timeGetTime from one virtual
// clock. It advances by 1 / fps seconds per SwapBuffers call and by the requested time when the
// game thread calls Sleep, and stands still otherwise, so a frame always lasts one step and a
// loading pause lasts none. The exception is a game thread that polls the time without sleeping
// (the frame-rate cap with [Graphics] frame_cap_sleep = false): after kVirtualPollLimit reads
// without an advance the clock moves on by 1 ms, so such a wait ends. The runner sets
// frame_cap_sleep = true, so this happens only in a client that reads no settings file.
// Timing::Delta (Common.dll) falls back to GetTickCount when it and
// QueryPerformanceCounter disagree by more than 50 ms, so both come from the same tick count.
// The clock starts at fixed values far above a real QueryPerformanceCounter reading, so a Delta
// started before its module was patched never sees time run backwards.
//
// srand in freelancer.exe and Server.dll (both seed with timeGetTime) gets the scenario's seed;
// Content.dll's srand (random missions, which seed from their own saved value) is left alone.
// rand is counted in every game module; the count goes into each trace `state` sample.

namespace {

constexpr double kVirtualQpcBaseSeconds = 8.0e6;  // about 93 days of uptime

constexpr DWORD kVirtualTickBase = 0x40000000u;

// Reads of the virtual clock by the game thread without an advance before it moves by 1 ms.
constexpr LONG kVirtualPollLimit = 1000000;

using FnQueryPerformanceCounter = BOOL(WINAPI*)(LARGE_INTEGER* counter);

using FnGetTickCount = DWORD(WINAPI*)();

using FnTimeGetTime = DWORD(WINAPI*)();

using FnSleep = void(WINAPI*)(DWORD ms);

using FnSrand = void(__cdecl*)(unsigned int seed);

using FnRand = int(__cdecl*)();

using FnLoadLibraryA = HMODULE(WINAPI*)(LPCSTR name);

using FnLoadLibraryExA = HMODULE(WINAPI*)(LPCSTR name, HANDLE file, DWORD flags);

LONGLONG g_VirtualQpcBase = 0;

LONGLONG g_VirtualStepTicks = 0;

// Ticks since the clock started; written by the game thread, read by every thread.
volatile LONGLONG g_VirtualTicks = 0;

int g_VirtualSleepCalls = 0;

// Game thread only.
LONG g_VirtualPollsSinceAdvance = 0;

FnQueryPerformanceCounter g_OrigQueryPerformanceCounter = nullptr;

FnGetTickCount g_OrigGetTickCount = nullptr;

FnTimeGetTime g_OrigTimeGetTime = nullptr;

FnSleep g_OrigSleep = nullptr;

FnSrand g_OrigSrand = nullptr;

FnRand g_OrigRand = nullptr;

FnLoadLibraryA g_OrigLoadLibraryA = nullptr;

FnLoadLibraryExA g_OrigLoadLibraryExA = nullptr;

LONGLONG VirtualTicksNow() {
    return InterlockedCompareExchange64(&g_VirtualTicks, 0, 0);
}

void AdvanceVirtualClock(LONGLONG ticks) {
    InterlockedExchange64(&g_VirtualTicks, VirtualTicksNow() + ticks);
    if (GetCurrentThreadId() == g_GameThreadId) {
        g_VirtualPollsSinceAdvance = 0;
    }
}

// Called for every read of the virtual clock. Moves the clock by 1 ms when the game thread has
// read it kVirtualPollLimit times without an advance.
void CountVirtualClockPoll() {
    if (GetCurrentThreadId() != g_GameThreadId) {
        return;
    }
    if (++g_VirtualPollsSinceAdvance < kVirtualPollLimit) {
        return;
    }
    AdvanceVirtualClock(g_QpcFrequency / 1000);
    ++g_VirtualPollAdvances;
}

// Seconds since the clock started: virtual with the virtual clock, real otherwise.
double GameClockSeconds() {
    if (g_VirtualClock) {
        return static_cast<double>(VirtualTicksNow()) / static_cast<double>(g_QpcFrequency);
    }
    return static_cast<double>(GetTickCount64() - g_AttachTickMs) / 1000.0;
}

BOOL WINAPI HookQueryPerformanceCounter(LARGE_INTEGER* counter) {
    if (!counter) {
        return FALSE;
    }
    CountVirtualClockPoll();
    counter->QuadPart = g_VirtualQpcBase + VirtualTicksNow();
    return TRUE;
}

DWORD WINAPI HookGetTickCount() {
    CountVirtualClockPoll();
    return VirtualTickCount();
}

DWORD WINAPI HookTimeGetTime() {
    CountVirtualClockPoll();
    return VirtualTickCount();
}

void WINAPI HookSleep(DWORD ms) {
    if (GetCurrentThreadId() == g_GameThreadId && ms != 0 && ms != INFINITE) {
        AdvanceVirtualClock(static_cast<LONGLONG>(ms) * g_QpcFrequency / 1000);
        ++g_VirtualSleepCalls;
    }
    g_OrigSleep(ms);
}

void __cdecl HookSrand(unsigned int seed) {
    const unsigned int applied = g_Config.seedFixed ? g_Config.seed : seed;
    const std::string module = ModuleNameOfAddress(_ReturnAddress());
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"srand\",\"frame\":%d,\"module\":\"%s\",\"requested\":%u,\"applied\":%u",
                  g_TotalFrames, JsonEscape(module).c_str(), seed, applied);
    WriteLogLine(msg);
    std::snprintf(msg, sizeof(msg), "\"event\":\"srand\",\"module\":\"%s\",\"seed\":%u",
                  JsonEscape(module).c_str(), applied);
    WriteTraceLine(msg);
    g_OrigSrand(applied);
}

int __cdecl HookRand() {
    InterlockedIncrement(&g_RandCalls);
    return g_OrigRand();
}

// Every module of the process seen so far (handle and lower-case path); the ones from the game
// folder are patched once each.
std::vector<std::pair<HMODULE, std::string>> g_SeenModules;

std::string g_GameDirLower;

std::string ModulePathLower(HMODULE mod) {
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    return ToLower(std::string(path, len));
}

// A module just loaded at the address of one freed earlier (the client frees rpclocal.dll and
// loads RemoteServer.dll in its place) is forgotten, so PatchGameModules patches it.
void ForgetReusedModule(HMODULE mod) {
    if (mod == nullptr) {
        return;
    }
    for (auto it = g_SeenModules.begin(); it != g_SeenModules.end(); ++it) {
        if (it->first == mod) {
            if (it->second != ModulePathLower(mod)) {
                g_SeenModules.erase(it);
            }
            return;
        }
    }
}

HMODULE WINAPI HookLoadLibraryA(LPCSTR name);

HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);

// The server's own freelancer.ini (FL_PROBE_FREELANCER_INI, written by the runner when a
// scenario has lines for the server only): CreateFileA of a file named freelancer.ini in a
// module of the game folder opens that file instead. The first opens are logged as
// `freelancer_ini_redirect` with the calling module.
using FnCreateFileA = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

FnCreateFileA g_RealCreateFileA = nullptr;

volatile LONG g_FreelancerIniRedirects = 0;

bool IsFreelancerIniName(const char* path) {
    const char* name = path;
    for (const char* at = path; *at != '\0'; ++at) {
        if (*at == '\\' || *at == '/' || *at == ':') {
            name = at + 1;
        }
    }
    return _stricmp(name, "freelancer.ini") == 0;
}

HANDLE WINAPI HookCreateFileA(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                              DWORD disposition, DWORD flags, HANDLE templateFile) {
    if (path != nullptr && !g_FreelancerIniRedirect.empty() && IsFreelancerIniName(path)) {
        const LONG count = InterlockedIncrement(&g_FreelancerIniRedirects);
        if (count <= 5) {
            WriteLogLine("\"event\":\"freelancer_ini_redirect\",\"from\":\"" + JsonEscape(path) + "\",\"to\":\"" +
                         JsonEscape(g_FreelancerIniRedirect) + "\",\"caller\":\"" +
                         JsonEscape(ModuleNameOfAddress(_ReturnAddress())) + "\",\"n\":" + std::to_string(count));
        }
        path = g_FreelancerIniRedirect.c_str();
    }
    return g_RealCreateFileA(path, access, share, security, disposition, flags, templateFile);
}

void PatchGameModule(HMODULE mod, const std::string& nameLower) {
    WriteLogLine("\"event\":\"game_module\",\"name\":\"" + JsonEscape(nameLower) + "\",\"frame\":" +
                 std::to_string(g_TotalFrames));
    if (!g_FreelancerIniRedirect.empty()) {
        PatchModuleIat(mod, nullptr, "CreateFileA", reinterpret_cast<void*>(&HookCreateFileA),
                       reinterpret_cast<void**>(&g_RealCreateFileA));
    }
    // The input hooks (virtual input, isolation) in every module of the game folder.
    if (g_VirtualInputActive) {
        PatchInputIatOnModule(mod);
    }
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryA", reinterpret_cast<void*>(&HookLoadLibraryA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryA));
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryExA",
                   reinterpret_cast<void*>(&HookLoadLibraryExA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryExA));
    if (g_VirtualClock) {
        PatchModuleIat(mod, nullptr, "QueryPerformanceCounter",
                       reinterpret_cast<void*>(&HookQueryPerformanceCounter),
                       reinterpret_cast<void**>(&g_OrigQueryPerformanceCounter));
        PatchModuleIat(mod, nullptr, "GetTickCount", reinterpret_cast<void*>(&HookGetTickCount),
                       reinterpret_cast<void**>(&g_OrigGetTickCount));
        PatchModuleIat(mod, nullptr, "timeGetTime", reinterpret_cast<void*>(&HookTimeGetTime),
                       reinterpret_cast<void**>(&g_OrigTimeGetTime));
        PatchModuleIat(mod, nullptr, "Sleep", reinterpret_cast<void*>(&HookSleep),
                       reinterpret_cast<void**>(&g_OrigSleep));
    }
    if (g_Config.seedFixed && (nameLower == "freelancer.exe" || nameLower == "server.dll")) {
        PatchModuleIat(mod, nullptr, "srand", reinterpret_cast<void*>(&HookSrand),
                       reinterpret_cast<void**>(&g_OrigSrand));
    }
    if (g_Config.trace) {
        PatchModuleIat(mod, nullptr, "rand", reinterpret_cast<void*>(&HookRand),
                       reinterpret_cast<void**>(&g_OrigRand));
    }
    PatchMultiplayerImports(mod, nameLower);
    if (nameLower == "rpclocal.dll") {
        InstallLocalPacketHooks();
    }
    if (g_OriginalClient) {
        if (mod == GetModuleHandleA(nullptr)) {
            PatchOriginalClientImports(mod);
        }
        CheckGuardedImports(mod, nameLower);
    }
}

// Content.dll can be loaded and receive its first messages (the story mission start of a
// loaded save) within a single frame, and a module loaded later must read the virtual clock
// from its first call, so every game module's LoadLibraryA / LoadLibraryExA patches the new
// modules (and Content.dll's trace imports) before returning.
HMODULE WINAPI HookLoadLibraryA(LPCSTR name) {
    const HMODULE mod = g_OrigLoadLibraryA(name);
    ForgetReusedModule(mod);
    PatchGameModules();
    if (g_OriginalClient) {
        RegisterProbePipeline();
    }
    InstallContentHooks();
    return mod;
}

HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    const HMODULE mod = g_OrigLoadLibraryExA(name, file, flags);
    ForgetReusedModule(mod);
    PatchGameModules();
    if (g_OriginalClient) {
        RegisterProbePipeline();
    }
    InstallContentHooks();
    return mod;
}

// Real time between frames (SwapBuffers to SwapBuffers, after the pace's wait) and the game time
// they advanced, by whether the game window was the foreground window; logged as `frame_rate` at
// the quit. Stalls (frames longer than kPaceMaxSteps clock steps, as while a screen loads) are
// counted apart. Short frames: shorter than 0.95 of a clock step (pace = realtime only).
struct FrameRateStats {
    LONGLONG lastQpc = 0;
    LONGLONG ticks[2] = {};
    LONGLONG gameTicks[2] = {};
    int frames[2] = {};
    LONGLONG stallTicks = 0;
    int stalls = 0;
    int shortFrames = 0;
    int lateFrames = 0;
};

FrameRateStats g_FrameRate;

// The pace (virtual_clock_pace = realtime): no frame is shorter than one clock step of real time
// (the wait before the present), and a frame that took longer advances the game clock by the
// real time it took, at most kPaceMaxSteps steps (a longer stall, such as a blocked game thread,
// is not made up). So the game runs at real-time speed whether its frames come at 60 per second
// or fewer (a window in the background, a slow device), and never faster.
constexpr LONGLONG kPaceMaxSteps = 6;

// One side of `frame_rate`: frames, real seconds, frames per real second and game seconds per
// real second.
std::string FrameRateSide(int side) {
    const double seconds = (double)g_FrameRate.ticks[side] / (double)g_QpcFrequency;
    const double gameSeconds = (double)g_FrameRate.gameTicks[side] / (double)g_QpcFrequency;
    char text[160];
    std::snprintf(text, sizeof(text), "{\"frames\":%d,\"seconds\":%.2f,\"fps\":%.1f,\"speed\":%.3f}",
                  g_FrameRate.frames[side], seconds, seconds > 0.0 ? g_FrameRate.frames[side] / seconds : 0.0,
                  seconds > 0.0 ? gameSeconds / seconds : 0.0);
    return text;
}

}  // namespace

bool g_VirtualClock = false;
LONGLONG g_QpcFrequency = 10000000;
DWORD g_GameThreadId = 0;
int g_VirtualPollAdvances = 0;
volatile LONG g_RandCalls = 0;

// Milliseconds for the step machine and the trace interval (virtual or real).
ULONGLONG ProbeClockMs() {
    if (g_VirtualClock) {
        return static_cast<ULONGLONG>(VirtualTicksNow() * 1000 / g_QpcFrequency);
    }
    return GetTickCount64();
}

DWORD VirtualTickCount() {
    return kVirtualTickBase + static_cast<DWORD>(VirtualTicksNow() * 1000 / g_QpcFrequency);
}

std::string ModuleNameOfAddress(const void* address) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(address), &mod)) {
        return "";
    }
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    const std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? full : full.substr(slash + 1);
}

std::string g_FreelancerIniRedirect;

// Patches the modules of the game folder that are new since the last call.
void PatchGameModules() {
    if (g_GameDirLower.empty()) {
        return;
    }
    HMODULE mods[512];
    DWORD needed = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        return;
    }
    const DWORD count = (std::min)(needed / static_cast<DWORD>(sizeof(HMODULE)), 512ul);
    for (DWORD i = 0; i < count; ++i) {
        const HMODULE mod = mods[i];
        if (mod == g_SelfModule ||
            std::find_if(g_SeenModules.begin(), g_SeenModules.end(),
                         [mod](const std::pair<HMODULE, std::string>& seen) { return seen.first == mod; }) !=
                g_SeenModules.end()) {
            continue;
        }
        const std::string full = ModulePathLower(mod);
        g_SeenModules.emplace_back(mod, full);
        const size_t slash = full.find_last_of("\\/");
        if (slash == std::string::npos || full.substr(0, slash) != g_GameDirLower) {
            continue;
        }
        PatchGameModule(mod, full.substr(slash + 1));
    }
}

void StartVirtualClock() {
    g_GameThreadId = GetCurrentThreadId();
    g_GameDirLower = ToLower(GetExeDir());
    LARGE_INTEGER freq = {};
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) {
        g_QpcFrequency = freq.QuadPart;
    }
    if (g_Config.virtualClockFps > 0.0) {
        g_VirtualClock = true;
        g_VirtualQpcBase = static_cast<LONGLONG>(kVirtualQpcBaseSeconds) * g_QpcFrequency;
        g_VirtualStepTicks = static_cast<LONGLONG>(
            std::llround(static_cast<double>(g_QpcFrequency) / g_Config.virtualClockFps));
        nulld3d9::g_PacePresent = g_Config.virtualClockPaced;
    }
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"virtual_clock\",\"enabled\":%s,\"fps\":%.3f,\"step_ticks\":%lld,\"qpc_frequency\":%lld,\"paced\":%s,\"seed_fixed\":%s,\"seed\":%u",
                  g_VirtualClock ? "true" : "false", g_Config.virtualClockFps, g_VirtualStepTicks,
                  g_QpcFrequency, g_Config.virtualClockPaced ? "true" : "false",
                  g_Config.seedFixed ? "true" : "false", g_Config.seed);
    WriteLogLine(msg);
    char header[320];
    std::snprintf(header, sizeof(header),
                  "\"event\":\"trace_start\",\"virtual_clock\":%.3f,\"seed\":%s,\"interval\":%.3f,\"radius\":%.1f",
                  g_VirtualClock ? g_Config.virtualClockFps : 0.0,
                  g_Config.seedFixed ? std::to_string(g_Config.seed).c_str() : "null",
                  g_Config.traceInterval, g_Config.traceRadius);
    WriteTraceLine(header);
    PatchGameModules();
}

bool g_GameInForeground = false;

LONGLONG RealQpcNow() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

LONGLONG g_PaceLastQpc = 0;

// Called once per SwapBuffers on the game thread: one clock step, the pace's wait, the frame rate.
void StepVirtualClock() {
    if (!g_VirtualClock) {
        return;
    }
    g_GameThreadId = GetCurrentThreadId();
    LONGLONG step = g_VirtualStepTicks;
    LONGLONG now = RealQpcNow();
    if (g_Config.virtualClockPaced && g_PaceLastQpc != 0) {
        const LONGLONG due = g_PaceLastQpc + step;
        if (now > due) {
            step = (std::min)(now - g_PaceLastQpc, step * kPaceMaxSteps);
            ++g_FrameRate.lateFrames;
        } else {
            const LONGLONG remainingMs = (due - now) * 1000 / g_QpcFrequency;
            if (remainingMs >= 2) {
                Sleep(static_cast<DWORD>(remainingMs - 1));
            }
            while ((now = RealQpcNow()) < due) {
                Sleep(0);
            }
        }
    }
    AdvanceVirtualClock(step);
    if (g_Config.virtualClockPaced) {
        g_PaceLastQpc = now;
    }
    if (g_FrameRate.lastQpc != 0) {
        const LONGLONG interval = now - g_FrameRate.lastQpc;
        const int side = g_GameInForeground ? 1 : 0;
        if (interval > g_VirtualStepTicks * kPaceMaxSteps) {
            g_FrameRate.stallTicks += interval;
            ++g_FrameRate.stalls;
        } else {
            g_FrameRate.ticks[side] += interval;
            g_FrameRate.gameTicks[side] += step;
            ++g_FrameRate.frames[side];
        }
        if (g_Config.virtualClockPaced && interval * 20 < g_VirtualStepTicks * 19) {
            ++g_FrameRate.shortFrames;
        }
    }
    g_FrameRate.lastQpc = now;
}

void LogFrameRate() {
    if (!g_VirtualClock || g_FrameRate.lastQpc == 0) {
        return;
    }
    char tail[200];
    std::snprintf(tail, sizeof(tail),
                  ",\"stalls\":{\"frames\":%d,\"seconds\":%.2f},\"short_frames\":%d,\"late_frames\":%d,\"game_s\":%.2f",
                  g_FrameRate.stalls, (double)g_FrameRate.stallTicks / (double)g_QpcFrequency,
                  g_FrameRate.shortFrames, g_FrameRate.lateFrames, GameClockSeconds());
    WriteLogLine(std::string("\"event\":\"frame_rate\",\"paced\":") +
                 (g_Config.virtualClockPaced ? "true" : "false") + ",\"foreground\":" + FrameRateSide(1) +
                 ",\"background\":" + FrameRateSide(0) + tail);
}

// One trace line: {"f":<frame>,"t":<game clock seconds>,<body>}. Written only with trace = true.
void WriteTraceLine(const std::string& body) {
    if (g_Config.trace) {
        AppendTraceLine(body);
    }
}

// One trace line in the trace file, which the first line creates.
void AppendTraceLine(const std::string& body) {
    if (g_TracePath.empty()) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (!g_TraceFile) {
        EnsureParentDirectories(g_TracePath);
        g_TraceFile = std::fopen(g_TracePath.c_str(), "wb");
    }
    if (g_TraceFile) {
        std::fprintf(g_TraceFile, "{\"f\":%d,\"t\":%.4f,%s}\n", g_TotalFrames, GameClockSeconds(),
                     body.c_str());
        std::fflush(g_TraceFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// A game event goes to the probe log and to the trace.
void WriteGameEvent(const std::string& body) {
    WriteLogLine(body);
    WriteTraceLine(body);
}

}  // namespace probe
