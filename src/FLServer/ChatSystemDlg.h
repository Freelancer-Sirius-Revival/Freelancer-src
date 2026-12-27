// The "Star System Chat" dialog (dialog 0x95): one modeless window per star system, found by
// system id while it exists. It sends system chat and shows the system's chat.
//
// The creator calls SetSystemID before Create.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#pragma once

#include "Common/IDTypes.h"

class CChatSystemDlg : public CDialog
{
public:
    enum { IDD = 0x95 };
    enum Control
    {
        CONTROL_INPUT = 1047,
        CONTROL_LOG = 1048,
        CONTROL_TITLE = 1049,
        CONTROL_CLOSE = 1053,
    };

    explicit CChatSystemDlg(CWnd* parent = nullptr);
    virtual ~CChatSystemDlg();

    // Null when the system has no open window.
    static CChatSystemDlg* FindBySystem(StarSystemID systemID);

    void SetSystemID(StarSystemID value) { m_SystemID = value; }

private:
    StarSystemID m_SystemID;

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();

    afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
    afx_msg void OnCloseButton();

    // Server.dll's g_SystemChatHook: adds a system's chat to the window of that system, if open.
    static void __cdecl OnSystemChat(wchar_t* text, StarSystemID systemID);

    DECLARE_MESSAGE_MAP()

private:
    CRichEditCtrl m_InputEdit;
    CRichEditCtrl m_LogEdit;
    CRichEditCtrl m_TitleEdit;
};
