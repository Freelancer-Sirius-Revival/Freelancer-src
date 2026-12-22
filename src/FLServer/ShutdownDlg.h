// The modal "Please wait while the server shuts down..." box (dialog 0xa0 in
// ServerResources.dll). It polls a worker thread of the app once a second and closes when that
// has finished.
//
// Retail: FLServer.exe, class CShutdownDlg.

#pragma once

class CShutdownDlg : public CDialog
{
public:
    enum { IDD = 0xa0 };

    enum WaitThread
    {
        WAIT_STARTUP_THREAD = 0,
        WAIT_SHUTDOWN_THREAD = 1,
    };

    explicit CShutdownDlg(CWnd* parent = nullptr);

    void SetWaitThread(WaitThread thread) { m_WaitThread = thread; }

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    // Enter, Escape and WM_CLOSE do not end the wait for the thread.
    virtual void OnOK() {}
    virtual void OnCancel() {}

    afx_msg void OnTCard(UINT action, DWORD actionData);
    afx_msg void OnTimer(UINT_PTR idEvent);

    DECLARE_MESSAGE_MAP()

    WaitThread m_WaitThread;
};
