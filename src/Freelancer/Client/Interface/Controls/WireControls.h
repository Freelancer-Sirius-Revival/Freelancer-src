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
#include <vector>

// Edges that are drawn. Init takes 0 as all four.
enum WireEdge
{
    WIRE_EDGE_TOP = 0x01,
    WIRE_EDGE_RIGHT = 0x02,
    WIRE_EDGE_BOTTOM = 0x04,
    WIRE_EDGE_LEFT = 0x08,
    WIRE_EDGE_ALL = 0x0f,
};

class CWireStaticControl : public CWinControl  // retail: WireStaticControl
{
public:
    static constexpr const char* FACTORY_NAME = "WireStaticControl";

    CWireStaticControl();
    ~CWireStaticControl() override;

    // Always false.
    bool HitTest(const Vector* ray) override;
    void SetPosition(const Vector* newPosition) override;
    void SetOrientation(const Matrix* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    void Init(WireControlFlags flags, const Vector* newOffset, const Vector* newHalfExtents,
              int newToolTipIDs, unsigned newEdgeMask);

    // Sets the edges of a column of boxes so that neighbours share an edge. All elements must be
    // wire controls and not null.
    static void JoinColumn(CWinControl* const* controls, int count);

    // The same for a list with one record per row. box is the member of the record that holds the
    // box, for example &NewsRow::Box.
    template <typename RowType, typename BoxType>
    static void JoinColumn(const RowType* rows, int count, BoxType box)
    {
        std::vector<CWinControl*> controls;
        for (int row = 0; row < count; ++row)
            controls.push_back(rows[row].*box);
        JoinColumn(controls.data(), count);
    }

    const Vector& GetWireCenter() const { return m_WireCenter; }
    void SetColour(const ColorRGBA8& colour) { m_Colour = colour; }
    void SetUseColour(bool value) { m_UseColour = value; }
    void SetSoundSlot(int value) { m_SoundSlot = value; }
    void SetEdgeMask(unsigned value) { m_EdgeMask = value; }

    bool PulseWhileHovered;
    bool FlushLines;                 // draw all queued lines at the end of Draw

protected:
    // Also finds the sound. Null or an empty name changes nothing.
    void StoreSoundName(const char* newSoundName);

    Matrix m_WireOrientation;
    Vector m_WireCenter;
    bool m_Hovered;
    bool m_Highlighted;              // see SetHighlighted
    bool m_Pressed;                  // and the mouse is over the box: yellow
    bool m_Lit;
    bool m_AlwaysWhite;
    bool m_DrawInactive;             // draw it in grey when it is not active
    bool m_Blink;
    bool m_BlinkPhase;
    float m_BlinkTimer;
    int m_ToolTipAux;                // command whose key the tool tip shows, 0 = none
    std::string m_SoundName;
    ColorRGBA8 m_Colour;
    bool m_UseColour;
    int m_SoundSlot;
    unsigned m_EdgeMask = WIRE_EDGE_ALL;

    void UpdateBlink();

private:
    CWireStaticControl(const CWireStaticControl&) = delete;
    CWireStaticControl& operator=(const CWireStaticControl&) = delete;
};

class CWireButtonControl : public CWireStaticControl  // retail: WireButtonControl
{
public:
    static constexpr const char* FACTORY_NAME = "WireButtonControl";

    CWireButtonControl();
    ~CWireButtonControl() override;

    bool HitTest(const Vector* ray) override;
    void Update() override;
    void MouseEnter(const Vector* ray) override;
    void MouseLeave(const Vector* ray) override;
    bool MouseEvent(const Win3DMouseEvent* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Posts the command. Without one it sends WIN_NOTIFY_CLICK to the parent.
    virtual void Activate();

    void Init(WireControlFlags flags, const char* newSoundName, const Vector* newOffset,
              const Vector* newHalfExtents, int newToolTipIDs, int newCommandID,
              unsigned newEdgeMask);

    bool Clickable;                  // otherwise it ignores the mouse buttons

private:
    bool m_HoldsMouse;               // pressed
    bool m_DoubleClicked;            // the press was a double click

protected:
    int m_CommandID;

private:
    CWireButtonControl(const CWireButtonControl&) = delete;
    CWireButtonControl& operator=(const CWireButtonControl&) = delete;
};

class CRichTextWireButtonControl : public CWireButtonControl  // retail: RichTextWireButtonControl
{
public:
    static constexpr const char* FACTORY_NAME = "RichTextWireButtonControl";

    CRichTextWireButtonControl();
    ~CRichTextWireButtonControl() override;

    void Init(WireControlFlags flags, const char* newSoundName, const Vector* newOffset,
              const Vector* newHalfExtents, int newToolTipIDs, unsigned captionIDs,
              int newCommandID, unsigned newEdgeMask);

    CRichTextWin** GetTextWinRef() const { return m_TextWinRef; }

private:
    CRichTextWin* m_TextWin;
    CRichTextWin** m_TextWinRef;

private:
    CRichTextWireButtonControl(const CRichTextWireButtonControl&) = delete;
    CRichTextWireButtonControl& operator=(const CRichTextWireButtonControl&) = delete;
};
