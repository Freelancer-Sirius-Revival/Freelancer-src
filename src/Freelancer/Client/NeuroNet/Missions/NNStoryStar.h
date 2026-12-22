// The mission log, the banner that shows new objectives and the icon that flies between the banner
// and its button.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#pragma once

// g_StoryStarHistory is the content of the log. g_StoryStarPending are the objectives that wait for
// the banner.

#include "Interface/Controls/ButtonMover.h"
#include "Interface/WinControl.h"

#include "Common/FmtStr.h"

#include <list>
#include <stddef.h>

class CNNTextControl;
class CRichTextWin;

// Appends a string and moves *cursor behind it. A string that is too long is cut off and *cursor is
// then end.
void AppendIDsStringOrWarn(wchar_t** cursor, wchar_t* end, unsigned int ids);

// The value with this tag and index, null for none. The index counts the values of one tag.
FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag);

// Formats fmt for the log. Escape codes are "%<code>[index][v<digit>]" with the codes ! B F G I L M
// R S Z d s; M only counts with includeMission. Returns the length. dest stays as it was when the
// template is empty.
int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission);

// Shows the first pending objective for a few seconds.
class CMissionObjectiveWindow : public CWinControl  // retail: MissionObjectiveWindow
{
public:
    CMissionObjectiveWindow();
    ~CMissionObjectiveWindow() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;

    // The objective is also kept for a repeat, except for IDS_NO_LAST_OBJECTIVE.
    void ShowFrontObjective();

    // Call it when the objective of the banner has been removed from g_StoryStarPending. The banner
    // then ends without removing another one.
    void ForgetObjective() { m_KeepQueue = true; }

private:
    float m_Elapsed;                  // seconds in the current phase
    bool m_Holding;                  // fully visible
    bool m_FadingIn;
    float m_HoldTime;                 // in seconds
    // The end of the banner does not remove the first objective: another window ended the banner, so
    // the objective is shown again, or the objective has already left the queue.
    bool m_KeepQueue;
    CNNTextControl* m_Text;

private:
    CMissionObjectiveWindow(CMissionObjectiveWindow const&) = delete;
    CMissionObjectiveWindow& operator=(CMissionObjectiveWindow const&) = delete;
};

// The window of the mission log. After the death of the player it is forced open: the game pauses
// and buttons to load a game, respawn or leave replace the close button. In single player it can
// switch between objectives and log lines.
class CNNStoryStar : public CWinControl  // retail: NeuroNetStoryStar
{
public:
    CNNStoryStar();
    ~CNNStoryStar() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t param3) override;

    // true for the objectives, false for the log lines. Each page keeps its scroll position.
    void SetMissionMode(bool mission);
    void RebuildHistoryText();
    void LoadAutosave();

private:
    CWinControl* m_CloseButton;
    CRichTextWin* m_HistoryText;
    int m_HistoryShownCount;          // the size of the history when the text was built
    CWinControl* m_LoadAutosaveButton;
    CWinControl* m_LoadSavegameButton;
    CWinControl* m_MainMenuButton;
    CWinControl* m_RespawnButton;
    CWinControl* m_NewPlayerButton;
    CWinControl* m_NewServerButton;
    CWinControl* m_MissionButton;
    CWinControl* m_MissionText;
    CWinControl* m_LogButton;
    CWinControl* m_LogText;
    bool m_MissionMode;
    bool m_SavedCursorDrawFlag;
    int m_MissionScrollY;
    int m_LogScrollY;
    int m_PendingScrollY;             // set by the next Draw, -1 for none
    bool m_PausedGame;

private:
    CNNStoryStar(CNNStoryStar const&) = delete;
    CNNStoryStar& operator=(CNNStoryStar const&) = delete;
};

// The icon flies from the middle of the screen to the mission log button. The window deletes itself
// at the end.
// retail: MissionLogMoveToNNWindow
class CMissionLogMoveToNNWindow : public CWinControl, public CButtonMover
{
public:
    CMissionLogMoveToNNWindow();
    ~CMissionLogMoveToNNWindow() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;

protected:
    CWinControl* m_Icon;

private:
    CMissionLogMoveToNNWindow(CMissionLogMoveToNNWindow const&) = delete;
    CMissionLogMoveToNNWindow& operator=(CMissionLogMoveToNNWindow const&) = delete;
};

// The icon flies out of the button to the middle.
// retail: MissionLogMoveFromNNWindow
class CMissionLogMoveFromNNWindow : public CMissionLogMoveToNNWindow
{
public:
    CMissionLogMoveFromNNWindow();

    bool Create(CWin3D* newParent, void* data) override;
};

// Newest first.
extern std::list<FmtStr> g_StoryStarHistory;
// The next one first.
extern std::list<FmtStr> g_StoryStarPending;
// For StoryStarRequeueLastObjective.
extern FmtStr g_StoryStarLastObjective;
extern bool g_StoryStarHasLastObjective;
// Null while the window is closed.
extern CMissionObjectiveWindow* g_MissionObjectiveWindow;
// Null while the window is closed.
extern CNNStoryStar* g_NNStoryStar;
// Seconds without a banner.
extern float g_StoryStarIdleTime;
// A new rank that was not announced yet, 0 for none.
extern int g_StoryStarRankUp;

void StoryStarSetRankUp(int rank);
void StoryStarForgetLastObjective();
// Shows the last objective again when no other one waits.
void StoryStarRequeueLastObjective();
// Removes the banner and, unless g_NNStoryStarKeepPending is set, the objectives.
void StoryStarReset();
// type is a MISSION_MSG_* value.
void StoryStarOnMissionMessage(FmtStr const* text, int type);
// An objective with the same text as the last one is not added.
void StoryStarPushPending(FmtStr const* text);
// Keeps only the log lines and removes the pending objectives.
void StoryStarPruneHistory();
// An objective with the same text as the newest one is not added.
void StoryStarAddHistory(FmtStr const* text);
// data is the log that the server packed: a MissionLogDataHeader and the texts.
void StoryStarLoadHistory(unsigned char* data, int size);
// Replaces the ids of objects, such as bases and factions, by the ids of their names.
void StoryStarResolveIDs(FmtStr* text);
// Opens the banner when an objective or a new rank waits and no other window is open.
void StoryStarTick();
