// The "Create Account" dialog (unused).
//
// Retail: FLServer.exe, class CCreateAccountDlg.

#include "StdAfx.h"

#include <wchar.h>

#include "CreateAccountDlg.h"
#include "ErrorDlg.h"
#include "FLServerApp.h"
#include "RichEditText.h"
#include "Server/PlayerDB.h"

// Retail: 0x00406fb0
CCreateAccountDlg::CCreateAccountDlg(CWnd* parent)
    : CDialog(IDD, parent)
{
}

// Retail: 0x004070f0
void CCreateAccountDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, CONTROL_NAME, m_NameEdit);
    DDX_Control(dx, CONTROL_PASSWORD, m_PasswordEdit);
}

BEGIN_MESSAGE_MAP(CCreateAccountDlg, CDialog)
END_MESSAGE_MAP()

// An empty name only closes the dialog. When the account cannot be created, CErrorDlg is shown
// and the dialog stays open.
// Retail: 0x00407140
void CCreateAccountDlg::OnOK()
{
    wchar_t nameText[0x40];
    wchar_t passwordText[0x40];
    GetRichEditText(m_NameEdit.m_hWnd, nameText, sizeof(nameText));
    GetRichEditText(m_PasswordEdit.m_hWnd, passwordText, sizeof(passwordText));
    if (wcslen(nameText) == 0)
    {
        CDialog::OnOK();
        return;
    }
    _wcslwr(nameText);

    CaseInsensitiveWString accountName;
    accountName.assign(nameText, wcslen(nameText));
    CaseInsensitiveWString password;
    password.assign(passwordText, wcslen(passwordText));

    LockServer();
    const bool created = g_Players.CreateAccount(accountName);
    if (created)
    {
        g_Players.SetAccountPassword(accountName, password);
        CDialog::OnOK();
    }
    UnlockServer();

    if (!created)
    {
        CErrorDlg error(nullptr);
        error.DoModal();
    }
}
