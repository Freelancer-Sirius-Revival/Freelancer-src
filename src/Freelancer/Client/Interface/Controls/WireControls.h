// The wire boxes of the NeuroNet: a rectangle of thin lines, also as a button and as a button with
// a text.
//
// Retail: freelancer.exe, the Wire control classes.

#pragma once

#include "RichDisplay.h"
#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

// CWireStaticControl::m_WireState.
enum WireState
{
    WIRE_HOVERED = 0x01,
    WIRE_FOCUSED = 0x02,           // between WIN_NOTIFY_HIGHLIGHT and WIN_NOTIFY_UNHIGHLIGHT
    WIRE_PRESSED = 0x04,
    WIRE_ALWAYS_WHITE = 0x08,
    WIRE_LIT = 0x10,
    WIRE_LIT_WHILE_PRESSED = 0x20,   // yellow while pressed
    WIRE_PULSE_WHILE_HOVERED = 0x40,
    WIRE_DRAW_INACTIVE = 0x80,
};

// CWireStaticControl::m_FlushFlags.
enum WireFlushFlags
{
    WIRE2_FLUSH_BATCHERS = 0x01,    // draw all queued lines at the end of Draw
};

// Edges that are drawn. Init takes 0 as all four.
enum WireEdge
{
    WIRE_EDGE_TOP = 0x01,
    WIRE_EDGE_RIGHT = 0x02,
    WIRE_EDGE_BOTTOM = 0x04,
    WIRE_EDGE_LEFT = 0x08,
    WIRE_EDGE_ALL = 0x0f,
};

// CWireButtonControl::m_ButtonState.
enum WireButtonState
{
    WIRE_BUTTON_CAPTURED = 0x01,
    WIRE_BUTTON_DOUBLE_CLICK = 0x02,
    WIRE_BUTTON_ENABLED = 0x04,
};

class CWireStaticControl : public CWinControl  // retail: WireStaticControl
{
public:
    CWireStaticControl();
    ~CWireStaticControl() override;

    // Always false.
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    void Init(Vector const* newOffset, Vector const* newHalfExtents, bool alwaysWhite,
              bool newNoZEnable, int newToolTipIDs, unsigned newEdgeMask);

    // Sets the edges of a column of boxes so that neighbours share an edge. All elements must be
    // wire controls and not null.
    static void JoinColumn(CWinControl* const* controls, int count);

    Vector const& GetWireCenter() const { return m_WireCenter; }
    unsigned char GetWireState() const { return m_WireState; }
    // Takes WireState bits.
    void ClearWireState(unsigned char flags) { m_WireState = (unsigned char)(m_WireState & ~flags); }
    // Takes WireFlushFlags bits.
    void SetFlushFlags(unsigned char flags) { m_FlushFlags = (unsigned char)(m_FlushFlags | flags); }
    void SetColour(ColorRGBA8 const& colour) { m_Colour = colour; }
    void SetUseColour(bool value) { m_UseColour = value; }
    void SetSoundSlot(int value) { m_SoundSlot = value; }
    void SetEdgeMask(unsigned value) { m_EdgeMask = value; }

protected:
    // Also finds the sound. Null or an empty name changes nothing.
    void StoreSoundName(char const* newSoundName);

    Matrix m_WireOrientation;
    Vector m_WireCenter;
    unsigned char m_WireState;
    unsigned char m_FlushFlags;
    bool m_Blink;
    bool m_BlinkPhase;
    float m_BlinkTimer;
    int m_ToolTipAux;                // command whose key the tool tip shows, 0 = none
    std::string m_SoundName;
    ColorRGBA8 m_Colour;
    bool m_UseColour;
    int m_SoundSlot;
    unsigned m_EdgeMask;

    void UpdateBlink();

private:
    CWireStaticControl(CWireStaticControl const&) = delete;
    CWireStaticControl& operator=(CWireStaticControl const&) = delete;
};

class CWireButtonControl : public CWireStaticControl  // retail: WireButtonControl
{
public:
    CWireButtonControl();
    ~CWireButtonControl() override;

    bool HitTest(Vector const* ray) override;
    void Update() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // Posts the command, if there is one, and sends WIN_NOTIFY_CLICK to the parent.
    virtual void Activate();

    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              bool alwaysWhite, bool newNoZEnable, int newToolTipIDs,
              int newCommandID, unsigned newEdgeMask);

    // Take WireButtonState bits.
    void SetButtonState(unsigned char flags) { m_ButtonState = (unsigned char)(m_ButtonState | flags); }
    void ClearButtonState(unsigned char flags) { m_ButtonState = (unsigned char)(m_ButtonState & ~flags); }
    void AssignButtonState(unsigned char flag, bool on)
    {
        m_ButtonState = (unsigned char)((m_ButtonState & ~flag) | (on ? flag : 0));
    }

private:
    unsigned char m_ButtonState;

protected:
    int m_CommandID;

private:
    CWireButtonControl(CWireButtonControl const&) = delete;
    CWireButtonControl& operator=(CWireButtonControl const&) = delete;
};

class CRichTextWireButtonControl : public CWireButtonControl  // retail: RichTextWireButtonControl
{
public:
    CRichTextWireButtonControl();
    ~CRichTextWireButtonControl() override;

    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              bool alwaysWhite, bool newNoZEnable, int newToolTipIDs,
              unsigned captionIDs, int newCommandID, unsigned newEdgeMask);

    CRichTextWin** GetTextWinRef() const { return m_TextWinRef; }

private:
    CRichTextWin* m_TextWin;
    CRichTextWin** m_TextWinRef;

private:
    CRichTextWireButtonControl(CRichTextWireButtonControl const&) = delete;
    CRichTextWireButtonControl& operator=(CRichTextWireButtonControl const&) = delete;
};
