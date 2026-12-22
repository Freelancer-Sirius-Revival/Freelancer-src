// The "Server Configuration" dialog (dialog 0x84 in ServerResources.dll): server name,
// description, password, player limit and three options. The settings are kept in FLServer.cfg in
// the local user directory.
//
// Retail: FLServer.exe, class CServerConfigDlg (the name follows the dialog caption).

#pragma once

class CServerConfigDlg : public CDialog
{
public:
    enum { IDD = 0x84 };
    enum Control
    {
        CONTROL_SERVER_NAME = 1006,
        CONTROL_DESCRIPTION = 1007,
        CONTROL_PASSWORD = 1008,
        CONTROL_ALLOW_NEW_PLAYERS = 1010,
        CONTROL_MAX_PLAYERS_SPIN = 1011,
        CONTROL_MAX_PLAYERS_EDIT = 1012,
        CONTROL_INTERNET_ACCESSIBLE = 1014,
        CONTROL_ALLOW_PVP = 1059,
        CONTROL_LEGAL_NOTICE = 1070,
    };

    explicit CServerConfigDlg(CWnd* parent = nullptr);

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();

    // Set by OnInitDialog; MFC's temporary wrappers.
    CWnd* m_MaxPlayersSpin;
    CWnd* m_ServerNameEdit;
    CWnd* m_DescriptionEdit;
    CWnd* m_PasswordEdit;
    CWnd* m_MaxPlayersEdit;
    CWnd* m_InternetCheck;
    CWnd* m_AllowNewPlayersCheck;
    CWnd* m_PvpCheck;
    CWnd* m_LegalNotice;
};
