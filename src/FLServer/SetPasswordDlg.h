// The "Set Password" dialog (dialog 0x8f): sets an account's password through
// g_Players.SetAccountPassword, then shows COperationCompleteDlg.
//
// Retail: FLServer.exe, class CSetPasswordDlg.

#pragma once

class CAccount;

class CSetPasswordDlg : public CDialog
{
public:
	enum { IDD = 0x8f };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_PASSWORD = 1038,
	};

	explicit CSetPasswordDlg(CWnd* parent = nullptr);

private:
	CRichEditCtrl m_PasswordEdit; // CONTROL_PASSWORD
	CAccount* m_Account;          // OnOK expects an account here, but nothing opens the dialog

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};
