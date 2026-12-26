// The tool tip: a short text beside the control under the mouse, after a short delay.
// NNRolloverControl.h has the longer description.
//
// Retail: freelancer.exe, class ToolTip.

#pragma once

// There is one, created at client start. A control under the mouse calls NNToolTipFeedHover in
// every frame.

#include "Common/Fonts/IDsStrings.h"
#include "TextWin.h"
#include "Common/Fonts/FontString.h"
#include "ToolTipHoverInfo.h"
#include "Interface/WinFactory.h"

#include <stddef.h>

class CNNToolTipControl : public CTextWin
{
public:
    CNNToolTipControl();
    ~CNNToolTipControl() override;

    void InitToolTipDefaults();

    bool HitTest(const Vector* ray) override;

    // Starts hidden.
    bool Create(CWin3D* newParent, void* data) override;

    // The control under the mouse in this frame.
    void UpdateFromHover(const ToolTipHoverInfo* info);

    // Sets the text, with the key of the command behind it.
    void ApplyHover(const ToolTipHoverInfo* info);

    // Once per frame. A tool tip that was not fed since the last call disappears.
    void TickToolTip(double deltaSeconds);

    // Hides it until it is fed again.
    void HideNow();

    void Draw() override;

    // Writes the ids, the position, the half extents and Live, nothing else.
    void ReadHover(ToolTipHoverInfo* out) const;

    bool BFedThisFrame() const { return m_FedThisFrame; }

private:
    // Puts it beside the control or the mouse, inside the screen.
    void RepositionAfterCaption(const ToolTipHoverInfo* info);

    // The caption and CommandID are not used.
    ToolTipHoverInfo m_Hover;
    bool m_WasVisible;  // in the last TickToolTip
    // After a click the tool tip stays hidden for the same control.
    bool m_SuppressSameHover;
    bool m_FedThisFrame;
    float m_GraceSeconds;
    float m_CursorStillSeconds;
    float m_DelayThreshold;       // seconds the mouse must rest
    float m_OffsetY;              // in font units, scaled by m_TextScale
    // Decomp-only: the shift of the control's window (WidescreenHUDShiftScope.h).
    float m_WidescreenShift;
};

// These functions do nothing before the tool tip exists.
void NNToolTipTickGlobal(double deltaSeconds);

void NNToolTipHideGlobal();

bool NNToolTipWasFedThisFrame();

// False, and out unchanged, before the tool tip exists.
bool NNToolTipReadHover(ToolTipHoverInfo* out);

CNNToolTipControl* GetNNToolTipSingleton();

class CToolTipFactory : public CWinFactory
{
public:
    explicit CToolTipFactory(const char* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override;
};
