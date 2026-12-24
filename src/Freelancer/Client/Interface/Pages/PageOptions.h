// CPageOptions: the options in the main menu.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageOptions.

#pragma once

// The page only holds the window NN_Preferences and the version line. MenuNavState::Update leaves
// the page when that window closes.

#include "Interface/UIPage/UIPage.h"

enum MenuState : int;
class CWinControl;

// value of WIN_MSG_COMMAND.
enum OptionsCommand
{
    OPTIONS_CMD_MAIN_MENU = 0x300c
};

class CPageOptions : public UIPage::CMasterWin  // retail: PageOptions
{
public:
    CPageOptions();
    ~CPageOptions() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;

    bool ProcessMessage(unsigned msg, unsigned command, unsigned extra) override;

    MenuState Result;
    CWinControl* Preferences;

private:
    CWin3D* m_Version;                   // version line, deleted by Destroy
};

CPageOptions& GetPageOptions();
