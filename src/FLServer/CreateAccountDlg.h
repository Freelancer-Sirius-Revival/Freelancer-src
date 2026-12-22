// The "Create Account" dialog (dialog 0x8a in ServerResources.dll): creates an account with a
// password. Nothing opens it.
//
// Retail: FLServer.exe, class CCreateAccountDlg (the name follows the dialog caption).

#pragma once

class CCreateAccountDlg : public CDialog
{
public:
    enum { IDD = 0x8a };
    enum Control
    {
        CONTROL_NAME = 1037,
        CONTROL_PASSWORD = 1038,
    };

    explicit CCreateAccountDlg(CWnd* parent = nullptr);

private:
    CRichEditCtrl m_NameEdit;
    CRichEditCtrl m_PasswordEdit;

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual void OnOK();

    DECLARE_MESSAGE_MAP()
};
