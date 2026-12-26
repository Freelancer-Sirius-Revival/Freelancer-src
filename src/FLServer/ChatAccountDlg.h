// The "Chat With Account" dialog (dialog 0x94): one modeless window per account, found by account
// name while it exists. It sends console chat to the account's client and shows the account's
// private chat to the server.
//
// The creator calls AssignAccountName before Create.
//
// Retail: FLServer.exe, class CChatAccountDlg.

#pragma once

#include "Server/PlayerDB.h"

class CChatAccountDlg : public CDialog
{
public:
    enum { IDD = 0x94 };
    enum Control
    {
        CONTROL_INPUT = 1047,
        CONTROL_LOG = 1048,
        CONTROL_TITLE = 1049,
        CONTROL_CLOSE = 1053,
    };

    explicit CChatAccountDlg(CWnd* parent = nullptr);
    virtual ~CChatAccountDlg();

    // Null when the account has no open window.
    static CChatAccountDlg* FindByName(const CaseInsensitiveWString& name);

    void AssignAccountName(const CaseInsensitiveWString& name) { m_AccountName.assign(name, 0, CaseInsensitiveWString::npos); }

private:
    CaseInsensitiveWString m_AccountName;

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();

    afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
    afx_msg void OnCloseButton();

    // Server.dll's g_PrivateChatHook: adds a player's private chat to the window of that account,
    // if open.
    static void __cdecl OnPrivateChat(wchar_t* text, GameClientID clientID);

    DECLARE_MESSAGE_MAP()

private:
    CRichEditCtrl m_InputEdit;
    CRichEditCtrl m_LogEdit;
    CRichEditCtrl m_TitleEdit;
};
