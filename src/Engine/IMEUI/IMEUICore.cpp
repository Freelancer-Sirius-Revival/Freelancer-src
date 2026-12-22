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

// Constants local to this file.
namespace
{
    // The keyboard layouts (HKL values) of the Chinese IMEs whose version GetIMEID reads.
    constexpr DWORD LAYOUT_CHT_NEW_PHONETIC = 0xe0080404;
    constexpr DWORD LAYOUT_CHT_NEW_CHANG_JIE = 0xe0090404;
    constexpr DWORD LAYOUT_CHS_MSPY = 0xe00e0804;

    // The language symbols the toolbar draws.
    constexpr const wchar_t* LANGUAGE_SYMBOL_CHINESE = L"\x4e2d";  // U+4E2D, zhong
    constexpr const wchar_t* LANGUAGE_SYMBOL_JAPANESE = L"\x3042"; // U+3042, hiragana a
    constexpr const wchar_t* LANGUAGE_SYMBOL_KOREAN = L"\xac00";   // U+AC00, hangul ga
    constexpr const wchar_t* LANGUAGE_SYMBOL_LATIN = L"A";

    // ImmDisableTextFrameService's thread id for every thread of the process.
    constexpr DWORD ALL_THREADS_OF_PROCESS = 0xffffffff;
    // The composition bounds until IMEUI_SetFontAppearance sets the input box's.
    constexpr LONG DEFAULT_BOUNDS_WIDTH = 640;
    constexpr LONG DEFAULT_BOUNDS_HEIGHT = 480;
    // Windows 95 is 4.0; a later 4.x version (Windows 98, Me) has the wide IME functions.
    constexpr DWORD WINDOWS_95_MAJOR_VERSION = 4;
    constexpr DWORD WINDOWS_95_MINOR_VERSION = 0;
    // Windows XP is 5.1; the IME status window is opened again only from XP with a service pack.
    constexpr DWORD WINDOWS_XP_MAJOR_VERSION = 5;
    constexpr DWORD WINDOWS_XP_MINOR_VERSION = 1;

    // The opaque alpha byte of a composition background drawn at IME_SUPPORT_DRAW_COMPOSITION.
    constexpr DWORD COLOR_OPAQUE_ALPHA = 0xff000000;
    // The RGB bytes of a colour, without its alpha byte.
    constexpr DWORD COLOR_RGB_MASK = 0x00ffffff;
    // One step of a colour's alpha byte.
    constexpr DWORD COLOR_ALPHA_ONE = 0x01000000;

    // A Simplified Chinese page holds candidates up to this many characters, terminators counted.
    constexpr DWORD CHS_CANDIDATE_PAGE_CHARACTERS = 18;
    // g_CandidateSelection and g_ReadingSelection when nothing is selected.
    constexpr int NO_CANDIDATE_SELECTED = -1;
    constexpr int NO_READING_SELECTED = -1;
    // The characters of a Chinese reading (phonetic symbols) shown as candidates.
    constexpr int READING_CHARACTERS = 4;

    // The composition caret is two pixels wide.
    constexpr int COMPOSITION_CARET_WIDTH = 2;
    // The most characters of the composition kept for drawing at IME_SUPPORT_DRAW_COMPOSITION.
    constexpr int RENDERED_COMPOSITION_MAX_LENGTH = 251;

    // Where each legacy IME's private data (INPUTCONTEXT::hPrivate) keeps the pointer to its
    // reading record, and for CHT 5.x / CHS 5.3 where that record keeps the pointer to the typing
    // record (see the records below).
    constexpr size_t CHT4_READING_RECORD_SLOT = 0x18;
    constexpr size_t CHS41_READING_RECORD_SLOT = 0x1c;
    // MSPY 4.1 from file version low word 2 on keeps the pointer one slot further.
    constexpr size_t CHS41_LATER_READING_RECORD_SLOT = 0x20;
    constexpr DWORD CHS41_LATER_VERSION_LS = 2;
    constexpr size_t CHS42_TYPING_RECORD_SLOT = 0x20;
    constexpr size_t CHT50_CONTEXT_SLOT = 0x0c;
    constexpr size_t CHT50_TYPING_RECORD_SLOT = 0x20;
    constexpr size_t CHT51_CONTEXT_SLOT = 4;
    constexpr size_t CHT51_TYPING_RECORD_SLOT = 0x18;

    // The "keyboard mapping" registry values for which the Chinese Traditional IME shows its
    // reading horizontally: 0x22 and 0x23 up to version 5.0, 0x22 to 0x24 in 5.1 and 5.2.
    constexpr BYTE HORIZONTAL_READING_MAPPING_FIRST = 0x22;
    constexpr BYTE HORIZONTAL_READING_MAPPING_LAST_5_0 = 0x23;
    constexpr BYTE HORIZONTAL_READING_MAPPING_LAST_5_2 = 0x24;

    // The lParam bits of a key message: bit 31 is set on release, bits 16-24 hold the scan code
    // and the extended-key flag, and a key-up message has bits 30 and 31 set and a repeat count
    // of one.
    constexpr DWORD KEY_DATA_RELEASED = (DWORD)KF_UP << 16;
    constexpr DWORD KEY_DATA_SCAN_CODE_AND_EXTENDED = 0x01ff0000;
    constexpr DWORD KEY_DATA_KEY_UP_ONCE = ((DWORD)(KF_UP | KF_REPEAT) << 16) | 1;

    // The modifier keys whose release IMEUI_ProcessMessage tracks.
    enum ModifierIndex
    {
        MODIFIER_ALT = 0,
        MODIFIER_CONTROL = 1,
        MODIFIER_SHIFT = 2,
        MODIFIER_COUNT = 3,
    };

    // IMEUI_SetActive's test of the IME status window before it is made.
    constexpr int DEFAULT_WINDOW_SUPPORT_UNKNOWN = -1;
} // namespace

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
    DWORD s_CompositionBackgrounds[ATTR_INPUT_ERROR + 1] = {};
    bool s_Finalizing = false;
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
    const wchar_t* s_LanguageSymbol = LANGUAGE_SYMBOL_LATIN;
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

IMEUIAPPEARANCE g_Appearance = {
    0,                       // SymbolOnColor
    0x404040,                // SymbolOffColor
    0xff000000,              // SymbolBackgroundColor
    24,                      // SymbolHeight
    160,                     // SymbolAlpha
    IME_SYMBOL_BESIDE_INPUT, // SymbolPosition
    NULL,                    // SymbolFont
    0xffffffff,              // CandidateTextColor
    0xff000000,              // CandidateSelectedTextColor
    0,                       // CandidateColor
    0x00ffff00,              // CompositionInputColor
    0xff,                    // CompositionTargetConvertedColor
    0xff00,                  // CompositionConvertedColor
    0xff0000,                // CompositionTargetNotConvertedColor
    0xff0000,                // CompositionErrorColor
    128,                     // CompositionAlpha
    0,                       // CompositionColor
};

// Helpers local to this file.
namespace
{
    void UpdateCompositionColors()
    {
        DWORD alpha = g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION ? COLOR_OPAQUE_ALPHA : DWORD(g_Appearance.CompositionAlpha) << 24;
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
    #pragma warning(suppress: 4996) // The platform branch uses GetVersionExA.
    GetVersionExA(&s_Version);
    s_UnicodeIME = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT || s_Version.dwMajorVersion > WINDOWS_95_MAJOR_VERSION || (s_Version.dwMajorVersion == WINDOWS_95_MAJOR_VERSION && s_Version.dwMinorVersion > WINDOWS_95_MINOR_VERSION);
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
    if (s_ImmDisableTextFrameService) s_ImmDisableTextFrameService(ALL_THREADS_OF_PROCESS);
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
    g_Bounding = { 0, 0, DEFAULT_BOUNDS_WIDTH, DEFAULT_BOUNDS_HEIGHT };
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

    if (PRIMARYLANGID(LOWORD(g_Language)) == LANG_KOREAN)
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
    g_Appearance.SymbolOnColor &= COLOR_RGB_MASK;
    g_Appearance.SymbolOffColor &= COLOR_RGB_MASK;
    g_Appearance.SymbolBackgroundColor &= COLOR_RGB_MASK;
    g_Appearance.CompositionInputColor &= COLOR_RGB_MASK;
    g_Appearance.CompositionTargetConvertedColor &= COLOR_RGB_MASK;
    g_Appearance.CompositionConvertedColor &= COLOR_RGB_MASK;
    g_Appearance.CompositionTargetNotConvertedColor &= COLOR_RGB_MASK;
    g_Appearance.CompositionErrorColor &= COLOR_RGB_MASK;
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
        if (subLanguage == SUBLANG_CHINESE_TRADITIONAL)
            s_LanguageSymbol = LANGUAGE_SYMBOL_CHINESE;
        else if (subLanguage == SUBLANG_CHINESE_SIMPLIFIED)
        {
            s_LanguageSymbol = LANGUAGE_SYMBOL_CHINESE;
            g_VerticalCandidates = GetIMEID(0) == 0;
        }
        else
            s_LanguageSymbol = LANGUAGE_SYMBOL_LATIN;
    }
    else if (language == LANG_JAPANESE)
    {
        g_VerticalCandidates = true;
        s_LanguageSymbol = LANGUAGE_SYMBOL_JAPANESE;
    }
    else if (language == LANG_KOREAN)
    {
        g_VerticalCandidates = false;
        s_LanguageSymbol = LANGUAGE_SYMBOL_KOREAN;
    }
    else
        s_LanguageSymbol = LANGUAGE_SYMBOL_LATIN;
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
            if (accumulated + length > CHS_CANDIDATE_PAGE_CHARACTERS)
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
        g_CandidateSelection = NO_CANDIDATE_SELECTED;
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
        g_CandidateSelection = NO_CANDIDATE_SELECTED;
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

// Types and helpers local to this file.
namespace
{
    // The reading string of an IME, WCHARs or bytes in s_CodePage. Error is the index of the first
    // wrong character.
    struct ReadingText
    {
        const BYTE* Characters;
        unsigned Length;
        unsigned Error;
        bool Unicode;
    };

    // Reads the private context record of the IME versions without a GetReadingString export. Leaves
    // the private context locked.
    ReadingText ReadPrivateContext(DWORD id, HIMCC privateHandle)
    {
        ReadingText text = {};
        BYTE* privateObject = NULL;
        BYTE* record = NULL;
        switch (id)
        {
        case IME_ID_CHT_4_2:
        case IME_ID_CHT_4_3:
        case IME_ID_CHT_4_4:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + CHT4_READING_RECORD_SLOT);
            if (record)
            {
                const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record);
                text.Length = reading4->Length;
                text.Error = reading4->Error;
                text.Characters = reading4->Reading;
                text.Unicode = true;
            }
            break;
        case IME_ID_CHS_4_1:
        {
            size_t offset = GetIMEID(1) < CHS41_LATER_VERSION_LS ? CHS41_READING_RECORD_SLOT
                                                                : CHS41_LATER_READING_RECORD_SLOT;
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + offset);
            if (!record)
                break;

            const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record);
            text.Length = reading4->Length;
            text.Error = reading4->Error;
            if (text.Error >= text.Length) text.Error = text.Length;
            text.Characters = reading4->Reading;
            text.Unicode = true;
            break;
        }
        case IME_ID_CHS_4_2:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + CHS42_TYPING_RECORD_SLOT);
            if (record)
            {
                // The Unicode record on Windows NT, the ANSI one otherwise.
                bool nt = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT;
                text.Length = *reinterpret_cast<unsigned*>(
                    record + (nt ? offsetof(IMETypingInfoW, Length) : offsetof(IMETypingInfoA, Length)));
                text.Error = *reinterpret_cast<unsigned*>(
                    record + (nt ? offsetof(IMETypingInfoW, Error) : offsetof(IMETypingInfoA, Error)));
                text.Characters = record + offsetof(IMETypingInfoW, Reading);
                text.Unicode = nt;
            }
            break;
        case IME_ID_CHT_5_0:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + CHT50_CONTEXT_SLOT);
            if (record) record = *reinterpret_cast<BYTE**>(record + CHT50_TYPING_RECORD_SLOT);
            if (record)
            {
                const IMETypingInfoA* typing = reinterpret_cast<const IMETypingInfoA*>(record);
                text.Length = typing->Length;
                text.Error = typing->Error;
                text.Characters = typing->Reading;
            }
            break;
        case IME_ID_CHT_5_1:
        case IME_ID_CHT_5_2:
        case IME_ID_CHS_5_3:
            privateObject = static_cast<BYTE*>(s_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + CHT51_CONTEXT_SLOT);
            if (record) record = *reinterpret_cast<BYTE**>(record + CHT51_TYPING_RECORD_SLOT);
            if (record)
            {
                const IMETypingInfoW* typing = reinterpret_cast<const IMETypingInfoW*>(record);
                text.Length = typing->Length;
                text.Error = typing->Error;
                text.Characters = typing->Reading;
                text.Unicode = true;
            }
            break;
        }
        return text;
    }

    // One character per candidate slot. A reading string longer than the slots is cut.
    void StoreReadingCharacters(const ReadingText& text)
    {
        g_CandidateSelection = NO_CANDIDATE_SELECTED;
        unsigned displayIndex = 0;
        if (text.Unicode)
        {
            for (; displayIndex < text.Length && displayIndex < MAX_CANDLIST; ++displayIndex)
            {
                if (text.Error <= displayIndex && g_CandidateSelection == NO_CANDIDATE_SELECTED) g_CandidateSelection = displayIndex;
                g_Candidates[displayIndex][0] = reinterpret_cast<const wchar_t*>(text.Characters)[displayIndex];
                g_Candidates[displayIndex][1] = 0;
            }
        }
        else
        {
            for (unsigned byteIndex = 0; byteIndex < text.Length && displayIndex < MAX_CANDLIST; ++byteIndex)
            {
                if (text.Error <= byteIndex && g_CandidateSelection == NO_CANDIDATE_SELECTED) g_CandidateSelection = displayIndex;
                bool lead = s_LeadBytes[text.Characters[byteIndex]] != 0;
                MultiByteToWideChar(s_CodePage, 0, reinterpret_cast<const char*>(text.Characters + byteIndex), lead ? 2 : 1, g_Candidates[displayIndex], 1);
                if (lead) ++byteIndex;
                ++displayIndex;
            }
        }
        g_CandidateCount = displayIndex;
        if (displayIndex < MAX_CANDLIST) g_Candidates[displayIndex][0] = 0;
    }
} // namespace

// Reuse the candidate slots for reading characters and highlight the first error.
void IMEUI_GetReadingString(HWND window)
{
    DWORD id = GetIMEID(0);
    if (!id) return;
    HIMC context = ImmGetContext(window);
    if (!context) return;
    ReadingText text = {};
    INPUTCONTEXT* lockedContext = NULL;
    std::vector<wchar_t> reading;
    if (s_GetReadingString)
    {
        BOOL vertical;
        UINT maxLength;
        int readingError = 0;
        text.Length = s_GetReadingString(context, 0, NULL, &readingError, &vertical, &maxLength);
        if (text.Length)
        {
            reading.resize(text.Length);
            text.Length = s_GetReadingString(context, text.Length, reading.data(), &readingError, &vertical, &maxLength);
            text.Characters = reinterpret_cast<const BYTE*>(reading.data());
        }
        text.Error = (unsigned)readingError;
        text.Unicode = true;
        s_HorizontalReading = !vertical;
    }
    else
    {
        lockedContext = static_cast<INPUTCONTEXT*>(s_LockImc(context));
        text = ReadPrivateContext(id, lockedContext->hPrivate);
        for (int index = 0; index < READING_CHARACTERS; ++index) g_Candidates[index][0] = 0;
    }
    StoreReadingCharacters(text);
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
        if (s_CaretVisible) g_DrawRect(x, y + 1, x + COMPOSITION_CARET_WIDTH, y + height - 1, s_CompositionColor);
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
                    if (renderedLength < RENDERED_COMPOSITION_MAX_LENGTH) s_RenderedComposition[renderedLength++] = g_Composition[index];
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

    // The horizontal reading string with its selected character inverted.
    void DrawReadingLine(int textX, int innerY, int maxHeight, DWORD inverseColor)
    {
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
            for (int candidateIndex = 0; candidateIndex < g_CandidatePageSize && g_Candidates[candidateIndex][0]; ++candidateIndex)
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
        DWORD inverseColor = ~(s_CandidateColor & COLOR_RGB_MASK) - COLOR_ALPHA_ONE;
        if (g_ShowReading && s_HorizontalReading)
        {
            DrawReadingLine(innerX + padding, innerY, maxHeight, inverseColor);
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
            DWORD size = GetComposition(context, GCS_RESULTSTR, text, MAX_COMPSTRING_SIZE);
            // An IMM error (negative) gives an empty string.
            if ((LONG)size < 0)
                size = 0;
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            SendComposition();
            ResetComposition();
        }
        if (messageData & GCS_COMPSTR)
        {
            DWORD size = GetComposition(context, GCS_COMPSTR, text, MAX_COMPSTRING_SIZE);
            if ((LONG)size < 0)
                size = 0;
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            LONG attributeSize = GetComposition(context, GCS_COMPATTR, s_CompositionAttributes, MAX_COMPSTRING_SIZE);
            // The terminator stays inside the array: no attributes on an IMM error, the last
            // one cut when the IMM fills the whole array.
            if (attributeSize < 0)
                attributeSize = 0;
            if (attributeSize >= MAX_COMPSTRING_SIZE)
                attributeSize = MAX_COMPSTRING_SIZE - 1;
            s_CompositionAttributes[attributeSize] = 0;
            if (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL && !GetIMEID(0))
            {
                if (!length) g_CandidateCount = 0;
                else
                {
                    g_CandidateCount = READING_CHARACTERS;
                    g_CandidateSelection = NO_CANDIDATE_SELECTED;
                    for (int index = READING_CHARACTERS - 1; index >= 0; --index)
                    {
                        g_Candidates[index][0] = index < length ? g_Composition[index] : 0;
                        if (index < length) g_Candidates[index][1] = 0;
                    }
                    memset(g_Composition, 0, READING_CHARACTERS * sizeof(wchar_t));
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

    void OnInputLanguageChange()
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
            return;

        HIMC context = ImmGetContext(g_Window);
        if (context)
        {
            s_ShowReadingWindow(context, FALSE);
            ImmReleaseContext(g_Window, context);
        }
    }

    // Remembers the state of the modifier keys. A key release also posts the release of a modifier
    // key that is up although its own release has not arrived.
    void TrackModifierKeys(bool keyUp, WPARAM key, LPARAM keyData)
    {
        static DWORD modifierState[MODIFIER_COUNT] = { KEY_DATA_RELEASED, KEY_DATA_RELEASED, KEY_DATA_RELEASED };
        if (keyUp)
        {
            unsigned modifier = 0;
            for (; modifier < MODIFIER_COUNT; ++modifier)
            {
                unsigned modifierKey = modifier == MODIFIER_ALT ? VK_MENU : modifier == MODIFIER_CONTROL ? VK_CONTROL : VK_SHIFT;
                if (!(modifierState[modifier] & KEY_DATA_RELEASED) && key != modifierKey && GetAsyncKeyState(modifierKey) >= 0)
                {
                    PostMessageA(GetFocus(), WM_KEYUP, modifierKey, (modifierState[modifier] & KEY_DATA_SCAN_CODE_AND_EXTENDED) | KEY_DATA_KEY_UP_ONCE);
                    break;
                }
            }
        }
        if (key == VK_MENU) modifierState[MODIFIER_ALT] = (DWORD)keyData;
        else if (key == VK_CONTROL) modifierState[MODIFIER_CONTROL] = (DWORD)keyData;
        else if (key == VK_SHIFT) modifierState[MODIFIER_SHIFT] = (DWORD)keyData;
    }

    // True for the IMN_PRIVATE data with which the IME announces its reading window.
    bool IsReadingNotification(DWORD id, LPARAM data)
    {
        switch (id)
        {
        case IME_ID_CHS_4_1:
        case IME_ID_CHS_4_2:
        case IME_ID_CHT_4_2:
        case IME_ID_CHT_4_3:
        case IME_ID_CHT_4_4:
            return data == 1 || data == 2;
        case IME_ID_CHT_5_0:
        case IME_ID_CHT_5_1:
        case IME_ID_CHT_5_2:
        case IME_ID_CHS_5_3:
        case IME_ID_CHT_6_0:
            return data == 0x10 || data == 0x11 || data == 0x1a || data == 0x1b || data == 0x1c;
        default:
            return false;
        }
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
        OnInputLanguageChange();
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        TrackModifierKeys(messageID == WM_KEYUP || messageID == WM_SYSKEYUP, messageParam, messageData);
        return 0;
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
            if (!g_CandidateListOpen) IMEUI_GetReadingString(window);
            if (IsReadingNotification(GetIMEID(0), messageData)) *handled = TRUE;
            return 0;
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
    // Tests uppercase X twice, so only 0X introduces hexadecimal.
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

    bool IsKnownIMEFile(const char* fileName)
    {
        if (s_GetReadingString) return true;
        static const char* names[] = { "TINTLGNT.IME", "CINTLGNT.IME", "MSTCIPHA.IME", "PINTLGNT.IME", "MSSCIPYA.IME" };
        for (int nameIndex = 0; nameIndex < _countof(names); ++nameIndex)
            if (CompareStringA(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT), NORM_IGNORECASE, fileName, -1, names[nameIndex], -1) == CSTR_EQUAL)
                return true;
        return false;
    }

    bool IsKnownIMEVersion(DWORD version, WORD language)
    {
        if (s_GetReadingString) return true;
        if (language == LANG_ID_CHINESE_TRADITIONAL)
            return version == IME_VERSION_4_2 || version == IME_VERSION_4_3 || version == IME_VERSION_4_4 || version == IME_VERSION_5_0 || version == IME_VERSION_5_1 || version == IME_VERSION_5_2 || version == IME_VERSION_6_0;
        if (language == LANG_ID_CHINESE_SIMPLIFIED)
            return version == IME_VERSION_4_1 || version == IME_VERSION_4_2 || version == IME_VERSION_5_3;
        return false;
    }

    bool ReadFileVersion(const char* fileName, VS_FIXEDFILEINFO& outVersion)
    {
        DWORD handle;
        DWORD size = GetFileVersionInfoSizeA(fileName, &handle);
        if (!size) return false;
        bool found = false;
        void* data = malloc(size);
        if (data && GetFileVersionInfoA(fileName, handle, size, data))
        {
            VS_FIXEDFILEINFO* version;
            UINT versionSize;
            if (VerQueryValueA(data, "\\", reinterpret_cast<void**>(&version), &versionSize))
            {
                outVersion = *version;
                found = true;
            }
        }
        free(data);
        return found;
    }

    // The id and the low version dword of the keyboard layout's IME. False when the IME is not
    // recognised.
    bool ReadIMEID(DWORD (&outID)[2])
    {
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        if (layout != LAYOUT_CHT_NEW_PHONETIC && layout != LAYOUT_CHT_NEW_CHANG_JIE && layout != LAYOUT_CHS_MSPY) return false;
        char fileName[1024];
        if (!ImmGetIMEFileNameA(g_KeyboardLayout, fileName, sizeof(fileName) - 1)) return false;
        VS_FIXEDFILEINFO fileVersion;
        if (!IsKnownIMEFile(fileName) || !ReadFileVersion(fileName, fileVersion)) return false;
        // The low bytes of the major and minor version as an IMEVersion.
        DWORD version = (((fileVersion.dwFileVersionMS & 0xff) << 8) | (fileVersion.dwFileVersionMS & 0xffff0000)) * 256;
        WORD language = LOWORD(layout);
        if (!IsKnownIMEVersion(version, language)) return false;
        outID[0] = version | language;
        outID[1] = fileVersion.dwFileVersionLS;
        return true;
    }

    // Cache the combined version and language at index zero and the low version word at one.
    DWORD GetIMEID(unsigned index)
    {
        if (index > 1) return 0;
        if (s_IMEIDLayout == g_KeyboardLayout) return s_IMEID[index];
        s_IMEIDLayout = g_KeyboardLayout;
        // The first lookup returns the first id whatever index is.
        if (ReadIMEID(s_IMEID)) return s_IMEID[0];
        s_IMEID[0] = s_IMEID[1] = 0;
        return s_IMEID[index];
    }

    void SetupReadingApi()
    {
        s_GetReadingString = NULL;
        s_ShowReadingWindow = NULL;
        char fileName[264];
        if (!ImmGetIMEFileNameA(g_KeyboardLayout, fileName, MAX_PATH))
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
            else SendMessageA(g_Window, WM_KEYDOWN, key, 0);
        }
        if (!g_SendKey) SendMessageA(g_Window, WM_KEYUP, key, 0);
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
                else SendMessageA(window, WM_KEYDOWN, VK_BACK, 0);
                if (!g_SendKey) SendMessageA(window, WM_CHAR, VK_BACK, 0);
            }
            if (!g_SendKey)
            {
                SendMessageA(window, WM_KEYUP, VK_BACK, 0);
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
            if (result < 0)
                return result;
            char text[512];
            LONG textResult = ImmGetCompositionStringA(context, GCS_COMPSTR, text, sizeof(text));
            if (!textResult) textResult = ImmGetCompositionStringA(context, GCS_RESULTSTR, text, sizeof(text));
            if (!textResult) return result;
            BYTE* next = static_cast<BYTE*>(output);
            // At most capacity attributes are written.
            for (unsigned index = 0;
                 index < (unsigned)result && (DWORD)(next - static_cast<BYTE*>(output)) < capacity;
                 ++index)
            {
                *next++ = (BYTE)bytes[index];
                if (s_LeadBytes[(BYTE)text[index]]) ++index;
            }
            return (LONG)(next - static_cast<BYTE*>(output));
        }
        if ((kind == GCS_COMPSTR || kind == GCS_RESULTSTR) && result)
        {
            // A negative result is an IMM error; a full buffer loses its last byte to the
            // terminator.
            if (result < 0)
                return 0;
            if (result >= (LONG)sizeof(bytes))
                result = sizeof(bytes) - 1;
            bytes[result] = 0;
            LONG converted = MultiByteToWideChar(s_CodePage, 0, bytes, -1, static_cast<wchar_t*>(output), capacity);
            result = converted ? converted * 2 - 2 : 0;
        }
        return result;
    }
    void UpdateReadingOrientation(DWORD id)
    {
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        if (layout == LAYOUT_CHS_MSPY || layout == LAYOUT_CHT_NEW_CHANG_JIE || !id)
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
        DWORD size = sizeof(mapping);
        DWORD type;
        if (RegQueryValueExA(key, "keyboard mapping", NULL, &type, reinterpret_cast<BYTE*>(&mapping), &size) == ERROR_SUCCESS)
        {
            BYTE value = (BYTE)mapping;
            if ((version <= IME_VERSION_5_0 && (value == HORIZONTAL_READING_MAPPING_FIRST || value == HORIZONTAL_READING_MAPPING_LAST_5_0)) ||
                ((version == IME_VERSION_5_1 || version == IME_VERSION_5_2) && value >= HORIZONTAL_READING_MAPPING_FIRST && value <= HORIZONTAL_READING_MAPPING_LAST_5_2))
                s_HorizontalReading = true;
        }
        RegCloseKey(key);
    }

    // Turn the selected candidate index into an offset in the horizontal reading string.
    void AssembleReading()
    {
        g_ReadingSelection = NO_READING_SELECTED;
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
    static int defaultWindowSupported = DEFAULT_WINDOW_SUPPORT_UNKNOWN;
    static DWORD savedFloatingFlags = 0;
    bool transition = previousInactive || inactive;
    previousInactive = inactive;
    if (!transition) return;
    if (defaultWindowSupported == DEFAULT_WINDOW_SUPPORT_UNKNOWN)
        defaultWindowSupported = s_Version.dwPlatformId == VER_PLATFORM_WIN32_NT && s_Version.dwMajorVersion >= WINDOWS_XP_MAJOR_VERSION && (s_Version.dwMinorVersion > WINDOWS_XP_MINOR_VERSION || (s_Version.dwMinorVersion == WINDOWS_XP_MINOR_VERSION && lstrlenA(s_Version.szCSDVersion) != 0));
    HWND imeWindow = ImmGetDefaultIMEWnd(g_Window);
    if (imeWindow && inactive && defaultWindowSupported) SendMessageA(imeWindow, WM_IME_CONTROL, IMC_OPENSTATUSWINDOW, 0);
    if (SUCCEEDED(CoInitialize(NULL)))
    {
        ITfLangBarMgr* manager = NULL;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_LangBarMgr, NULL, CLSCTX_INPROC_SERVER, __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager))) && manager)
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
