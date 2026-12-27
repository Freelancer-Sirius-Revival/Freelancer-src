// The universe chat dialog: sends typed text as universe chat and shows the universe chat.
//
// Retail: FLServer.exe, class CUniverseChatDlg.

#include "StdAfx.h"
#include "UniverseChatDlg.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/IServerImpl.h"

// Helpers local to this file.
namespace
{
    // The target of every message of this dialog.
    const ChatID CHAT_ID_UNIVERSE(ChatAddress::UNIVERSE);
} // namespace

CUniverseChatDlg g_UniverseChatDlg;

// Retail: 0x00418120
CUniverseChatDlg::CUniverseChatDlg(CWnd* parent)
    : CDialog(IDD, parent)
{
}

// Retail: 0x004181c0
void CUniverseChatDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
    DDX_Control(dx, CONTROL_LOG, m_LogEdit);
}

BEGIN_MESSAGE_MAP(CUniverseChatDlg, CDialog)
    ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CUniverseChatDlg::OnMsgFilterInput)
    ON_BN_CLICKED(CONTROL_CLOSE, &CUniverseChatDlg::OnCloseButton)
    ON_WM_CLOSE()
    ON_WM_DESTROY()
END_MESSAGE_MAP()

// Retail: 0x00418210
BOOL CUniverseChatDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    InitChatInput(m_InputEdit);
    LockServer();
    g_UniverseChatHook = &CUniverseChatDlg::OnUniverseChat;
    UnlockServer();
    return TRUE;
}

// Enter in the input box must not close the window.
// Retail: 0x00418580
void CUniverseChatDlg::OnOK()
{
}

// Retail: 0x00418570
void CUniverseChatDlg::OnCancel()
{
    DestroyWindow();
}

// Retail: 0x00418590
void CUniverseChatDlg::OnCloseButton()
{
    DestroyWindow();
}

// Retail: 0x004185a0
void CUniverseChatDlg::OnClose()
{
    DestroyWindow();
    Default();
}

// Retail: 0x004185b0
void CUniverseChatDlg::OnDestroy()
{
    CWnd::OnDestroy();
    g_UniverseChatHook = nullptr;
}

// Enter in the input box sends the text to everyone and clears the box.
// Retail: 0x004182f0
void CUniverseChatDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
{
    const MSGFILTER* filter = reinterpret_cast<const MSGFILTER*>(header);
    if (filter->wParam != VK_RETURN)
    {
        *result = 0;
        return;
    }

    LockServer();
    ChatInputMessage message;
    if (TakeChatInput(m_InputEdit, ChatStyle::UNIVERSE, message))
    {
        const ChatID sender(ChatAddress::CONSOLE);
        g_Server.SubmitChat(sender, message.Size, message.Data, CHAT_ID_UNIVERSE, NO_CHAT_SYSTEM_ID);
    }
    UnlockServer();
    *result = 1;
}

// Called inside IServerImpl::SubmitChat, on the server thread or on the UI thread.
// The hook is installed only while the window exists.
// Retail: 0x00418270
void __cdecl CUniverseChatDlg::OnUniverseChat(wchar_t* text, GameClientID playerID)
{
    (void)playerID;
    LockServer();
    AppendChatLogLine(g_UniverseChatDlg.m_LogEdit, text);
    UnlockServer();
}
