// CRichTextEditWin: the caret, the keys, the clipboard and the input method.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#include "RichTextEditWin.h"

#include "Common/Graphics/OpenGL.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Interface/FLIMEInputBox.h"
#include "Interface/WinFactory.h"

#include <algorithm>
#include <string.h>
#include <windows.h>
#include <wctype.h>

namespace
{
    // Control, and the bit above it, which is never set.
    constexpr unsigned CONTROL_MODIFIER_MASK = 0xc;
    // The caret is shorter by this at the top and at the bottom.
    float const CARET_INSET_PIXELS = 2.0f;
    // How long the caret is shown, then hidden.
    float const CARET_BLINK_SECONDS = 0.5f;
    // For a text without a maximum length.
    int const IME_DEFAULT_INPUT_CHARS = 0x50;
    // One step of the font index in TEXT_ATTR_FONT_MASK.
    unsigned const FONT_STYLE_STEP = 8;
    unsigned int const TRA_MASK_ALL = 0xffffffff;

    TextRenderAttributes const RICH_EDIT_DEFAULT_ATTR = {0xffffff00};
} // namespace

// Retail: 0x0057b8d0
CRichTextEditWin::CRichTextEditWin()
    : m_Caret(0)
    , m_CaretVisible(true)
    , m_CaretTimer(CARET_BLINK_SECONDS)
    , m_CaretPeriod(CARET_BLINK_SECONDS)
    , m_CaretHeightScale(1.0f)
    , m_Editable(true)
    , m_CurrentAttr(RICH_EDIT_DEFAULT_ATTR)
    , m_FormatMask(-1)
    , m_FixedStyleFlag(false)
    , m_PasswordMode(false)
    , m_CaseMode(RICH_CASE_KEEP)
    , m_MaxLength(0)
    , m_ReplacementChar(L'_')
    , m_FilterIsAllowList(false)
    , m_IMEEnabled(true)
{
    m_CaretColor = {0xff, 0xff, 0xff, 0xff};

    if (IMEFocus::GetSingleton() != nullptr)
        m_IMEBox = std::make_unique<CFLIMEInputBox>(this);
}

// Retail: 0x0057bbf0
CRichTextEditWin::~CRichTextEditWin()
{
}

// Retail: 0x0057c360
void CRichTextEditWin::Update()
{
    m_Content.Update((float)GetClientFrameTimeCapped());
    FeedToolTipIfHovered();
    CWin3D::Update();

    m_CaretTimer -= (float)GetClientFrameTimeCapped();
    if (m_CaretTimer > 0.0f)
        return;
    m_CaretVisible = !m_CaretVisible;
    while (m_CaretTimer < 0.0f)
        m_CaretTimer += m_CaretPeriod;
}

// Retail: 0x0057c440
void CRichTextEditWin::Draw()
{
    CBaseRichTextWin::Draw();

    if (m_IMEBox != nullptr)
        UpdateIMEBox();

    if (!HasFlag(WIN3D_VISIBLE))
        return;
    if (HUDGetInputFocus() != this)
        return;
    if (!m_CaretVisible)
        return;

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_BLEND);
    Win3DPushProjection();
    Win3DSetOrtho2D();

    DrawCaret();

    Win3DPopProjection();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}

void CRichTextEditWin::UpdateIMEBox()
{
    RECT rect;
    rect.left = m_ScreenRect[0];
    rect.top = m_ScreenRect[1];
    rect.right = m_ScreenRect[2];
    rect.bottom = m_ScreenRect[3];
    int bufferSize = m_MaxLength;
    if (bufferSize <= 0)
        bufferSize = IME_DEFAULT_INPUT_CHARS;
    m_IMEBox->SetInputBufferSize((DWORD)bufferSize);
    m_IMEBox->Resize(&rect);
}

void CRichTextEditWin::DrawCaret()
{
    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    float posH = 0.0f;
    float posV = 0.0f;
    float caretHeight = 0.0f;
    int const index = m_Prefix.GetElementCount() + m_Caret;
    if (!m_LayoutList.GetElementPos(m_Trc, index, posH, posV, caretHeight))
        return;

    int scrollX = 0;
    int scrollY = 0;
    GetScrollOrigin(&scrollX, &scrollY);
    posH -= scrollX;
    caretHeight = caretHeight * m_CaretHeightScale - CARET_INSET_PIXELS * 2.0f;
    posV += CARET_INSET_PIXELS - scrollY;

    if (posH < 0.0f || posH >= m_PixelWidth || posV >= m_PixelHeight || posV <= -caretHeight)
        return;

    if (posV < 0.0f)
    {
        caretHeight += posV;
        posV = 0.0f;
    }
    caretHeight = std::min<float>(caretHeight, m_PixelHeight - posV);

    posH += m_ScreenRect[0];
    posV += m_ScreenRect[1];

    Win3DColor4Ubv(m_CaretColor);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DBegin(WIN3D_LINES);
    Win3DVertex3f(posH, posV, 0.0f);
    Win3DVertex3f(posH, posV + caretHeight, 0.0f);
    Win3DEnd();
}

// Retail: 0x0057d1d0
bool CRichTextEditWin::MouseEvent(Win3DMouseEvent const* event)
{
    CWin3D* const up = m_Parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return CWinControl::MouseEvent(event);
}

// Retail: 0x0057c330
void CRichTextEditWin::CreateSized(CWin3D* newParent, float width, float height)
{
    Create(newParent, nullptr);
    m_NormWidth = width;
    m_NormHeight = height;
}

bool CRichTextEditWin::AllowsFormatKey(HUDCmdRecord const* record, unsigned attributes) const
{
    return !m_FixedStyleFlag && (m_FormatMask & attributes) != 0 &&
           (record->Modifiers & CONTROL_MODIFIER_MASK) != 0;
}

bool CRichTextEditWin::ToggleAttribute(HUDCmdRecord const* record, unsigned attribute)
{
    if (!AllowsFormatKey(record, attribute))
        return false;
    m_CurrentAttr.Packed ^= attribute;
    return true;
}

// The first and the last font style stay.
bool CRichTextEditWin::StepFontStyle(HUDCmdRecord const* record, int step)
{
    if (!AllowsFormatKey(record, TEXT_ATTR_FONT_MASK))
        return false;
    int const style = (int)((m_CurrentAttr.Packed & TEXT_ATTR_FONT_MASK) / FONT_STYLE_STEP);
    int const styleMax = (int)(TEXT_ATTR_FONT_MASK / FONT_STYLE_STEP);
    unsigned const newStyle = (unsigned)std::clamp(style + step, 0, styleMax);
    m_CurrentAttr.Packed =
        (m_CurrentAttr.Packed & ~(unsigned)TEXT_ATTR_FONT_MASK) | newStyle * FONT_STYLE_STEP;
    return true;
}

// Enter and Escape reach the input method first, then the parent.
// Retail: 0x0057c9b0
bool CRichTextEditWin::OnKeyDown(HUDCmdRecord const* record)
{
    if (!HasFlag(WIN3D_ACTIVE))
        return false;

    if (!record->KeyDown)
        return false;

    unsigned const key = record->Key;
    if ((record->Modifiers & CONTROL_MODIFIER_MASK) != 0 && m_IMEBox == nullptr &&
        EditByWord(key))
        return true;

    bool result = true;
    switch (key)
    {
    case VK_BACK:
        if (m_Caret > 0)
        {
            SetCaret(m_Caret - 1);
            int const at = ClampedCellIndex(m_Caret);
            m_Cells.erase(m_Cells.begin() + at);
            RebuildDisplay();
        }
        break;
    case VK_TAB:
    case VK_INSERT:
        // Not used by the text, so that the parent can use them.
        if (m_IMEBox != nullptr)
            return false;
        result = false;
        break;
    case VK_RETURN:
        if (m_IMEBox != nullptr)
            m_IMEBox->HandleKey(key);
        if (m_Parent != nullptr)
            m_Parent->ProcessMessage(WIN_MSG_ENTER, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
        return true;
    case VK_ESCAPE:
        if (m_IMEBox != nullptr)
            m_IMEBox->HandleKey(key);
        if (m_Parent != nullptr)
            m_Parent->ProcessMessage(WIN_MSG_ESCAPE, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
        return true;
    case VK_END:
        if (m_IMEBox != nullptr)
            return false;
        SetCaret((int)m_Cells.size());
        break;
    case VK_HOME:
        if (m_IMEBox != nullptr)
            return false;
        SetCaret(0);
        break;
    case VK_LEFT:
        if (m_IMEBox != nullptr)
            return false;
        SetCaret(m_Caret - 1);
        break;
    case VK_RIGHT:
        if (m_IMEBox != nullptr)
            return false;
        SetCaret(m_Caret + 1);
        break;
    case VK_DELETE:
        if (!m_Cells.empty())
        {
            int const at = ClampedCellIndex(m_Caret);
            if (at != (int)m_Cells.size())
            {
                m_Cells.erase(m_Cells.begin() + at);
                SetCaret(m_Caret);
                RebuildDisplay();
            }
        }
        break;
    case 'B':
        result = ToggleAttribute(record, TEXT_ATTR_BOLD);
        break;
    case 'I':
        result = ToggleAttribute(record, TEXT_ATTR_ITALIC);
        break;
    case 'U':
        result = ToggleAttribute(record, TEXT_ATTR_UNDERLINE);
        break;
    case VK_ADD:
        result = StepFontStyle(record, 1);
        break;
    case VK_SUBTRACT:
        result = StepFontStyle(record, -1);
        break;
    default:
        // Copying and pasting leave the key to others too.
        if ((record->Modifiers & CONTROL_MODIFIER_MASK) != 0)
        {
            if (key == 'C')
                CopyToClipboard();
            else if (key == 'V')
                PasteFromClipboard();
        }
        result = false;
        break;
    }

    if (m_IMEBox != nullptr)
        m_IMEBox->HandleKey(record->Key);
    return result;
}

// Control characters are taken but not inserted. The input method also gets a character that did
// not fit.
// Retail: 0x0057ceb0
bool CRichTextEditWin::OnChar(HUDCmdRecord const* record)
{
    if (!HasFlag(WIN3D_ACTIVE))
        return false;

    unsigned ch = (unsigned short)record->WParam;
    if (iswcntrl((wint_t)ch))
        return true;

    InsertTypedChar(ch);

    if (m_IMEBox != nullptr)
        m_IMEBox->HandleMultiByteChar((char)(ch & 0xff));
    return true;
}

namespace
{
    bool IsWordChar(wchar_t ch)
    {
        return iswalnum((wint_t)ch) != 0 || ch == L'_';
    }
} // namespace

int CRichTextEditWin::PreviousWordStart(int position) const
{
    while (position > 0 && !IsWordChar(m_Cells[position - 1].Ch))
        --position;
    while (position > 0 && IsWordChar(m_Cells[position - 1].Ch))
        --position;
    return position;
}

int CRichTextEditWin::NextWordStart(int position) const
{
    int const count = (int)m_Cells.size();
    while (position < count && IsWordChar(m_Cells[position].Ch))
        ++position;
    while (position < count && !IsWordChar(m_Cells[position].Ch))
        ++position;
    return position;
}

void CRichTextEditWin::EraseCells(int first, int last)
{
    if (first < last)
        m_Cells.erase(m_Cells.begin() + first, m_Cells.begin() + last);
    SetCaret(first);
    RebuildDisplay();
}

bool CRichTextEditWin::EditByWord(unsigned key)
{
    int const caret = ClampedCellIndex(m_Caret);
    switch (key)
    {
    case VK_LEFT:
        SetCaret(PreviousWordStart(caret));
        return true;
    case VK_RIGHT:
        SetCaret(NextWordStart(caret));
        return true;
    case VK_BACK:
        EraseCells(PreviousWordStart(caret), caret);
        return true;
    case VK_DELETE:
        EraseCells(caret, NextWordStart(caret));
        return true;
    default:
        return false;
    }
}

void CRichTextEditWin::InsertTypedChar(unsigned ch)
{
    if (m_CaseMode == RICH_CASE_UPPER)
        ch = towupper((wint_t)ch);
    else if (m_CaseMode == RICH_CASE_LOWER)
        ch = towlower((wint_t)ch);

    // An allow list replaces the characters it does not hold, a deny list those it does.
    wchar_t const lookup = (wchar_t)(ch & 0xffff);
    bool const inSet = m_FilterChars.find(lookup) != m_FilterChars.end();
    if (m_FilterIsAllowList ? !inSet : inSet)
        ch = (ch & 0xffff0000) | (unsigned short)m_ReplacementChar;

    if (m_MaxLength == 0 || (unsigned)m_Cells.size() < (unsigned)m_MaxLength)
    {
        RichEditCell cell;
        cell.Ch = (wchar_t)(ch & 0xffff);
        cell.Attr = m_CurrentAttr;
        int const at = ClampedCellIndex(m_Caret);
        m_Cells.insert(m_Cells.begin() + at, cell);
        SetCaret(m_Caret + 1);
        RebuildDisplay();
    }
}

void CRichTextEditWin::PasteFromClipboard()
{
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(nullptr))
        return;
    HANDLE const data = GetClipboardData(CF_UNICODETEXT);
    wchar_t const* const text = data != nullptr ? static_cast<wchar_t const*>(GlobalLock(data)) : nullptr;
    if (text != nullptr)
    {
        for (int index = 0; text[index] != L'\0'; ++index)
        {
            if (m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength)
                break;
            unsigned const ch = (unsigned short)text[index];
            if (!iswcntrl((wint_t)ch))
                InsertTypedChar(ch);
        }
        GlobalUnlock(data);
    }
    CloseClipboard();
}

void CRichTextEditWin::CopyToClipboard() const
{
    if (m_PasswordMode || m_Cells.empty() || !OpenClipboard(nullptr))
        return;
    size_t const length = m_Cells.size();
    HGLOBAL const data = EmptyClipboard() ? GlobalAlloc(GMEM_MOVEABLE, (length + 1) * sizeof(wchar_t)) : nullptr;
    wchar_t* const text = data != nullptr ? static_cast<wchar_t*>(GlobalLock(data)) : nullptr;
    if (text != nullptr)
    {
        for (size_t index = 0; index < length; ++index)
            text[index] = m_Cells[index].Ch;
        text[length] = L'\0';
        GlobalUnlock(data);
        // The clipboard owns the memory after a successful call.
        if (SetClipboardData(CF_UNICODETEXT, data) == nullptr)
            GlobalFree(data);
    }
    else if (data != nullptr)
    {
        GlobalFree(data);
    }
    CloseClipboard();
}

// Retail: 0x00401e90
void CRichTextEditWin::OnActivated()
{
}

// Retail: 0x00401e90
void CRichTextEditWin::OnDeactivating()
{
}

// Retail: 0x0057c930
bool CRichTextEditWin::OnEvent(unsigned msgID)
{
    if (msgID == USER_KEY)
        return OnKeyDown(HUDCommandRecord());
    if (msgID == USER_CHAR)
        return OnChar(HUDCommandRecord());
    if (msgID == USER_CANCEL)
    {
        // USER_CANCEL from the keyboard is posted again, for the windows behind this one.
        if (HUDCommandRecord()->WindowMessage != 0)
        {
            HUDPostCommand(USER_CANCEL, false);
            return true;
        }
    }
    return false;
}

// Retail: 0x0057bdb0
void CRichTextEditWin::SetMaxLength(int maxChars)
{
    if (maxChars >= 0)
        m_MaxLength = maxChars;
}

// Retail: 0x0057bdd0
void CRichTextEditWin::SetFixedStyle(bool fixed)
{
    bool const changed = fixed != m_FixedStyleFlag;
    m_FixedStyleFlag = fixed;
    if (changed)
        RebuildDisplay();
}

// Retail: 0x0057be00
void CRichTextEditWin::SetPasswordMode(bool password)
{
    bool const changed = password != m_PasswordMode;
    m_PasswordMode = password;
    if (changed)
        RebuildDisplay();
}

// Creating the input box clears the text.
// Retail: 0x0057be30
void CRichTextEditWin::SetIMEEnabled(bool enabled)
{
    m_IMEEnabled = enabled;
    if (enabled)
    {
        // ClearText creates the input box a second time.
        if (m_IMEBox != nullptr)
            return;
        if (IMEFocus::GetSingleton() == nullptr)
            return;
        m_IMEBox = std::make_unique<CFLIMEInputBox>(this);
        ClearText();
        return;
    }
    m_IMEBox.reset();
}

// A read-only window with the input focus also gets USER_CANCEL.
// Retail: 0x0057bfa0
void CRichTextEditWin::SetEditable(bool newEditable)
{
    if (m_Editable == newEditable)
        return;
    m_Editable = newEditable;
    if (HUDGetInputFocus() != this)
        return;
    if (m_Editable)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
}

// Retail: 0x0057bff0
void CRichTextEditWin::ClearText()
{
    // The input box keeps its own copy of the text, so a new one is made.
    m_Cells.clear();
    m_Caret = 0;
    RebuildDisplay();
    if (m_IMEBox != nullptr)
    {
        m_IMEBox.reset();
        m_IMEBox = std::make_unique<CFLIMEInputBox>(this);
    }
}

// Retail: 0x0057c0e0
void CRichTextEditWin::SetText(wchar_t const* text, TextRenderAttributes const* attr)
{
    m_Cells.clear();
    TextRenderAttributes const runAttr = (attr != nullptr) ? *attr : m_CurrentAttr;

    wchar_t const* p = text;
    while (*p != L'\0')
    {
        if (m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength)
            break;
        wchar_t ch;
        if (m_CaseMode == RICH_CASE_KEEP)
            ch = *p;
        else if (m_CaseMode == RICH_CASE_UPPER)
            ch = (wchar_t)towupper((wint_t)(*p));
        else
            ch = (wchar_t)towlower((wint_t)(*p));
        bool const inSet = m_FilterChars.find(ch) != m_FilterChars.end();
        if (m_FilterIsAllowList ? !inSet : inSet)
            ch = m_ReplacementChar;
        RichEditCell cell;
        cell.Ch = ch;
        cell.Attr = runAttr;
        m_Cells.push_back(cell);
        ++p;
    }

    m_Caret = (int)m_Cells.size();
    RebuildDisplay();
}

// Retail: 0x0057c2c0
int CRichTextEditWin::GetText(wchar_t* buffer, int maxChars)
{
    int const count = (int)m_Cells.size();

    if (maxChars <= 0)
        return count;

    int limit = count;
    if (limit > maxChars - 1)
        limit = maxChars - 1;
    int index = 0;
    while (index < limit)
    {
        buffer[index] = m_Cells[index].Ch;
        ++index;
    }
    buffer[index] = L'\0';
    return index + 1;
}

// Notifies the derived class last.
// Retail: 0x0057c750
void CRichTextEditWin::Activate()
{
    ShowAndActivate();
    HUDPushInputFocus(this);
    RegisterEvent(USER_KEY);
    RegisterEvent(USER_CHAR);
    if (m_Editable)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
    if (m_IMEBox != nullptr)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(m_IMEBox.get(), false);
    }
    OnActivated();
}

// Notifies the derived class first.
// Retail: 0x0057c7d0
void CRichTextEditWin::Deactivate(bool hide)
{
    OnDeactivating();
    UnregisterEvent(USER_KEY);
    UnregisterEvent(USER_CHAR);
    UnregisterEvent(USER_CANCEL);
    HUDPopInputFocus(this);
    if (hide)
        HideAndDeactivate();
    if (m_IMEEnabled)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(nullptr, false);
    }
}

// Retail: 0x0057c840
void CRichTextEditWin::SetCaseMode(RichTextCase mode)
{
    m_CaseMode = mode;
}

// Retail: 0x0057c850
void CRichTextEditWin::SetFilterIsAllowList(bool allowList)
{
    m_FilterIsAllowList = allowList;
}

// Retail: 0x0057c860
void CRichTextEditWin::AddFilterChars(wchar_t const* chars, int count)
{
    if (chars == nullptr || count == 0)
        return;
    wchar_t const* p = chars + count;
    int remaining = count;
    do
    {
        --p;
        m_FilterChars.insert(*p);
        --remaining;
    } while (remaining != 0);
}

// Retail: 0x0057c920
void CRichTextEditWin::SetReplacementChar(wchar_t ch)
{
    m_ReplacementChar = ch;
}

// One node per run of characters with the same attributes, or one style for all.
// Retail: 0x0057d330
void CRichTextEditWin::RebuildDisplay()
{
    if (m_Content.GetCount() != 0)
    {
        m_Content.Clear();
        MarkDirty(true, true);
    }

    {
        CRDLRefNode const ref(m_Prefix);
        m_Content.Append(ref);
        MarkDirty(true, true);
    }
    {
        CRDLRefNode const ref(m_TextDisplay);
        m_Content.Append(ref);
        MarkDirty(true, true);
    }

    m_TextDisplay.Clear();
    if (m_Cells.empty())
        return;

    TextRenderAttributes runAttr = m_Cells[0].Attr;
    if (m_FixedStyleFlag)
    {
        CRDLRefNode const ref(m_FixedStyle);
        m_TextDisplay.Append(ref);
    }
    else
    {
        CTRANode const node(runAttr, TRA_MASK_ALL, 0);
        m_TextDisplay.Append(node);
    }

    int start = 0;
    if (!m_FixedStyleFlag)
    {
        int index = 0;
        while ((unsigned)index < (unsigned)m_Cells.size())
        {
            if (m_Cells[index].Attr.Packed != runAttr.Packed)
            {
                AppendTextRun(start, index - start);
                runAttr = m_Cells[index].Attr;
                CTRANode const node(runAttr, TRA_MASK_ALL, 0);
                m_TextDisplay.Append(node);
                start = index;
            }
            ++index;
        }
    }

    if ((unsigned)start < (unsigned)m_Cells.size())
        AppendTextRun(start, (int)m_Cells.size() - start);
}

// Retail: 0x0057d6a0
void CRichTextEditWin::SetCaret(int position)
{
    m_Caret = position;
    if (position < 0)
    {
        m_Caret = 0;
    }
    else if ((unsigned)position > (unsigned)m_Cells.size())
    {
        m_Caret = (int)m_Cells.size();
    }

    if (m_Cells.empty())
        return;
    int const count = (int)m_Cells.size();
    if (m_Caret == count)
        m_CurrentAttr = m_Cells[count - 1].Attr;
    else if (m_Caret > 0)
        m_CurrentAttr = m_Cells[m_Caret - 1].Attr;
    else
        m_CurrentAttr = m_Cells[0].Attr;
}

// Retail: 0x0057d1f0
void CRichTextEditWin::AppendTextRun(int start, int count)
{
    if (count <= 0)
        return;
    std::vector<wchar_t> buffer((size_t)count + 1);
    if (m_PasswordMode)
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = L'*';
            ++index;
        }
    }
    else
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = m_Cells[start + index].Ch;
            ++index;
        }
    }
    buffer[count] = L'\0';
    CTextNode const node(buffer.data(), -1);
    m_TextDisplay.Append(node);
}

int CRichTextEditWin::ClampedCellIndex(int position) const
{
    int const count = (int)m_Cells.size();
    int index = 0;
    int remaining = position;
    while (index != count && remaining > 0)
    {
        ++index;
        --remaining;
    }
    return index;
}

namespace
{
    CWinfactory<CRichTextEditWin> s_RichTextEditWinFactory(CRichTextEditWin::FACTORY_NAME);
} // namespace
