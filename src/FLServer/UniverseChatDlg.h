// The universe chat dialog (dialog 0x92), one modeless instance (g_UniverseChatDlg). It sends
// universe chat and shows the universe chat while the window exists.
//
// Retail: FLServer.exe, class CUniverseChatDlg.

#pragma once

#include "Common/IDTypes.h"

class CUniverseChatDlg : public CDialog
{
public:
    enum { IDD = 0x92 };
    enum Control
    {
        CONTROL_INPUT = 1047,
        CONTROL_LOG = 1048,
        CONTROL_CLOSE = 1053,
    };

    explicit CUniverseChatDlg(CWnd* parent = nullptr);

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();

    afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
    afx_msg void OnCloseButton();
    afx_msg void OnClose();
    afx_msg void OnDestroy();

    // Server.dll's g_UniverseChatHook.
    static void __cdecl OnUniverseChat(wchar_t* text, GameClientID playerID);

    DECLARE_MESSAGE_MAP()

    CRichEditCtrl m_InputEdit;
    CRichEditCtrl m_LogEdit;
};

extern CUniverseChatDlg g_UniverseChatDlg;
