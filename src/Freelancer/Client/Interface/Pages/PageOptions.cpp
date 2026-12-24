// CPageOptions.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageOptions.

#include "PageOptions.h"

#include "Interface/UISounds.h"
#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"
#include "MenuNavState.h"

namespace
{
    CPageOptions s_PageOptions;
} // namespace

// Retail: 0x005735d0
CPageOptions::CPageOptions()
    : UIPage::CMasterWin(nullptr)
    , Result(MENU_STATE_NONE)
    , Preferences(nullptr)
    , m_Version(nullptr)
{
}

// Retail: 0x00573710
CPageOptions::~CPageOptions()
{
}

// NN_Preferences has no parent.
// Retail: 0x00573650
bool CPageOptions::Create(CWin3D* newParent, void* /*Payload*/)
{
    UIPage::CMasterWin::Create(newParent, nullptr);
    Result = MENU_STATE_NONE;
    CWin3D* const created =
        WinFactoryCreate("NN_Preferences", "NN_Preferences", nullptr, reinterpret_cast<void*>(1));
    Preferences = created->AsWinControl();
    // The original shows it in the main menu.
    m_Version = CreateMenuVersionText(this);
    return true;
}

// Not in the original, which has nothing to delete here.
void CPageOptions::Destroy()
{
    UIPage::CMasterWin::Destroy();
    delete m_Version;
    m_Version = nullptr;
}

// Retail: 0x005736a0
bool CPageOptions::ProcessMessage(unsigned msg, unsigned command, unsigned /*extra*/)
{
    if (msg != WIN_MSG_COMMAND)
        return msg == WIN_MSG_DOUBLE_CLICK;

    PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
    if (command != OPTIONS_CMD_MAIN_MENU)
        return false;
    Result = MENU_STATE_MAIN_MENU;
    return true;
}

CPageOptions& GetPageOptions()
{
    return s_PageOptions;
}
