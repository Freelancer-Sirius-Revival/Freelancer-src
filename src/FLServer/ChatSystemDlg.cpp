// The "Star System Chat" dialog: sends typed text as system chat and shows the system's chat.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#include "StdAfx.h"
#include "ChatSystemDlg.h"
#include "RichEditText.h"
#include "StarSystemList.h"
#include "FLServerApp.h"
#include "Server/IServerImpl.h"

#include <map>

// Helpers local to this file.
namespace
{
    std::map<StarSystemID, CChatSystemDlg*> s_ChatSystemDialogs;

    // The target of every message of this dialog.
    const ChatID CHAT_ID_SYSTEM(ChatAddress::SYSTEM);

    const int TITLE_CHARS = 0x400;

    // m_SystemID before SetSystemID.
    const StarSystemID NO_CHAT_SYSTEM = (StarSystemID)0xffffffff;
} // namespace

// Retail: 0x004161d0
CChatSystemDlg::CChatSystemDlg(CWnd* parent)
    : CDialog(IDD, parent)
    , m_SystemID(NO_CHAT_SYSTEM)
{
}

// Retail: 0x00416290
CChatSystemDlg::~CChatSystemDlg()
{
    if (m_SystemID != NO_CHAT_SYSTEM)
    {
        s_ChatSystemDialogs.erase(m_SystemID);
    }
}

// Retail: 0x00416420
void CChatSystemDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
    DDX_Control(dx, CONTROL_LOG, m_LogEdit);
    DDX_Control(dx, CONTROL_TITLE, m_TitleEdit);
}

BEGIN_MESSAGE_MAP(CChatSystemDlg, CDialog)
    ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CChatSystemDlg::OnMsgFilterInput)
    ON_BN_CLICKED(CONTROL_CLOSE, &CChatSystemDlg::OnCloseButton)
END_MESSAGE_MAP()

// Retail: 0x00416620
CChatSystemDlg* CChatSystemDlg::FindBySystem(StarSystemID systemID)
{
    std::map<StarSystemID, CChatSystemDlg*>::iterator it = s_ChatSystemDialogs.find(systemID);
    if (it == s_ChatSystemDialogs.end())
    {
        return nullptr;
    }
    return it->second;
}

// Retail: 0x00416480
BOOL CChatSystemDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    InitChatInput(m_InputEdit);
    s_ChatSystemDialogs[m_SystemID] = this;
    wchar_t title[TITLE_CHARS];
    GetSystemName(m_SystemID, title, TITLE_CHARS);
    SetRichEditText(m_TitleEdit.m_hWnd, title);
    LockServer();
    g_SystemChatHook = &CChatSystemDlg::OnSystemChat;
    UnlockServer();
    return TRUE;
}

// Enter in the input box must not close the window.
// Retail: 0x00416750
void CChatSystemDlg::OnOK()
{
}

// The window is modeless and owns itself.
// Retail: 0x00416730
void CChatSystemDlg::OnCancel()
{
    DestroyWindow();
    delete this;
}

// Retail: 0x004169e0
void CChatSystemDlg::OnCloseButton()
{
    OnCancel();
}

// Enter in the input box sends the text to the system and clears the box.
// Retail: 0x00416760
void CChatSystemDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
{
    const MSGFILTER* filter = reinterpret_cast<const MSGFILTER*>(header);
    if (filter->wParam != VK_RETURN)
    {
        *result = 0;
        return;
    }

    LockServer();
    ChatInputMessage message;
    if (TakeChatInput(m_InputEdit, ChatStyle::SYSTEM, message))
    {
        const ChatID sender(ChatAddress::CONSOLE);
        g_Server.SubmitChat(sender, message.Size, message.Data, CHAT_ID_SYSTEM, m_SystemID);
    }
    UnlockServer();
    *result = 1;
}

// Called inside IServerImpl::SubmitChat, on the server thread or on the UI thread.
// Retail: 0x00416670
void __cdecl CChatSystemDlg::OnSystemChat(wchar_t* text, StarSystemID systemID)
{
    std::map<StarSystemID, CChatSystemDlg*>::iterator it = s_ChatSystemDialogs.find(systemID);
    if (it == s_ChatSystemDialogs.end() || it->second == nullptr)
    {
        return;
    }
    CChatSystemDlg* dlg = it->second;
    LockServer();
    AppendChatLogLine(dlg->m_LogEdit, text);
    UnlockServer();
}
