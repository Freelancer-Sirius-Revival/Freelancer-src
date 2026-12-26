// input_and_window.cpp -- Virtual input, input isolation, modal dialog answers, startup movies, window discovery and shutdown helpers.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// In-process virtual mouse, keyboard, focus, and DirectInput8 hooks
// ---------------------------------------------------------------------------
//
// The game gets the scenario's input inside its own process; the desktop's cursor and keyboard
// state do not change, and the window needs no focus.
// - Mouse: DirectInput8Create returns an object whose mouse device has the buttons and movement
//   of the scenario (buffered and immediate data).
// - Cursor, held keys and focus: the USER32 functions the game modules import (GetCursorPos,
//   GetKeyState, GetForegroundWindow, ...) answer from the probe's state.
// - Keys, characters and mouse moves are window messages to the game window.

namespace {

bool g_InputHooksInstalled = false;

WNDPROC g_OrigWndProc = nullptr;

bool g_WndProcHooked = false;

bool g_InitialFocusPumped = false;

bool g_VirtMouseButtons[8] = {};

bool g_VirtKeys[256] = {};

int g_VirtShowCursorCount = 0;

LONG g_VirtNudgeX = 0;

LONG g_VirtNudgeY = 0;

DWORD g_DiSeqCounter = 1;

std::deque<DIDEVICEOBJECTDATA> g_DiBuffer;

using FnGetForegroundWindow = HWND(WINAPI*)();

using FnGetFocus = HWND(WINAPI*)();

using FnGetActiveWindow = HWND(WINAPI*)();

using FnGetCursorPos = BOOL(WINAPI*)(LPPOINT);

using FnSetCursorPos = BOOL(WINAPI*)(int, int);

using FnShowCursor = int(WINAPI*)(BOOL);

using FnGetKeyState = SHORT(WINAPI*)(int);

using FnGetAsyncKeyState = SHORT(WINAPI*)(int);

using FnDirectInput8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

FnGetForegroundWindow g_RealGetForegroundWindow = nullptr;

FnGetFocus g_RealGetFocus = nullptr;

FnGetActiveWindow g_RealGetActiveWindow = nullptr;

FnGetCursorPos g_RealGetCursorPos = nullptr;

FnSetCursorPos g_RealSetCursorPos = nullptr;

FnShowCursor g_RealShowCursor = nullptr;

FnGetKeyState g_RealGetKeyState = nullptr;

FnGetAsyncKeyState g_RealGetAsyncKeyState = nullptr;

FnDirectInput8Create g_RealDirectInput8Create = nullptr;

class ProbeDirectInputDevice8 final : public IDirectInputDevice8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInputDevice8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInputDevice8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall GetCapabilities(LPDIDEVCAPS lpDIDevCaps) override {
        if (lpDIDevCaps && lpDIDevCaps->dwSize >= sizeof(DIDEVCAPS)) {
            std::memset(lpDIDevCaps, 0, sizeof(DIDEVCAPS));
            lpDIDevCaps->dwSize = sizeof(DIDEVCAPS);
            lpDIDevCaps->dwFlags = DIDC_ATTACHED;
            lpDIDevCaps->dwDevType = DI8DEVTYPE_MOUSE | (DI8DEVTYPEMOUSE_TRADITIONAL << 8);
            lpDIDevCaps->dwAxes = 3;
            lpDIDevCaps->dwButtons = 8;
        }
        return DI_OK;
    }

    HRESULT __stdcall EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA cb, LPVOID ref, DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall GetProperty(REFGUID rguidProp, LPDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall SetProperty(REFGUID rguidProp, LPCDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall Acquire() override {
        m_acquired = true;
        return DI_OK;
    }

    HRESULT __stdcall Unacquire() override {
        m_acquired = false;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceState(DWORD cbData, LPVOID lpvData) override {
        if (!lpvData || cbData < sizeof(DIMOUSESTATE)) {
            return DIERR_INVALIDPARAM;
        }
        std::memset(lpvData, 0, cbData);
        auto* state = static_cast<DIMOUSESTATE2*>(lpvData);
        EnterCriticalSection(&g_InputLock);
        state->lX = g_VirtNudgeX;
        state->lY = g_VirtNudgeY;
        state->lZ = g_VirtWheel;
        g_VirtWheel = 0;
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
        const size_t btnCap = (cbData >= sizeof(DIMOUSESTATE2)) ? 8 : 4;
        for (size_t i = 0; i < btnCap; ++i) {
            state->rgbButtons[i] = g_VirtMouseButtons[i] ? 0x80 : 0x00;
        }
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceData(DWORD cbObjectData, LPDIDEVICEOBJECTDATA rgdod,
                                    LPDWORD pdwInOut, DWORD dwFlags) override {
        if (!pdwInOut || cbObjectData != sizeof(DIDEVICEOBJECTDATA)) {
            return DIERR_INVALIDPARAM;
        }
        const DWORD maxCount = *pdwInOut;
        EnterCriticalSection(&g_InputLock);
        DWORD copied = 0;
        if (maxCount == 0 && rgdod == nullptr) {
            copied = static_cast<DWORD>(g_DiBuffer.size());
        } else {
            const DWORD avail = static_cast<DWORD>(g_DiBuffer.size());
            copied = (std::min)(maxCount, avail);
            if (rgdod) {
                for (DWORD i = 0; i < copied; ++i) {
                    rgdod[i] = g_DiBuffer[i];
                }
            }
            if ((dwFlags & DIGDD_PEEK) == 0) {
                for (DWORD i = 0; i < copied; ++i) {
                    g_DiBuffer.pop_front();
                }
            }
        }
        *pdwInOut = copied;
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall SetDataFormat(LPCDIDATAFORMAT lpdf) override {
        (void)lpdf;
        return DI_OK;
    }

    HRESULT __stdcall SetEventNotification(HANDLE hEvent) override {
        (void)hEvent;
        return DI_OK;
    }

    HRESULT __stdcall SetCooperativeLevel(HWND hwnd, DWORD dwFlags) override {
        (void)hwnd;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA pdidoi, DWORD dwObj,
                                    DWORD dwHow) override {
        (void)pdidoi;
        (void)dwObj;
        (void)dwHow;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceInfo(LPDIDEVICEINSTANCEA pdidi) override {
        (void)pdidi;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion, REFGUID rguid) override {
        (void)hinst;
        (void)dwVersion;
        (void)rguid;
        return DI_OK;
    }

    HRESULT __stdcall CreateEffect(REFGUID rguid, LPCDIEFFECT lpeff, LPDIRECTINPUTEFFECT* ppdeff,
                                   LPUNKNOWN punkOuter) override {
        (void)rguid;
        (void)lpeff;
        (void)ppdeff;
        (void)punkOuter;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall EnumEffects(LPDIENUMEFFECTSCALLBACKA cb, LPVOID ref, DWORD effType) override {
        (void)cb;
        (void)ref;
        (void)effType;
        return DI_OK;
    }

    HRESULT __stdcall GetEffectInfo(LPDIEFFECTINFOA pdei, REFGUID rguid) override {
        (void)pdei;
        (void)rguid;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall GetForceFeedbackState(LPDWORD pdwOut) override {
        if (pdwOut) *pdwOut = 0;
        return DI_OK;
    }

    HRESULT __stdcall SendForceFeedbackCommand(DWORD dwFlags) override {
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, LPVOID ref,
                                               DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall Escape(LPDIEFFESCAPE pesc) override {
        (void)pesc;
        return DI_OK;
    }

    HRESULT __stdcall Poll() override {
        return DI_OK;
    }

    HRESULT __stdcall SendDeviceData(DWORD cbObjectData, LPCDIDEVICEOBJECTDATA rgdod,
                                     LPDWORD pdwInOut, DWORD fl) override {
        (void)cbObjectData;
        (void)rgdod;
        (void)pdwInOut;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall EnumEffectsInFile(LPCSTR lpszFileName, LPDIENUMEFFECTSINFILECALLBACK pec,
                                        LPVOID pvRef, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)pec;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall WriteEffectToFile(LPCSTR lpszFileName, DWORD dwEntries,
                                        LPDIFILEEFFECT rgDiFileEft, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)dwEntries;
        (void)rgDiFileEft;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall BuildActionMap(LPDIACTIONFORMATA lpdiaf, LPCSTR lpszUserName,
                                     DWORD dwFlags) override {
        (void)lpdiaf;
        (void)lpszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall SetActionMap(LPDIACTIONFORMATA lpdiActionFormat, LPCSTR lptszUserName,
                                   DWORD dwFlags) override {
        (void)lpdiActionFormat;
        (void)lptszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetImageInfo(LPDIDEVICEIMAGEINFOHEADERA lpdiDevImageInfoHeader) override {
        (void)lpdiDevImageInfoHeader;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
    bool m_acquired = false;
};

ProbeDirectInputDevice8 g_VirtMouseDevice;

class ProbeDirectInput8 final : public IDirectInput8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInput8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInput8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall CreateDevice(REFGUID rguid, LPDIRECTINPUTDEVICE8A* lplpDirectInputDevice,
                                   LPUNKNOWN pUnkOuter) override {
        (void)pUnkOuter;
        if (!lplpDirectInputDevice) {
            return E_POINTER;
        }
        if (IsEqualGUID(rguid, GUID_SysMouse)) {
            g_VirtMouseDevice.AddRef();
            *lplpDirectInputDevice = &g_VirtMouseDevice;
            WriteLogLine("\"event\":\"virtual_dinput_mouse_created\"");
            return DI_OK;
        }
        *lplpDirectInputDevice = nullptr;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevices(DWORD dwDevType, LPDIENUMDEVICESCALLBACKA lpCallback, LPVOID pvRef,
                                  DWORD dwFlags) override {
        (void)dwDevType;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceStatus(REFGUID rguidInstance) override {
        (void)rguidInstance;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion) override {
        (void)hinst;
        (void)dwVersion;
        return DI_OK;
    }

    HRESULT __stdcall FindDevice(REFGUID rguidClass, LPCSTR ptszName, LPGUID pguidInstance) override {
        (void)rguidClass;
        (void)ptszName;
        (void)pguidInstance;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevicesBySemantics(LPCSTR ptszUserName, LPDIACTIONFORMATA lpdiActionFormat,
                                             LPDIENUMDEVICESBYSEMANTICSCBA lpCallback, LPVOID pvRef,
                                             DWORD dwFlags) override {
        (void)ptszUserName;
        (void)lpdiActionFormat;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK lpdiCallback,
                                       LPDICONFIGUREDEVICESPARAMSA lpdiCDParams, DWORD dwFlags,
                                       LPVOID pvRefData) override {
        (void)lpdiCallback;
        (void)lpdiCDParams;
        (void)dwFlags;
        (void)pvRefData;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
};

ProbeDirectInput8 g_VirtDirectInput8;

HWND WINAPI HookGetForegroundWindow() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetForegroundWindow ? g_RealGetForegroundWindow() : GetForegroundWindow();
}

HWND WINAPI HookGetFocus() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetFocus ? g_RealGetFocus() : GetFocus();
}

HWND WINAPI HookGetActiveWindow() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetActiveWindow ? g_RealGetActiveWindow() : GetActiveWindow();
}

BOOL WINAPI HookGetCursorPos(LPPOINT lpPoint) {
    if (g_VirtualInputActive && lpPoint && g_Hwnd && IsWindow(g_Hwnd)) {
        EnterCriticalSection(&g_InputLock);
        POINT pt{g_VirtMouseX, g_VirtMouseY};
        LeaveCriticalSection(&g_InputLock);
        if (ClientToScreen(g_Hwnd, &pt)) {
            *lpPoint = pt;
            return TRUE;
        }
    }
    return g_RealGetCursorPos ? g_RealGetCursorPos(lpPoint) : GetCursorPos(lpPoint);
}

BOOL WINAPI HookSetCursorPos(int x, int y) {
    if (g_VirtualInputActive) {
        return TRUE;
    }
    return g_RealSetCursorPos ? g_RealSetCursorPos(x, y) : SetCursorPos(x, y);
}

int WINAPI HookShowCursor(BOOL bShow) {
    if (g_VirtualInputActive) {
        return bShow ? (++g_VirtShowCursorCount) : (--g_VirtShowCursorCount);
    }
    return g_RealShowCursor ? g_RealShowCursor(bShow) : ShowCursor(bShow);
}

SHORT QueryVirtualKeyState(int nVirtKey) {
    if (nVirtKey < 0 || nVirtKey >= 256) {
        return 0;
    }
    EnterCriticalSection(&g_InputLock);
    bool down = g_VirtKeys[nVirtKey];
    if (!down) {
        if (nVirtKey == VK_SHIFT) {
            down = g_VirtKeys[VK_LSHIFT] || g_VirtKeys[VK_RSHIFT];
        } else if (nVirtKey == VK_CONTROL) {
            down = g_VirtKeys[VK_LCONTROL] || g_VirtKeys[VK_RCONTROL];
        } else if (nVirtKey == VK_MENU) {
            down = g_VirtKeys[VK_LMENU] || g_VirtKeys[VK_RMENU];
        }
    }
    LeaveCriticalSection(&g_InputLock);
    return down ? static_cast<SHORT>(0x8001) : 0;
}

SHORT WINAPI HookGetKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetKeyState ? g_RealGetKeyState(nVirtKey) : GetKeyState(nVirtKey);
}

SHORT WINAPI HookGetAsyncKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetAsyncKeyState ? g_RealGetAsyncKeyState(nVirtKey) : GetAsyncKeyState(nVirtKey);
}

HRESULT WINAPI HookDirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf,
                                        LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    if (g_VirtualInputActive && ppvOut && IsEqualIID(riidltf, IID_IDirectInput8A)) {
        (void)hinst;
        (void)dwVersion;
        (void)punkOuter;
        g_VirtDirectInput8.AddRef();
        *ppvOut = static_cast<IDirectInput8A*>(&g_VirtDirectInput8);
        return DI_OK;
    }
    return g_RealDirectInput8Create
               ? g_RealDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter)
               : E_FAIL;
}

}  // namespace

CRITICAL_SECTION g_InputLock;
bool g_InputLockInitialized = false;

// Probe the same WM_ACTIVATEAPP handler that normally sees an Alt-Tab, without changing
// the desktop foreground window. The probe's virtual input keeps the game active otherwise.
void TestAudioFocus() {
    if (!g_OrigWndProc || !g_Hwnd || !g_VirtualInputActive || g_RealActivation) {
        WriteGameEvent("\"event\":\"audio_focus_error\",\"reason\":\"window\"");
        return;
    }
    HANDLE symbols = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F7F));
    if (!SymInitialize(symbols, GetExeDir().c_str(), FALSE)) {
        WriteGameEvent("\"event\":\"audio_focus_error\",\"reason\":\"symbols\"");
        return;
    }
    struct AudioSettings {
        const long* offset = nullptr;
        const DWORD* flags = nullptr;
    };
    auto resolve = [&](const char* module, const char* offset, const char* flags) {
        AudioSettings result;
        HMODULE dll = GetModuleHandleA(module);
        char path[MAX_PATH] = {};
        MODULEINFO info = {};
        if (dll && GetModuleFileNameA(dll, path, MAX_PATH) &&
            K32GetModuleInformation(GetCurrentProcess(), dll, &info, sizeof(info))) {
            DWORD64 base = SymLoadModuleEx(symbols, nullptr, path, nullptr, reinterpret_cast<uintptr_t>(dll),
                                           info.SizeOfImage, nullptr, 0);
            if (base) {
                result.offset = reinterpret_cast<const long*>(static_cast<uintptr_t>(PdbGlobalAddress(symbols, base, offset)));
                result.flags = reinterpret_cast<const DWORD*>(static_cast<uintptr_t>(PdbGlobalAddress(symbols, base, flags)));
                SymUnloadModule64(symbols, base);
            }
        }
        return result;
    };
    AudioSettings effects = resolve("SoundManager.dll", "s_FocusOffset", "s_Ds3DCreateFlags");
    AudioSettings streams = resolve("SoundStreamer.dll", "StreamingSound::FocusOffset", "s_ExtraBufferFlags");
    SymCleanup(symbols);
    if (!effects.offset || !effects.flags || !streams.offset || !streams.flags) {
        WriteGameEvent("\"event\":\"audio_focus_error\",\"reason\":\"sound_pdb\"");
        return;
    }
    for (int active : {0, 1, 0, 1}) {
        CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_ACTIVATEAPP, active, 0);
        char line[256];
        std::snprintf(line, sizeof(line),
                      "\"event\":\"audio_focus\",\"type\":\"%s\",\"effects\":%ld,\"streams\":%ld,"
                      "\"global_effects\":%d,\"global_streams\":%d",
                      active ? "active" : "inactive", *effects.offset, *streams.offset,
                      (*effects.flags & DSBCAPS_GLOBALFOCUS) != 0, (*streams.flags & DSBCAPS_GLOBALFOCUS) != 0);
        WriteGameEvent(line);
    }
    CountGameEvent("audio_focus");
}

int g_VirtMouseX = 800;
int g_VirtMouseY = 450;

// Turns of the mouse wheel that the game has not read yet, in the units of DirectInput.
LONG g_VirtWheel = 0;

// ---------------------------------------------------------------------------
// Input isolation (input_isolation = true)
// ---------------------------------------------------------------------------
namespace {

constexpr UINT kProbeInputMessage = WM_APP + 0x3F21;

constexpr LPARAM kProbeInputMarker = 0x46504C42;

struct QueuedInput {
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
};

QueuedInput g_ProbeInputRing[256] = {};

unsigned int g_ProbeInputNext = 0;

volatile LONG g_ProbeInputsPosted = 0;

volatile LONG g_RealInputsDropped = 0;

std::map<UINT, int> g_DroppedByMessage;

int g_DroppedLogged = 0;

bool IsInputMessage(UINT message) {
    return (message >= WM_KEYFIRST && message <= WM_KEYLAST) ||
           (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
           (message >= WM_NCMOUSEMOVE && message <= WM_NCXBUTTONDBLCLK) || message == WM_INPUT ||
           (message >= WM_IME_STARTCOMPOSITION && message <= WM_IME_KEYLAST) ||
           message == WM_IME_CHAR || message == WM_IME_KEYDOWN || message == WM_IME_KEYUP ||
           (message >= 0x0240 && message <= 0x0251) ||  // WM_TOUCH, WM_POINTER*
           (message >= WM_NCMOUSEHOVER && message <= WM_MOUSELEAVE) || message == WM_APPCOMMAND;
}

bool IsCharacterMessage(UINT message) {
    return message == WM_CHAR || message == WM_DEADCHAR || message == WM_SYSCHAR ||
           message == WM_SYSDEADCHAR || message == WM_UNICHAR;
}

// Posts an input message of the probe (or of a game module) to the game window: under isolation
// through the probe's channel, which the message hooks turn back into the message.
void PostGameInput(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (!g_InputIsolation) {
        PostMessageA(hwnd, message, wParam, lParam);
        return;
    }
    EnterCriticalSection(&g_InputLock);
    const unsigned int slot = g_ProbeInputNext++ & 255u;
    g_ProbeInputRing[slot] = {message, wParam, lParam};
    LeaveCriticalSection(&g_InputLock);
    InterlockedIncrement(&g_ProbeInputsPosted);
    PostMessageA(hwnd, kProbeInputMessage, slot, kProbeInputMarker);
}

void NoteDroppedInput(UINT message) {
    InterlockedIncrement(&g_RealInputsDropped);
    EnterCriticalSection(&g_InputLock);
    ++g_DroppedByMessage[message];
    const bool log = g_DroppedLogged < 5;
    g_DroppedLogged += log ? 1 : 0;
    LeaveCriticalSection(&g_InputLock);
    if (log) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"input_dropped\",\"message\":\"0x%04X\",\"frame\":%d", message,
                      g_TotalFrames);
        WriteLogLine(msg);
    }
}

// A message just taken from the queue: true when it goes on to the game (a probe message turned
// back into its input message), false when it is a real input message to drop.
bool AcceptQueuedMessage(MSG* msg, bool removing) {
    if (msg->message == kProbeInputMessage && msg->lParam == kProbeInputMarker) {
        EnterCriticalSection(&g_InputLock);
        const QueuedInput queued = g_ProbeInputRing[msg->wParam & 255u];
        LeaveCriticalSection(&g_InputLock);
        msg->message = queued.message;
        msg->wParam = queued.wParam;
        msg->lParam = queued.lParam;
        return true;
    }
    if (!g_InputIsolation || !IsInputMessage(msg->message)) {
        return true;
    }
    if (IsCharacterMessage(msg->message) && InterlockedCompareExchange(&g_TranslatedChars, 0, 0) > 0) {
        if (removing) {
            InterlockedDecrement(&g_TranslatedChars);
        }
        return true;
    }
    if (removing) {
        NoteDroppedInput(msg->message);
    }
    return false;
}

BOOL WINAPI HookGetMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last) {
    for (;;) {
        const BOOL result = GetMessageA(msg, hwnd, first, last);
        if (result == 0 || result == -1 || AcceptQueuedMessage(msg, true)) {
            return result;
        }
    }
}

BOOL WINAPI HookPeekMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last, UINT flags) {
    for (;;) {
        const BOOL result = PeekMessageA(msg, hwnd, first, last, flags);
        const bool removing = (flags & PM_REMOVE) != 0;
        if (!result || AcceptQueuedMessage(msg, removing)) {
            return result;
        }
        if (!removing) {
            // Takes the dropped message itself out of the queue: the first of its kind for its
            // window.
            MSG dropped = {};
            if (PeekMessageA(&dropped, msg->hwnd, msg->message, msg->message, PM_REMOVE | PM_NOYIELD)) {
                NoteDroppedInput(dropped.message);
            }
        }
    }
}

// TranslateMessage posts the character of a key press at once; under isolation only probe key
// messages reach it, so a character that follows in the same frame is let through.
BOOL WINAPI HookTranslateMessage(const MSG* msg) {
    const BOOL result = TranslateMessage(msg);
    if (result && g_InputIsolation && msg != nullptr &&
        (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN)) {
        InterlockedIncrement(&g_TranslatedChars);
    }
    return result;
}

BOOL WINAPI HookPostMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_InputIsolation && IsInputMessage(message)) {
        PostGameInput(hwnd, message, wParam, lParam);
        return TRUE;
    }
    return PostMessageA(hwnd, message, wParam, lParam);
}

int NonActivatingShowCommand(int command) {
    switch (command) {
    case SW_SHOWNORMAL:
    case SW_SHOWDEFAULT:
    case SW_RESTORE:
        return SW_SHOWNOACTIVATE;
    case SW_SHOW:
        return SW_SHOWNA;
    case SW_SHOWMINIMIZED:
    case SW_MINIMIZE:
        return SW_SHOWMINNOACTIVE;
    default:
        return command;
    }
}

BOOL WINAPI HookShowWindow(HWND hwnd, int command) {
    if (!g_InputIsolation) {
        return ShowWindow(hwnd, command);
    }
    const BOOL result = ShowWindow(hwnd, NonActivatingShowCommand(command));
    if (command != SW_HIDE && GetParent(hwnd) == nullptr) {
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return result;
}

BOOL WINAPI HookSetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (g_InputIsolation) {
        flags |= SWP_NOACTIVATE;
        if (GetParent(hwnd) == nullptr && (flags & SWP_NOZORDER) == 0) {
            after = HWND_BOTTOM;
        }
    }
    return SetWindowPos(hwnd, after, x, y, cx, cy, flags);
}

HWND WINAPI HookSetFocus(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetFocus(hwnd);
}

HWND WINAPI HookSetActiveWindow(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetActiveWindow(hwnd);
}

BOOL WINAPI HookSetForegroundWindow(HWND hwnd) {
    return g_InputIsolation ? TRUE : SetForegroundWindow(hwnd);
}

BOOL WINAPI HookBringWindowToTop(HWND hwnd) {
    return g_InputIsolation ? TRUE : BringWindowToTop(hwnd);
}

// input_isolation summary: the probe's input messages and the real ones dropped, by message.
void LogInputIsolationSummary() {
    if (!g_InputIsolation) {
        return;
    }
    std::string body = "\"event\":\"input_isolation\",\"probe_posted\":" +
                       std::to_string(InterlockedCompareExchange(&g_ProbeInputsPosted, 0, 0)) +
                       ",\"dropped\":" + std::to_string(InterlockedCompareExchange(&g_RealInputsDropped, 0, 0)) +
                       ",\"by_message\":{";
    EnterCriticalSection(&g_InputLock);
    bool first = true;
    for (const auto& entry : g_DroppedByMessage) {
        char item[48];
        std::snprintf(item, sizeof(item), "%s\"0x%04X\":%d", first ? "" : ",", entry.first, entry.second);
        body += item;
        first = false;
    }
    LeaveCriticalSection(&g_InputLock);
    WriteLogLine(body + "}");
}

LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (g_VirtualInputActive && !g_RealActivation) {
        if (msg == WM_ACTIVATEAPP && wparam == FALSE) {
            return 0;
        }
        if (msg == WM_KILLFOCUS) {
            return 0;
        }
    }
    if (g_InputIsolation) {
        if (msg == WM_MOUSEACTIVATE) {
            return MA_NOACTIVATE;
        }
        if (IsInputMessage(msg) && InSendMessage()) {
            NoteDroppedInput(msg);
            return 0;
        }
    }
    return g_OrigWndProc ? CallWindowProcA(g_OrigWndProc, hwnd, msg, wparam, lparam)
                         : DefWindowProcA(hwnd, msg, wparam, lparam);
}

void PatchIsolationIatOnModule(HMODULE mod) {
    if (!mod || !g_InputIsolation) {
        return;
    }
    PatchModuleIat(mod, "USER32.dll", "GetMessageA", reinterpret_cast<void*>(&HookGetMessageA));
    PatchModuleIat(mod, "USER32.dll", "PeekMessageA", reinterpret_cast<void*>(&HookPeekMessageA));
    PatchModuleIat(mod, "USER32.dll", "TranslateMessage", reinterpret_cast<void*>(&HookTranslateMessage));
    PatchModuleIat(mod, "USER32.dll", "PostMessageA", reinterpret_cast<void*>(&HookPostMessageA));
    PatchModuleIat(mod, "USER32.dll", "ShowWindow", reinterpret_cast<void*>(&HookShowWindow));
    PatchModuleIat(mod, "USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&HookSetWindowPos));
    PatchModuleIat(mod, "USER32.dll", "SetFocus", reinterpret_cast<void*>(&HookSetFocus));
    PatchModuleIat(mod, "USER32.dll", "SetActiveWindow", reinterpret_cast<void*>(&HookSetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "SetForegroundWindow", reinterpret_cast<void*>(&HookSetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "BringWindowToTop", reinterpret_cast<void*>(&HookBringWindowToTop));
}

}  // namespace

//
// The game reads the keyboard from window messages (its pump, MessagePump.cpp, peeks with
// PM_NOREMOVE, takes the message with GetMessage and hands key messages to
// KeyMapRouteInputMessage before TranslateMessage / DispatchMessage), held keys with GetKeyState,
// the mouse through DirectInput (Mouse.cpp) and the cursor with GetCursorPos. Key state, cursor
// and DirectInput are virtual (above). Every message an input message of the probe would be
// (keys, characters, mouse, raw input, IME, pointer) is posted under kProbeInputMessage with the
// real message kept in a ring; the GetMessageA / PeekMessageA hooks of the game modules turn it
// back into that message and drop every other input message (real input, or input posted by
// another program). Input messages a game module posts itself (imeui.dll) take the probe's
// channel too. A character a probe key press makes through TranslateMessage is let through in
// the same frame. Input messages sent to the window from another thread are dropped in the
// window procedure.
//
// The window is shown and placed without activation (ShowWindow, SetWindowPos with
// SWP_NOACTIVATE, at the bottom of the z-order; SetForegroundWindow, SetActiveWindow, SetFocus
// and BringWindowToTop do nothing) and refuses activation by a click (WM_MOUSEACTIVATE). The game
// still counts itself active: it starts active (Window.cpp), WM_ACTIVATEAPP(FALSE) and
// WM_KILLFOCUS are swallowed, and GetForegroundWindow / GetFocus / GetActiveWindow return its
// window.
bool g_InputIsolation = false;
volatile LONG g_TranslatedChars = 0;

// The hooks below call the real functions through the probe's own imports, which are not
// patched.

void PatchInputIatOnModule(HMODULE mod) {
    if (!mod) {
        return;
    }
    PatchIsolationIatOnModule(mod);
    PatchModuleIat(mod, "USER32.dll", "GetForegroundWindow",
                   reinterpret_cast<void*>(&HookGetForegroundWindow),
                   reinterpret_cast<void**>(&g_RealGetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "GetFocus", reinterpret_cast<void*>(&HookGetFocus),
                   reinterpret_cast<void**>(&g_RealGetFocus));
    PatchModuleIat(mod, "USER32.dll", "GetActiveWindow",
                   reinterpret_cast<void*>(&HookGetActiveWindow),
                   reinterpret_cast<void**>(&g_RealGetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "GetCursorPos",
                   reinterpret_cast<void*>(&HookGetCursorPos),
                   reinterpret_cast<void**>(&g_RealGetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "SetCursorPos",
                   reinterpret_cast<void*>(&HookSetCursorPos),
                   reinterpret_cast<void**>(&g_RealSetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "ShowCursor", reinterpret_cast<void*>(&HookShowCursor),
                   reinterpret_cast<void**>(&g_RealShowCursor));
    PatchModuleIat(mod, "USER32.dll", "GetKeyState", reinterpret_cast<void*>(&HookGetKeyState),
                   reinterpret_cast<void**>(&g_RealGetKeyState));
    PatchModuleIat(mod, "USER32.dll", "GetAsyncKeyState",
                   reinterpret_cast<void*>(&HookGetAsyncKeyState),
                   reinterpret_cast<void**>(&g_RealGetAsyncKeyState));
    PatchModuleIat(mod, "DINPUT8.dll", "DirectInput8Create",
                   reinterpret_cast<void*>(&HookDirectInput8Create),
                   reinterpret_cast<void**>(&g_RealDirectInput8Create));
}

void InstallVirtualInputHooks() {
    if (!g_VirtualInputActive) {
        return;
    }
    PatchInputIatOnModule(GetModuleHandleA(nullptr));
    PatchInputIatOnModule(GetModuleHandleA("imeui.dll"));
    PatchInputIatOnModule(GetModuleHandleA("Common.dll"));
    if (!g_InputHooksInstalled) {
        g_InputHooksInstalled = true;
        WriteLogLine("\"event\":\"virtual_input_hooks_installed\"");
    }
}

// ---------------------------------------------------------------------------
// Modal dialog answers
// ---------------------------------------------------------------------------
//
// A message box or the low-machine warning dialog blocks the game thread until someone clicks
// it. In a disconnected session DirectSound has no device, and DALib's sound start-up calls the
// client's critical warning ("continue without sound?", MB_YESNO). The probe answers every game
// message box itself and logs a `message_box` event with caption, text and answer.

namespace {

using FnMessageBoxA = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);

using FnMessageBoxW = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT);

using FnDialogBoxParamA = INT_PTR(WINAPI*)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);

FnMessageBoxA g_RealMessageBoxA = nullptr;

FnMessageBoxW g_RealMessageBoxW = nullptr;

FnDialogBoxParamA g_RealDialogBoxParamA = nullptr;

// Template id of the client's low-machine warning (EngineInit.cpp); 1 continues the start-up.
constexpr uintptr_t kLowMachineWarningDialog = 0x82;

// The button that keeps the game running: Yes, Ignore, OK; Cancel for Retry/Cancel.
int AutoAnswerMessageBox(UINT type) {
    switch (type & MB_TYPEMASK) {
    case MB_YESNO:
    case MB_YESNOCANCEL:
        return IDYES;
    case MB_ABORTRETRYIGNORE:
        return IDIGNORE;
    case MB_RETRYCANCEL:
    case MB_CANCELTRYCONTINUE:
        return IDCANCEL;
    default:
        return IDOK;
    }
}

const char* MessageBoxAnswerName(int answer) {
    switch (answer) {
    case IDYES:
        return "yes";
    case IDIGNORE:
        return "ignore";
    case IDCANCEL:
        return "cancel";
    default:
        return "ok";
    }
}

int LogAndAnswerMessageBox(const std::string& caption, const std::string& text, UINT type) {
    const int answer = AutoAnswerMessageBox(type);
    std::string msg = "\"event\":\"message_box\",\"caption\":\"" + JsonEscape(caption) +
                      "\",\"text\":\"" + JsonEscape(text) + "\",\"type\":" +
                      std::to_string(type) + ",\"answer\":\"" + MessageBoxAnswerName(answer) + "\"";
    WriteLogLine(msg);
    return answer;
}

int WINAPI HookMessageBoxA(HWND owner, LPCSTR text, LPCSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(caption ? caption : "", text ? text : "", type);
}

int WINAPI HookMessageBoxW(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(WideToUtf8(caption), WideToUtf8(text), type);
}

INT_PTR WINAPI HookDialogBoxParamA(HINSTANCE instance, LPCSTR templateName, HWND owner,
                                   DLGPROC dialogProc, LPARAM initParam) {
    const uintptr_t templateId = reinterpret_cast<uintptr_t>(templateName);
    if (IS_INTRESOURCE(templateName) && templateId == kLowMachineWarningDialog) {
        std::string msg = "\"event\":\"message_box\",\"caption\":\"low machine warning\",\"text\":\"";
        if (initParam) {
            msg += JsonEscape(WideToUtf8(*reinterpret_cast<const wchar_t* const*>(initParam)));
        }
        msg += "\",\"type\":0,\"answer\":\"yes\"";
        WriteLogLine(msg);
        return 1;
    }
    return g_RealDialogBoxParamA
               ? g_RealDialogBoxParamA(instance, templateName, owner, dialogProc, initParam)
               : -1;
}

}  // namespace

std::string WideToUtf8(const wchar_t* text) {
    if (!text) {
        return std::string();
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return std::string();
    }
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], len, nullptr, nullptr);
    return out;
}

void InstallModalDialogHooks() {
    const char* const modules[] = {nullptr, "Common.dll", "dacom.dll"};
    for (const char* name : modules) {
        HMODULE mod = GetModuleHandleA(name);
        PatchModuleIat(mod, "USER32.dll", "MessageBoxA", reinterpret_cast<void*>(&HookMessageBoxA),
                       reinterpret_cast<void**>(&g_RealMessageBoxA));
        PatchModuleIat(mod, "USER32.dll", "MessageBoxW", reinterpret_cast<void*>(&HookMessageBoxW),
                       reinterpret_cast<void**>(&g_RealMessageBoxW));
    }
    PatchModuleIat(GetModuleHandleA(nullptr), "USER32.dll", "DialogBoxParamA",
                   reinterpret_cast<void*>(&HookDialogBoxParamA),
                   reinterpret_cast<void**>(&g_RealDialogBoxParamA));
}

// ---------------------------------------------------------------------------
// Startup movies
// ---------------------------------------------------------------------------
//
// freelancer.exe plays the [Startup] movie_file entries through movie.dll's MediaPlayer before
// the menu (the runner comments them out unless intro_movies = true). Each PlayMovie logs and
// counts `movie_play` (file name, result, time since the probe loaded); each StopMovie logs and
// counts `movie_stop` with the seconds since its PlayMovie.

namespace {

using PlayMovieFn = long(__cdecl*)(HWND, bool, const char*);

using StopMovieFn = void(__cdecl*)();

PlayMovieFn g_RealPlayMovie = nullptr;

StopMovieFn g_RealStopMovie = nullptr;

ULONGLONG g_MovieStartMs = 0;

long __cdecl HookPlayMovie(HWND hwnd, bool fullscreen, const char* path) {
    const long result = g_RealPlayMovie(hwnd, fullscreen, path);
    const char* name = path != nullptr ? path : "";
    for (const char* c = name; *c != '\0'; ++c) {
        if (*c == '\\' || *c == '/') {
            name = c + 1;
        }
    }
    g_MovieStartMs = GetTickCount64();
    WriteLogLine("\"event\":\"movie_play\",\"file\":\"" + JsonEscape(name) + "\",\"result\":" +
                 std::to_string(result) + ",\"fullscreen\":" + (fullscreen ? "true" : "false"));
    CountGameEvent("movie_play");
    return result;
}

void __cdecl HookStopMovie() {
    g_RealStopMovie();
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"movie_stop\",\"played_s\":%.2f",
                  static_cast<double>(GetTickCount64() - g_MovieStartMs) / 1000.0);
    WriteLogLine(msg);
    CountGameEvent("movie_stop");
}

bool IsExtendedKey(int vk) {
    switch (vk) {
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_RCONTROL:
    case VK_RMENU:
        return true;
    default:
        return false;
    }
}

LPARAM BuildKeyLParam(int vk, bool isUp) {
    const UINT scan = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC) & 0xFF;
    DWORD lp = 1u | (scan << 16);
    if (IsExtendedKey(vk)) {
        lp |= (1u << 24);
    }
    if (isUp) {
        lp |= 0xC0000000u;
    }
    return static_cast<LPARAM>(lp);
}

WPARAM CurrentMouseMkFlags() {
    WPARAM mk = 0;
    EnterCriticalSection(&g_InputLock);
    if (g_VirtMouseButtons[0]) mk |= MK_LBUTTON;
    if (g_VirtMouseButtons[1]) mk |= MK_RBUTTON;
    if (g_VirtMouseButtons[2]) mk |= MK_MBUTTON;
    if (g_VirtKeys[VK_SHIFT]) mk |= MK_SHIFT;
    if (g_VirtKeys[VK_CONTROL]) mk |= MK_CONTROL;
    LeaveCriticalSection(&g_InputLock);
    return mk;
}

}  // namespace

void InstallMovieHooks() {
    HMODULE exe = GetModuleHandleA(nullptr);
    const bool play = PatchModuleIat(exe, "movie.dll", "?PlayMovie@MediaPlayer@@YAJPAUHWND__@@_NPBD@Z",
                                     reinterpret_cast<void*>(&HookPlayMovie),
                                     reinterpret_cast<void**>(&g_RealPlayMovie));
    const bool stop = PatchModuleIat(exe, "movie.dll", "?StopMovie@MediaPlayer@@YAXXZ",
                                     reinterpret_cast<void*>(&HookStopMovie),
                                     reinterpret_cast<void**>(&g_RealStopMovie));
    WriteLogLine(std::string("\"event\":\"movie_hooks\",\"ok\":") + (play && stop ? "true" : "false"));
}

// Logs `foreground` when a window of this process becomes or stops being the real foreground
// window (the probe's own import, not the virtual one the game sees). While it is in front, real
// keyboard and mouse input reach the game unless virtual input replaces them.
void NoteForegroundChange() {
    static int lastState = -1;
    const HWND foreground = GetForegroundWindow();
    DWORD processId = 0;
    if (foreground != nullptr) {
        GetWindowThreadProcessId(foreground, &processId);
    }
    const int state = processId == GetCurrentProcessId() ? 1 : 0;
    g_GameInForeground = state != 0;
    if (state == lastState) {
        return;
    }
    lastState = state;
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"foreground\",\"frame\":%d,\"value\":%s",
                  g_TotalFrames, state != 0 ? "true" : "false");
    WriteLogLine(msg);
}

void EnsureWindowSubclassAndFocus(bool pumpFocus) {
    if (!g_VirtualInputActive || !g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    if (!g_WndProcHooked) {
        g_OrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongA(g_Hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(&HookWndProc)));
        g_WndProcHooked = (g_OrigWndProc != nullptr);
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
    if (pumpFocus && !g_InitialFocusPumped) {
        g_InitialFocusPumped = true;
        if (g_OrigWndProc) {
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_SETFOCUS, 0, 0);
        } else {
            PostMessageA(g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            PostMessageA(g_Hwnd, WM_SETFOCUS, 0, 0);
        }
    }
}

void UpdateClientDimensionsFromWindow() {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
}

void InjectSingleKey(int vk, bool down) {
    if (vk <= 0 || vk >= 256) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtKeys[vk] = down;
    LeaveCriticalSection(&g_InputLock);
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, down ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM>(vk),
                     BuildKeyLParam(vk, !down));
    }
}

// Posts the WM_CHAR message TranslateMessage would make for a typed character: repeat count 1
// and the scan code of the character's key in lParam.
void PostTypedCharacter(unsigned char ch) {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    const SHORT vkAndShift = VkKeyScanA(static_cast<CHAR>(ch));
    const UINT vk = (vkAndShift == -1) ? 0u : static_cast<UINT>(vkAndShift & 0xFF);
    const UINT scan = vk != 0 ? (MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) & 0xFF) : 0u;
    PostGameInput(g_Hwnd, WM_CHAR, static_cast<WPARAM>(ch), static_cast<LPARAM>(1u | (scan << 16)));
}

void ApplyKeyComboList(const std::vector<KeyCombo>& combos, bool down) {
    if (down) {
        for (const KeyCombo& c : combos) {
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, true);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, true);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, true);
            InjectSingleKey(c.vk, true);
        }
    } else {
        for (const KeyCombo& c : combos) {
            InjectSingleKey(c.vk, false);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, false);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, false);
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, false);
        }
    }
}

void ResolveStepPoint(double rawX, double rawY, CoordMode mode, int& outX, int& outY) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    bool useNorm = false;
    if (mode == CoordMode::Normalized) {
        useNorm = true;
    } else if (mode == CoordMode::Auto) {
        useNorm = (rawX >= 0.0 && rawX <= 1.0 && rawY >= 0.0 && rawY <= 1.0);
    }
    int px = useNorm ? static_cast<int>(std::lround(rawX * static_cast<double>(w - 1)))
                     : static_cast<int>(std::lround(rawX));
    int py = useNorm ? static_cast<int>(std::lround(rawY * static_cast<double>(h - 1)))
                     : static_cast<int>(std::lround(rawY));
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));
    outX = px;
    outY = py;
}

void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));

    ResolveGameCursor();
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = px;
    g_VirtMouseY = py;
    if (triggerMoveEvent) {
        const LONG counts = MouseMoveCounts();
        g_VirtNudgeX = (px < w - 24) ? counts : -counts;
        g_VirtNudgeY = 0;
    } else {
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
    }
    LeaveCriticalSection(&g_InputLock);

    // The step runs on the game thread and places the cursor directly.
    if (g_GameCursorX != nullptr) {
        *g_GameCursorX = px;
        *g_GameCursorY = py;
    }

    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, WM_MOUSEMOVE, CurrentMouseMkFlags(), MAKELPARAM(px, py));
    }
}

void SetVirtualMouseButton(int buttonIndex, bool down) {
    if (buttonIndex < 0 || buttonIndex >= 8) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseButtons[buttonIndex] = down;
    DIDEVICEOBJECTDATA ev = {};
    ev.dwOfs = DIMOFS_BUTTON0 + static_cast<DWORD>(buttonIndex * 1);
    ev.dwData = down ? 0x80u : 0x00u;
    ev.dwTimeStamp = g_VirtualClock ? VirtualTickCount() : GetTickCount();
    ev.dwSequence = g_DiSeqCounter++;
    g_DiBuffer.push_back(ev);
    LeaveCriticalSection(&g_InputLock);
}

void ClearAllVirtualInputs() {
    if (!g_InputLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    for (bool& b : g_VirtMouseButtons) {
        b = false;
    }
    for (bool& k : g_VirtKeys) {
        k = false;
    }
    g_VirtNudgeX = 0;
    g_VirtNudgeY = 0;
    g_DiBuffer.clear();
    LeaveCriticalSection(&g_InputLock);
}

// ---------------------------------------------------------------------------
// Window discovery & clean shutdown helpers
// ---------------------------------------------------------------------------

namespace {

struct FindWindowCtx {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lparam) {
    auto* ctx = reinterpret_cast<FindWindowCtx*>(lparam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) {
        return TRUE;
    }
    char cls[64] = {};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (std::strcmp(cls, "Freelancer") == 0 || IsWindowVisible(hwnd)) {
        ctx->hwnd = hwnd;
        if (std::strcmp(cls, "Freelancer") == 0) {
            return FALSE;
        }
    }
    return TRUE;
}

// The end of a run whose game has not exited quit_grace seconds after the quit: a modal loop
// (NN_Prompt, NN_Error, the connect handshake) takes the WM_QUIT of the closed window and the
// game goes on without a window. The logs are complete (every line is flushed); the summary
// lines are written and the process ends with the given exit code.
void EndProcessAfterQuit(UINT exitCode, const char* reason) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_forced\",\"reason\":\"%s\",\"after_ms\":%llu,\"quit_frame\":%d,\"frames\":%d,"
                  "\"exit_code\":%u",
                  reason, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs), g_QuitFrame,
                  g_TotalFrames, exitCode);
    WriteLogLine(msg);
    LogNetGuardSummary();
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"forced\":true,\"quit_to_exit_ms\":%llu",
                  g_TotalFrames, g_SceneFrames, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs));
    WriteLogLine(msg);
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    TerminateProcess(GetCurrentProcess(), exitCode);
}

// Watches the run in real time: at max_seconds the quit (watchdog_timeout); after the quit a
// WM_QUIT for the game thread every kQuitRepostMs from kQuitRepostAfterMs on (a modal loop that
// took the first one returns and the main loop gets the next), and at quit_grace the end of the
// process.
constexpr ULONGLONG kQuitRepostAfterMs = 500;

constexpr ULONGLONG kQuitRepostMs = 250;

DWORD WINAPI WatchdogThreadProc(LPVOID) {
    const ULONGLONG deadlineMs = g_AttachTickMs + static_cast<ULONGLONG>(g_Config.maxSeconds * 1000.0);
    const ULONGLONG graceMs = static_cast<ULONGLONG>(g_Config.quitGraceSec * 1000.0);
    bool timedOut = false;
    ULONGLONG lastRepost = 0;
    for (;;) {
        if (InterlockedCompareExchange(&g_ProbeDetaching, 0, 0) != 0) {
            return 0;
        }
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG quitAt = static_cast<ULONGLONG>(
            InterlockedCompareExchange64(&g_QuitRequestedMs, 0, 0));
        if (quitAt != 0) {
            if (now - quitAt >= graceMs) {
                EndProcessAfterQuit(timedOut ? 2u : 0u, timedOut ? "watchdog_timeout" : "quit_grace");
                return 0;
            }
            if (now - quitAt >= kQuitRepostAfterMs && now - lastRepost >= kQuitRepostMs && g_GameThreadId != 0) {
                lastRepost = now;
                PostThreadMessageA(g_GameThreadId, WM_QUIT, 0, 0);
            }
        } else if (now >= deadlineMs) {
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"watchdog_timeout\",\"max_seconds\":%.2f,\"frames\":%d,\"scene_frames\":%d,\"step\":%u",
                          g_Config.maxSeconds, g_TotalFrames, g_SceneFrames,
                          static_cast<unsigned int>(g_StepIndex));
            WriteLogLine(msg);
            timedOut = true;
            RequestCleanQuit("watchdog_timeout");
        }
        Sleep(100);
    }
}

bool g_MissileHooksTried = false;

bool g_RcTraceHooksTried = false;

}  // namespace

HWND ResolveMainWindow() {
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    FindWindowCtx ctx{GetCurrentProcessId(), nullptr};
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.hwnd) {
        g_Hwnd = ctx.hwnd;
    }
    return g_Hwnd;
}

// The clip as PNG frames (video_start format = frames, or no H.264 encoder): <stem>_frames\.
bool g_VideoFrames = false;
std::string g_VideoFramesDir;
// video_start contact_sheet = true: a copy of every frame at most 400 pixels wide, for
// <stem>_sheet.png at the stop.
bool g_VideoSheet = false;
std::vector<std::vector<uint8_t>> g_VideoSheetFrames;
std::vector<double> g_VideoSheetTimes;

void RequestCleanQuit(const char* reason) {
    if (g_QuitPosted) {
        return;
    }
    g_QuitPosted = true;
    if (g_Config.heapCheckFrames > 0) {
        const bool heapOk = ValidateProcessHeaps("quit");
        char heapMsg[128];
        std::snprintf(heapMsg, sizeof(heapMsg),
                      "\"event\":\"heap_check_quit\",\"ok\":%s,\"frame\":%d", heapOk ? "true" : "false",
                      g_TotalFrames);
        WriteLogLine(heapMsg);
    }
    InterlockedExchange(&g_ShutdownRequested, 1);

    ClearAllVirtualInputs();
    StopVideoCaptureIfActive(reason, -1);
    // A prompt still open at the end (the run fails with its text); not from the watchdog
    // thread, which must not walk the interface while the game thread changes it.
    if (g_ProbeRole != "server" && std::strcmp(reason, "watchdog_timeout") != 0) {
        LogOpenPrompts("quit", g_StepIndex < g_Config.steps.size() ? g_Config.steps[g_StepIndex].order : -1);
    }

    HWND target = ResolveMainWindow();
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_requested\",\"reason\":\"%s\",\"hwnd\":\"0x%p\",\"frames\":%d,\"scene_frames\":%d",
                  reason, static_cast<void*>(target), g_TotalFrames, g_SceneFrames);
    WriteLogLine(msg);

    LogInputIsolationSummary();
    LogFrameRate();
    LogProjectileSummary();
    LogWatchSummaries();
    g_QuitFrame = g_TotalFrames;
    InterlockedExchange64(&g_QuitRequestedMs, static_cast<LONGLONG>(GetTickCount64()));
    EnsureWatchdogStarted();
    if (target && IsWindow(target)) {
        PostMessageA(target, WM_CLOSE, 0, 0);
    } else {
        PostQuitMessage(0);
    }
}

void EnsureWatchdogStarted() {
    if (!g_WatchdogThread && g_Config.valid && g_Config.maxSeconds > 0.0) {
        g_WatchdogThread = CreateThread(nullptr, 0, WatchdogThreadProc, nullptr, 0, nullptr);
    }
}

// One server frame (server role): the frame count, Content.dll's trace hooks once Server.dll
// has loaded it, the trace sample, the missile trace and test, and the watchdog from the first
// frame on.
void ServerTick() {
    ++g_TotalFrames;
    if (g_TotalFrames == 1) {
        EnsureWatchdogStarted();
        WriteLogLine("\"event\":\"server_first_frame\"");
    }
    InstallContentHooks();
    NoteForegroundChange();
    TraceTick();
    if (!g_MissileHooksTried && (g_Config.missileTrace || g_Config.missileTestLaunches > 0)) {
        HMODULE serverDll = GetModuleHandleA("server.dll");
        if (serverDll != nullptr) {
            g_MissileHooksTried = true;
            InstallMissileHooks(serverDll);
        }
    }
    if (!g_RcTraceHooksTried && g_Config.rcTrace) {
        HMODULE serverDll = GetModuleHandleA("server.dll");
        if (serverDll != nullptr) {
            g_RcTraceHooksTried = true;
            InstallRcTraceHooks(serverDll);
        }
    }
    MissileTick();
    ServerSideTick();
    ServerObjectsTick();
    if (g_Config.serverBusyMs > 0.0 && (g_TotalFrames % 2) == 0) {
        LARGE_INTEGER start = {};
        LARGE_INTEGER now = {};
        QueryPerformanceCounter(&start);
        const LONGLONG busyTicks = static_cast<LONGLONG>(g_Config.serverBusyMs * g_QpcFrequency / 1000.0);
        do {
            QueryPerformanceCounter(&now);
        } while (now.QuadPart - start.QuadPart < busyTicks);
    }
}

}  // namespace probe
