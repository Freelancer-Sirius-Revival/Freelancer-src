// The "Chat With Account" dialog: sends typed text to one account's client and shows that
// account's private chat.
//
// Retail: FLServer.exe, class CChatAccountDlg.

#include "StdAfx.h"
#include "ChatAccountDlg.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h"

#include <map>

// Helpers local to this file.
namespace
{
    std::map<CaseInsensitiveWString, CChatAccountDlg*> s_ChatAccountDialogs;

    // The sender of every message of this dialog.
    const ChatID CHAT_ID_CONSOLE(ChatAddress::CONSOLE);
} // namespace

// Retail: 0x00413fd0
CChatAccountDlg::CChatAccountDlg(CWnd* parent)
    : CDialog(IDD, parent)
{
}

// Retail: 0x004140a0
CChatAccountDlg::~CChatAccountDlg()
{
    s_ChatAccountDialogs.erase(m_AccountName);
}

// Retail: 0x004141a0
void CChatAccountDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
    DDX_Control(dx, CONTROL_LOG, m_LogEdit);
    DDX_Control(dx, CONTROL_TITLE, m_TitleEdit);
}

BEGIN_MESSAGE_MAP(CChatAccountDlg, CDialog)
    ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CChatAccountDlg::OnMsgFilterInput)
    ON_BN_CLICKED(CONTROL_CLOSE, &CChatAccountDlg::OnCloseButton)
END_MESSAGE_MAP()

// Retail: 0x004141e0
CChatAccountDlg* CChatAccountDlg::FindByName(CaseInsensitiveWString const& name)
{
    std::map<CaseInsensitiveWString, CChatAccountDlg*>::iterator it =
        s_ChatAccountDialogs.find(name);
    if (it == s_ChatAccountDialogs.end())
    {
        return nullptr;
    }
    return it->second;
}

// Retail: 0x00414510
BOOL CChatAccountDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    InitChatInput(m_InputEdit);
    s_ChatAccountDialogs[m_AccountName] = this;
    SetRichEditText(m_TitleEdit.m_hWnd, m_AccountName.c_str());
    LockServer();
    g_PrivateChatHook = &CChatAccountDlg::OnPrivateChat;
    UnlockServer();
    return TRUE;
}

// Enter in the input box must not close the window.
// Retail: 0x00414680
void CChatAccountDlg::OnOK()
{
}

// The window is modeless and owns itself.
// Retail: 0x00414660
void CChatAccountDlg::OnCancel()
{
    DestroyWindow();
    delete this;
}

// Retail: 0x00414690
void CChatAccountDlg::OnCloseButton()
{
    OnCancel();
}

// Enter in the input box sends the text to the account's client (id 0 when the account is not
// found) and clears the box.
// Retail: 0x00414260
void CChatAccountDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
{
    const MSGFILTER* filter = reinterpret_cast<const MSGFILTER*>(header);
    if (filter->wParam != VK_RETURN)
    {
        *result = 0;
        return;
    }

    LockServer();
    ChatInputMessage message;
    if (TakeChatInput(m_InputEdit, ChatStyle::PLAYER, message))
    {
        CAccount const* account = g_Players.FindAccountFromName(m_AccountName);
        const ChatID target = account != nullptr ? ChatIDForPlayer(account->ClientID) : CHAT_ID_CONSOLE;
        g_Server.SubmitChat(CHAT_ID_CONSOLE, message.Size, message.Data, target, NO_CHAT_SYSTEM_ID);
    }
    UnlockServer();
    *result = 1;
}

// Called inside IServerImpl::SubmitChat, on the server thread or on the UI thread.
// Retail: 0x004145a0
void __cdecl CChatAccountDlg::OnPrivateChat(wchar_t* text, int clientID)
{
    LockServer();
    CAccount const* account = g_Players.FindAccountFromClientID((unsigned int)clientID);
    if (account != nullptr)
    {
        std::map<CaseInsensitiveWString, CChatAccountDlg*>::iterator it =
            s_ChatAccountDialogs.find(account->Name);
        if (it != s_ChatAccountDialogs.end() && it->second != nullptr)
        {
            AppendChatLogLine(it->second->m_LogEdit, text);
        }
    }
    UnlockServer();
}
