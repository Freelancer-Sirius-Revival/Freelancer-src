// CPageCharacterSelect: the multiplayer character list (PAGE_CharacterSelect.page), a
// UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#pragma once

// MenuNavState::EnterState (MENU_STATE_CHARACTER_SELECT) loads the descriptor, calls
// Create(0, 0) and makes this the active page. MenuNavState::Update watches m_LoadRequested and
// m_IntroBaseLeft and moves to the state in m_Result with m_SelectedCharacter.
// MENU_STATE_MAIN_MENU and MENU_STATE_SERVER_SELECT reset m_CurrentCharacter to g_NoCharacterID.
//
// The rows are CLoginMgr's character roster, sorted with qsort by one of ten column comparators
// (five ascending, five descending); each row keeps a CCharacterRowData (the character's
// CharacterID) as the UIFastTable payload.

#include "Server/CharacterSet.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

enum MenuState : int; // MenuNavState.h
class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// A static CharacterID only its static initializer writes (first byte 0): the "no character"
// value the page compares and resets against.
extern CharacterID g_NoCharacterID;

// The new character's pick: the CreateCharacterInfo IServer's CreateNewCharacter takes, then
// the index of the faction record it came from. Written by CPageCharacterSelect's leave toward
// character creation; CPageCharacterCreate gets its address at static init, shows it and
// writes the typed name into Info.Name.
struct CharacterCreateSelection
{
    CreateCharacterInfo Info;
    int FactionIndex;
};
extern CharacterCreateSelection g_CharacterCreateSelection;

// CPageCharacterSelect::m_LeaveDirection: where the page goes once its leave slide has run.
enum CharacterSelectLeave
{
    CHAR_SELECT_LEAVE_BACK = -2,       // shut the server connection, main menu state
    CHAR_SELECT_LEAVE_MAIN_MENU = -1,
    CHAR_SELECT_LEAVE_NONE = 0,
    CHAR_SELECT_LEAVE_LOAD = 1,        // m_LoadRequested
    CHAR_SELECT_LEAVE_NEW = 2          // the character create page
};

// The button commands CPageCharacterSelect::ProcessMessage receives with WIN_MSG_COMMAND; the
// leave direction each starts is in the comment.
enum CharacterSelectCommand
{
    CHAR_SELECT_CMD_MAIN_MENU = 0x3e9,   // CHAR_SELECT_LEAVE_MAIN_MENU
    CHAR_SELECT_CMD_BACK = 0x3ea,       // CHAR_SELECT_LEAVE_BACK
    CHAR_SELECT_CMD_NEW = 0x3001,       // CHAR_SELECT_LEAVE_NEW
    CHAR_SELECT_CMD_DELETE = 0x3002,    // opens the confirm box
    CHAR_SELECT_CMD_LOAD = 0x3003,      // CHAR_SELECT_LEAVE_LOAD
    CHAR_SELECT_CMD_CONFIRM_NO = 0xf003 // sent to itself when the delete confirm says no
};

enum CharacterSelectColumn : int
{
    CHARACTER_COLUMN_NAME = 0,
    CHARACTER_COLUMN_RANK = 1,
    CHARACTER_COLUMN_MONEY = 2,
    CHARACTER_COLUMN_SHIP = 3,
    CHARACTER_COLUMN_SYSTEM = 4,
    CHARACTER_COLUMN_COUNT = 5,
};


// The multiplayer character list: a sortable table of the roster, the server's details and its
// message of the day.
class CPageCharacterSelect : public UIPage::CMasterWin  // retail: PageCharacterSelect
{
public:
    // A table row's payload: the character's id. Built by FillRow.
    class CCharacterRowData : public CUIFastTableRefCounter
    {
    public:
        explicit CCharacterRowData(CharacterID const& source);
        ~CCharacterRowData() override;

        CharacterID ID;
    };

    CPageCharacterSelect();
    ~CPageCharacterSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    // USER_CANCEL reconnects to the server unless a leave runs.
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    MenuState GetResult() const { return m_Result; }
    void SetCurrentCharacter(CharacterID const& value) { m_CurrentCharacter = value; }
    CharacterID const& GetSelectedCharacter() const { return m_SelectedCharacter; }
    bool GetLoadRequested() const { return m_LoadRequested; }
    void SetIntroBaseLeft(bool value) { m_IntroBaseLeft = value; }

private:
    CharacterID m_CurrentCharacter;
    UIPageDesc m_Desc;                        // MENU_STATE_CHARACTER_SELECT loads it
    MenuState m_Result;                        // the next CIntroFocus state
    CUIFastTable* m_CharacterTable;             // "CharacterTable"
    CUIScroll* m_CharacterScroll;               // "CharacterScroll"
    CUITextMsgButton* m_LoadCharacter;          // "LoadCharacter"
    CUITextMsgButton* m_NewCharacter;           // "NewCharacter"
    CUITextMsgButton* m_DeleteCharacter;        // "DeleteCharacter"
    CUITextMsgButton* m_Back;                   // "Back"
    CUITextMsgButton* m_MainMenu;               // "MainMenu"
    CWin3D* m_CharacterBox;                     // "CharacterBox"
    CWin3D* m_MotdBox;                          // "MOTDBox"
    CWin3D* m_ServerDetailsBox;                 // "ServerDetailsBox"
    CUIRichTextWin* m_Title;                    // "Title"
    CUIRichTextWin* m_ServerDetails;            // "ServerDetails"
    CUIRichTextWin* m_Motd;                     // "MOTD"
    int m_MotdVersion;                         // ChatGetServerMotdVersion at the last copy
    RenderDisplayList m_ColumnHeaders[CHARACTER_COLUMN_COUNT];      // COLUMN_HEADER_IDS
    RenderDisplayList m_TitleText;             // IDS_SELECT_A_CHARACTER, trailing paragraph cut
    RenderDisplayList m_ServerNameText;        // IDS_SERVER_NAME "SERVER NAME"
    RenderDisplayList m_DetailsHeader;         // IDS_SERVER_DESCRIPTION
    // IDS_SERVER_REQUIRES_PASSWORD_CONNECT (the server's Password set)
    RenderDisplayList m_DetailsPassword;
    // IDS_ACCOUNT_CREATION_DISABLED_SERVER (the server's AllowNewPlayers clear)
    RenderDisplayList m_DetailsNoNewPlayers;
    RenderDisplayList m_DetailsRestricted;     // IDS_OTHER_INFORMATION, trailing paragraph cut
    RenderDisplayList m_MotdHeader;            // IDS_SERVER_NEWS, trailing paragraph cut
    // The original has text attributes here that the constructor sets to flags 0 and colour
    // 0x52eaf5; nothing reads them.
    CTextRenderContext::CTextImage* m_UpPip;         // interface\intro\images\uppip.bmp
    CTextRenderContext::CTextImage* m_DownPip;       // interface\intro\images\DownPip.bmp
    unsigned m_SortColumn;
    bool m_Ascending[CHARACTER_COLUMN_COUNT];             // constructor false, Create true
    CharacterID m_SelectedCharacter;
    bool m_CharacterChosen;          // set once the load sequence picked one
    int m_FirstVisible;                        // the scroll value at the last rebuild
    UIFastTableEdges m_Edges;                 // HKCU\...\CharacterTable "Columns"/"Rows"
    Vector m_CharacterBoxHome;               // m_CharacterBox's position after Create
    Vector m_MotdBoxHome;
    Vector m_DetailsBoxHome;
    double m_SlideT;                           // Create -1.0; 0..2 in, 0..-0.9 leaving
    bool m_Leaving;
    CharacterSelectLeave m_LeaveDirection;
    bool m_LoadRequested;            // the MenuNavState::Update poll reads it
    bool m_IntroBaseLeft;            // the MenuNavState::Update poll sets it

private:
    // The table's edges into the registry key
    // HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0\CharacterTable; true when saved.
    bool SaveEdges();
    // The edges SaveEdges saved, or the table's own rows with the default columns.
    void RestoreTableEdges();
    // Content into the cell (row, column) behind a style (the header
    // row: the sort column's, with its sort arrow after the content) and a justification.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content, bool enabled,
                 bool selected);
    // The column captions into row 0, which does not hover.
    void FillHeaderRow();
    // m_ServerDetails shows the current server's name, description and restrictions.
    void ShowServerDetails();
    // The sorted roster into the visible rows, the rest emptied.
    void RebuildTable();
    // One character into the five cells of row and the row payload.
    void FillRow(unsigned row, CharacterSet::CharacterInfo const* character);
    // m_SelectedCharacter becomes the character of the row selected in the table, or none.
    void SelectClickedRow();
    // The server deletes the character of the selected row.
    void DeleteSelectedCharacter();
    // The tool tips of the five buttons, m_ServerDetails and m_Motd off.
    void DisableToolTips();
    // Every cell of row emptied, its payload released.
    void ClearRow(unsigned row);
    // Load and Delete need a selection. New requires room under the account limit.
    void UpdateButtons();
    // m_Motd re-filled when the server's message of the day changed.
    void RefreshMotd();
    // The leave sequence; the caller sets the direction.
    void BeginLeave();
    // One frame of the slide in, and of the slide out.
    void SlideIn();
    void SlideOut();
    // The end of the slide out: everything hidden, then the step m_LeaveDirection asks for.
    void FinishLeave();
    // The five buttons drawn at offset from their places.
    void SetButtonOffset(Vector const& offset);

    CPageCharacterSelect(CPageCharacterSelect const&) = delete;
    CPageCharacterSelect& operator=(CPageCharacterSelect const&) = delete;
};

CPageCharacterSelect& GetPageCharacterSelect();
