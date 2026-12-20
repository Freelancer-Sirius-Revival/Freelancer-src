// The chat overlay uses the recent messages. The history pane uses the same class with the
// full snapshot. Both post affiliation notices for the local player.
//
// ChatCreateMsgWin builds it. The members are defined in MsgWin.cpp.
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

    // Always false: never picked.
    bool HitTest(Vector const* ray) override;

    // Post affiliation notices, expire recent messages and refresh the assigned snapshot.
    void Update() override;

    // Draws nothing while the HUD is hidden. Messages that arrive meanwhile stay in the chat
    // history.
    void Draw() override;

    // ClearContent, one RDLRefNode on the snapshot's display list, remember the
    // generation.
    void RefreshFromSnapshot();

    void SetSnapshot(ChatDisplaySnapshot* value) { m_Snapshot = value; }
    void SetSnapshotGeneration(int value) { m_SnapshotGeneration = value; }

private:
    ChatDisplaySnapshot* m_Snapshot;
    int m_SnapshotGeneration;

private:
    CMsgWin(CMsgWin const&) = delete;
    CMsgWin& operator=(CMsgWin const&) = delete;
};

// With no MsgWin yet and a Recent snapshot: build, place and show the
// MsgWin. Caller: the multiplayer entry of the menu state machine.
void ChatCreateMsgWin();
