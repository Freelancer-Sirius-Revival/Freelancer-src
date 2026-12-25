// The rollover: a longer description of the control under the mouse. interface\Rollover.ini gives
// the description for the string id of a tool tip.
//
// Retail: freelancer.exe, class Rollover.

#pragma once

// There is one, created at client start.

#include "TextWin.h"
#include "ToolTipHoverInfo.h"
#include "Interface/WinFactory.h"

#include <map>

class CNNRolloverControl : public CTextWin
{
public:
    CNNRolloverControl();
    ~CNNRolloverControl() override;

    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    // WIN_MSG_HIDE hides the rollover.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;

    void InitRolloverDefaults();

    // Reads map = tool tip id, description id from [RolloverTable].
    void LoadRolloverTable();

    // Once per frame.
    void TickRollover(double deltaSeconds);

    // The control under the mouse; shows its description when the mouse has rested long enough.
    void FeedHover(ToolTipHoverInfo const* info);

    // Shows a description for holdSeconds at the usual place.
    void ShowHover(ToolTipHoverInfo const* info, float holdSeconds);

    // The same at anchorX.
    void ShowHoverAt(ToolTipHoverInfo const* info, float holdSeconds, float anchorX);

    void HideRollover();

    // Decomp-only: at the usual place on the left, not beside the main menu or the options
    // (WidescreenHUDShiftScope.h).
    bool IsAtScreenEdge() const { return m_Anchor.x == m_AnchorXSpace; }

private:
    ToolTipHoverInfo m_Entry;
    std::map<int, int> m_Table;
    float m_HoldSeconds;
    Vector m_Anchor;
    bool m_WasVisible;
    float m_HiddenGrace;
    float m_CursorStillSeconds;
    float m_AnchorXSpace;           // outside the intro menus
    float m_AnchorXIntro;           // in the intro menus
};

class CRolloverFactory : public CWinFactory
{
public:
    explicit CRolloverFactory(char const* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override;
};

// These functions do nothing before the rollover exists.
void NNRolloverTickGlobal(double deltaSeconds);
void NNRolloverFeedHoverGlobal(ToolTipHoverInfo const* info);
void NNRolloverShowHoverGlobal(ToolTipHoverInfo const* info, float holdSeconds);
void NNRolloverShowIDsGlobal(int ids, float holdSeconds);
void NNRolloverShowHoverAtGlobal(ToolTipHoverInfo const* info, float holdSeconds,
                                 float anchorX);
void NNRolloverShowIDsAtGlobal(int ids, float holdSeconds, float anchorX);
void NNRolloverHideGlobal();
void NNRolloverDestroyGlobal();
