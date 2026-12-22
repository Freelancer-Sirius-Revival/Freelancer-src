// imeui.dll: the input boxes with support for input method editors (IME), which East Asian
// languages need, and the focus manager that draws the IME windows. The game derives its own box
// and focus from IMEInputBox and IMEFocus. Not tested with an installed Chinese, Japanese or Korean
// input method.
//
// Retail: imeui.dll, class IMEFocus.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(IMEUI_EXPORTS)
#define IMEUI_API __declspec(dllexport)
#else
#define IMEUI_API __declspec(dllimport)
#endif

struct IMEInputBox;
class CImeUiFont_Base;
class CImeUiFont;

// The caret, the base input box and the input box with IME support.

class IMEUI_API Caret  // retail: CCaret
{
public:
    Caret(HWND wnd = NULL);
    ~Caret();

    Caret& operator=(const Caret& other);

    void Show(bool show);
    bool SetPos(int x, int y);
    // Advances the blink timer. True when the caret is to be drawn now; false during a composition.
    bool UpdateCaret();
    void SetBlink(bool blink);

public:
    bool Visible;
    DWORD BlinkTimestamp;
    bool CaretState;
    bool Blink;
};

class IMEUI_API CInputBox
{
public:
    CInputBox();
    CInputBox(const CInputBox& other);
    virtual ~CInputBox();

    CInputBox& operator=(const CInputBox& other);

    virtual void OnSetFocus();
    virtual void OnKillFocus();
    virtual void Resize(const RECT* rect);
    virtual bool HandleKey(UINT uKey);
    // The base class accepts every character that is not a control character.
    virtual bool CharFilter(wchar_t ch) const;
    virtual void UpdatedText(const wchar_t* text);

    Caret* GetCaret();
    const RECT* GetRect();
    DWORD GetMarginX() const;
    DWORD GetMarginY() const;
    wchar_t* GetTitle();
    void SetTitle(const wchar_t* title);
    void SetMargins(DWORD marginX, DWORD marginY);
    // size is in characters, without the terminator.
    void SetInputBufferSize(DWORD size);
    bool HandleWideChar(wchar_t ch);
    // A lead byte is kept until the next call completes the character.
    bool HandleMultiByteChar(char ch);
    wchar_t* GetBuffer() const { return m_Buffer; }
    DWORD GetCaretPos() const { return m_CaretPos; }
    bool HasFocus() const { return m_HasFocus; }
    bool IsInsertMode() const { return m_InsertMode; }

protected:
    virtual void ToggleInsertMode();
    // One character, or with headTail to the start or the end.
    virtual bool MoveCaret(bool right, bool headTail);
    virtual bool CalcCaretPos(POINT* point) = 0;
    virtual void RecalcCaretPos();

    void AddChar(wchar_t ch);
    bool DeleteChar();
    void ResetCaret();
    bool MoveCaretLeft(bool headTail);
    bool MoveCaretRight(bool headTail);
    bool MoveCaretHead();
    bool MoveCaretTail();
    // The space from the caret to the end of the buffer, whatever text is there.
    int GetFreeInputBufferSize() const;

private:
    Caret m_Caret;
    RECT m_Bounding;
    int m_CaretPosX;
    int m_CaretPosY;
    wchar_t m_Title[32];
    DWORD m_MarginX;
    DWORD m_MarginY;
    bool m_HasFocus;
    DWORD m_BufferSize;
    wchar_t* m_Buffer;
    DWORD m_CaretPos;
    bool m_InsertMode;
};

struct IMEUI_API IMEInputBox : public CInputBox
{
public:
    IMEInputBox(const LOGFONTA* logFont = NULL);
    IMEInputBox(const IMEInputBox& other);
    virtual ~IMEInputBox();

    IMEInputBox& operator=(const IMEInputBox& other);

    virtual void OnSetFocus() override;
    virtual void OnKillFocus() override;
    virtual void Resize(const RECT* rect) override;

    // context comes from IMEFocus::Draw.
    virtual void Draw(void* context) = 0;
    // Draws text of the IME font.
    virtual void DrawString(int x, int y, unsigned color, const wchar_t* text) = 0;

    HFONT GetHFont();
    const LOGFONTA* GetFont();
    bool IsIMEOn() const;  // retail: IsImeOn
    void SetFont(LOGFONTA* logFont);

protected:
    // retail: ImeShowToolbar
    virtual void IMEShowToolbar(bool show);
    virtual void ToggleInsertMode() override;
    virtual bool CalcCaretPos(POINT* point) override;
    void UpdateAppearance();

private:
    CImeUiFont* m_Font;
};

class CImeUiFont_Base
{
public:
    virtual void SetHeight(int height) = 0;
    virtual void SetColor(unsigned color) = 0;
    virtual void SetPosition(int x, int y) = 0;
    virtual void GetTextExtent(const wchar_t* text, int* width, int* height) = 0;
    virtual void Draw(const wchar_t* text) = 0;
};

// IMEUIAPPEARANCE::SymbolPosition: where the IME symbol is drawn.
enum IMESymbolPosition
{
    IME_SYMBOL_BESIDE_INPUT = 0, // right of the input box, or left of it when the screen edge is too close
    IME_SYMBOL_TOP_LEFT = 1,
    IME_SYMBOL_TOP_RIGHT = 2,
    IME_SYMBOL_BOTTOM_RIGHT = 3,
    IME_SYMBOL_BOTTOM_LEFT = 4,
};

struct IMEUIAPPEARANCE  // retail: _IMEUI_APPEARANCE
{
    unsigned SymbolOnColor;                 // resource 1
    unsigned SymbolOffColor;                // resource 2
    unsigned SymbolBackgroundColor;         // resource 3
    BYTE SymbolHeight;                     // resource 4
    BYTE SymbolAlpha;                      // resource 6
    BYTE SymbolPosition;                   // resource 5
    CImeUiFont_Base* SymbolFont;
    unsigned CandidateTextColor;            // resource 7
    unsigned CandidateSelectedTextColor;    // resource 8
    unsigned CandidateColor;               // resource 9 (candidate font color)
    unsigned CompositionInputColor;         // resource 10
    unsigned CompositionTargetConvertedColor; // resource 11
    unsigned CompositionConvertedColor;     // resource 12
    unsigned CompositionTargetNotConvertedColor; // resource 13
    unsigned CompositionErrorColor;         // resource 14
    BYTE CompositionAlpha;                 // resource 15
    unsigned CompositionColor;              // resource 16 (composition font color)
};
typedef struct IMEUIAPPEARANCE ImeuiAppearance;

// A node of the ring of input boxes in IMEFocus.
struct IMEBoxNode
{
    IMEBoxNode* Next;
    IMEBoxNode* Prev;
    IMEInputBox* Box;
};

// A corner of the IME symbol, a fan of sixteen vertices.
struct IMEToolbarVertex
{
    float x;
    float y;
    float z;
    float Rhw;
    unsigned Color;
};

#pragma pack(push, 4)
// The registered input boxes, the active one, and the drawing of the IME symbol.
struct IMEUI_API IMEFocus
{
public:
    IMEFocus(HWND wnd = NULL);
    IMEFocus(const IMEFocus& other);
    virtual ~IMEFocus() noexcept(false);

    IMEFocus& operator=(const IMEFocus& other);

    virtual void DrawRect(int x1, int y1, int x2, int y2, DWORD color) = 0;
    // Reads x, y and Color of layout. A count above 1 draws underlines.
    virtual void DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex* layout, unsigned count) = 0;

    virtual void OnSize(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual void OnSetFocus();
    virtual void OnKillFocus();
    virtual bool OnLButtonDown(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnLButtonUp(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnMouseMove(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnChar(UINT uChar);
    virtual bool OnKeyDown(UINT uKey);
    // With force, the boxes are notified even when the focus does not change.
    virtual void SetFocus(IMEInputBox* inputBox, bool force = false);

    void Draw(void* context);
    const IMEUIAPPEARANCE* GetDefaultAppearance();
    IMEInputBox* GetFocus() const;
    IMEInputBox* GetInputBox(int index) const;
    CImeUiFont_Base* GetSymbolFont();
    bool HasRevertedLevel3Drawing() const;
    bool IgnoreHotKey(const MSG* msg) const;
    bool IsIMEAvailable() const;  // retail: IsImeAvailable
    int NumInputBoxes() const;
    // The first box gets the focus.
    IMEInputBox* RegisterInputBox(IMEInputBox* inputBox);
    // The caller owns the returned box. The active box loses the focus.
    IMEInputBox* RemoveInputBox(int index);
    IMEInputBox* RemoveInputBox(IMEInputBox* inputBox);
    void RevertLevel3Drawing(bool revert);
    void SetSupportLevel(int nLevel);
    // True when the IME handled the message; handledResult is then the result for Windows.
    bool WndProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam, int* handledResult);

    static IMEFocus* GetSingleton();

private:
    friend struct IMEListConstructionGuard;

    IMEBoxNode* m_ListHead;
    int m_NumBoxes;
    IMEInputBox* m_ActiveInputBox;
    bool m_RevertLevel3Drawing;
    bool m_UIInitOk;
    bool m_IMEAvailable;
};
#pragma pack(pop)

static_assert(sizeof(void*) == 4, "IMEFocus is 32-bit");
