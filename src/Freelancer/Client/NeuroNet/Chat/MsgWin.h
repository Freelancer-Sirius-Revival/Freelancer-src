// A window that shows chat messages: the recent ones over the view of space, or the whole history
// in the chat panel.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class MsgWin.

#pragma once

#include "ChatInit.h"
#include "Interface/Controls/RichDisplay.h"

class CMsgWin : public CRichTextWin  // retail: MsgWin
{
public:
    CMsgWin();
    ~CMsgWin() override;

    bool HitTest(const Vector* ray) override;

    // Also posts a notice when the affiliation of the player has changed.
    void Update() override;

    // Draws nothing while the HUD is off.
    void Draw() override;

    void RefreshFromSnapshot();

    void SetSnapshot(ChatDisplaySnapshot* value) { m_Snapshot = value; }

    // Decomp-only: at the usual place on the left, not beside the trade window
    // (WidescreenHUDShiftScope.h).
    bool IsAtScreenEdge() const { return m_AtScreenEdge; }
    void SetAtScreenEdge(bool value) { m_AtScreenEdge = value; }

private:
    ChatDisplaySnapshot* m_Snapshot;
    int m_SnapshotGeneration;
    bool m_AtScreenEdge;

private:
    CMsgWin(const CMsgWin&) = delete;
    CMsgWin& operator=(const CMsgWin&) = delete;
};

// Creates the window with the recent messages.
void ChatCreateMsgWin();
