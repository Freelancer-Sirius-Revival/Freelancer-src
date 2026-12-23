// CPageAccountSelect: the multiplayer page for the CD key (PAGE_AccountSelect.page).
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageAccountSelect.

#pragma once

#include "Common/RenderDisplayList.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

enum MenuState : int;
class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;

// value of WIN_MSG_COMMAND.
enum AccountSelectCommand
{
    ACCOUNT_CMD_BACK = 0x3e9,
    ACCOUNT_CMD_SELECT_SERVER = 0x3ea
};

// Where the page goes after it has moved out.
enum AccountSelectLeave : int
{
    ACCOUNT_SELECT_LEAVE_BACK = -1,          // to the main menu
    ACCOUNT_SELECT_LEAVE_NONE = 0,
    ACCOUNT_SELECT_LEAVE_SERVER_SELECT = 1,
};

class CPageAccountSelect : public UIPage::CMasterWin  // retail: PageAccountSelect
{
public:
    CPageAccountSelect();
    ~CPageAccountSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned command, unsigned extra) override;
    bool OnEvent(unsigned msgID) override;


    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }

private:
    UIPageDesc m_Desc;
public:
    MenuState Result;              // MENU_STATE_NONE until the page is left
private:
    double m_SlideT;                 // time of the movement, see SLIDE_IN_START
    bool m_Leaving;
    AccountSelectLeave m_LeaveDirection;
    Vector m_BoxHome;                // position of the box at rest
    CUITextEdit* m_AccountID;
    CUITextMsgButton* m_SelectServer;
    CUITextMsgButton* m_Back;
    CUIRichTextWin* m_Explain;
    CWin3D* m_AccountBox;             // "AccountBoxShort"
    RenderDisplayList m_ExplainText;

    // While the page moves, its texts are hidden and nothing has a tool tip.
    void SetMoving(bool moving);
    // slideT is 0 for the positions at rest.
    void PlaceControls(double slideT);
    // Starts the movement out and disables the controls.
    void BeginLeave(AccountSelectLeave direction);
    // Leaves to the server page when the key is valid, otherwise shows an error. Always returns
    // true.
    bool SubmitTypedKey();

    CPageAccountSelect(CPageAccountSelect const&) = delete;
    CPageAccountSelect& operator=(CPageAccountSelect const&) = delete;
};

CPageAccountSelect& GetPageAccountSelect();
