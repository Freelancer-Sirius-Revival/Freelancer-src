// original_client.cpp -- The original game's freelancer.exe as the client (role client, original_client).

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// The original client
// ---------------------------------------------------------------------------
//
// The runner starts a copy of the original freelancer.exe whose import table names fl_probe.dll
// first (original_client.py). Windows calls the probe's DllMain before the entry point of every
// DLL of the game and before the program's own start code, so the network guard, the user folder
// and the registry in memory are in place before the first instruction of the game.
//
// The original has no PDB. The addresses of its globals and the offsets of its classes stand here
// as constants of the only build of the original freelancer.exe (image base 0x00400000); it comes
// without relocations, so the addresses hold in every run. CheckOriginalClient compares the code of
// some functions that read these globals and ends the process when it is another build.
//
// The interface classes have the names of the original (UITextMsgButton, TextControl,
// NN_MainButton); DecompClassName turns them into the names that the scenarios use.

namespace {

// The code of a getter whose operand is one of the globals below.
struct KnownCode {
    uintptr_t address;
    unsigned char bytes[8];
    size_t size;
};

const KnownCode kKnownCode[] = {
    {0x0059DAA0, {0xA1, 0xD8, 0xDC, 0x67, 0x00, 0xC3}, 6},              // the control under the cursor
    {0x0054BAF0, {0xA1, 0x44, 0x97, 0x67, 0x00, 0x85, 0xC0}, 7},        // the player's ship
    {0x0041DD90, {0xA0, 0xDC, 0x07, 0x61, 0x00, 0xC3}, 6},              // whether the cursor is drawn
    {0x0059D9B0, {0xA1, 0xE0, 0xDC, 0x67, 0x00, 0xC3}, 6},              // the control with the mouse
};

bool HasKnownCode() {
    __try {
        for (const KnownCode& code : kKnownCode) {
            if (std::memcmp(reinterpret_cast<const void*>(code.address), code.bytes, code.size) != 0) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
T* At(uintptr_t address) {
    return reinterpret_cast<T*>(address);
}

using FnCreateMutexA = HANDLE(WINAPI*)(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR);

FnCreateMutexA g_RealCreateMutexA = nullptr;

// The original ends at once when its named mutex exists. Test runs of other working copies have
// games open, so its mutex gets no name.
HANDLE WINAPI HookCreateMutexA(LPSECURITY_ATTRIBUTES attributes, BOOL owner, LPCSTR /*name*/) {
    return g_RealCreateMutexA(attributes, owner, nullptr);
}

using FnCreateProcessA = BOOL(WINAPI*)(LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD,
                                       LPVOID, LPCSTR, LPSTARTUPINFOA, LPPROCESS_INFORMATION);

FnCreateProcessA g_RealCreateProcessA = nullptr;

// Another program (FLServer.exe when the data are missing, the crash reporter dw15.exe) would run
// without the probe.
BOOL WINAPI HookCreateProcessA(LPCSTR application, LPSTR commandLine, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
                               BOOL, DWORD, LPVOID, LPCSTR, LPSTARTUPINFOA, LPPROCESS_INFORMATION) {
    WriteLogLine("\"event\":\"process_refused\",\"application\":\"" +
                 JsonEscape(application != nullptr ? application : commandLine != nullptr ? commandLine : "") + "\"");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

// Imports of a game module that would write outside the run or start another program. Each must lead
// into the probe.
const char* const kGuardedImports[] = {"RegCreateKey",      "RegSetValue",        "RegDelete",         "RegOpenKey",
                                       "RegSaveKey",        "RegReplaceKey",      "RegLoadKey",        "RegUnLoadKey",
                                       "RegConnectRegistry", "SHGetFolderPath",   "SHGetSpecialFolder", "SHFileOperation",
                                       "SHGetKnownFolder",  "ShellExecute",       "CreateProcess",     "WinExec",
                                       "WriteProfile"};

bool IsGuardedImport(const char* name) {
    for (const char* prefix : kGuardedImports) {
        if (std::strncmp(name, prefix, std::strlen(prefix)) == 0) {
            return true;
        }
    }
    return false;
}

bool LiesInProbe(uintptr_t address) {
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), g_SelfModule, &info, sizeof(info));
    const uintptr_t begin = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
    return address >= begin && address < begin + info.SizeOfImage;
}

}  // namespace

bool g_OriginalClient = false;

// Logs the guarded imports of a game module and ends the process when one of them does not lead
// into the probe.
void CheckGuardedImports(HMODULE mod, const std::string& nameLower) {
    const auto* base = reinterpret_cast<const uint8_t*>(mod);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    std::string redirected;
    std::string open;
    for (const auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports);
         imports != 0 && imp->Name != 0; ++imp) {
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (imp->OriginalFirstThunk != 0 ? imp->OriginalFirstThunk : imp->FirstThunk));
        const auto* addresses = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++addresses) {
            if ((names->u1.Ordinal & IMAGE_ORDINAL_FLAG32) != 0) {
                continue;
            }
            const char* const name = reinterpret_cast<const char*>(
                reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name);
            if (IsGuardedImport(name)) {
                std::string& list = LiesInProbe(addresses->u1.Function) ? redirected : open;
                list += std::string(list.empty() ? "" : ",") + "\"" + name + "\"";
            }
        }
    }
    WriteLogLine("\"event\":\"original_module\",\"name\":\"" + JsonEscape(nameLower) + "\",\"redirected\":[" +
                 redirected + "],\"open\":[" + open + "]");
    if (!open.empty()) {
        TerminateProcess(GetCurrentProcess(), kNetGuardFailedExitCode);
    }
}

bool CheckOriginalClient() {
    g_OriginalClient = !GetEnvString("FL_PROBE_ORIGINAL_CLIENT").empty();
    if (!g_OriginalClient) {
        return true;
    }
    const bool knownBuild = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)) == 0x00400000 && HasKnownCode();
    // Without one of these the user folder or the registry would be the real one.
    const bool redirected = g_Config.valid && g_ProbeRole == "client" && !GetEnvString("FL_PROBE_USER_DIR").empty() &&
                            !GetEnvString("FL_PROBE_MP_ACCOUNT").empty();
    WriteLogLine(std::string("\"event\":\"original_client\",\"known_build\":") + (knownBuild ? "true" : "false") +
                 ",\"redirected\":" + (redirected ? "true" : "false"));
    return knownBuild && redirected;
}

void PatchOriginalClientImports(HMODULE exe) {
    PatchModuleIat(exe, "KERNEL32.dll", "CreateMutexA", reinterpret_cast<void*>(&HookCreateMutexA),
                   reinterpret_cast<void**>(&g_RealCreateMutexA));
    PatchModuleIat(exe, "KERNEL32.dll", "CreateProcessA", reinterpret_cast<void*>(&HookCreateProcessA),
                   reinterpret_cast<void**>(&g_RealCreateProcessA));
}

void DecompClassName(const char* original, char* out, size_t outSize) {
    static const char* const s_NeuroNetControls[] = {"TextControl", "ButtonControl", "ToggleButtonControl",
                                                     "RichTextButtonControl"};
    const char* prefix = "C";
    if (std::strncmp(original, "NN_", 3) == 0) {
        prefix = "CNN";
        original += 3;
    }
    for (const char* name : s_NeuroNetControls) {
        // The name can end with the "@@" of the RTTI name.
        const size_t length = std::strlen(name);
        if (std::strncmp(original, name, length) == 0 && (original[length] == '\0' || original[length] == '@')) {
            prefix = "CNN";
        }
    }
    std::snprintf(out, outSize, "%s%s", prefix, original);
}

void ResolveOriginalWin3D() {
    g_Win3D.hover = At<void* const>(0x0067DCD8);
    // The registry: the number of entries, the first and the last one; an entry has the previous one,
    // the next one and the window.
    g_Win3D.registry = At<const uint8_t>(0x0067DBE4);
    g_Win3D.camera = At<const uint8_t>(0x0067DBF8);
    // Win3D
    g_Win3D.parentOffset = 0x04;
    g_Win3D.nameOffset = 0x18;
    g_Win3D.placementOffset = 0x3C;
    g_Win3D.flagsOffset = 0x6C;
    // WinControl
    g_Win3D.controlOffsetOffset = 0xA8;
    g_Win3D.hitOffsetOffset = 0xC0;
    g_Win3D.userDataOffset = 0x2EC;
    // TextWin, BaseRichTextWin, TextControl
    g_Win3D.textWidthOffset = 0xB4;
    g_Win3D.textHeightOffset = 0xB8;
    g_Win3D.richRectOffset = 0x338;
    g_Win3D.nnTextWidthOffset = 0x32C;
    g_Win3D.nnTextHeightOffset = 0x330;
    // The camera of the interface
    g_Win3D.camRotationOffset = 0x04;
    g_Win3D.camCenterXOffset = 0x68;
    g_Win3D.camCenterYOffset = 0x6C;
    g_Win3D.camXScaleOffset = 0x78;
    g_Win3D.camYScaleOffset = 0x7C;
    g_Win3D.ok = true;
    g_Win3D.registryOk = true;
    WriteLogLine("\"event\":\"win3d_access\",\"source\":\"original\",\"ok\":true,\"direct_lookup\":true");
}

void ResolveOriginalGameState() {
    GameStateAccess& gs = g_GameState;
    // The script sequences: the manager's list has its first entry at +8.
    gs.scriptManager = At<const uint8_t>(0x0066D2D0);
    gs.sequencesOffset = 0x08;
    gs.seqLetterbox = 0x06;
    gs.seqSkippable = 0x15;
    gs.seqPlaying = 0x2D;
    gs.seqActive = 0xC4;
    gs.roomEntry = At<void* const>(0x00668748);
    gs.roomRuntimeOffset = 0x08;
    gs.cameraMovingOffset = 0x1338;
    gs.typeSelect = At<const uint8_t>(0x0067BCEC);
    gs.typeSelectAnimatingOffset = 0;
    gs.playerBase = At<const unsigned int>(0x00673358);
    gs.tableRowsOffset = 0x4C4;
    gs.rowSize = 12;
    gs.rowSelectableOffset = 1;
    gs.nnScreenUp = At<const bool>(0x0067DCC8);
    gs.cursorDrawFlag = At<const unsigned char>(0x006107DC);
    gs.serverTickPauseDepth = At<const int>(0x00667D54);
    gs.locationInTransition = At<const bool>(0x00668761);
    gs.fadeAnimating = At<const bool>(0x006105AC);
    gs.playerShipWatched = At<const uint8_t* const>(0x00679744);
    gs.watchableInObjRW = 8;
    gs.inspectInObjRW = 0;
    gs.getTargetSlot = 29;
    gs.getThrottleSlot = 19;
    gs.keyFocus = At<void* const>(0x0067DCDC);
    gs.loginMgr = At<uint8_t>(0x0067E7B8);
    gs.loginClientBase = 4;
    WriteLogLine("\"event\":\"game_state_access\",\"source\":\"original\"");
}

void ResolveOriginalCursor() {
    g_GameCursorX = At<int>(0x00616840);
    g_GameCursorY = At<int>(0x00616844);
    g_GameMouseSpeed = At<const float>(0x006107D0);
    // The factor of the original is a constant in its code.
    static const double s_AxisScale = 0.00125;
    g_GameMouseAxisScale = &s_AxisScale;
    g_GameSurfaceWidth = At<const unsigned>(0x00610850);
}

}  // namespace probe
