// The FLServer.exe application object: starts and stops the server threads, owns the server-host
// settings (ServerControl), the summary form and the shutdown dialog, and handles the menu
// commands.
//
// Retail: FLServer.exe, class CFLServerApp.

#pragma once

#include <memory>
#include <string>

#include "ServerControl.h"
#include "ServerLock.h"
#include "Common/INIReader.h"
#include "GunDll/GunDll.h"
#include "ShutdownDlg.h"

class CGunWrapper;
class CFLServerDoc;
class CFLSummaryForm;

class CFLServerApp : public CWinApp
{
public:
    CFLServerApp();
    virtual ~CFLServerApp();

    virtual BOOL InitInstance();
    virtual BOOL OnIdle(LONG count);
    virtual int ExitInstance();

    // Stops the server and gun threads, shuts Server.dll down on another thread and shows the
    // shutdown dialog until that is done.
    bool BeginShutdown();
    // True when no shutdown thread runs any more.
    bool PollShutdownThread();
    // True when no startup thread runs any more. The call that finds it finished returns the
    // result of OnServerStartupFinished.
    bool PollStartupThread();
    bool IsShuttingDown() const { return m_ShuttingDown; }
    // Waits in the shutdown dialog.
    void WaitForStartupThread();
    bool IsStartupPending() const { return m_StartupPending; }

    CView* GetMainView() const { return m_MainView; }
    CFLSummaryForm* GetSummaryForm() const { return m_SummaryForm; }

    // The title made by ServerControl::SetTitle.
    LPCTSTR GetServerTitle() const;

    ServerControl const& GetServerControl() const { return m_ServerControl; }
    ServerControl& GetServerControl() { return m_ServerControl; }
    CDocument* GetMainDocument() const { return m_MainDocument; }

    // Changes between the console view and the summary form and returns the old view.
    CView* SwitchView();

protected:
    bool OnServerStartupFinished(bool started);
    // Reads [Freelancer], [ListServer], [Server] and [Resources]. True when a "Data path" was
    // given to DALib::OpenData.
    bool ReadFreelancerINI(const char* path);
public:
    // Once a second on the gun thread.
    void UpdateListServer();
    // Runs on the gun thread.
    bool UpdateGunReport();

protected:
    afx_msg void OnAppAbout();
    afx_msg void OnDebugDebug();
    afx_msg void OnDebugAIDebugger();
    afx_msg void OnUpdateDisabled(CCmdUI* cmdUI);
    afx_msg void OnUpdateNeedsServer(CCmdUI* cmdUI);
    afx_msg void OnEditAccounts();
    afx_msg void OnChatPlayer();
    afx_msg void OnChatStarSystem();
    afx_msg void OnChatUniverse();
    afx_msg void OnServerNews();
    afx_msg void OnDebugCrashMe();
    afx_msg void OnUpdateViewConsole(CCmdUI* cmdUI);
    afx_msg void OnUpdateViewStatusSummary(CCmdUI* cmdUI);
    afx_msg void OnSwitchView();

    DECLARE_MESSAGE_MAP()

private:
    void CreateSummaryForm();
    void WaitForServerThread();
    void OnListServerStatus(IGunConnection::ConnectStatus status);

    std::unique_ptr<CGunWrapper> m_GunWrapper;  // connection to the list server
    IGunConnection::ConnectStatus m_LastGunStatus = IGunConnection::STATUS_NONE;
    unsigned int m_GunConnectTime = 0;          // in seconds
    ServerControl m_ServerControl;

    RECT m_ConsoleFrameRect = {};             // frame rect of the console while the summary is shown
    CView* m_MainView = nullptr;
    CFLSummaryForm* m_SummaryForm = nullptr;
    CDocument* m_MainDocument = nullptr;
    HMODULE m_RichEditModule = nullptr;       // RICHED20.DLL
    CWinThread* m_StartupThread = nullptr;    // runs IServerImpl::Startup
    CWinThread* m_ShutdownThread = nullptr;   // runs IServerImpl::Shutdown
    bool m_StartupPending = false;
    bool m_ShuttingDown = false;
    CShutdownDlg m_ShutdownDlg;
};

// Null before the constructor and after the destructor.
extern CFLServerApp* g_App;

void LockApp();
void UnlockApp();
