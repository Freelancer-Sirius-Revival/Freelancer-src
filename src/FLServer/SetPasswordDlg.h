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

	// account: the account whose password OnOK sets.
	explicit CSetPasswordDlg(CAccount* account, CWnd* parent = nullptr);

private:
	CRichEditCtrl m_PasswordEdit; // CONTROL_PASSWORD
	CAccount* m_Account;          // the constructor's account; nothing opens the dialog yet

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};
