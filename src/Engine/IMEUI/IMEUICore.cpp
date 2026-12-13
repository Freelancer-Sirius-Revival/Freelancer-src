// The IME engine of imeui.dll: it follows the keyboard layout and IME state, handles composition,
// reading-window and candidate-list messages, and draws them.
//
// IMEUI_ProcessMessage is the message entry point; IMEUI_Render draws the composition string,
// candidate list and reading window through the callbacks that IMEFocus registers (g_DrawRect,
// g_DrawFan, g_SendChar, g_SendKey). It tells the Chinese and Korean IME families apart where their
// reading and candidate windows differ. Declared in IMEUICore.h.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include "IMEUIFont.h"
#include <imm.h>
#include <immdev.h>
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>
#include <vector>
#include <msctf.h>
#include <ctfutb.h>

#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "version.lib")

// Language ids of the two Chinese IME families the reading-window and candidate-layout code
// tells apart (the low word of the keyboard layout / IME id).
enum
{
    LANG_ID_CHINESE_TRADITIONAL = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL),
    LANG_ID_CHINESE_SIMPLIFIED = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
};

// File versions of the Chinese IMEs that GetIMEID recognizes: the major version in the top byte,
// the minor version in the next.
enum IMEVersion : DWORD
{
    IME_VERSION_4_1 = 0x04010000,
    IME_VERSION_4_2 = 0x04020000,
    IME_VERSION_4_3 = 0x04030000,
    IME_VERSION_4_4 = 0x04040000,
    IME_VERSION_5_0 = 0x05000000,
    IME_VERSION_5_1 = 0x05010000,
    IME_VERSION_5_2 = 0x05020000,
    IME_VERSION_5_3 = 0x05030000,
    IME_VERSION_6_0 = 0x06000000,
};

// The ids GetIMEID returns: the IME's version in the high word, its language id in the low word.
// CHT is Chinese Traditional, CHS Chinese Simplified.
enum IMEID : DWORD
{
    IME_ID_CHS_4_1 = IME_VERSION_4_1 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHS_4_2 = IME_VERSION_4_2 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHS_5_3 = IME_VERSION_5_3 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHT_4_2 = IME_VERSION_4_2 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_4_3 = IME_VERSION_4_3 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_4_4 = IME_VERSION_4_4 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_0 = IME_VERSION_5_0 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_1 = IME_VERSION_5_1 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_2 = IME_VERSION_5_2 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_6_0 = IME_VERSION_6_0 | LANG_ID_CHINESE_TRADITIONAL,
};

// Global variables
HWND g_Window = NULL;
HWND g_MessageWindow = NULL;
bool g_Initialized = false;
bool g_Enabled = false;
DWORD g_SupportLevel = 0;
DWORD g_RequestedSupportLevel = 0;
bool g_InsertMode = true;
bool g_ShowReading = false;
bool g_CandidateListOpen = false;
bool g_VerticalCandidates = true;
// Variables local to this file.
namespace
{
    bool s_Disabled = false;
    IMEState s_IMEState = IME_STATE_OFF;
    int s_ScreenWidth = 0;
    int s_ScreenHeight = 0;
    CImeUiFont_Base* s_CompositionFont = NULL;
    int s_CandidateColor = 0;
    DWORD s_CompositionColor = 0;
    DWORD s_CompositionBackgrounds[5] = {};
    bool s_Finalizing = false;
    bool s_SyntheticKey = false;
    BYTE s_CompositionAttributes[MAX_COMPSTRING_SIZE] = {};
} // namespace
PfnSendcharFn g_SendChar = NULL;
PfnSendkeyFn g_SendKey = NULL;
// Helpers local to this file.
namespace
{
    void SendComposition();
    bool s_UnicodeWindow = true;
    bool s_UnicodeIME = true;
    bool s_CapturedContextFlag = false;
    OSVERSIONINFOA s_Version = { sizeof(OSVERSIONINFOA) };
    DWORD s_CodePage = 0;
    BYTE s_LeadBytes[256] = {};
    const wchar_t* s_LanguageSymbol = L"A";
    bool s_HorizontalReading = false;
    DWORD s_IMEID[2] = {};
    HKL s_IMEIDLayout = NULL;
    DWORD GetIMEID(unsigned index);
    int ParseUnsigned(const char* text);
    void SetupReadingApi();
    DWORD AllocateCandidates(HIMC context, DWORD index, CANDIDATELIST** output);
    void FormatCandidate(wchar_t* destination, int number, const wchar_t* source);
    LONG GetComposition(HIMC context, DWORD kind, void* output, DWORD capacity);
    void SendKey(unsigned key, unsigned count);
    void RemoveComposition(HWND window, bool all, int newLength);
    void ResetComposition();
    void UpdateReadingOrientation(DWORD id);
    void AssembleReading();
} // namespace
DWORD g_Language = 0;
HKL g_KeyboardLayout = NULL;
HIMC g_CapturedContext = NULL;
UINT g_CaretBlinkInterval = 0;

POINT g_Position = { 0, 0 };
RECT g_Bounding = {};

wchar_t g_Composition[MAX_COMPSTRING_SIZE] = { 0 };
wchar_t g_Candidates[MAX_CANDLIST][MAX_COMPSTRING_SIZE] = { 0 };
wchar_t g_Reading[MAX_COMPSTRING_SIZE] = { 0 };

int g_ClientCaret = 0;
int g_CompositionCursor = 0;
int g_CandidateSelection = 0;
int g_CandidateCount = 0;
int g_CandidatePageSize = 0;
int g_ReadingSelection = 0;

IMEUIAPPEARANCE g_Appearance = { 0, 0x404040, 0xff000000, 24, 160, 0, 0, NULL, 0xffffffff, 0xff000000, 0, 0x00ffff00, 0xff, 0xff00, 0xff0000, 0xff0000, 128, {}, 0 };

// Helpers local to this file.
namespace
{
    void UpdateCompositionColors()
    {
        DWORD alpha = g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION ? 0xff000000 : DWORD(g_Appearance.CompositionAlpha) << 24;
        s_CompositionBackgrounds[ATTR_INPUT] = g_Appearance.CompositionInputColor | alpha;
        s_CompositionBackgrounds[ATTR_TARGET_CONVERTED] = g_Appearance.CompositionTargetConvertedColor | alpha;
        s_CompositionBackgrounds[ATTR_CONVERTED] = g_Appearance.CompositionConvertedColor | alpha;
        s_CompositionBackgrounds[ATTR_TARGET_NOTCONVERTED] = g_Appearance.CompositionTargetNotConvertedColor | alpha;
        s_CompositionBackgrounds[ATTR_INPUT_ERROR] = g_Appearance.CompositionErrorColor | alpha;
    }
} // namespace
PfnDrawrectFn g_DrawRect = NULL;
PfnDrawfanFn g_DrawFan = NULL;

typedef UINT (WINAPI *PfnGetreadingstringFn)(HIMC, UINT, PVOID, PINT, BOOL*, PUINT);
// Variables local to this file.
namespace
{
    PfnGetreadingstringFn s_GetReadingString = NULL;
} // namespace

typedef BOOL (WINAPI *PfnShowreadingwindowFn)(HIMC, BOOL);
// Variables local to this file.
namespace
{
    PfnShowreadingwindowFn s_ShowReadingWindow = NULL;
} // namespace

typedef BOOL (WINAPI *PfnImmdisabletextframeserviceFn)(DWORD);
// Variables local to this file.
namespace
{
    PfnImmdisabletextframeserviceFn s_ImmDisableTextFrameService = NULL;
} // namespace
typedef void* (WINAPI *PfnLockimcFn)(HIMC);
typedef BOOL (WINAPI *PfnUnlockimcFn)(HIMC);
typedef void* (WINAPI *PfnLockimccFn)(HIMCC);
typedef BOOL (WINAPI *PfnUnlockimccFn)(HIMCC);
// Variables local to this file.
namespace
{
    PfnLockimcFn s_LockImc = NULL;
    PfnUnlockimcFn s_UnlockImc = NULL;
    PfnLockimccFn s_LockImcc = NULL;
    PfnUnlockimccFn s_UnlockImcc = NULL;
} // namespace

// Capture the window's input context once. It stays detached until a box gains focus.
bool IMEUI_Initialize(HWND window, bool disabled)
{
    g_MessageWindow = window;
    #pragma warning(suppress: 4996) // Retail platform branch uses GetVersionExA.
    GetVersionExA(&s_Version);
    s_UnicodeIME = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT || s_Version.dwMajorVersion > 4 || (s_Version.dwMajorVersion == 4 && s_Version.dwMinorVersion > 0);
    HMODULE library = LoadLibraryA("imm32.dll");
    if (!library)
    {
        s_Disabled = true;
        return false;
    }
    s_LockImc = reinterpret_cast<PfnLockimcFn>(GetProcAddress(library, "ImmLockIMC"));
    s_UnlockImc = reinterpret_cast<PfnUnlockimcFn>(GetProcAddress(library, "ImmUnlockIMC"));
    s_LockImcc = reinterpret_cast<PfnLockimccFn>(GetProcAddress(library, "ImmLockIMCC"));
    s_UnlockImcc = reinterpret_cast<PfnUnlockimccFn>(GetProcAddress(library, "ImmUnlockIMCC"));
    s_ImmDisableTextFrameService = reinterpret_cast<PfnImmdisabletextframeserviceFn>(GetProcAddress(library, "ImmDisableTextFrameService"));
    if (s_ImmDisableTextFrameService) s_ImmDisableTextFrameService(0xffffffff);
    s_UnicodeWindow = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT || IsWindowUnicode(window);
    g_Initialized = true;
    if (!s_CapturedContextFlag)
    {
        s_CapturedContextFlag = true;
        IMEUI_SetMessageWindow(window);
        g_CapturedContext = ImmGetContext(window);
        ImmReleaseContext(window, g_CapturedContext);
    }
    if (!g_CapturedContext || disabled || !g_DrawRect || !g_DrawFan)
    {
        s_Disabled = true;
        IMEUI_SetState(false);
        g_Initialized = !g_CapturedContext || disabled;
        return false;
    }
    g_CaretBlinkInterval = GetCaretBlinkTime();
    g_Position.x = g_Position.y = 0;
    s_CompositionFont = NULL;
    s_CandidateColor = 0;
    s_CompositionColor = 0;
    g_Bounding = { 0, 0, 640, 480 };
    IMEUI_CheckLanguage();
    IMEUI_SetSupportLevel(IME_SUPPORT_SEND_COMPOSITION);
    IMEUI_GetState();
    IMEUI_SetState(false);
    SetupReadingApi();
    return s_CapturedContextFlag && g_Initialized && !s_Disabled;
}

// Attach or detach the saved context only on the original message window.
void IMEUI_SetState(bool state)
{
    if (!g_Initialized || !g_Window)
        return;

    if (s_Disabled)
        state = false;
    if (g_Window == g_MessageWindow)
    {
        HIMC imc = state ? g_CapturedContext : NULL;
        ImmAssociateContext(g_Window, imc);
    }
    g_Enabled = state;
    if (state)
    {
        IMEUI_GetState();
    }
}

void IMEUI_SetMessageWindow(HWND window)
{
    g_Window = window;
}

bool IMEUI_IsCompositionEmpty()
{
    return !g_Initialized || g_Composition[0] == 0;
}

IMEState IMEUI_GetState()
{
    if (!g_Initialized)
        return IME_STATE_OFF;
    IMEUI_CheckLanguage();
    HIMC context = ImmGetContext(g_Window);
    if (!context)
        return s_IMEState = IME_STATE_OFF;
    if (ImmIsIME(g_KeyboardLayout))
    {
        if (PRIMARYLANGID(LOWORD(g_Language)) == LANG_CHINESE)
        {
            DWORD conversion;
            DWORD sentence;
            ImmGetConversionStatus(context, &conversion, &sentence);
            s_IMEState = (conversion & IME_CMODE_NATIVE) ? IME_STATE_ON : IME_STATE_ALPHANUMERIC;
        }
        else
            s_IMEState = ImmGetOpenStatus(context) ? IME_STATE_ON : IME_STATE_OFF;
    }
    else
        s_IMEState = IME_STATE_OFF;
    ImmReleaseContext(g_Window, context);
    return s_IMEState;
}

// Remember the requested level across Korean input and finish any pending composition.
void IMEUI_SetSupportLevel(DWORD level)
{
    if (!g_Initialized)
        return;
    g_RequestedSupportLevel = level;
    if (level < IME_SUPPORT_DRAW_COMPOSITION || level > IME_SUPPORT_SEND_COMPOSITION)
        return;

    if ((g_Language & 0x3FF) == LANG_KOREAN) // Korean
    {
        level = IME_SUPPORT_SEND_COMPOSITION;
    }
    g_SupportLevel = level;
    IMEUI_FinalizeString(true);
    UpdateCompositionColors();
}

void IMEUI_SetAppearance(const IMEUIAPPEARANCE* appearance)
{
    if (!g_Initialized || !appearance)
        return;

    g_Appearance = *appearance;
    g_Appearance.SymbolOnColor &= 0x00ffffff;
    g_Appearance.SymbolOffColor &= 0x00ffffff;
    g_Appearance.SymbolBackgroundColor &= 0x00ffffff;
    g_Appearance.CompositionInputColor &= 0x00ffffff;
    g_Appearance.CompositionTargetConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionTargetNotConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionErrorColor &= 0x00ffffff;
    UpdateCompositionColors();
}

void IMEUI_SetInsertMode(bool insert)
{
    if (g_Initialized)
    {
        g_InsertMode = insert;
    }
}

// Match the key behind VK_PROCESSKEY against the IME shortcut table.
bool IMEUI_IgnoreHotKey(const MSG* message)
{
    if (!(g_Initialized && message && (message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN)))
        return false;

    if (message->wParam != VK_PROCESSKEY)
        return false;

    struct HotKey { bool Control; bool Shift; UINT Key; };
    int const HOT_KEY_COUNT = 20;
    static const HotKey hotKeys[HOT_KEY_COUNT] = {
        {false,false,VK_APPS}, {true,false,'8'}, {true,false,'Y'},
        {true,false,VK_DELETE}, {true,false,VK_F7}, {true,false,VK_F9},
        {true,false,VK_F10}, {true,false,VK_F11}, {true,false,VK_F12},
        {false,false,VK_F2}, {false,false,VK_F3}, {false,false,VK_F4},
        {false,false,VK_F5}, {false,false,VK_F10}, {false,true,VK_F6},
        {false,true,VK_F7}, {false,true,VK_F8}, {true,true,VK_F10},
        {true,false,VK_SPACE}, {true,false,VK_BACK}
    };
    UINT key = ImmGetVirtualKey(message->hwnd);
    bool control = GetKeyState(VK_CONTROL) < 0;
    bool shift = GetKeyState(VK_SHIFT) < 0;
    for (int index = 0; index < HOT_KEY_COUNT; ++index)
        if (hotKeys[index].Control == control && hotKeys[index].Shift == shift && hotKeys[index].Key == key)
            return true;
    return false;
}

void IMEUI_SetCaretPosition(int x, int y)
{
    if (g_Initialized)
    {
        g_Position.x = x;
        g_Position.y = y;
    }
}

void IMEUI_SetFontAppearance(CImeUiFont_Base* font, unsigned color, const RECT* rect)
{
    if (!g_Initialized)
        return;

    s_CompositionFont = font;
    g_Bounding = *rect;
    s_CandidateColor = g_Appearance.CandidateColor ? g_Appearance.CandidateColor : color;
    s_CompositionColor = g_Appearance.CompositionColor ? g_Appearance.CompositionColor : color;
}

void IMEUI_SetScreenSize(int width, int height)
{
    if (g_Initialized)
    {
        s_ScreenWidth = width;
        s_ScreenHeight = height;
    }
}

// Only level 2 still has text to send. Callbacks can reenter before cancellation finishes.
void IMEUI_FinalizeString(bool sendMsg)
{
    if (!g_Initialized || !g_Window)
        return;

    HIMC imc = ImmGetContext(g_Window);
    if (!imc)
        return;

    if (s_Finalizing)
    {
        ImmReleaseContext(g_Window, imc);
        return;
    }
    s_Finalizing = true;
    if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION && sendMsg)
    {
        SendComposition();
    }
    memset(g_Composition, 0, sizeof(g_Composition));
    memset(s_CompositionAttributes, 0, sizeof(s_CompositionAttributes));
    g_ClientCaret = 0;
    g_CompositionCursor = 0;
    ImmNotifyIME(imc, NI_CLOSECANDIDATE, 4, 0);
    ImmNotifyIME(imc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    ImmReleaseContext(g_Window, imc);
    s_Finalizing = false;
}

// Helpers local to this file.
namespace
{
    // Prefer the input box callback. The ANSI fallback also sends the terminating byte.
    void SendComposition()
    {
        if (g_SendChar)
        {
            for (int index = 0; g_Composition[index]; ++index)
                g_SendChar(g_Composition[index]);
        }
        else if (s_UnicodeWindow)
        {
            for (int index = 0; g_Composition[index]; ++index)
                SendMessageW(g_Window, WM_CHAR, g_Composition[index], 0);
        }
        else
        {
            char bytes[512];
            int count = WideCharToMultiByte(IMEUI_GetCodePage(), 0, g_Composition, -1, bytes, sizeof(bytes), NULL, NULL);
            for (int index = 0; index < count; ++index)
                SendMessageA(g_Window, WM_CHAR, (unsigned char)bytes[index], 0);
        }
    }
} // namespace

// Refresh the symbol, candidate orientation and lead byte table when the layout changes.
void IMEUI_CheckLanguage()
{
    static HKL previousLayout = NULL;
    g_KeyboardLayout = GetKeyboardLayout(0);
    g_Language = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
    if (previousLayout == g_KeyboardLayout) return;
    previousLayout = g_KeyboardLayout;
    DWORD language = PRIMARYLANGID(LOWORD(g_Language));
    if (language == LANG_CHINESE)
    {
        DWORD subLanguage = SUBLANGID(LOWORD(g_Language));
        g_VerticalCandidates = true;
        s_LanguageSymbol = L"\x4e2d";
        if (subLanguage != SUBLANG_CHINESE_TRADITIONAL)
        {
            s_LanguageSymbol = L"A";
            if (subLanguage == SUBLANG_CHINESE_SIMPLIFIED)
            {
                s_LanguageSymbol = L"\x4e2d";
                g_VerticalCandidates = GetIMEID(0) == 0;
            }
        }
    }
    else if (language == LANG_JAPANESE)
    {
        g_VerticalCandidates = true;
        s_LanguageSymbol = L"\x3042";
    }
    else if (language == LANG_KOREAN)
    {
        g_VerticalCandidates = false;
        s_LanguageSymbol = L"\xac00";
    }
    else
        s_LanguageSymbol = L"A";
    char codePage[8];
    GetLocaleInfoA(LOWORD(g_Language), LOCALE_IDEFAULTANSICODEPAGE, codePage, sizeof(codePage));
    s_CodePage = ParseUnsigned(codePage);
    for (int index = 0; index < 256; ++index)
        s_LeadBytes[index] = (BYTE)IsDBCSLeadByteEx(s_CodePage, (BYTE)index);
}

// Build the page containing the selection. Recognized Simplified Chinese IMEs page by text length.
void IMEUI_UpdateCandidateList(HWND window)
{
    HIMC context = ImmGetContext(window);
    if (!context) return;
    CANDIDATELIST* list;
    g_ShowReading = false;
    if (!AllocateCandidates(context, 0, &list)) return;
    g_CandidateSelection = (int)list->dwSelection;
    g_CandidateCount = (int)list->dwCount;
    DWORD start = 0;
    if (LOWORD(g_Language) == LANG_ID_CHINESE_SIMPLIFIED && GetIMEID(0))
    {
        DWORD accumulated = 0;
        DWORD index = 0;
        for (; index < list->dwCount; ++index)
        {
            const wchar_t* text = reinterpret_cast<const wchar_t*>(reinterpret_cast<BYTE*>(list) + list->dwOffset[index]);
            DWORD length = (DWORD)wcslen(text) + 1;
            if (accumulated + length > 18)
            {
                if (index > list->dwSelection) break;
                start = index;
                accumulated = length;
            }
            else accumulated += length;
        }
        g_CandidatePageSize = (int)(index - start);
    }
    else
    {
        g_CandidatePageSize = list->dwPageSize < MAX_CANDLIST ? list->dwPageSize : MAX_CANDLIST;
        start = (list->dwSelection / g_CandidatePageSize) * g_CandidatePageSize;
    }
    if (LOWORD(g_Language) == LANG_ID_CHINESE_SIMPLIFIED && !GetIMEID(0))
        g_CandidateSelection = -1;
    else
        g_CandidateSelection -= start;
    memset(g_Candidates, 0, sizeof(g_Candidates));
    DWORD displayIndex = 0;
    for (DWORD index = start; index < list->dwCount && displayIndex < (DWORD)g_CandidatePageSize; ++index)
    {
        const wchar_t* text = reinterpret_cast<const wchar_t*>(reinterpret_cast<BYTE*>(list) + list->dwOffset[index]);
        FormatCandidate(g_Candidates[displayIndex], (int)displayIndex + 1, text);
        ++displayIndex;
    }
    free(list);
    ImmReleaseContext(window, context);
    if (PRIMARYLANGID(LOWORD(g_Language)) == LANG_KOREAN || (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL && !GetIMEID(0)))
        g_CandidateSelection = -1;
}

// The reading-string records inside the private context data (INPUTCONTEXT::hPrivate) of the
// legacy Chinese IMEs that have no GetReadingString export. Undocumented: each IME's own data,
// with no SDK or DDK declaration; these are the layouts IMEUI_GetReadingString reads (the same
// ones the DirectX SDK's IME sample reads). Only the fields read are named.
//
// New Phonetic / ChanJie (CHT 4.2-4.4) and MSPY (CHS 4.1).
struct IMEReadingRecord4
{
    unsigned char Unknown00[0x38];
    unsigned char Reading[0x64];   // +0x38 the reading string, WCHARs
    DWORD Length;                  // +0x9C characters in Reading
    DWORD Error;                   // +0xA0 the first character in error
};
static_assert(offsetof(IMEReadingRecord4, Length) == 0x9C, "reading record Length");
static_assert(offsetof(IMEReadingRecord4, Error) == 0xA0, "reading record Error");

// The typing record of CHT 5.0 (ANSI) and CHT 5.1 / 5.2, CHS 5.3 (Unicode): sixteen
// characters of reading string, then its length and the first character in error.
struct IMETypingInfoA
{
    unsigned char Unknown00[0x40];
    unsigned char Reading[0x10];   // +0x40 chars
    DWORD Length;                  // +0x50
    DWORD Error;                   // +0x54
};
static_assert(offsetof(IMETypingInfoA, Length) == 0x50, "typing record A Length");
static_assert(offsetof(IMETypingInfoA, Error) == 0x54, "typing record A Error");

struct IMETypingInfoW
{
    unsigned char Unknown00[0x40];
    unsigned char Reading[0x20];   // +0x40 WCHARs
    DWORD Length;                  // +0x60
    DWORD Error;                   // +0x64
};
static_assert(offsetof(IMETypingInfoW, Length) == 0x60, "typing record W Length");
static_assert(offsetof(IMETypingInfoW, Error) == 0x64, "typing record W Error");

// Reuse the candidate slots for reading characters and highlight the first error.
void IMEUI_GetReadingString(HWND window)
{
    DWORD id = GetIMEID(0);
    if (!id) return;
    HIMC context = ImmGetContext(window);
    if (!context) return;
    unsigned length = 0;
    unsigned error = 0;
    const BYTE* text = NULL;
    bool unicode = false;
    INPUTCONTEXT* lockedContext = NULL;
    BYTE* privateObject = NULL;
    std::vector<wchar_t> reading;
    if (s_GetReadingString)
    {
        BOOL vertical;
        UINT maxLength;
        length = s_GetReadingString(context, 0, NULL, reinterpret_cast<int*>(&error), &vertical, &maxLength);
        if (length)
        {
            reading.resize(length);
            length = s_GetReadingString(context, length, reading.data(), reinterpret_cast<int*>(&error), &vertical, &maxLength);
            text = reinterpret_cast<const BYTE*>(reading.data());
        }
        unicode = true;
        s_HorizontalReading = !vertical;
    }
    else
    {
        lockedContext = static_cast<INPUTCONTEXT*>(s_LockImc(context));
        HIMCC privateHandle = lockedContext->hPrivate;
        BYTE* record = NULL;
        switch (id)
        {
        case IME_ID_CHT_4_2:
        case IME_ID_CHT_4_3:
        case IME_ID_CHT_4_4:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x18);
            if (record)
            {
                const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record);
                length = reading4->Length;
                error = reading4->Error;
                text = reading4->Reading;
                unicode = true;
            }
            break;
        case IME_ID_CHS_4_1:
        {
            unsigned offset = GetIMEID(1) < 2 ? 0x1c : 0x20;
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + offset);
            if (!record)
                break;

            const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record);
            length = reading4->Length;
            error = reading4->Error;
            if (error >= length) error = length;
            text = reading4->Reading;
            unicode = true;
            break;
        }
        case IME_ID_CHS_4_2:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x20);
            if (record)
            {
                bool nt = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT;
                length = *reinterpret_cast<unsigned*>(record + (nt ? 0x60 : 0x50));
                error = *reinterpret_cast<unsigned*>(record + (nt ? 0x64 : 0x54));
                text = record + 0x40;
                unicode = nt;
            }
            break;
        case IME_ID_CHT_5_0:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x0c);
            if (record) record = *reinterpret_cast<BYTE**>(record + 0x20);
            if (record)
            {
                const IMETypingInfoA* typing = reinterpret_cast<const IMETypingInfoA*>(record);
                length = typing->Length;
                error = typing->Error;
                text = typing->Reading;
            }
            break;
        case IME_ID_CHT_5_1:
        case IME_ID_CHT_5_2:
        case IME_ID_CHS_5_3:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 4);
            if (record) record = *reinterpret_cast<BYTE**>(record + 0x18);
            if (record)
            {
                const IMETypingInfoW* typing = reinterpret_cast<const IMETypingInfoW*>(record);
                length = typing->Length;
                error = typing->Error;
                text = typing->Reading;
                unicode = true;
            }
            break;
        }
        for (int index = 0; index < 4; ++index) g_Candidates[index][0] = 0;
    }
    g_CandidateSelection = -1;
    g_CandidateCount = length;
    unsigned displayIndex = 0;
    if (unicode)
    {
        for (; displayIndex < length; ++displayIndex)
        {
            if (error <= displayIndex && g_CandidateSelection == -1) g_CandidateSelection = displayIndex;
            g_Candidates[displayIndex][0] = reinterpret_cast<const wchar_t*>(text)[displayIndex];
            g_Candidates[displayIndex][1] = 0;
        }
    }
    else
    {
        for (unsigned byteIndex = 0; byteIndex < length; ++byteIndex)
        {
            if (error <= byteIndex && g_CandidateSelection == -1) g_CandidateSelection = displayIndex;
            bool lead = s_LeadBytes[text[byteIndex]] != 0;
            MultiByteToWideChar(s_CodePage, 0, reinterpret_cast<const char*>(text + byteIndex), lead ? 2 : 1, g_Candidates[displayIndex], 1);
            if (lead) ++byteIndex;
            ++displayIndex;
        }
        g_CandidateCount = displayIndex;
    }
    g_Candidates[displayIndex][0] = 0;
    if (!s_GetReadingString)
    {
        s_UnlockImcc(lockedContext->hPrivate);
        s_UnlockImc(context);
        UpdateReadingOrientation(id);
    }
    ImmReleaseContext(window, context);
    g_ShowReading = true;
    if (s_HorizontalReading) AssembleReading();
    g_CandidatePageSize = MAX_CANDLIST;
}

DWORD IMEUI_GetCodePage()
{
    return s_CodePage;
}

// Types and helpers local to this file.
namespace
{
    DWORD s_LastCaretTick = 0;
    bool s_CaretVisible = false;
    wchar_t s_RenderedComposition[MAX_COMPSTRING_SIZE] = {};

    void DrawCompositionCaret(int x, int y, int height)
    {
        if (s_CaretVisible) g_DrawRect(x, y + 1, x + 2, y + height - 1, s_CompositionColor);
    }

    struct CompositionLayout
    {
        int AnchorX;      // where the candidate list goes (before its fit to the screen)
        int AnchorY;
        int FontHeight;   // the composition font's height
    };

    // The composition string (and, at support level 2, its caret and line text); returns where
    // the candidate list goes and the composition font's height.
    CompositionLayout RenderComposition(bool drawComposition)
    {
        DWORD tick = GetTickCount();
        if (tick - s_LastCaretTick > g_CaretBlinkInterval)
        {
            s_CaretVisible = !s_CaretVisible;
            s_LastCaretTick = tick;
        }
        s_CompositionFont->SetColor(s_CompositionColor);
        int length = (int)wcslen(g_Composition);
        int x = g_Position.x;
        int y = g_Position.y;
        int spaceWidth = 0;
        int fontHeight = 0;
        s_CompositionFont->GetTextExtent(L" ", &spaceWidth, &fontHeight);
        if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION && g_ClientCaret && g_Composition[0])
        {
            wchar_t saved = g_Composition[g_ClientCaret];
            g_Composition[g_ClientCaret] = 0;
            int width;
            int height;
            s_CompositionFont->GetTextExtent(g_Composition, &width, &height);
            x -= width;
            g_Composition[g_ClientCaret] = saved;
        }
        int startX = x;
        int anchorX = 0;
        int anchorY = 0;
        int renderedLength = 0;
        int index = 0;
        if (PRIMARYLANGID(LOWORD(g_Language)) != LANG_KOREAN || s_CaretVisible)
        {
            for (; index < length; ++index)
            {
                int previousX = x;
                wchar_t saved = g_Composition[index + 1];
                g_Composition[index + 1] = 0;
                int width;
                s_CompositionFont->GetTextExtent(g_Composition, &width, &fontHeight);
                x = width + startX;
                g_Composition[index + 1] = saved;
                DWORD background = 0;
                bool target = false;
                BYTE attribute = s_CompositionAttributes[index];
                if (attribute <= ATTR_INPUT_ERROR)
                {
                    background = s_CompositionBackgrounds[attribute];
                    if (attribute == ATTR_TARGET_CONVERTED && LOWORD(GetIMEID(0)) != LANG_ID_CHINESE_SIMPLIFIED) target = true;
                }
                if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION)
                {
                    if (drawComposition && previousX >= g_Bounding.left && previousX <= g_Bounding.right)
                        g_DrawRect(previousX, y, x, y + fontHeight, background);
                }
                else if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION)
                {
                    g_DrawRect(previousX, y, x, y + fontHeight, background);
                    if (renderedLength < 251) s_RenderedComposition[renderedLength++] = g_Composition[index];
                    if (index == g_ClientCaret) DrawCompositionCaret(previousX, y, fontHeight);
                }
                if ((target && !anchorX) || (LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED && index == g_CompositionCursor))
                {
                    anchorX = previousX;
                    anchorY = y;
                }
            }
        }
        if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION)
        {
            if (length && index == g_ClientCaret) DrawCompositionCaret(x, y, fontHeight);
            s_RenderedComposition[renderedLength] = 0;
            s_RenderedComposition[renderedLength + 1] = 0;
            int lineX = g_Position.x;
            int lineY = g_Position.y;
            wchar_t* line = s_RenderedComposition;
            while (*line && line - s_RenderedComposition < MAX_COMPSTRING_SIZE)
            {
                s_CompositionFont->SetPosition(lineX, lineY);
                s_CompositionFont->Draw(line);
                line += wcslen(line) + 1;
                lineY += fontHeight;
                lineX = g_Bounding.left;
            }
        }
        CompositionLayout layout;
        layout.AnchorX = anchorX;
        layout.AnchorY = anchorY;
        layout.FontHeight = fontHeight;
        return layout;
    }

    // The candidate list, or the reading window when the reading is shown horizontally, at Layout's
    // anchor.
    void RenderCandidates(const CompositionLayout& layout)
    {
        int anchorX = layout.AnchorX;
        int anchorY = layout.AnchorY;
        const int fontHeight = layout.FontHeight;
        int spaceWidth = 0;
        if (!anchorX) { anchorX = g_Position.x; anchorY = g_Position.y; }
        int digitWidth = 0;
        int maxWidth = 0;
        int maxHeight = 0;
        s_CompositionFont->GetTextExtent(L"0", &digitWidth, &maxHeight);
        s_CompositionFont->GetTextExtent(L" ", &spaceWidth, &maxHeight);
        int padding = (unsigned)(spaceWidth + 1) >> 1;
        int widths[MAX_CANDLIST];
        int totalWidth = 0;
        if (g_ShowReading && s_HorizontalReading)
            s_CompositionFont->GetTextExtent(g_Reading, &maxWidth, &maxHeight);
        else
        {
            for (int candidateIndex = 0; g_Candidates[candidateIndex][0] && candidateIndex < g_CandidatePageSize; ++candidateIndex)
            {
                int width;
                int height;
                s_CompositionFont->GetTextExtent(g_Candidates[candidateIndex], &width, &height);
                if (width > maxWidth) maxWidth = width;
                if (height > maxHeight) maxHeight = height;
                widths[candidateIndex] = width;
                totalWidth += width;
            }
        }
        int count = g_ShowReading && g_CandidateCount < g_CandidatePageSize ? g_CandidateCount : g_CandidatePageSize;
        int outerHeight = (g_VerticalCandidates && (!g_ShowReading || !s_HorizontalReading) ? count * maxHeight : maxHeight) + 2;
        if ((unsigned)(anchorY + fontHeight + outerHeight) > (unsigned)s_ScreenHeight) anchorY -= outerHeight;
        else anchorY += fontHeight;
        if (anchorY < 0) anchorY = 0;
        int outerWidth;
        if (!g_ShowReading && LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED) outerWidth = totalWidth + count * padding;
        else if (g_ShowReading && s_HorizontalReading) outerWidth = maxWidth + padding * 2 + 2;
        else if (!g_VerticalCandidates && !g_ShowReading) outerWidth = (maxWidth + 1) * count + 1;
        else outerWidth = maxWidth + padding * 2 + 2;
        if (anchorX < 0) anchorX = 0;
        int right = anchorX + outerWidth;
        int bottom = anchorY + outerHeight;
        g_DrawRect(anchorX, anchorY, right, bottom, g_Appearance.CandidateSelectedTextColor);
        int innerX = anchorX + 1;
        int innerY = anchorY + 1;
        --right;
        --bottom;
        if (!g_ShowReading && LOWORD(GetIMEID(0)) != LANG_ID_CHINESE_SIMPLIFIED)
        {
            if (!g_VerticalCandidates)
            {
                int cellX = innerX;
                for (int candidateIndex = 0; candidateIndex < count; ++candidateIndex)
                {
                    g_DrawRect(cellX, innerY, cellX + maxWidth, bottom, g_Appearance.CandidateTextColor);
                    cellX += maxWidth + 1;
                }
            }
            else
            {
                int divider = innerX + ((unsigned)spaceWidth >> 1) + padding + digitWidth - 1;
                g_DrawRect(innerX, innerY, divider, bottom, g_Appearance.CandidateTextColor);
                g_DrawRect(divider + 1, innerY, right, bottom, g_Appearance.CandidateTextColor);
            }
        }
        else g_DrawRect(innerX, innerY, right, bottom, g_Appearance.CandidateTextColor);
        DWORD inverseColor = ~(s_CandidateColor & 0xffffff) - 0x01000000;
        if (g_ShowReading && s_HorizontalReading)
        {
            int textX = innerX + padding;
            int leftWidth = -1;
            if (g_ReadingSelection >= 0)
            {
                wchar_t prefix[MAX_COMPSTRING_SIZE];
                wcscpy(prefix, g_Reading);
                prefix[g_ReadingSelection + 1] = 0;
                int rightWidth;
                int height;
                s_CompositionFont->GetTextExtent(prefix, &rightWidth, &height);
                wchar_t saved = prefix[g_ReadingSelection];
                prefix[g_ReadingSelection] = 0;
                s_CompositionFont->GetTextExtent(prefix, &leftWidth, &height);
                prefix[g_ReadingSelection] = saved;
                g_DrawRect(textX + leftWidth, innerY, textX + rightWidth, innerY + maxHeight, g_Appearance.CandidateSelectedTextColor);
            }
            s_CompositionFont->SetPosition(textX, innerY);
            s_CompositionFont->SetColor(s_CandidateColor);
            s_CompositionFont->Draw(g_Reading);
            if (leftWidth < 0)
                return;

            s_CompositionFont->SetPosition(textX + leftWidth, innerY);
            s_CompositionFont->SetColor(inverseColor);
            wchar_t selected[MAX_COMPSTRING_SIZE];
            wcscpy(selected, g_Reading);
            selected[g_ReadingSelection + 1] = 0;
            s_CompositionFont->Draw(selected + g_ReadingSelection);
            return;
        }
        for (int candidateIndex = 0; candidateIndex < g_CandidatePageSize; ++candidateIndex)
        {
            if (candidateIndex >= g_CandidateCount) return;
            if (candidateIndex == g_CandidateSelection)
            {
                s_CompositionFont->SetColor(inverseColor);
                if (!g_ShowReading && !g_VerticalCandidates)
                    g_DrawRect(innerX, innerY, innerX + widths[candidateIndex], innerY + maxHeight, g_Appearance.CandidateSelectedTextColor);
                else
                    g_DrawRect(innerX, innerY + maxHeight * candidateIndex, innerX + outerWidth - 1, innerY + maxHeight * (candidateIndex + 1), g_Appearance.CandidateSelectedTextColor);
            }
            else s_CompositionFont->SetColor(s_CandidateColor);
            if (g_Candidates[candidateIndex][0])
            {
                if (!g_ShowReading && !g_VerticalCandidates)
                    s_CompositionFont->SetPosition(innerX + ((unsigned)spaceWidth >> 1), innerY);
                else s_CompositionFont->SetPosition(innerX + padding, innerY + maxHeight * candidateIndex);
                s_CompositionFont->Draw(g_Candidates[candidateIndex]);
            }
            if (!g_ShowReading && !g_VerticalCandidates)
                innerX += LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED ? widths[candidateIndex] + padding : maxWidth + 1;
        }
    }
} // namespace

// A separate pass can draw level 3 backgrounds before the boxes. Candidates follow the toolbar.
void IMEUI_Render(bool drawComposition, bool showToolbar)
{
    if (!g_Initialized || !g_Enabled || !s_CompositionFont || (!drawComposition && !showToolbar)) return;
    if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION && !showToolbar) return;
    if (showToolbar) IMEUI_RenderToolbar(g_Appearance, g_Bounding, s_ScreenWidth, s_ScreenHeight, s_IMEState, g_Language, s_LanguageSymbol);
    const CompositionLayout layout = RenderComposition(drawComposition);
    if (!showToolbar || !g_CandidateCount || !g_Candidates[0][0]) return;
    RenderCandidates(layout);
}

// Helpers local to this file.
namespace
{
    // WM_IME_COMPOSITION: the result string is sent, the composition string and its attributes
    // taken (with the Chinese Traditional IME without an id, its four reading characters as
    // candidates), the caret read and, at support level 3, the string sent with the caret moved.
    void OnComposition(HWND window, LPARAM messageData)
    {
        HIMC context = ImmGetContext(window);
        if (!context) return;
        wchar_t text[MAX_COMPSTRING_SIZE];
        if (messageData & GCS_RESULTSTR)
        {
            DWORD size = GetComposition(context, GCS_RESULTSTR, text, 256);
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            SendComposition();
            ResetComposition();
        }
        if (messageData & GCS_COMPSTR)
        {
            DWORD size = GetComposition(context, GCS_COMPSTR, text, 256);
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            LONG attributeSize = GetComposition(context, GCS_COMPATTR, s_CompositionAttributes, 256);
            s_CompositionAttributes[attributeSize] = 0;
            if (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL && !GetIMEID(0))
            {
                if (!length) g_CandidateCount = 0;
                else
                {
                    g_CandidateCount = 4;
                    g_CandidateSelection = -1;
                    for (int index = 3; index >= 0; --index)
                    {
                        g_Candidates[index][0] = index < length ? g_Composition[index] : 0;
                        if (index < length) g_Candidates[index][1] = 0;
                    }
                    memset(g_Composition, 0, 8);
                    g_CandidatePageSize = MAX_CANDLIST;
                    g_ShowReading = true;
                    UpdateReadingOrientation(0);
                    if (s_HorizontalReading) AssembleReading();
                }
            }
            g_ClientCaret = GetComposition(context, GCS_CURSORPOS, NULL, 0);
            g_CompositionCursor = g_ClientCaret;
            if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION)
            {
                SendComposition();
                SendKey(VK_LEFT, (unsigned)wcslen(g_Composition + g_ClientCaret));
            }
        }
        ImmReleaseContext(window, context);
    }
} // namespace

// Korean input temporarily forces composition messages. Keep the requested support level so a
// subsequent language change can restore it.
int IMEUI_ProcessMessage(HWND window, UINT messageID, WPARAM messageParam, LPARAM messageData, BOOL* handled)
{
    *handled = FALSE;
    if (!g_Initialized || s_Disabled) return 0;
    switch (messageID)
    {
    case WM_INPUTLANGCHANGE:
        {
            DWORD oldLanguage = PRIMARYLANGID(LOWORD(g_Language));
            IMEUI_GetState();
            DWORD newLanguage = PRIMARYLANGID(LOWORD(g_Language));
            if (oldLanguage != newLanguage)
            {
                DWORD requested = g_RequestedSupportLevel;
                IMEUI_SetSupportLevel(newLanguage == LANG_KOREAN ? IME_SUPPORT_SEND_COMPOSITION : requested);
                g_RequestedSupportLevel = requested;
            }
            SetupReadingApi();
            if (!s_ShowReadingWindow)
                return 0;

            HIMC context = ImmGetContext(g_Window);
            if (context)
            {
                s_ShowReadingWindow(context, FALSE);
                ImmReleaseContext(g_Window, context);
            }
            return 0;
        }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        {
            static DWORD modifierState[3] = { 0x80000000, 0x80000000, 0x80000000 };
            if (messageID == WM_KEYUP || messageID == WM_SYSKEYUP)
            {
                unsigned modifier = 0;
                for (; modifier < 3; ++modifier)
                {
                    unsigned key = modifier == 0 ? VK_MENU : modifier == 1 ? VK_CONTROL : VK_SHIFT;
                    if (!(modifierState[modifier] & 0x80000000) && messageParam != key && GetAsyncKeyState(key) >= 0)
                    {
                        PostMessageA(GetFocus(), WM_KEYUP, key, (modifierState[modifier] & 0x01ff0000) | 0xc0000001);
                        break;
                    }
                }
            }
            if (messageParam == VK_MENU) modifierState[0] = (DWORD)messageData;
            else if (messageParam == VK_CONTROL) modifierState[1] = (DWORD)messageData;
            else if (messageParam == VK_SHIFT) modifierState[2] = (DWORD)messageData;
            return 0;
        }
    case WM_IME_SETCONTEXT:
        return 0;
    case WM_IME_STARTCOMPOSITION:
        ResetComposition();
        *handled = TRUE;
        return 0;
    case WM_IME_ENDCOMPOSITION:
        RemoveComposition(g_Window, true, 0);
        ResetComposition();
        return 0;
    case WM_IME_COMPOSITION:
        *handled = TRUE;
        OnComposition(window, messageData);
        return 0;
    case WM_IME_NOTIFY:
        switch (messageParam)
        {
        case IMN_SETCONVERSIONMODE:
        case IMN_SETOPENSTATUS:
            IMEUI_GetState();
            return 0;
        case IMN_OPENCANDIDATE:
        case IMN_CHANGECANDIDATE:
            g_CandidateListOpen = true;
            *handled = TRUE;
            IMEUI_UpdateCandidateList(window);
            return 0;
        case IMN_CLOSECANDIDATE:
            g_CandidateListOpen = false;
            if (!g_ShowReading)
            {
                g_CandidateCount = 0;
                memset(g_Candidates, 0, sizeof(g_Candidates));
                *handled = TRUE;
            }
            return 0;
        case IMN_PRIVATE:
            {
                if (!g_CandidateListOpen) IMEUI_GetReadingString(window);
                DWORD id = GetIMEID(0);
                bool handledFlag;
                switch (id)
                {
                case IME_ID_CHS_4_1:
                case IME_ID_CHS_4_2:
                case IME_ID_CHT_4_2:
                case IME_ID_CHT_4_3:
                case IME_ID_CHT_4_4:
                    handledFlag = messageData == 1 || messageData == 2;
                    break;
                case IME_ID_CHT_5_0:
                case IME_ID_CHT_5_1:
                case IME_ID_CHT_5_2:
                case IME_ID_CHS_5_3:
                case IME_ID_CHT_6_0:
                    handledFlag = messageData == 0x10 || messageData == 0x11 || messageData == 0x1a || messageData == 0x1b || messageData == 0x1c;
                    break;
                default:
                    return 0;
                }
                if (handledFlag) *handled = TRUE;
                return 0;
            }
        default:
            *handled = TRUE;
            return 0;
        }
    default:
        return 0;
    }
}
// Helpers local to this file.
namespace
{
    // The original tests uppercase X twice, so only 0X introduces hexadecimal.
    int ParseUnsigned(const char* text)
    {
        if (!text) return 0;
        unsigned result = 0;
        if (text[0] == '0' && (text[1] == 'X' || text[1] == 'X'))
        {
            text += 2;
            while (*text)
            {
                unsigned digit;
                if (*text >= '0' && *text <= '9') digit = *text - '0';
                else if (*text >= 'A' && *text <= 'F') digit = *text - 'A' + 10;
                else if (*text >= 'a' && *text <= 'f') digit = *text - 'a' + 10;
                else break;
                result = result * 16 + digit;
                ++text;
            }
        }
        else
        {
            while (*text >= '0' && *text <= '9')
                result = result * 10 + *text++ - '0';
        }
        return (int)result;
    }

    // Cache the combined version and language at index zero and the low version word at one.
    DWORD GetIMEID(unsigned index)
    {
        if (index > 1) return 0;
        if (s_IMEIDLayout == g_KeyboardLayout) return s_IMEID[index];
        s_IMEIDLayout = g_KeyboardLayout;
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        WORD language = LOWORD(layout);
        if (layout == 0xe0080404 || layout == 0xe0090404 || layout == 0xe00e0804)
        {
            char fileName[1024];
            if (ImmGetIMEFileNameA(g_KeyboardLayout, fileName, 1023))
            {
                bool recognized = s_GetReadingString != NULL;
                static const char* names[] = { "TINTLGNT.IME", "CINTLGNT.IME", "MSTCIPHA.IME", "PINTLGNT.IME", "MSSCIPYA.IME" };
                for (int nameIndex = 0; nameIndex < 5 && !recognized; ++nameIndex)
                    if (CompareStringA(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT), NORM_IGNORECASE, fileName, -1, names[nameIndex], -1) == CSTR_EQUAL)
                        recognized = true;
                if (recognized)
                {
                    DWORD handle;
                    DWORD size = GetFileVersionInfoSizeA(fileName, &handle);
                    if (size)
                    {
                        void* data = malloc(size);
                        if (data && GetFileVersionInfoA(fileName, handle, size, data))
                        {
                            VS_FIXEDFILEINFO* version;
                            UINT versionSize;
                            if (VerQueryValueA(data, "\\", reinterpret_cast<void**>(&version), &versionSize))
                            {
                                DWORD id = (((version->dwFileVersionMS & 0xff) << 8) | (version->dwFileVersionMS & 0xffff0000)) * 256;
                                bool versionRecognized = s_GetReadingString != NULL;
                                if (language == LANG_ID_CHINESE_TRADITIONAL)
                                    versionRecognized = versionRecognized || id == IME_VERSION_4_2 || id == IME_VERSION_4_3 || id == IME_VERSION_4_4 || id == IME_VERSION_5_0 || id == IME_VERSION_5_1 || id == IME_VERSION_5_2 || id == IME_VERSION_6_0;
                                else if (language == LANG_ID_CHINESE_SIMPLIFIED)
                                    versionRecognized = versionRecognized || id == IME_VERSION_4_1 || id == IME_VERSION_4_2 || id == IME_VERSION_5_3;
                                if (versionRecognized)
                                {
                                    s_IMEID[0] = id | language;
                                    s_IMEID[1] = version->dwFileVersionLS;
                                    free(data);
                                    // The first lookup returns the first id whatever index is, as in the original.
                                    return s_IMEID[0];
                                }
                            }
                        }
                        free(data);
                    }
                }
            }
        }
        s_IMEID[0] = s_IMEID[1] = 0;
        return s_IMEID[index];
    }

    void SetupReadingApi()
    {
        s_GetReadingString = NULL;
        s_ShowReadingWindow = NULL;
        char fileName[264];
        if (!ImmGetIMEFileNameA(g_KeyboardLayout, fileName, 260))
            return;

        HMODULE library = LoadLibraryA(fileName);
        if (library)
        {
            s_GetReadingString = reinterpret_cast<PfnGetreadingstringFn>(GetProcAddress(library, "GetReadingString"));
            s_ShowReadingWindow = reinterpret_cast<PfnShowreadingwindowFn>(GetProcAddress(library, "ShowReadingWindow"));
        }
    }
    // Synthesized cursor keys do not feed the client's normal key filtering.
    // Retail: 0x067142e0
    void SendKey(unsigned key, unsigned count)
    {
        if (!count) return;
        for (unsigned index = 0; index < count; ++index)
        {
            if (g_SendKey) g_SendKey(key);
            else
            {
                s_SyntheticKey = true;
                SendMessageA(g_Window, WM_KEYDOWN, key, 0);
                s_SyntheticKey = false;
            }
        }
        if (!g_SendKey)
        {
            s_SyntheticKey = true;
            SendMessageA(g_Window, WM_KEYUP, key, 0);
            s_SyntheticKey = false;
        }
    }

    void MoveCompositionCaretToEnd()
    {
        SendKey(VK_RIGHT, (unsigned)(wcslen(g_Composition) - g_CompositionCursor));
    }

    // Backspace over text sent to the box. In overwrite mode leave room for the replacement
    // and move the caret back over the retained characters.
    // Retail: 0x06714360
    void RemoveComposition(HWND window, bool all, int newLength)
    {
        if (g_SupportLevel != IME_SUPPORT_SEND_COMPOSITION) return;
        int length = (int)wcslen(g_Composition);
        MoveCompositionCaretToEnd();
        if (all || g_InsertMode) newLength = 0;
        if (newLength < length)
        {
            for (int index = 0; index < length - newLength; ++index)
            {
                if (g_SendKey) g_SendKey(VK_BACK);
                else
                {
                    s_SyntheticKey = true;
                    SendMessageA(window, WM_KEYDOWN, VK_BACK, 0);
                    s_SyntheticKey = false;
                }
                if (!g_SendKey) SendMessageA(window, WM_CHAR, VK_BACK, 0);
            }
            if (!g_SendKey)
            {
                s_SyntheticKey = true;
                SendMessageA(window, WM_KEYUP, VK_BACK, 0);
                s_SyntheticKey = false;
                SendKey(VK_LEFT, newLength);
                return;
            }
        }
        else newLength = length;
        SendKey(VK_LEFT, newLength);
    }

    void ResetComposition()
    {
        memset(g_Composition, 0, sizeof(g_Composition));
        memset(s_CompositionAttributes, 0, sizeof(s_CompositionAttributes));
        g_ClientCaret = 0;
        g_CompositionCursor = 0;
    }

    void FormatCandidate(wchar_t* destination, int number, const wchar_t* source)
    {
        *destination++ = (wchar_t)(number % 10 + L'0');
        if (g_VerticalCandidates) *destination++ = L' ';
        while (*source) *destination++ = *source++;
        if (!g_VerticalCandidates) *destination++ = L' ';
        *destination = 0;
    }

    // Return the byte size of a wide candidate list. The caller owns the malloc buffer.
    DWORD AllocateCandidates(HIMC context, DWORD index, CANDIDATELIST** output)
    {
        DWORD size = s_UnicodeIME ? ImmGetCandidateListW(context, index, NULL, 0) : ImmGetCandidateListA(context, index, NULL, 0);
        if (!size) return 0;
        CANDIDATELIST* list = static_cast<CANDIDATELIST*>(malloc(size));
        if (s_UnicodeIME)
        {
            *output = list;
            return ImmGetCandidateListW(context, index, list, size);
        }
        if (!list) return 0;
        DWORD result = ImmGetCandidateListA(context, index, list, size);
        if (!result)
        {
            free(list);
            return 0;
        }
        DWORD unicodeSize = list->dwOffset[0];
        for (DWORD candidateIndex = 0; candidateIndex < list->dwCount; ++candidateIndex)
        {
            const char* text = reinterpret_cast<const char*>(list) + list->dwOffset[candidateIndex];
            unicodeSize += MultiByteToWideChar(s_CodePage, 0, text, -1, NULL, 0) * 2;
        }
        CANDIDATELIST* converted = static_cast<CANDIDATELIST*>(malloc(unicodeSize));
        *output = converted;
        memcpy(converted, list, list->dwOffset[0]);
        wchar_t* next = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(converted) + list->dwOffset[0]);
        for (DWORD candidateIndex = 0; candidateIndex < list->dwCount; ++candidateIndex)
        {
            converted->dwOffset[candidateIndex] = (DWORD)(reinterpret_cast<BYTE*>(next) - reinterpret_cast<BYTE*>(converted));
            const char* text = reinterpret_cast<const char*>(list) + list->dwOffset[candidateIndex];
            next += MultiByteToWideChar(s_CodePage, 0, text, -1, next, 256);
        }
        free(list);
        return unicodeSize;
    }

    // String results count bytes. The ANSI converter takes capacity in wide characters.
    LONG GetComposition(HIMC context, DWORD kind, void* output, DWORD capacity)
    {
        if (s_UnicodeIME) return ImmGetCompositionStringW(context, kind, output, capacity);
        char bytes[512];
        LONG result = ImmGetCompositionStringA(context, kind, bytes, sizeof(bytes));
        if (kind == GCS_CURSORPOS) return (DWORD)result >> 1;
        if (kind == GCS_COMPATTR)
        {
            char text[512];
            LONG textResult = ImmGetCompositionStringA(context, GCS_COMPSTR, text, sizeof(text));
            if (!textResult) textResult = ImmGetCompositionStringA(context, GCS_RESULTSTR, text, sizeof(text));
            if (!textResult) return result;
            BYTE* next = static_cast<BYTE*>(output);
            for (unsigned index = 0; index < (unsigned)result; ++index)
            {
                *next++ = (BYTE)bytes[index];
                if (s_LeadBytes[(BYTE)text[index]]) ++index;
            }
            return (LONG)(next - static_cast<BYTE*>(output));
        }
        if ((kind == GCS_COMPSTR || kind == GCS_RESULTSTR) && result)
        {
            bytes[result] = 0;
            LONG converted = MultiByteToWideChar(s_CodePage, 0, bytes, -1, static_cast<wchar_t*>(output), capacity);
            result = converted ? converted * 2 - 2 : 0;
        }
        return result;
    }
    void UpdateReadingOrientation(DWORD id)
    {
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        if (layout == 0xe00e0804 || layout == 0xe0090404 || !id)
        {
            s_HorizontalReading = true;
            return;
        }
        s_HorizontalReading = false;
        if (LOWORD(id) != LANG_ID_CHINESE_TRADITIONAL) return;
        DWORD version = id & 0xffff0000;
        char keyName[260];
        lstrcpyA(keyName, "software\\microsoft\\windows\\currentversion\\");
        lstrcatA(keyName, version < IME_VERSION_5_1 ? "TINTLGNT" : "MSTCIPH");
        HKEY key;
        if (RegOpenKeyExA(HKEY_CURRENT_USER, keyName, 0, KEY_READ, &key) != ERROR_SUCCESS)
            return;

        DWORD mapping;
        DWORD size = 4;
        DWORD type;
        if (RegQueryValueExA(key, "keyboard mapping", NULL, &type, reinterpret_cast<BYTE*>(&mapping), &size) == ERROR_SUCCESS)
        {
            BYTE value = (BYTE)mapping;
            if ((version <= IME_VERSION_5_0 && (value == 0x22 || value == 0x23)) ||
                ((version == IME_VERSION_5_1 || version == IME_VERSION_5_2) && value >= 0x22 && value <= 0x24))
                s_HorizontalReading = true;
        }
        RegCloseKey(key);
    }

    // Turn the selected candidate index into an offset in the horizontal reading string.
    void AssembleReading()
    {
        g_ReadingSelection = -1;
        g_Reading[0] = 0;
        for (int index = 0; index < g_CandidateCount; ++index)
        {
            if (g_CandidateSelection == index) g_ReadingSelection = (int)wcslen(g_Reading);
            wcscat(g_Reading, g_Candidates[index]);
        }
    }
} // namespace
// The argument is true on deactivation, when the floating language bar is restored.
void IMEUI_SetActive(bool inactive)
{
    static bool previousInactive = true;
    static int defaultWindowSupported = -1;
    static DWORD savedFloatingFlags = 0;
    bool transition = previousInactive || inactive;
    previousInactive = inactive;
    if (!transition) return;
    if (defaultWindowSupported == -1)
        defaultWindowSupported = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT && s_Version.dwMajorVersion >= 5 && (s_Version.dwMinorVersion > 1 || (s_Version.dwMinorVersion == 1 && lstrlenA(s_Version.szCSDVersion) != 0));
    HWND imeWindow = ImmGetDefaultIMEWnd(g_Window);
    if (imeWindow && inactive && defaultWindowSupported) SendMessageA(imeWindow, WM_IME_CONTROL, IMC_OPENSTATUSWINDOW, 0);
    if (SUCCEEDED(CoInitialize(NULL)))
    {
        static const CLSID languageBarClass = { 0xebb08c45, 0x6c4a, 0x4fdc, { 0xae, 0x53, 0x4e, 0xb8, 0xc4, 0xc7, 0xdb, 0x8e } };
        ITfLangBarMgr* manager = NULL;
        if (SUCCEEDED(CoCreateInstance(languageBarClass, NULL, CLSCTX_INPROC_SERVER, __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager))) && manager)
        {
            if (!inactive)
            {
                DWORD flags;
                if (SUCCEEDED(manager->GetShowFloatingStatus(&flags))) savedFloatingFlags = flags;
                if (!(savedFloatingFlags & TF_SFT_DESKBAND)) manager->ShowFloating(TF_SFT_HIDDEN);
            }
            else if (savedFloatingFlags) manager->ShowFloating(savedFloatingFlags);
            manager->Release();
        }
        CoUninitialize();
    }
    if (imeWindow && !inactive) SendMessageA(imeWindow, WM_IME_CONTROL, IMC_CLOSESTATUSWINDOW, 0);
}
