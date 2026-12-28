// The IME engine of imeui.dll: it follows the keyboard layout and IME state, handles composition,
// reading-window and candidate-list messages, and draws them.
//
// IMEUI_ProcessMessage is the message entry point; IMEUI_Render draws the composition string,
// candidate list and reading window through the callbacks that IMEFocus registers (g_DrawRect,
// g_DrawFan, g_SendChar, g_SendKey). Declared in IMEUICore.h.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include "IMEUIFont.h"
#include "Decomp/TextBuffer.h"
#include <imm.h>
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>
#include <msctf.h>
#include <ctfutb.h>

#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")

// Language ids of the two kinds of Chinese (the low word of the keyboard layout).
enum
{
    LANG_ID_CHINESE_TRADITIONAL = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL),
    LANG_ID_CHINESE_SIMPLIFIED = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
};

// Constants local to this file.
namespace
{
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

    // The opaque alpha byte of a composition background drawn at IME_SUPPORT_DRAW_COMPOSITION.
    constexpr DWORD COLOR_OPAQUE_ALPHA = 0xff000000;
    // The RGB bytes of a colour, without its alpha byte.
    constexpr DWORD COLOR_RGB_MASK = 0x00ffffff;
    // One step of a colour's alpha byte.
    constexpr DWORD COLOR_ALPHA_ONE = 0x01000000;

    // g_CandidateSelection when nothing is selected.
    constexpr int NO_CANDIDATE_SELECTED = -1;
    // The characters of a Chinese reading (phonetic symbols) shown as candidates.
    constexpr int READING_CHARACTERS = 4;

    // The composition caret is two pixels wide.
    constexpr int COMPOSITION_CARET_WIDTH = 2;
    // The most characters of the composition kept for drawing at IME_SUPPORT_DRAW_COMPOSITION.
    constexpr int RENDERED_COMPOSITION_MAX_LENGTH = 251;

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
    bool s_CapturedContextFlag = false;
    const wchar_t* s_LanguageSymbol = LANGUAGE_SYMBOL_LATIN;
    void SetupReadingApi();
    DWORD AllocateCandidates(HIMC context, DWORD index, CANDIDATELIST** output);
    void FormatCandidate(wchar_t* destination, int number, const wchar_t* source);
    void SendKey(unsigned key, unsigned count);
    void RemoveComposition(HWND window, bool all, int newLength);
    void ResetComposition();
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

// Capture the window's input context once. It stays detached until a box gains focus.
bool IMEUI_Initialize(HWND window, bool disabled)
{
    g_MessageWindow = window;
    HMODULE library = LoadLibraryA("imm32.dll");
    if (!library)
    {
        s_Disabled = true;
        return false;
    }
    s_ImmDisableTextFrameService = reinterpret_cast<PfnImmdisabletextframeserviceFn>(GetProcAddress(library, "ImmDisableTextFrameService"));
    if (s_ImmDisableTextFrameService) s_ImmDisableTextFrameService(ALL_THREADS_OF_PROCESS);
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
    // To the input box callback, or to the window when there is none.
    void SendComposition()
    {
        if (g_SendChar)
        {
            for (int index = 0; g_Composition[index]; ++index)
                g_SendChar(g_Composition[index]);
        }
        else
        {
            for (int index = 0; g_Composition[index]; ++index)
                SendMessageW(g_Window, WM_CHAR, g_Composition[index], 0);
        }
    }
} // namespace

// Refresh the symbol and the candidate orientation when the layout changes.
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
        if (subLanguage == SUBLANG_CHINESE_TRADITIONAL || subLanguage == SUBLANG_CHINESE_SIMPLIFIED)
            s_LanguageSymbol = LANGUAGE_SYMBOL_CHINESE;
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
}

// Build the page containing the selection. For Korean and Chinese no candidate is highlighted.
void IMEUI_UpdateCandidateList(HWND window)
{
    HIMC context = ImmGetContext(window);
    if (!context) return;
    CANDIDATELIST* list;
    g_ShowReading = false;
    if (!AllocateCandidates(context, 0, &list))
    {
        ImmReleaseContext(window, context);
        return;
    }
    g_CandidateCount = (int)list->dwCount;
    g_CandidatePageSize = MAX_CANDLIST;
    if (list->dwPageSize > 0 && list->dwPageSize < MAX_CANDLIST)
        g_CandidatePageSize = (int)list->dwPageSize;
    DWORD const start = (list->dwSelection / g_CandidatePageSize) * g_CandidatePageSize;
    WORD const language = LOWORD(g_Language);
    if (PRIMARYLANGID(language) == LANG_KOREAN || language == LANG_ID_CHINESE_TRADITIONAL ||
        language == LANG_ID_CHINESE_SIMPLIFIED)
        g_CandidateSelection = NO_CANDIDATE_SELECTED;
    else
        g_CandidateSelection = (int)(list->dwSelection - start);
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
                    target = attribute == ATTR_TARGET_CONVERTED;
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
                if (target && !anchorX)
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
            wchar_t const* line = s_RenderedComposition;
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

    // The candidate list, or the reading window, at the anchor of layout.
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
        int widths[MAX_CANDLIST] = {};
        if (g_ShowReading)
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
            }
        }
        const int count = g_CandidatePageSize;
        int outerHeight = (g_VerticalCandidates && !g_ShowReading ? count * maxHeight : maxHeight) + 2;
        if ((unsigned)(anchorY + fontHeight + outerHeight) > (unsigned)s_ScreenHeight) anchorY -= outerHeight;
        else anchorY += fontHeight;
        if (anchorY < 0) anchorY = 0;
        int outerWidth;
        if (!g_VerticalCandidates && !g_ShowReading) outerWidth = (maxWidth + 1) * count + 1;
        else outerWidth = maxWidth + padding * 2 + 2;
        if (anchorX < 0) anchorX = 0;
        int right = anchorX + outerWidth;
        int bottom = anchorY + outerHeight;
        g_DrawRect(anchorX, anchorY, right, bottom, g_Appearance.CandidateSelectedTextColor);
        int innerX = anchorX + 1;
        int innerY = anchorY + 1;
        --right;
        --bottom;
        if (!g_ShowReading)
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
        if (g_ShowReading)
        {
            s_CompositionFont->SetPosition(innerX + padding, innerY);
            s_CompositionFont->SetColor(s_CandidateColor);
            s_CompositionFont->Draw(g_Reading);
            return;
        }
        DWORD inverseColor = ~(s_CandidateColor & COLOR_RGB_MASK) - COLOR_ALPHA_ONE;
        for (int candidateIndex = 0; candidateIndex < g_CandidatePageSize; ++candidateIndex)
        {
            if (candidateIndex >= g_CandidateCount) return;
            if (candidateIndex == g_CandidateSelection)
            {
                s_CompositionFont->SetColor(inverseColor);
                if (!g_VerticalCandidates)
                    g_DrawRect(innerX, innerY, innerX + widths[candidateIndex], innerY + maxHeight, g_Appearance.CandidateSelectedTextColor);
                else
                    g_DrawRect(innerX, innerY + maxHeight * candidateIndex, innerX + outerWidth - 1, innerY + maxHeight * (candidateIndex + 1), g_Appearance.CandidateSelectedTextColor);
            }
            else s_CompositionFont->SetColor(s_CandidateColor);
            if (g_Candidates[candidateIndex][0])
            {
                if (!g_VerticalCandidates)
                    s_CompositionFont->SetPosition(innerX + ((unsigned)spaceWidth >> 1), innerY);
                else s_CompositionFont->SetPosition(innerX + padding, innerY + maxHeight * candidateIndex);
                s_CompositionFont->Draw(g_Candidates[candidateIndex]);
            }
            if (!g_VerticalCandidates)
                innerX += maxWidth + 1;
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
    // taken (for Traditional Chinese its first four characters as the reading), the caret read and,
    // at support level 3, the string sent with the caret moved.
    void OnComposition(HWND window, LPARAM messageData)
    {
        HIMC context = ImmGetContext(window);
        if (!context) return;
        wchar_t text[MAX_COMPSTRING_SIZE];
        if (messageData & GCS_RESULTSTR)
        {
            DWORD size = ImmGetCompositionStringW(context, GCS_RESULTSTR, text, MAX_COMPSTRING_SIZE);
            // An IMM error (negative) gives an empty string.
            if ((LONG)size < 0)
                size = 0;
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            CopyToBuffer(g_Composition, text);
            SendComposition();
            ResetComposition();
        }
        if (messageData & GCS_COMPSTR)
        {
            DWORD size = ImmGetCompositionStringW(context, GCS_COMPSTR, text, MAX_COMPSTRING_SIZE);
            if ((LONG)size < 0)
                size = 0;
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            CopyToBuffer(g_Composition, text);
            LONG attributeSize = ImmGetCompositionStringW(context, GCS_COMPATTR, s_CompositionAttributes, MAX_COMPSTRING_SIZE);
            // The terminator stays inside the array: no attributes on an IMM error, the last
            // one cut when the IMM fills the whole array.
            if (attributeSize < 0)
                attributeSize = 0;
            if (attributeSize >= MAX_COMPSTRING_SIZE)
                attributeSize = MAX_COMPSTRING_SIZE - 1;
            s_CompositionAttributes[attributeSize] = 0;
            if (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL)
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
                    g_Reading[0] = 0;
                    for (int index = 0; index < g_CandidateCount; ++index)
                        AppendToBuffer(g_Reading, g_Candidates[index]);
                }
            }
            g_ClientCaret = ImmGetCompositionStringW(context, GCS_CURSORPOS, NULL, 0);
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
            *handled = TRUE;
            IMEUI_UpdateCandidateList(window);
            return 0;
        case IMN_CLOSECANDIDATE:
            if (!g_ShowReading)
            {
                g_CandidateCount = 0;
                memset(g_Candidates, 0, sizeof(g_Candidates));
                *handled = TRUE;
            }
            return 0;
        case IMN_PRIVATE:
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
    void SetupReadingApi()
    {
        s_ShowReadingWindow = NULL;
        char fileName[264];
        if (!ImmGetIMEFileNameA(g_KeyboardLayout, fileName, MAX_PATH))
            return;

        HMODULE library = LoadLibraryA(fileName);
        if (library)
        {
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
        DWORD size = ImmGetCandidateListW(context, index, NULL, 0);
        if (!size) return 0;
        CANDIDATELIST* list = static_cast<CANDIDATELIST*>(malloc(size));
        if (!list) return 0;
        size = ImmGetCandidateListW(context, index, list, size);
        if (!size)
        {
            free(list);
            return 0;
        }
        *output = list;
        return size;
    }
} // namespace

// Hides the floating language bar while the window is active. A repeated deactivation runs again, a
// repeated activation does not.
void IMEUI_OnActivate(bool active)
{
    static bool s_WasActive = false;
    static DWORD s_FloatingFlags = 0;
    bool const alreadyActive = s_WasActive && active;
    s_WasActive = active;
    if (alreadyActive) return;
    HWND imeWindow = ImmGetDefaultIMEWnd(g_Window);
    if (imeWindow && !active) SendMessageA(imeWindow, WM_IME_CONTROL, IMC_OPENSTATUSWINDOW, 0);
    if (SUCCEEDED(CoInitialize(NULL)))
    {
        ITfLangBarMgr* manager = NULL;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_LangBarMgr, NULL, CLSCTX_INPROC_SERVER, __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager))) && manager)
        {
            if (active)
            {
                DWORD flags;
                if (SUCCEEDED(manager->GetShowFloatingStatus(&flags))) s_FloatingFlags = flags;
                if (!(s_FloatingFlags & TF_SFT_DESKBAND)) manager->ShowFloating(TF_SFT_HIDDEN);
            }
            else if (s_FloatingFlags) manager->ShowFloating(s_FloatingFlags);
            manager->Release();
        }
        CoUninitialize();
    }
    if (imeWindow && active) SendMessageA(imeWindow, WM_IME_CONTROL, IMC_CLOSESTATUSWINDOW, 0);
}
