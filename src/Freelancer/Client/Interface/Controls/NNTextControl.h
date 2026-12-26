// CNNTextControl, a text in a font of the menus, and CNNEditControl, a text the player can edit.
//
// Retail: freelancer.exe, classes TextControl and EditControl.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Common/Fonts/FontString.h"
#include "Interface/WinControl.h"
#include "Decomp/BitCast.h"

#include <stddef.h>
#include <string>

class CNNTextControl : public CWinControl
{
public:
    static constexpr const char* FACTORY_NAME = "TextControl";

    CNNTextControl();
    ~CNNTextControl() override;

    void Init(const char* styleName, const Vector* position, const char* hardpoint,
              float width, float height, unsigned ids, int justification,
              int textToolTipIDs, bool topLeftAnchor);

    // format is a printf format for the numbers of the text (FontString::SetNumberText).
    void SetNumberText(const char* format);

    void SetFont(IFont* font);

    // With cached, Draw centres the text once and keeps the place; invalidate drops the kept place.
    void SetCachedDraw(bool cached, bool invalidate);

    // An unknown style changes nothing.
    void SetFontByName(const char* styleName);
    void SetWidth(float newWidth);

    void SetPosition(const Vector* newPosition) override;

    // Reads font, offset, hardpoint, width, height, font_scale (ignored), stringID, justification
    // and tooltip from the INIReader in data.
    bool Create(CWin3D* newParent, void* data) override;

    // Only for a text with a tool tip or a clickable one. A hit shows the tool tip and sends
    // WIN_NOTIFY_TEXT_HOVER to the parent.
    bool HitTest(const Vector* ray) override;

    // Only for a clickable text: sends WIN_NOTIFY_CLICK or WIN_NOTIFY_DOUBLE_CLICK to the parent.
    bool MouseEvent(const Win3DMouseEvent* event) override;

    // Does not turn the children, unlike CWinControl.
    void SetOrientation(const Matrix* newOrientation) override;

    // Shows the whole text when it still appears letter by letter.
    void UpdateInactive() override;

    void Update() override;

    virtual void Draw() override;

    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // The characters appear one after the other, msPerCharacter milliseconds apart.
    void SetTypewriter(bool on, int msPerCharacter)
    {
        SetProperty(TEXT_PROP_TYPEWRITER, on, (uintptr_t)msPerCharacter);
    }
    // The widths cut off the text's left and right ends.
    void SetTrim(float left, float right)
    {
        SetProperty(TEXT_PROP_TRIM, BitCast<uintptr_t>(left), BitCast<uintptr_t>(right));
    }

    FontString* GetFontString() const { return m_FontString; }
    void SetFontString(FontString* value) { m_FontString = value; }
    void SetTextColour(const ColorRGBA8& colour) { m_TextColour = colour; }
    bool IsTypewriter() const { return m_Typewriter; }
    void SetHoverPulse(bool value) { m_HoverPulse = value; }
    // Colours of the two phases of a blinking text.
    void SetBlinkColourOn(const ColorRGBA8& colour) { m_BlinkColourOn = colour; }
    void SetBlinkColourOff(const ColorRGBA8& colour) { m_BlinkColourOff = colour; }

    // Limit of the word wrap; at most 0x400 lines.
    void SetMaxLines(int value) { m_FontString->SetMaxLines(value); }

protected:
    // Unlike TEXT_PROP_SET_TEXT, leaves the text of the typewriter and the cursor flag of an edit
    // control.
    void StoreText(const wchar_t* text);

private:
    // "IDS?" for a missing string, an empty text for 0.
    void StoreTextIDs(unsigned ids);
    void AdvanceTypewriter();
    // Stops the typing sound when no other text is being typed, and shows the whole text.
    void EndTyping();
    void UpdateBlink();
    void ShowTypedText();
    void SetDrawColour();

    float m_Width;
    float m_Height;

protected:
    FontString* m_FontString;        // owned

private:
    int m_LineCount;                  // of the last Draw
    int m_TextToolTipIDs;             // 0 = none
    ColorRGBA8 m_TextColour;
    // Width cut off at the left.
    float m_TrimLeft;
    // Width cut off at the right.
    float m_TrimRight;
    bool m_Highlighted;     // drawn in amber
    int m_Justification;              // horizontal FONT_ALIGN_... value
    // Sends clicks to the parent.
    bool m_Clickable;
    bool m_ColourOverride;           // draw in m_OverrideColour
    ColorRGBA8 m_OverrideColour;
    bool m_Typewriter;               // the text appears letter by letter
    // Characters shown so far.
    int m_TypedCount;
    float m_TypeElapsed;              // seconds since the last character
    float m_TypeInterval;             // seconds per character
    std::wstring m_PendingText;       // whole text of the typewriter
    bool m_TopLeftAnchor;   // Offset is the upper left corner of the text, not its middle
    bool m_Blink;
    bool m_BlinkPhase;
    float m_BlinkElapsed;
    bool m_HoverPulse;      // a clickable text pulses under the mouse
    ColorRGBA8 m_BlinkColourOn;
    ColorRGBA8 m_BlinkColourOff;
    bool m_Typing;          // this text counts for the shared typing sound
    float m_CachedX = 0.0f;
    float m_CachedY = 0.0f;
    bool m_CachedPlacementValid;
    bool m_UseCachedPlacement;
    unsigned m_CachedSurfaceWidth = 0; // g_RenderSurfaceWidth for m_CachedX
    bool m_InCaptureList;   // holds the mouse
};

// A text the player types into, for example the quantity in the dealer's window. The cursor is a
// '|' at the end of the text that comes and goes every 0.5 s, so a text read from the control can
// end with it. Each change is sent to the parent as WIN_NOTIFY_EDIT_CHANGED.
class CNNEditControl : public CNNTextControl
{
public:
    static constexpr const char* FACTORY_NAME = "EditControl";

    CNNEditControl();

    // Does nothing while the control is not editable.
    void Update() override;
    // Enter, Backspace and characters.
    bool KeyEvent(unsigned key, const unsigned char* modifiers) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    void RemoveCursor();

private:
    float m_CursorTimer;
    bool m_CursorShown; // the text ends with '|'
    int m_MaxLength;              // in characters; <= 0 = no limit
    bool m_Editable;
    bool m_DigitsOnly;

private:
    void EraseLastCharacter();
    // text can be null for an empty text.
    void ReportText(const wchar_t* text);

    CNNEditControl(const CNNEditControl&) = delete;
    CNNEditControl& operator=(const CNNEditControl&) = delete;
};
