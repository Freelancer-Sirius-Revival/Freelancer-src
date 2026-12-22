// CPageCharacterSelect: the multiplayer page with the list of characters
// (PAGE_CharacterSelect.page).
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#pragma once

// The rows are the characters of g_LoginMgr. Each row keeps the id of its character as payload, a
// CCharacterRowData.

#include "Server/CharacterSet.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

enum MenuState : int;
class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// "No character".
extern CharacterID g_NoCharacterID;

// The new character: what the server gets, and the index of its faction. This page fills it before
// CPageCharacterCreate opens, which adds the name.
struct CharacterCreateSelection
{
    CreateCharacterInfo Info;
    int FactionIndex;
};
extern CharacterCreateSelection g_CharacterCreateSelection;

// Where the page goes after it has moved out. The names BACK and MAIN_MENU are swapped here and in
// CharacterSelectCommand: MAIN_MENU goes to MENU_STATE_MULTIPLAYER.
enum CharacterSelectLeave
{
    CHAR_SELECT_LEAVE_BACK = -2,       // disconnects, goes to the main menu
    CHAR_SELECT_LEAVE_MAIN_MENU = -1,
    CHAR_SELECT_LEAVE_NONE = 0,
    CHAR_SELECT_LEAVE_LOAD = 1,        // loads the selected character
    CHAR_SELECT_LEAVE_NEW = 2          // to the page for a new character
};

// param2 of WIN_MSG_COMMAND.
enum CharacterSelectCommand
{
    CHAR_SELECT_CMD_MAIN_MENU = 0x3e9,   // button "Back"
    CHAR_SELECT_CMD_BACK = 0x3ea,       // button "MainMenu"
    CHAR_SELECT_CMD_NEW = 0x3001,
    CHAR_SELECT_CMD_DELETE = 0x3002,    // asks for confirmation first
    CHAR_SELECT_CMD_LOAD = 0x3003,
    CHAR_SELECT_CMD_CONFIRM_NO = 0xf003 // the player does not confirm the deletion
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


class CPageCharacterSelect : public UIPage::CMasterWin  // retail: PageCharacterSelect
{
public:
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
    // USER_CANCEL connects again and goes to the list of servers.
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
    UIPageDesc m_Desc;
    MenuState m_Result;                        // MENU_STATE_NONE until the page is left
    CUIFastTable* m_CharacterTable;
    CUIScroll* m_CharacterScroll;
    CUITextMsgButton* m_LoadCharacter;
    CUITextMsgButton* m_NewCharacter;
    CUITextMsgButton* m_DeleteCharacter;
    CUITextMsgButton* m_Back;
    CUITextMsgButton* m_MainMenu;
    CWin3D* m_CharacterBox;
    CWin3D* m_MotdBox;
    CWin3D* m_ServerDetailsBox;
    CUIRichTextWin* m_Title;
    CUIRichTextWin* m_ServerDetails;
    CUIRichTextWin* m_Motd;
    int m_MotdVersion;                         // of the shown server message
    RenderDisplayList m_ColumnHeaders[CHARACTER_COLUMN_COUNT];
    RenderDisplayList m_TitleText;
    RenderDisplayList m_ServerNameText;
    RenderDisplayList m_DetailsHeader;
    // The server needs a password.
    RenderDisplayList m_DetailsPassword;
    // The server takes no new players.
    RenderDisplayList m_DetailsNoNewPlayers;
    RenderDisplayList m_DetailsRestricted;
    RenderDisplayList m_MotdHeader;
    CTextRenderContext::CTextImage* m_UpPip;         // sort arrow, descending
    CTextRenderContext::CTextImage* m_DownPip;       // sort arrow, ascending
    unsigned m_SortColumn;
    bool m_Ascending[CHARACTER_COLUMN_COUNT];
    CharacterID m_SelectedCharacter;
    bool m_CharacterChosen;          // the selected character is being loaded
    int m_FirstVisible;                        // first shown character of the sorted list
    UIFastTableEdges m_Edges;                 // stored in the registry
    Vector m_CharacterBoxHome;               // position at rest
    Vector m_MotdBoxHome;
    Vector m_DetailsBoxHome;
    double m_SlideT;                           // time of the movement, see SLIDE_IN_START
    bool m_Leaving;
    CharacterSelectLeave m_LeaveDirection;
    bool m_LoadRequested;            // asks MenuNavState::Update to leave the intro base
    bool m_IntroBaseLeft;            // answer to m_LoadRequested

private:
    // Stores the edges in HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0\CharacterTable.
    bool SaveEdges();
    // The stored edges, or the default ones for the columns.
    void RestoreTableEdges();
    // Sets the text of a cell. In row 0, the header, the sorted column gets the arrow.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content, bool enabled,
                 bool selected);
    void FillHeaderRow();
    // Name, description and restrictions of the server.
    void ShowServerDetails();
    // Fills the visible rows with the sorted characters.
    void RebuildTable();
    void FillRow(unsigned row, CharacterSet::CharacterInfo const* character);
    void SelectClickedRow();
    void DeleteSelectedCharacter();
    void DisableToolTips();
    void ClearRow(unsigned row);
    // Load and Delete need a selected character, New a free place in the account.
    void UpdateButtons();
    // Shows the server's message again when it has changed.
    void RefreshMotd();
    // Starts the movement out. The caller sets m_LeaveDirection.
    void BeginLeave();
    void SlideIn();
    void SlideOut();
    void FinishLeave();
    void SetButtonOffset(Vector const& offset);

    CPageCharacterSelect(CPageCharacterSelect const&) = delete;
    CPageCharacterSelect& operator=(CPageCharacterSelect const&) = delete;
};

CPageCharacterSelect& GetPageCharacterSelect();
