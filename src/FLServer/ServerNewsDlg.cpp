// The "Edit Server News" dialog: edits the message of the day, saves it and passes it to
// g_Players.SetMOTD.
//
// Retail: FLServer.exe, class CServerNewsDlg.

#include "StdAfx.h"
#include "ServerNewsDlg.h"
#include "RichEditText.h"
#include "Motd.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"

// Constants local to this file.
namespace
{
    // Without the terminator.
    const int NEWS_TEXT_LENGTH = 0xA00 - 1;
} // namespace

// Retail: 0x00413560
CServerNewsDlg::CServerNewsDlg(CWnd* parent)
    : CDialog(IDD, parent)
{
}

// Retail: 0x004135e0
void CServerNewsDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, CONTROL_NEWS, m_NewsEdit);
}

BEGIN_MESSAGE_MAP(CServerNewsDlg, CDialog)
END_MESSAGE_MAP()

// Retail: 0x00413730
BOOL CServerNewsDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    LockServer();
    m_NewsEdit.LimitText(NEWS_TEXT_LENGTH);
    SetRichEditText(m_NewsEdit.m_hWnd, g_Motd.c_str());
    UnlockServer();
    return TRUE;
}

// Retail: 0x00413620
void CServerNewsDlg::OnOK()
{
    wchar_t text[NEWS_TEXT_LENGTH + 1];
    GetRichEditText(m_NewsEdit.m_hWnd, text, sizeof(text));
    LockServer();
    g_Motd = text;
    SaveMotd();
    g_Players.SetMOTD(g_Motd);
    UnlockServer();
    CDialog::OnOK();
}

// Retail: 0x00413780
void ApplyServerNews()
{
    LockServer();
    g_Players.SetMOTD(g_Motd);
    UnlockServer();
}
