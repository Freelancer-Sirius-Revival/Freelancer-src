// CRichTextEditWin: an editable text. Each character has its own attributes (m_Cells). A change
// rebuilds the content as m_Prefix followed by m_TextDisplay. Keys and characters come as events
// while the window has the input focus (Activate).
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#pragma once

#include "RichDisplay.h"
#include "Interface/EventHandler.h"

#include <memory>
#include <set>
#include <vector>

struct CFLIMEInputBox;

// Applies to typed and to set characters.
enum RichTextCase
{
    RICH_CASE_KEEP = 0,
    RICH_CASE_UPPER = 1,
    RICH_CASE_LOWER = 2
};

struct RichEditCell
{
    wchar_t Ch;
    TextRenderAttributes Attr;
};

class CRichTextEditWin : public CRichTextWin, public CEventHandler  // retail: RichTextEditWin
{
public:
    static constexpr char const* FACTORY_NAME = "RichTextEditWin";

    CRichTextEditWin();
    ~CRichTextEditWin() override;

    void Update() override;
    void Draw() override;
    // The parent gets the event when there is one.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    virtual bool OnKeyDown(HUDCmdRecord const* record);
    virtual bool OnChar(HUDCmdRecord const* record);
    // For derived classes.
    virtual void OnActivated();
    virtual void OnDeactivating();

    // Gets USER_KEY, USER_CHAR and USER_CANCEL.
    bool OnEvent(unsigned msgID) override;

    // In characters, 0 = no limit. A negative value is ignored.
    void SetMaxLength(int maxChars);
    // With a fixed style the whole text has the style of m_FixedStyle.
    void SetFixedStyle(bool fixed);
    // Shows '*' in place of the characters.
    void SetPasswordMode(bool password);
    void SetIMEEnabled(bool enabled);
    void SetEditable(bool newEditable);
    void ClearText();
    // attr null = the current attributes.
    void SetText(wchar_t const* text, TextRenderAttributes const* attr);
    // Copies at most maxChars - 1 characters and a terminator. Returns the number written with the
    // terminator. With maxChars <= 0 writes nothing and returns the length of the text.
    int GetText(wchar_t* buffer, int maxChars);
    // Shows the window and gives it the input focus.
    void Activate();
    void Deactivate(bool hide);
    void SetCaseMode(RichTextCase mode);
    void SetFilterIsAllowList(bool allowList);
    void AddFilterChars(wchar_t const* chars, int count);
    void SetReplacementChar(wchar_t ch);
    void RebuildDisplay();
    // Limits the position to the text and takes the attributes of the character before it.
    void SetCaret(int position);

    RenderDisplayList const& GetPrefix() const { return m_Prefix; }
    RenderDisplayList& GetPrefix() { return m_Prefix; }
    RenderDisplayList const& GetTextDisplay() const { return m_TextDisplay; }
    RenderDisplayList const& GetFixedStyle() const { return m_FixedStyle; }
    RenderDisplayList& GetFixedStyle() { return m_FixedStyle; }

protected:
    int m_Caret;
    bool m_CaretVisible;
    float m_CaretTimer;
    float m_CaretPeriod;
    ColorRGBA8 m_CaretColor;
    float m_CaretHeightScale;
    bool m_Editable;
    std::vector<RichEditCell> m_Cells;
    TextRenderAttributes m_CurrentAttr;
    RenderDisplayList m_Prefix;
    RenderDisplayList m_TextDisplay;
    int m_FormatMask;                     // TEXT_ATTR_... bits that the player can change
    bool m_FixedStyleFlag;
    RenderDisplayList m_FixedStyle;
    bool m_PasswordMode;
    RichTextCase m_CaseMode;
    int m_MaxLength;                      // 0 = no limit
    std::set<wchar_t> m_FilterChars;
    wchar_t m_ReplacementChar;
    bool m_FilterIsAllowList;
    bool m_IMEEnabled;
    std::unique_ptr<CFLIMEInputBox> m_IMEBox;

    void AppendTextRun(int start, int count);
    // position limited to the text.
    int ClampedCellIndex(int position) const;
    // Applies the case and the filter, and inserts the character when the text is not full.
    void InsertTypedChar(unsigned ch);
    // Inserts as much of the clipboard as fits, without control characters.
    void PasteFromClipboard();
    // Copies the whole text; nothing from a password field.
    void CopyToClipboard() const;
    // Ctrl with Left, Right, Backspace and Delete: moves or deletes by a word (letters, digits and
    // '_'). Returns false for other keys.
    bool EditByWord(unsigned key);
    // Start of the word at or before position, and of the next word.
    int PreviousWordStart(int position) const;
    int NextWordStart(int position) const;
    // Deletes [first, last) and puts the caret at first.
    void EraseCells(int first, int last);

private:
    void UpdateIMEBox();
    // Expects the orthographic projection.
    void DrawCaret();
    // Whether Ctrl is held and the player can change these attributes (TEXT_ATTR_...).
    bool AllowsFormatKey(HUDCmdRecord const* record, unsigned attributes) const;
    // Both return false when the key is not allowed.
    bool ToggleAttribute(HUDCmdRecord const* record, unsigned attribute);
    bool StepFontStyle(HUDCmdRecord const* record, int step);

    CRichTextEditWin(CRichTextEditWin const&) = delete;
    CRichTextEditWin& operator=(CRichTextEditWin const&) = delete;
};
