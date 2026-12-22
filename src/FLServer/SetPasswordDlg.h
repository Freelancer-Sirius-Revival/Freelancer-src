// The "Set Password" dialog (dialog 0x8f): sets an account's password. Nothing opens it.
//
// Retail: FLServer.exe, class CSetPasswordDlg.

#pragma once

class CAccount;

class CSetPasswordDlg : public CDialog
{
public:
    enum { IDD = 0x8f };
    enum Control
    {
        CONTROL_PASSWORD = 1038,
    };

    explicit CSetPasswordDlg(CAccount* account, CWnd* parent = nullptr);

private:
    CRichEditCtrl m_PasswordEdit;
    CAccount* m_Account;

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual void OnOK();

    DECLARE_MESSAGE_MAP()
};
