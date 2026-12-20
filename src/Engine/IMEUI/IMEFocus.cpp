// The IME input-focus manager: the list of registered input boxes, which one has focus, window
// message routing, the default IME appearance and the symbol font.
//
// IMEFocus is a singleton; it forwards keyboard, character and mouse messages to the focused box
// and to the IMEUI_* engine, and can suppress and restore the operating system language bar.
// The class is declared in src/include/IMEUI/IMEUI.h.
//
// Retail: imeui.dll, class IMEFocus.

#include "IMEUI/IMEUI.h"
#include "IMEUIFont.h"
#include "IMEUICore.h"
#include <ctfutb.h>
#include <cstring>
#include <cwchar>

// Variables local to this file.
namespace
{
    IMEFocus* s_IMEFocusSingleton = NULL;
} // namespace
// The symbol font: height, position and draw do nothing; it holds the symbol and its colour for
// StaticDrawFan.
class CSymbolFont : public CImeUiFont_Base
{
public:
    CSymbolFont() : m_Symbol{0}, m_Color(0xffffffff) {}
    void SetHeight(int) override {}
    void SetColor(unsigned color) override { m_Color = color; }
    void SetPosition(int, int) override {}
    void GetTextExtent(const wchar_t*, int* width, int* height) override
    {
        *width = 0;
        *height = 0;
    }
    void Draw(const wchar_t*) override {}
    virtual void SetSymbol(const wchar_t* text)
    {
        wcsncpy(m_Symbol, text, _countof(m_Symbol));
        m_Symbol[_countof(m_Symbol) - 1] = 0;
    }
    const wchar_t* GetSymbol() const { return m_Symbol; }
    unsigned GetColor() const { return m_Color; }

private:
    wchar_t m_Symbol[5];
    unsigned m_Color;
};
// Variables local to this file.
namespace
{
    CSymbolFont s_SymbolFont;
    ImeuiAppearance s_DefaultAppearance;
    bool s_DefaultAppearanceReady = false;
    // LoadAppearanceString's buffers, used in turn.
    constexpr int RESOURCE_STRING_BUFFERS = 4;
    wchar_t s_ResourceStrings[RESOURCE_STRING_BUFFERS][1024];
    int s_ResourceStringIndex = -1;

    // The string resources of imeui.rc that hold the default appearance, one per
    // IMEUIAPPEARANCE field.
    enum AppearanceStringID : unsigned
    {
        APPEARANCE_STRING_SYMBOL_ON_COLOR = 1,
        APPEARANCE_STRING_SYMBOL_OFF_COLOR = 2,
        APPEARANCE_STRING_SYMBOL_BACKGROUND_COLOR = 3,
        APPEARANCE_STRING_SYMBOL_HEIGHT = 4,
        APPEARANCE_STRING_SYMBOL_POSITION = 5,
        APPEARANCE_STRING_SYMBOL_ALPHA = 6,
        APPEARANCE_STRING_CANDIDATE_TEXT_COLOR = 7,
        APPEARANCE_STRING_CANDIDATE_SELECTED_TEXT_COLOR = 8,
        APPEARANCE_STRING_CANDIDATE_COLOR = 9,
        APPEARANCE_STRING_COMPOSITION_INPUT_COLOR = 10,
        APPEARANCE_STRING_COMPOSITION_TARGET_CONVERTED_COLOR = 11,
        APPEARANCE_STRING_COMPOSITION_CONVERTED_COLOR = 12,
        APPEARANCE_STRING_COMPOSITION_TARGET_NOT_CONVERTED_COLOR = 13,
        APPEARANCE_STRING_COMPOSITION_ERROR_COLOR = 14,
        APPEARANCE_STRING_COMPOSITION_ALPHA = 15,
        APPEARANCE_STRING_COMPOSITION_COLOR = 16,
    };
} // namespace

// Destroys the box list when the constructor or destructor does not complete.
struct IMEListConstructionGuard
{
    explicit IMEListConstructionGuard(IMEFocus* owner) : Owner(owner), Complete(false) {}
    ~IMEListConstructionGuard()
    {
        if (Complete)
            return;
        IMEBoxNode* node = Owner->m_ListHead->Next;
        while (node != Owner->m_ListHead)
        {
            IMEBoxNode* next = node->Next;
            node->Prev->Next = next;
            next->Prev = node->Prev;
            delete node;
            --Owner->m_NumBoxes;
            node = next;
        }
        delete Owner->m_ListHead;
        Owner->m_ListHead = nullptr;
        Owner->m_NumBoxes = 0;
    }
    IMEFocus* Owner;
    bool Complete;
};

// Helpers local to this file.
namespace
{
    // Invalid hex characters repeat the preceding digit.
    // Retail: 0x067121e0
    unsigned ParseAppearanceNumber(const wchar_t* text)
    {
        unsigned value = 0;
        if (text == nullptr)
            return value;
        if (text[0] == L'0' && (text[1] == L'x' || text[1] == L'X'))
        {
            text += 2;
            unsigned digit = 0;
            while (*text != 0)
            {
                wchar_t const character = *text++;
                if (character >= L'0' && character <= L'9')
                    digit = character - L'0';
                else if (character >= L'A' && character <= L'F')
                    digit = character - L'A' + 10;
                else if (character >= L'a' && character <= L'f')
                    digit = character - L'a' + 10;
                value = (value << 4) + digit;
            }
        }
        else
        {
            while (*text >= L'0' && *text <= L'9')
                value = value * 10 + (unsigned)(*text++ - L'0');
        }
        return value;
    }

    // The returned string lasts until the fourth subsequent load reuses its buffer.
    const wchar_t* LoadAppearanceString(HMODULE module, unsigned id)
    {
        if (module == nullptr)
            return nullptr;
        if (++s_ResourceStringIndex == RESOURCE_STRING_BUFFERS)
            s_ResourceStringIndex = 0;
        wchar_t* text = s_ResourceStrings[s_ResourceStringIndex];
        if (LoadStringW(module, id, text, 2048) == 0)
            wsprintfW(text, L"%d Not defined", id);
        return text;
    }

    void StaticDrawRect(int x1, int y1, int x2, int y2, DWORD color)
    {
        if (s_IMEFocusSingleton)
            s_IMEFocusSingleton->DrawRect(x1, y1, x2, y2, color);
    }

    // Bridges the g_DrawFan callback of IMEUICore.cpp to the arguments of IMEFocus::DrawTextW.
    void StaticDrawFan(IMEToolbarVertex* layout, unsigned count)
    {
        if (s_IMEFocusSingleton != nullptr)
            s_IMEFocusSingleton->DrawTextW(s_SymbolFont.GetSymbol(), s_SymbolFont.GetColor(), layout, count);
    }

    void StaticSendChar(unsigned character)
    {
        if (s_IMEFocusSingleton != nullptr)
            s_IMEFocusSingleton->OnChar(LOWORD(character));
    }

    void StaticSendKey(unsigned key)
    {
        if (s_IMEFocusSingleton != nullptr)
            s_IMEFocusSingleton->OnKeyDown(key);
    }

    // Suppress and restore the operating-system language bar.
    DWORD s_LangBarStatus = 0;

    // Remember the floating state for RestoreLanguageBar. Leave a docked bar visible.
    // Retail: 0x06712310
    void HideLanguageBar()
    {
        ITfLangBarMgr* manager = nullptr;
        HRESULT const result = CoCreateInstance(CLSID_TF_LangBarMgr, nullptr, CLSCTX_INPROC_SERVER,
            __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager));
        if (FAILED(result) || manager == nullptr)
            return;

        DWORD status;
        if (SUCCEEDED(manager->GetShowFloatingStatus(&status)))
            s_LangBarStatus = status;
        if ((s_LangBarStatus & TF_SFT_DESKBAND) == 0)
            manager->ShowFloating(TF_SFT_HIDDEN);
        manager->Release();
    }

    // Retail: 0x06712380
    void RestoreLanguageBar()
    {
        ITfLangBarMgr* manager = nullptr;
        HRESULT const result = CoCreateInstance(CLSID_TF_LangBarMgr, nullptr, CLSCTX_INPROC_SERVER,
            __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager));
        if (SUCCEEDED(result) && manager != nullptr)
        {
            if (s_LangBarStatus != 0)
                manager->ShowFloating(s_LangBarStatus);
            manager->Release();
        }
    }

    bool CheckAnyIME()
    {
        UINT count = GetKeyboardLayoutList(0, NULL);
        if (count == 0)
            return false;
        HKL* layouts = new HKL[count];
        count = GetKeyboardLayoutList(count, layouts);
        bool hasIME = false;
        for (UINT index = 0; index < count; ++index)
        {
            if (ImmIsIME(layouts[index]))
            {
                hasIME = true;
                break;
            }
        }
        delete[] layouts;
        return hasIME;
    }
} // namespace

// Retail: 0x067112c0
IMEFocus::IMEFocus(HWND window)
{
    m_ListAllocator = (BYTE)reinterpret_cast<UINT_PTR>(window);

    IMEBoxNode* dummy = new IMEBoxNode();
    dummy->Next = dummy;
    dummy->Prev = dummy;
    dummy->Box = NULL;
    m_ListHead = dummy;
    m_NumBoxes = 0;
    IMEListConstructionGuard constructionGuard(this);
    m_ActiveInputBox = NULL;
    Field_0x14 = false;
    m_RevertLevel3Drawing = false;
    m_UIInitOk = false;
    m_IMEAvailable = false;

    g_DrawRect = StaticDrawRect;
    g_DrawFan = StaticDrawFan;
    g_SendChar = StaticSendChar;
    g_SendKey = StaticSendKey;
    s_IMEFocusSingleton = this;

    bool initOk = IMEUI_Initialize(window, false);
    m_IMEAvailable = initOk;
    if (initOk)
        m_IMEAvailable = CheckAnyIME();

    IMEUI_SetSupportLevel(IME_SUPPORT_DRAW_COMPOSITION);
    HideLanguageBar();

    m_UIInitOk = IsWindowUnicode(window) != FALSE;
    RECT rc;
    GetClientRect(window, &rc);
    IMEUI_SetScreenSize(rc.right, rc.bottom);
    constructionGuard.Complete = true;
}

// Copy the list nodes. Both lists refer to the same input boxes.
IMEFocus::IMEFocus(const IMEFocus& other)
{
    m_ListAllocator = other.m_ListAllocator;
    IMEBoxNode* dummy = new IMEBoxNode();
    dummy->Next = dummy;
    dummy->Prev = dummy;
    dummy->Box = NULL;
    m_ListHead = dummy;
    m_NumBoxes = 0;
    for (IMEBoxNode* source = other.m_ListHead->Next; source != other.m_ListHead; source = source->Next)
    {
        IMEBoxNode* node = new IMEBoxNode{dummy, dummy->Prev, source->Box};
        dummy->Prev->Next = node;
        dummy->Prev = node;
        ++m_NumBoxes;
    }
    m_ActiveInputBox = other.m_ActiveInputBox;
    Field_0x14 = other.Field_0x14;
    m_RevertLevel3Drawing = other.m_RevertLevel3Drawing;
    m_UIInitOk = other.m_UIInitOk;
    m_IMEAvailable = other.m_IMEAvailable;

}

// Retail: 0x067111d0
IMEFocus::~IMEFocus() noexcept(false)
{
    IMEListConstructionGuard destructionGuard(this);
    SetFocus(nullptr, false);
    IMEBoxNode* node = m_ListHead->Next;
    while (node != m_ListHead)
    {
        IMEBoxNode* next = node->Next;
        node->Prev->Next = next;
        next->Prev = node->Prev;
        delete node;
        --m_NumBoxes;
        node = next;
    }
    s_IMEFocusSingleton = nullptr;
    RestoreLanguageBar();
    delete m_ListHead;
    m_ListHead = NULL;
    m_NumBoxes = 0;
    destructionGuard.Complete = true;
}

// Reuse existing nodes up to the length of the shorter list.
IMEFocus& IMEFocus::operator=(const IMEFocus& other)
{
    if (this != &other)
    {
        IMEBoxNode* node = m_ListHead->Next;
        IMEBoxNode* source = other.m_ListHead->Next;
        while (node != m_ListHead && source != other.m_ListHead)
        {
            node->Box = source->Box;
            node = node->Next;
            source = source->Next;
        }
        while (node != m_ListHead)
        {
            IMEBoxNode* next = node->Next;
            node->Prev->Next = next;
            next->Prev = node->Prev;
            delete node;
            --m_NumBoxes;
            node = next;
        }
        while (source != other.m_ListHead)
        {
            IMEBoxNode* added = new IMEBoxNode{m_ListHead, m_ListHead->Prev, source->Box};
            m_ListHead->Prev->Next = added;
            m_ListHead->Prev = added;
            ++m_NumBoxes;
            source = source->Next;
        }
    }
    m_ActiveInputBox = other.m_ActiveInputBox;
    Field_0x14 = other.Field_0x14;
    m_RevertLevel3Drawing = other.m_RevertLevel3Drawing;
    m_UIInitOk = other.m_UIInitOk;
    m_IMEAvailable = other.m_IMEAvailable;
    return *this;
}

// Retail: 0x06711650
void IMEFocus::OnSize(HWND window, UINT message, LPARAM messageData)
{
    (void)window;
    (void)message;
    IMEUI_SetScreenSize(LOWORD(messageData), HIWORD(messageData));
}

// Retail: 0x06711690
void IMEFocus::OnSetFocus()
{
    if (m_ActiveInputBox)
        m_ActiveInputBox->OnSetFocus();
}

// Retail: 0x067116a0
void IMEFocus::OnKillFocus()
{
    if (m_ActiveInputBox)
        m_ActiveInputBox->OnKillFocus();
}

// Retail: 0x067116b0
bool IMEFocus::OnLButtonDown(HWND window, UINT message, LPARAM messageData)
{
    (void)window;
    (void)message;
    (void)messageData;
    return false;
}

bool IMEFocus::OnLButtonUp(HWND window, UINT message, LPARAM messageData)
{
    (void)window;
    (void)message;
    (void)messageData;
    return false;
}

bool IMEFocus::OnMouseMove(HWND window, UINT message, LPARAM messageData)
{
    (void)window;
    (void)message;
    (void)messageData;
    return false;
}

// Retail: 0x067116c0
bool IMEFocus::OnChar(UINT character)
{
    if (m_ActiveInputBox)
        return m_ActiveInputBox->HandleWideChar((wchar_t)character);
    return false;
}

// Retail: 0x067116f0
bool IMEFocus::OnKeyDown(UINT key)
{
    if (m_ActiveInputBox)
        return m_ActiveInputBox->HandleKey(key);
    return false;
}

// A forced change sends both focus callbacks even when the box stays the same.
// Retail: 0x067114f0
void IMEFocus::SetFocus(IMEInputBox* inputBox, bool force)
{
    if (!force && m_ActiveInputBox == inputBox)
        return;

    if (m_ActiveInputBox)
        m_ActiveInputBox->OnKillFocus();
    m_ActiveInputBox = inputBox;
    if (m_ActiveInputBox)
        m_ActiveInputBox->OnSetFocus();
}

// Reversed level 3 drawing puts the composition background behind the input boxes.
// Retail: 0x067113d0
void IMEFocus::Draw(void* context)
{
    if (m_RevertLevel3Drawing)
        IMEUI_Render(true, false);
    IMEBoxNode* node = m_ListHead->Next;
    while (node != m_ListHead)
    {
        node->Box->Draw(context);
        node = node->Next;
    }
    IMEUI_Render(!m_RevertLevel3Drawing, true);
}

// Retail: 0x067117d0
const IMEUIAPPEARANCE* IMEFocus::GetDefaultAppearance()
{
    if (s_DefaultAppearanceReady)
        return &s_DefaultAppearance;

    memset(&s_DefaultAppearance, 0, sizeof(s_DefaultAppearance));
    s_DefaultAppearanceReady = true;
    HMODULE module = LoadLibraryW(L"ImeUi.dll");
    if (module == nullptr)
        module = LoadLibraryA("ImeUi.dll");
    s_DefaultAppearance.SymbolFont = &s_SymbolFont;
    s_DefaultAppearance.SymbolOnColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_ON_COLOR));
    s_DefaultAppearance.SymbolOffColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_OFF_COLOR));
    s_DefaultAppearance.SymbolBackgroundColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_BACKGROUND_COLOR));
    s_DefaultAppearance.SymbolHeight = (BYTE)ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_HEIGHT));
    s_DefaultAppearance.SymbolPosition = (BYTE)ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_POSITION));
    s_DefaultAppearance.SymbolAlpha = (BYTE)ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_SYMBOL_ALPHA));
    s_DefaultAppearance.CandidateTextColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_CANDIDATE_TEXT_COLOR));
    s_DefaultAppearance.CandidateSelectedTextColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_CANDIDATE_SELECTED_TEXT_COLOR));
    s_DefaultAppearance.CandidateColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_CANDIDATE_COLOR));
    s_DefaultAppearance.CompositionInputColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_INPUT_COLOR));
    s_DefaultAppearance.CompositionTargetConvertedColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_TARGET_CONVERTED_COLOR));
    s_DefaultAppearance.CompositionConvertedColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_CONVERTED_COLOR));
    s_DefaultAppearance.CompositionTargetNotConvertedColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_TARGET_NOT_CONVERTED_COLOR));
    s_DefaultAppearance.CompositionErrorColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_ERROR_COLOR));
    s_DefaultAppearance.CompositionAlpha = (BYTE)ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_ALPHA));
    s_DefaultAppearance.CompositionColor = ParseAppearanceNumber(LoadAppearanceString(module, APPEARANCE_STRING_COMPOSITION_COLOR));
    return &s_DefaultAppearance;
}

// Retail: 0x067114e0
IMEInputBox* IMEFocus::GetFocus() const
{
    return m_ActiveInputBox;
}

// Retail: 0x06711540
IMEInputBox* IMEFocus::GetInputBox(int index) const
{
    if (index < 0)
        return NULL;
    IMEBoxNode* node = m_ListHead->Next;
    while (node != m_ListHead)
    {
        if (--index < 0)
            return node->Box;
        node = node->Next;
    }
    return NULL;
}

// Retail: 0x06711430
CImeUiFont_Base* IMEFocus::GetSymbolFont()
{
    return &s_SymbolFont;
}

// Retail: 0x06711ee0
bool IMEFocus::HasRevertedLevel3Drawing() const
{
    return m_RevertLevel3Drawing;
}

// Retail: 0x06711460
bool IMEFocus::IgnoreHotKey(const MSG* message) const
{
    return m_NumBoxes != 0 && IMEUI_IgnoreHotKey(message);
}

// Retail: 0x06711ed0
bool IMEFocus::IsIMEAvailable() const
{
    return m_IMEAvailable;
}

// Retail: 0x06711530
int IMEFocus::NumInputBoxes() const
{
    return m_NumBoxes;
}

// Inserts before the list head, at the end of the circular list.
// Retail: 0x06711480
IMEInputBox* IMEFocus::RegisterInputBox(IMEInputBox* inputBox)
{
    if (inputBox == NULL)
        return NULL;
    if (m_ActiveInputBox == NULL)
        SetFocus(inputBox, false);

    IMEBoxNode* head = m_ListHead;
    IMEBoxNode* prev = head->Prev;
    IMEBoxNode* node = new IMEBoxNode();
    node->Next = head;
    node->Prev = prev;
    head->Prev = node;
    prev->Next = node;
    node->Box = inputBox;
    ++m_NumBoxes;
    return inputBox;
}

// Both overloads release focus before unlinking the box. The caller still owns it.
IMEInputBox* IMEFocus::RemoveInputBox(int index)
{
    if (index < 0)
        return NULL;
    IMEBoxNode* head = m_ListHead;
    IMEBoxNode* node = head->Next;
    while (node != head)
    {
        IMEInputBox* box = node->Box;
        if (--index < 0)
        {
            if (m_ActiveInputBox == box)
            {
                if (box != NULL)
                    box->OnKillFocus();
                m_ActiveInputBox = NULL;
            }
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            delete node;
            --m_NumBoxes;
            return box;
        }
        node = node->Next;
    }
    return NULL;
}

IMEInputBox* IMEFocus::RemoveInputBox(IMEInputBox* inputBox)
{
    if (inputBox == NULL || m_ListHead == NULL)
        return NULL;
    IMEBoxNode* head = m_ListHead;
    IMEBoxNode* node = head->Next;
    while (node != head)
    {
        if (node->Box == inputBox)
        {
            if (m_ActiveInputBox == inputBox)
            {
                inputBox->OnKillFocus();
                m_ActiveInputBox = NULL;
            }
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            delete node;
            --m_NumBoxes;
            return inputBox;
        }
        node = node->Next;
    }
    return NULL;
}

// Retail: 0x06711450
void IMEFocus::RevertLevel3Drawing(bool revert)
{
    m_RevertLevel3Drawing = revert;
}

// Retail: 0x06711440
void IMEFocus::SetSupportLevel(int level)
{
    IMEUI_SetSupportLevel((DWORD)level);
}

// With boxes registered, process focus and size changes even when the IME handles the message.
// Retail: 0x06711710
bool IMEFocus::WndProc(HWND window, UINT message, WPARAM messageParam, LPARAM messageData, int* handledResult)
{
    BOOL handled = FALSE;
    int result = 0;
    if (m_NumBoxes != 0)
    {
        result = IMEUI_ProcessMessage(window, message, messageParam, messageData, &handled);
        if (!handled)
            result = 0;
        switch (message)
        {
        case WM_SIZE:
            OnSize(window, (UINT)messageParam, messageData);
            break;
        case WM_ACTIVATE:
            IMEUI_SetActive(LOWORD(messageParam) == WA_INACTIVE);
            break;
        case WM_SETFOCUS:
            OnSetFocus();
            break;
        case WM_KILLFOCUS:
            OnKillFocus();
            break;
        }
    }
    *handledResult = result;
    return handled != FALSE;
}

// Retail: 0x067111c0
IMEFocus* IMEFocus::GetSingleton()
{
    return s_IMEFocusSingleton;
}
