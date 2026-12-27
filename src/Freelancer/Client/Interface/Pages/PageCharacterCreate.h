// CPageCharacterCreate: the multiplayer page for a new character (PAGE_CharacterCreate.page), with
// the ship, the pilot and the name.
//
// Retail: freelancer.exe, Client\Interface\CharCreate.cpp.

#pragma once

// CPageCharacterSelect chooses faction, base, ship and pilot, this page adds the name.
// CLoginMgr::CreateNewCharacter sends them.

#include "Common/RenderDisplayList.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Server/IServerTypes.h"

enum MenuState : int;
class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;
class CUIWinDeform;
class CUIWinObject;

// value of WIN_MSG_COMMAND.
enum CharacterCreateCommand
{
    CHAR_CREATE_CMD_BACK = 0x300c,
    CHAR_CREATE_CMD_SELECT_SHIP = 0x300d
};

// Where the page goes after it has moved out.
enum CharacterCreateLeave : int
{
    CHAR_CREATE_LEAVE_BACK = -1,       // to the list of characters
    CHAR_CREATE_LEAVE_NONE = 0,
    CHAR_CREATE_LEAVE_CREATED = 1,     // to the list of characters
    CHAR_CREATE_LEAVE_FAILED = 2,      // to the list of servers
};

class CPageCharacterCreate : public UIPage::CMasterWin
{
public:
    CPageCharacterCreate();
    ~CPageCharacterCreate() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool ProcessMessage(unsigned msg, unsigned command, unsigned extra) override;
    bool OnEvent(unsigned msgID) override;

    // Call it before Load.
    void SetSelection(CreateCharacterInfo const& value) { m_Selection = value; }

    MenuState GetResult() const;
    // Loads the page file and creates the page. False when the file cannot be read.
    bool Load(char const* fullPath);
    bool HasResult() const;

private:
    UIPageDesc m_Desc;
    // MENU_STATE_NONE until the page is left.
    MenuState m_Result;
    CreateCharacterInfo m_Selection;
    RenderDisplayList m_BackText;
    double m_SlideT;                       // time of the movement, see SLIDE_IN_START
    bool m_Leaving;
    CharacterCreateLeave m_LeaveDirection;
    Vector m_DataFrameHome;                // position at rest
    CUIWinObject* m_DataFrame;
    CUIWinDeform* m_BaseCostume;
    CUITextMsgButton* m_Back;
    CUITextMsgButton* m_SelectShip;
    CUITextEdit* m_CharacterName;
    CUIRichTextWin* m_StartingDesc;
    CUIRichTextWin* m_Title;
    CUIRichTextWin* m_NameLabel;
    RenderDisplayList m_NameLabelText;
    RenderDisplayList m_BaseLabelText;
    RenderDisplayList m_ShipLabelText;
    RenderDisplayList m_MoneyLabelText;
    RenderDisplayList m_PackageDescText;
    RenderDisplayList m_TitleText;

private:
    // Fills the texts and dresses the pilot.
    void ShowSelection();
    // Creates the character on the server and leaves the page, unless the name is empty or refused.
    void Confirm();
    // While the page moves, its texts are hidden and nothing has a tool tip.
    void SetMoving(bool moving);
    // slideT is 0 for the positions at rest.
    void PlaceControls(double slideT);
    // Starts the movement out and disables the buttons.
    void BeginLeave(CharacterCreateLeave direction);
    void ReadNameIntoSelection();

    CPageCharacterCreate(CPageCharacterCreate const&) = delete;
    CPageCharacterCreate& operator=(CPageCharacterCreate const&) = delete;
};

CPageCharacterCreate& GetPageCharacterCreate();
