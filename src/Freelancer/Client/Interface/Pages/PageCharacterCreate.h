// CPageCharacterCreate: the multiplayer page for a new character (PAGE_CharacterCreate.page), with
// the ship, the pilot and the name.
//
// Retail: freelancer.exe, Client\Interface\CharCreate.cpp.

#pragma once

// Shows and completes g_CharacterCreateSelection, which CPageCharacterSelect fills.
// CLoginMgr::CreateNewCharacter sends it.

#include "Common/RenderDisplayList.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

enum MenuState : int;
struct CreateCharacterInfo;
class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;
class CUIWinDeform;
class CUIWinObject;

// param2 of WIN_MSG_COMMAND.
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
    CHAR_CREATE_LEAVE_NAME_IN_USE = 3, // not used
};

class CPageCharacterCreate : public UIPage::CMasterWin
{
public:
    // newSelection must outlive the page.
    explicit CPageCharacterCreate(CreateCharacterInfo* newSelection);
    ~CPageCharacterCreate() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool ProcessMessage(unsigned msg, unsigned command, unsigned param3) override;
    bool OnEvent(unsigned msgID) override;

    MenuState GetResult() const;
    // Loads the page file and creates the page. False when the file cannot be read.
    bool Load(char const* fullPath);
    bool HasResult() const;

private:
    UIPageDesc m_Desc;
    // MENU_STATE_NONE until the page is left.
    MenuState m_Result;
    CreateCharacterInfo* m_Selection;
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
    // Fills the texts; withCostume also dresses the pilot.
    void ShowSelection(bool withCostume);
    // Creates the character on the server and leaves the page, unless the name is empty or refused.
    void Confirm();
    void BeginLeave();
    void ReadNameIntoSelection();

    CPageCharacterCreate(CPageCharacterCreate const&) = delete;
    CPageCharacterCreate& operator=(CPageCharacterCreate const&) = delete;
};

CPageCharacterCreate& GetPageCharacterCreate();
