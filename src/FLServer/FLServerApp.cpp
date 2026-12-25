// The FLServer.exe application: start-up and shutdown, the server thread (IServerImpl::Update /
// ElapseTime at 30 Hz), the list-server ("gun") thread, the server and app locks, and the menu
// commands.
//
// Retail: FLServer.exe, class CFLServerApp.

#include "StdAfx.h"

#include "FLServerApp.h"
#include "FLServerDoc.h"
#include "FLServerView.h"
#include "FLSummaryForm.h"
#include "MainFrame.h"
#include "AccountsDlg.h"
#include "ChoosePlayerDlg.h"
#include "SelectStarSystemDlg.h"
#include "UniverseChatDlg.h"
#include "ServerNewsDlg.h"
#include "ServerConfigDlg.h"
#include "FLServerCommandLineInfo.h"
#include "Motd.h"
#include "ResourceStrings.h"
#include "CrashReport.h"

#include "DALib/Core.h"
#include "DALib/Net.h"
#include "DACOM/DACOM.h"
#include "RemoteClient/RemoteClient.h"
#include "Server/IServerImpl.h"
#include "Server/PlayerDB.h"
#include "Server/PluginConnections.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "Common/Timing.h"
#include "Resources/StringIDs.h"
#include "DACOM/FdumpSeverity.h"

#include <afxpriv.h>
#include <atomic>
#include <float.h>
#include <stdio.h>
#include <wchar.h>
#include <mmsystem.h>
#include <vector>

CFLServerApp g_TheApp;
CFLServerApp* g_App = NULL;

// Guards m_GunWrapper and the gun thread's work.
HANDLE g_AppMutex = CreateMutexA(NULL, FALSE, NULL);
// Nothing reads the handle; the named mutex only has to exist while the process runs.
HANDLE g_CoopMutex = CreateMutexA(NULL, FALSE, "FreelancerCoopMutex");
// Held by the server thread around IServerImpl::Update.
HANDLE g_ServerMutex = CreateMutexA(NULL, FALSE, NULL);

HANDLE g_ServerThread = NULL;
DWORD g_ServerThreadID = 0;
HANDLE g_GunThread = NULL;

// Helpers local to this file.
namespace
{
    // A line of the log from the resources.
    void LogResourceString(UINT stringID)
    {
        CString text;
        LoadStringChecked(text, stringID);
        ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
    }

    // The same, shown at every log level.
    void AlwaysLogResourceString(ServerControl& control, UINT stringID)
    {
        ServerLogLevel const savedLevel = control.LogLevel;
        control.SetLogLevel(LOG_LEVEL_TRACE1);
        LogResourceString(stringID);
        control.SetLogLevel(savedLevel);
    }
} // namespace

// Constants local to this file.
namespace
{
    // Ids of ServerResources.dll.
    constexpr UINT IDR_MAINFRAME = 128;
    constexpr UINT IDR_CNTR_INPLACE = 6;
    constexpr UINT IDP_OLE_INIT_FAILED = 100;

    // Exit codes of StartupThreadProc.
    constexpr UINT STARTUP_SUCCEEDED = 1;
    constexpr UINT STARTUP_FAILED = 0;

    // A list server connection is made again after 13 hours.
    constexpr DWORD GUN_THREAD_PERIOD_MILLISECONDS = 1000;
    constexpr unsigned int GUN_RECONNECT_SECONDS = 13 * 60 * 60;
    constexpr unsigned long GUN_SESSION_ITEM = 0;

    constexpr float SERVER_FRAME_PERIOD = 1.0f / 30.0f;

    // Every control word bit below the denormal control.
    constexpr unsigned int FPU_CONTROL_LOW_BITS = 0xfffff;

    constexpr int SHUTDOWN_WAIT_TRIES = 600;
    constexpr DWORD SHUTDOWN_WAIT_MILLISECONDS = 100;
} // namespace

// Variables local to this file.
namespace
{
    // Cleared by the UI thread to stop the server and gun threads.
    std::atomic<bool> s_ServerRunning{false};

    IGunConnection::ConnectStatus s_LastGunStatus = IGunConnection::STATUS_NONE;
} // namespace

// Common's progress refreshes do nothing in the server.
class CServerLoadingScreen : public ILoadingScreen
{
public:
    // Retail: 0x0040b350
    virtual void Refresh() override {}
    // Retail: 0x0040b360
    virtual void Start() override {}
};
// Variables local to this file.
namespace
{
    CServerLoadingScreen s_ServerLoadingScreen;
} // namespace

// Retail: 0x0040afa0
void LockApp()
{
    WaitForSingleObject(g_AppMutex, INFINITE);
}

// Retail: 0x0040afb0
void UnlockApp()
{
    ReleaseMutex(g_AppMutex);
}

// Every thread but the server thread keeps its message queue pumped while it waits.
// Retail: 0x0040cf90
void LockServer()
{
    if (GetCurrentThreadId() == g_ServerThreadID)
    {
        WaitForSingleObject(g_ServerMutex, INFINITE);
        return;
    }
    if (MsgWaitForMultipleObjects(1, &g_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
        return;

    MSG msg;
    do
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE))
        {
            AfxGetApp()->PumpMessage();
        }
    } while (MsgWaitForMultipleObjects(1, &g_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1);
}

// Retail: 0x0040d040
void UnlockServer()
{
    ReleaseMutex(g_ServerMutex);
}

class CAboutDlg : public CDialog
{
public:
    enum { IDD = 100 };

    CAboutDlg() : CDialog(IDD, NULL) {}

protected:
    // Retail: 0x0040cab0
    virtual void DoDataExchange(CDataExchange* dx) {}

    DECLARE_MESSAGE_MAP()
};

BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)
END_MESSAGE_MAP()

// Commands of ServerResources.dll's menu 128 that have no MFC name.
enum MenuCommand
{
    CMD_DEBUG_DEBUG = 32771,
    CMD_DEBUG_AI_DEBUGGER = 32772,
    CMD_EDIT_ACCOUNTS = 32774,
    CMD_CHAT_UNIVERSE = 32775,
    CMD_CHAT_STAR_SYSTEM = 32776,
    CMD_CHAT_PLAYER = 32777,
    CMD_SERVER_NEWS = 32778,
    CMD_DEBUG_CRASH_ME = 32779,
    CMD_VIEW_STATUS_SUMMARY = 32780,
    CMD_VIEW_CONSOLE = 32781,
};

BEGIN_MESSAGE_MAP(CFLServerApp, CWinApp)
    ON_COMMAND(ID_APP_ABOUT, &CFLServerApp::OnAppAbout)
    ON_COMMAND(CMD_DEBUG_DEBUG, &CFLServerApp::OnDebugDebug)
    ON_COMMAND(CMD_DEBUG_AI_DEBUGGER, &CFLServerApp::OnDebugAIDebugger)
    ON_UPDATE_COMMAND_UI(CMD_DEBUG_DEBUG, &CFLServerApp::OnUpdateDisabled)
    ON_UPDATE_COMMAND_UI(CMD_EDIT_ACCOUNTS, &CFLServerApp::OnUpdateNeedsServer)
    ON_COMMAND(CMD_EDIT_ACCOUNTS, &CFLServerApp::OnEditAccounts)
    ON_COMMAND(CMD_CHAT_PLAYER, &CFLServerApp::OnChatPlayer)
    ON_UPDATE_COMMAND_UI(CMD_CHAT_PLAYER, &CFLServerApp::OnUpdateNeedsServer)
    ON_COMMAND(CMD_CHAT_STAR_SYSTEM, &CFLServerApp::OnChatStarSystem)
    ON_UPDATE_COMMAND_UI(CMD_CHAT_STAR_SYSTEM, &CFLServerApp::OnUpdateNeedsServer)
    ON_COMMAND(CMD_CHAT_UNIVERSE, &CFLServerApp::OnChatUniverse)
    ON_UPDATE_COMMAND_UI(CMD_CHAT_UNIVERSE, &CFLServerApp::OnUpdateNeedsServer)
    ON_COMMAND(CMD_SERVER_NEWS, &CFLServerApp::OnServerNews)
    ON_UPDATE_COMMAND_UI(CMD_SERVER_NEWS, &CFLServerApp::OnUpdateNeedsServer)
    ON_COMMAND(CMD_DEBUG_CRASH_ME, &CFLServerApp::OnDebugCrashMe)
    ON_UPDATE_COMMAND_UI(CMD_DEBUG_CRASH_ME, &CFLServerApp::OnUpdateDisabled)
    ON_UPDATE_COMMAND_UI(CMD_VIEW_CONSOLE, &CFLServerApp::OnUpdateViewConsole)
    ON_UPDATE_COMMAND_UI(CMD_VIEW_STATUS_SUMMARY, &CFLServerApp::OnUpdateViewStatusSummary)
    ON_COMMAND(CMD_VIEW_STATUS_SUMMARY, &CFLServerApp::OnSwitchView)
    ON_COMMAND(CMD_VIEW_CONSOLE, &CFLServerApp::OnSwitchView)
    ON_COMMAND(ID_FILE_NEW, &CWinApp::OnFileNew)
    ON_COMMAND(ID_FILE_OPEN, &CWinApp::OnFileOpen)
    ON_COMMAND(ID_FILE_PRINT_SETUP, &CWinApp::OnFilePrintSetup)
END_MESSAGE_MAP()

// Retail: 0x0040b370
CFLServerApp::CFLServerApp()
    : CWinApp(NULL)
{
    g_App = this;
}

// Retail: 0x0040b420
CFLServerApp::~CFLServerApp()
{
    if (m_RichEditModule != NULL)
    {
        FreeLibrary(m_RichEditModule);
        m_RichEditModule = NULL;
    }
    g_App = NULL;
}

// Helpers local to this file.
namespace
{
    // DALib's g_CriticalWarningFn. Any answer but Yes ends the process.
    // Retail: 0x0040b740
    bool __cdecl CriticalWarning(unsigned int code, const char* text)
    {
        wchar_t title[0x100];
        wchar_t message[0x1000];
        if (LoadIDsString(IDS_FREELANCER_CRITICAL_WARNING, title, _countof(title)) == 0)
        {
            wcscpy(title, L"Freelancer Critical Warning");
        }
        if (LoadIDsString(code, message, _countof(message)) == 0)
        {
            wcscpy(message, L"Freelancer has encountered an unknown issue.\n");
        }
        if (text != NULL)
        {
            wcscat(message, L"\n\n");
            int length = (int)wcslen(message);
            MultiByteToWideChar(CP_ACP, 0, text, -1, message + length, _countof(message) - length);
        }
        if (MessageBoxW(NULL, message, title, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES)
        {
            exit(EXIT_FAILURE);
        }
        return true;
    }

    // Retail: 0x0040be90
    UINT __cdecl StartupThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(NULL);
        UINT started = g_Server.Startup(g_TheApp.GetServerControl().GetStartupInfo()) ? STARTUP_SUCCEEDED : STARTUP_FAILED;
        if (result == S_OK || result == S_FALSE)
        {
            CoUninitialize();
        }
        return started;
    }

    // Retail: 0x0040b710
    UINT __cdecl ShutdownThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(NULL);
        g_Server.Shutdown();
        if (result == S_OK || result == S_FALSE)
        {
            CoUninitialize();
        }
        return 1;
    }

    // Once a second, under g_AppMutex: creates the CGunWrapper when there is none, pumps it and
    // logs its status changes.
    // Retail: 0x0040afc0
    DWORD WINAPI GunThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(NULL);
        unsigned int connectTime = 0;
        wchar_t versionText[0x400];
        while (s_ServerRunning)
        {
            WaitForSingleObject(g_AppMutex, INFINITE);
            CGunWrapper* wrapper = g_App->GetGunWrapper();
            if (wrapper == NULL)
            {
                _swprintf(versionText, L"%d", g_ServerVersion);
                ServerControl const& control = g_App->GetServerControl();
                wrapper = new CGunWrapper("gundll.dll", control.AppGUID,
                    control.ListServerHost.c_str(), control.ListServerPort, versionText);
                g_App->SetGunWrapper(wrapper);
            }
            if (g_App->GetGunWrapper() != NULL)
            {
                g_App->GetGunWrapper()->Update();
                g_App->GetGunWrapper()->DispatchQueue();
                IGunConnection::ConnectStatus status = g_App->GetGunWrapper()->GetStatus();
                if (status != s_LastGunStatus)
                {
                    s_LastGunStatus = status;
                    switch (status)
                    {
                    case IGunConnection::STATUS_CONNECTING:
                        LogResourceString(IDS_LIST_SERVER_CONNECTING);
                        break;
                    case IGunConnection::STATUS_FAILED:
                        LogResourceString(IDS_LIST_SERVER_CONNECT_FAILED);
                        break;
                    case IGunConnection::STATUS_DISCONNECTED:
                        LogResourceString(IDS_LIST_SERVER_CONNECTION_LOST);
                        delete wrapper;
                        g_App->SetGunWrapper(NULL);
                        break;
                    case IGunConnection::STATUS_CONNECTED:
                        connectTime = timeGetTime() / 1000;
                        LogResourceString(IDS_LIST_SERVER_CONNECTED);
                        LogResourceString(IDS_LIST_SERVER_SENDING_INFO);
                        if (g_App != NULL)
                        {
                            g_App->UpdateGunReport();
                        }
                        break;
                    }
                }
                if (status == IGunConnection::STATUS_CONNECTED && timeGetTime() / 1000 - connectTime > GUN_RECONNECT_SECONDS)
                {
                    delete wrapper;
                    g_App->SetGunWrapper(NULL);
                }
            }
            ReleaseMutex(g_AppMutex);
            Sleep(GUN_THREAD_PERIOD_MILLISECONDS);
        }
        if (result == S_OK || result == S_FALSE)
        {
            CoUninitialize();
        }
        return 0;
    }

    // With unmaskExceptions, zero-divide, overflow and invalid raise; otherwise every exception
    // is masked and the precision is 53 bits.
    void SetupServerFpu(bool unmaskExceptions)
    {
        if (unmaskExceptions)
        {
            _clearfp();
            _control87(_controlfp(0, 0) & ~(_EM_ZERODIVIDE | _EM_OVERFLOW | _EM_INVALID), _MCW_EM);
        }
        else
        {
            _control87(_CW_DEFAULT, FPU_CONTROL_LOW_BITS);
        }
    }

    void LoadMessageOfTheDay()
    {
        char motdPath[0x400] = "";
        g_Players.MakeLocalUserPath(motdPath, "motd.dat");
        FILE* motdFile = fopen(motdPath, "rb");
        if (motdFile == NULL)
            return;

        wchar_t motdText[0x1400] = L"";
        fread(motdText, sizeof(motdText), 1, motdFile);
        motdText[_countof(motdText) - 1] = L'\0';
        fclose(motdFile);
        g_Motd.assign(motdText, wcslen(motdText));
        ApplyServerNews();
    }

    CFLServerDoc* InitializeServerThread()
    {
        LoadMessageOfTheDay();
        if (g_App == NULL)
            return NULL;

        SetupServerFpu(g_App->GetServerControl().UnmaskFpuExceptions);
        AlwaysLogResourceString(g_App->GetServerControl(), IDS_SERVER_RUNNING);
        return static_cast<CFLServerDoc*>(g_App->GetMainDocument());
    }

    // The time is read before the sleep, so the time asleep counts for the next tick.
    // Retail: 0x0040cb40
    DWORD WINAPI ServerThreadProc(LPVOID)
    {
        HRESULT const result = CoInitialize(NULL);
        CFLServerDoc* const document = InitializeServerThread();
        long long lastTicks = Timing::ReadTicks();
        srand(timeGetTime());
        while (s_ServerRunning)
        {
            long long const ticks = Timing::ReadTicks();
            double const elapsed = Timing::Seconds(ticks - lastTicks);
            if ((double)SERVER_FRAME_PERIOD > elapsed)
                SleepEx((DWORD)(long)(((double)SERVER_FRAME_PERIOD - elapsed) * 1000.0), FALSE);

            // The displayed load includes the wait for the permission to run, but not the sleep.
            DWORD const frameStart = timeGetTime();
            WaitForServerRunPermission();
            lastTicks = ticks;
            Timing::Read();

            LockServer();
            g_Server.Update();
            Timing::UpdateGlobalTime(elapsed);
            g_Server.ElapseTime((float)elapsed);
            ReleaseMutex(g_ServerMutex);

            Timing::Read();
            GiveClientRunPermission();
            DWORD const frameEnd = timeGetTime();
            // Decomp-only.
            ServerPluginsSetFrameTime(frameEnd - frameStart);
            if (document == NULL)
                continue;

            document->SetLoad((int)(frameEnd - frameStart));
            ServerStats stats;
            g_Server.GetServerStats(stats);
            document->SetStats(&stats);
        }
        if (result == S_OK || result == S_FALSE)
            CoUninitialize();
        return 0;
    }
} // namespace


// Helpers local to this file.
namespace
{
    // Shows the license when it has not been accepted before. false when it is refused and without
    // a working EBUEula.dll.
    bool AcceptLicense()
    {
        HMODULE eulaModule = LoadLibraryA("..\\EBUEula.dll");
        if (eulaModule == NULL)
        {
            eulaModule = LoadLibraryA("EBUEula.dll");
            if (eulaModule == NULL)
            {
                MessageBoxA(NULL, "FreeLancer failed to attach to EBUEula.dll.", "Notice", MB_ICONHAND);
                return false;
            }
        }
        typedef int (__cdecl* EbuEulaFn)(const char* registryKey, const char* eulaPath,
            const char* warrantyPath, int checkFirstRun);
        EbuEulaFn ebuEula = (EbuEulaFn)GetProcAddress(eulaModule, "EBUEula");
        if (ebuEula == NULL)
        {
            FreeLibrary(eulaModule);
            MessageBoxA(NULL, "FreeLancer failed to find EBUEula entry point.", "Notice", MB_ICONHAND);
            return false;
        }
        const char* warrantyPath = GetFileAttributesA("..\\Warranty.rtf") != INVALID_FILE_ATTRIBUTES
            ? "..\\Warranty.rtf" : NULL;
        const bool accepted = ebuEula("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0",
            "..\\EULA.rtf", warrantyPath, 1) != 0;
        FreeLibrary(eulaModule);
        return accepted;
    }

    // Major and minor version in the upper bytes, the build in the lower 16 bits. A file without a
    // version counts as 1.0, build 11.
    unsigned int GetProgramVersion(char const* modulePath)
    {
        unsigned int major;
        unsigned int minor;
        unsigned int build;
        if (DACOM_GetDllVersion(modulePath, &major, &minor, &build) != 0)
        {
            major = 1;
            minor = 0;
            build = 0xb;
        }
        return (((minor & 0xff) | (major << 8)) << 16) | (build & 0xffff);
    }
} // namespace

// Adds the summary form to the main window. SwitchView changes between it and the console.
void CFLServerApp::CreateSummaryForm()
{
    CFrameWnd* frame = static_cast<CFrameWnd*>(m_pMainWnd);
    m_MainView = frame->GetActiveView();
    m_SummaryForm = new CFLSummaryForm;
    m_MainDocument = frame->GetActiveDocument();

    CCreateContext context;
    context.m_pCurrentDoc = m_MainDocument;
    CRect rect(0, 0, 0, 0);
    CString name;
    LoadStringChecked(name, IDS_FREELANCER_SERVER);
    // CFormView::Create is protected, the virtual CWnd::Create is not.
    static_cast<CWnd*>(m_SummaryForm)->Create(NULL, name, WS_CHILD, rect, m_pMainWnd, AFX_IDW_PANE_FIRST + 1, &context);
    SendMessageA(m_SummaryForm->m_hWnd, WM_INITIALUPDATE, 0, 0);
}

// The frame is shown before the game data loads. The server starts on its own thread after the
// configuration dialog.
// Retail: 0x0040b840
BOOL CFLServerApp::InitInstance()
{
    if (!AcceptLicense())
        return FALSE;

    g_CriticalWarningFn = CriticalWarning;

    char modulePath[MAX_PATH] = {};
    GetModuleFileNameA(GetModuleHandleA(NULL), modulePath, MAX_PATH);
    g_ServerVersion = GetProgramVersion(modulePath);

    // Decomp-only: the decomp's own texts, then a test for the two resource DLLs of the game
    // installation. Without them the window has no menus and the game texts are empty, so the
    // start ends here with a message that names the file.
    DecompStrings::LoadAtStart();
    if (!DecompStrings::RequireResourceDll(L"ServerResources.dll") ||
        !DecompStrings::RequireResourceDll(L"resources.dll"))
    {
        return FALSE;
    }

    HMODULE resourceModule = LoadLibraryA("ServerResources.dll");
    if (resourceModule != NULL)
    {
        AfxSetResourceHandle(resourceModule);
    }

    SetIsMPServer(true);
    m_StartupPending = true;
    m_ShuttingDown = false;

    if (!AfxOleInit())
    {
        AfxMessageBox(IDP_OLE_INIT_FAILED, 0, (UINT)-1);
        return FALSE;
    }

    if (m_RichEditModule == NULL)
    {
        m_RichEditModule = LoadLibraryA("RICHED20.DLL");
        if (m_RichEditModule == NULL)
        {
            AfxMessageBox("Failed to load RichText DLL.", 0, 0);
            return FALSE;
        }
    }

    AddResourceDll(LoadLibraryA("resources.dll"));
    InstallCrashHandler(L"Freelancer-Server");

    m_ServerControl.SetTitle("FLServer -");
    SetRegistryKey("Microsoft");
    LoadStdProfileSettings(_AFX_MRU_COUNT);
    m_ServerControl.SetServerPort(0);
    m_ServerControl.SetMaxPlayers(DEFAULT_MAX_PLAYERS);

    CSingleDocTemplate* docTemplate = new CSingleDocTemplate(IDR_MAINFRAME,
        RUNTIME_CLASS(CFLServerDoc), RUNTIME_CLASS(CMainFrame), RUNTIME_CLASS(CFLServerView));
    docTemplate->SetContainerInfo(IDR_CNTR_INPLACE);
    AddDocTemplate(docTemplate);

    CFLServerCommandLineInfo commandLine;
    ParseCommandLine(commandLine);

    SetupServerFpu(m_ServerControl.UnmaskFpuExceptions);

    if (!ProcessShellCommand(commandLine))
    {
        return FALSE;
    }

    CreateSummaryForm();
    SwitchView();
    if (m_SummaryForm != NULL)
    {
        m_SummaryForm->ResizeParentToFit(FALSE);
    }
    m_pMainWnd->ShowWindow(SW_SHOW);

    RegisterLoadingScreen(&s_ServerLoadingScreen);

    m_ServerControl.SetINIPath(modulePath);
    m_ServerControl.SetClientModulePath("RemoteClient.dll");
    AlwaysLogResourceString(m_ServerControl, IDS_LOADING_INITIAL_DATA);
    WriteServerTrafficPanesNotice();

    UpdateWindow(m_pMainWnd->m_hWnd);
    RedrawWindow(m_pMainWnd->m_hWnd, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    RedrawWindow(m_SummaryForm->m_hWnd, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);

    if (!DALib::Startup(NULL, "DACOMsrv.ini"))
    {
        return FALSE;
    }
    ReadFreelancerINI(m_ServerControl.INIPath);
    ReadFreelancerINI(m_ServerControl.LocalServerINIPath);
    // Decomp-only: decomp_extended.ini from the data folder just opened and from beside the EXE,
    // or the file that [Data] decomp_extended names.
    DecompExtended::LoadAtStart(m_ServerControl.INIPath, nullptr);

    CServerConfigDlg configDlg(NULL);
    if (configDlg.DoModal() != IDOK)
    {
        return FALSE;
    }
    UpdateWindow(m_pMainWnd->m_hWnd);
    SetServerLogFunction(ServerLogf);
    DoWaitCursor(1);
    m_StartupThread = AfxBeginThread(StartupThreadProc, NULL, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED, NULL);
    if (m_StartupThread == NULL)
    {
        return FALSE;
    }
    m_StartupThread->m_bAutoDelete = FALSE;
    ::ResumeThread(m_StartupThread->m_hThread);
    return TRUE;
}

// Retail: 0x0040b6f0
int CFLServerApp::ExitInstance()
{
    DALib::CloseData();
    DALib::Shutdown(NULL);
    return 0;
}

// Retail: 0x0040d670
BOOL CFLServerApp::OnIdle(LONG count)
{
    PollStartupThread();
    return CWinApp::OnIdle(count);
}

// Handles window messages between the waits. After SHUTDOWN_WAIT_TRIES waits, or when the message
// pump fails, the server thread is killed.
void CFLServerApp::WaitForServerThread()
{
    int tries = SHUTDOWN_WAIT_TRIES;
    if (WaitForSingleObject(g_ServerThread, SHUTDOWN_WAIT_MILLISECONDS) == WAIT_TIMEOUT)
    {
        for (;;)
        {
            MSG msg;
            while (PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE))
            {
                if (!PumpMessage())
                {
                    TerminateThread(g_ServerThread, 0);
                    break;
                }
            }
            if (--tries == 0)
            {
                TerminateThread(g_ServerThread, 0);
                break;
            }
            if (WaitForSingleObject(g_ServerThread, SHUTDOWN_WAIT_MILLISECONDS) != WAIT_TIMEOUT)
            {
                break;
            }
        }
    }
    CloseHandle(g_ServerThread);
    g_ServerThread = NULL;
}

// Messages handled during the wait can call this function again, so the flag is set before the
// first wait.
// Retail: 0x0040b510
bool CFLServerApp::BeginShutdown()
{
    if (m_ShuttingDown)
    {
        return true;
    }
    m_ShuttingDown = true;
    if (s_ServerRunning)
    {
        s_ServerRunning = false;
        if (g_ServerThread != NULL)
        {
            WaitForServerThread();
        }
        if (g_GunThread != NULL)
        {
            WaitForSingleObject(g_GunThread, INFINITE);
            CloseHandle(g_GunThread);
            g_GunThread = NULL;
        }
    }

    LockApp();
    if (m_GunWrapper != NULL)
    {
        delete m_GunWrapper;
        m_GunWrapper = NULL;
    }
    UnlockApp();

    m_ShutdownThread = AfxBeginThread(ShutdownThreadProc, NULL, THREAD_PRIORITY_HIGHEST, 0, CREATE_SUSPENDED, NULL);
    if (m_ShutdownThread != NULL)
    {
        m_ShutdownThread->m_bAutoDelete = FALSE;
        ::ResumeThread(m_ShutdownThread->m_hThread);
        m_ShutdownDlg.SetWaitThread(CShutdownDlg::WAIT_SHUTDOWN_THREAD);
        m_ShutdownDlg.DoModal();
        return true;
    }
    g_Server.Shutdown();
    return true;
}

// Retail: 0x0040b6a0
bool CFLServerApp::PollShutdownThread()
{
    if (m_ShutdownThread == NULL)
        return true;

    if (WaitForSingleObject(m_ShutdownThread->m_hThread, 0) == WAIT_TIMEOUT)
    {
        return false;
    }
    delete m_ShutdownThread;
    m_ShutdownThread = NULL;
    m_ShuttingDown = false;
    return true;
}

// Retail: 0x0040c100
bool CFLServerApp::PollStartupThread()
{
    if (m_StartupThread == NULL)
    {
        return true;
    }
    DWORD exitCode;
    bool started = false;
    if (GetExitCodeThread(m_StartupThread->m_hThread, &exitCode))
    {
        if (exitCode == STILL_ACTIVE)
        {
            return false;
        }
        started = exitCode == STARTUP_SUCCEEDED;
        delete m_StartupThread;
        m_StartupThread = NULL;
        DoWaitCursor(-1);
        m_StartupPending = false;
    }
    return OnServerStartupFinished(started);
}

// Retail: 0x0040bf20
void CFLServerApp::WaitForStartupThread()
{
    if (m_StartupPending)
    {
        m_ShutdownDlg.SetWaitThread(CShutdownDlg::WAIT_STARTUP_THREAD);
        m_ShutdownDlg.DoModal();
    }
}

// A failed start-up also sets the session information and opens the bandwidth log.
// Retail: 0x0040bf50
bool CFLServerApp::OnServerStartupFinished(bool started)
{
    if (started)
    {
        s_ServerRunning = true;
        AlwaysLogResourceString(m_ServerControl, IDS_STARTING_LOGIC_THREAD);
        // CWinThread has a CreateThread of its own.
        g_ServerThread = ::CreateThread(NULL, 0, ServerThreadProc, NULL, 0, &g_ServerThreadID);
        if (g_ServerThread == NULL)
        {
            s_ServerRunning = false;
            return false;
        }
        g_GunThread = m_ServerControl.ListServerReporting
            ? ::CreateThread(NULL, 0, GunThreadProc, NULL, 0, NULL) : NULL;
    }
    SetRemoteClientSessionName(m_ServerControl.ServerName.c_str());
    SetRemoteClientPassword(m_ServerControl.ServerPassword.c_str());
    SetRemoteClientResponseData(m_ServerControl.GetAllowPvp(), m_ServerControl.GetAllowNewPlayers(),
        (int)g_ServerVersion, m_ServerControl.ServerDescription.c_str(), g_Server.GetServerID(),
        g_Server.GetServerSig());
    static_cast<CMainFrame*>(m_pMainWnd)->OpenBandwidthLog(m_ServerControl.BandwidthLogPath);
    return true;
}

// Retail: 0x0040c190
bool CFLServerApp::ReadFreelancerINI(const char* path)
{
    INIReader reader;
    bool dataPath = false;
    if (!reader.Open(path, false))
        return dataPath;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Freelancer"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("Data path"))
                {
                    DALib::OpenData(reader.GetValueString());
                    dataPath = true;
                }
                else if (reader.IsValue("AppGUID"))
                {
                    GUID guid;
                    m_ServerControl.SetAppGUID(ParseGUID(reader.GetValueString(), &guid));
                }
            }
        }
        else if (reader.IsHeader("ListServer"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("hostname"))
                {
                    m_ServerControl.SetListServerHost(reader.GetValueString());
                }
                else if (reader.IsValue("port"))
                {
                    m_ServerControl.SetListServerPort((int)reader.GetValueFloat(0));
                }
            }
        }
        else if (reader.IsHeader("Resources"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("DLL"))
                {
                    AddResourceDll(LoadLibraryA(reader.GetValueString()));
                }
            }
        }
    }
    return dataPath;
}

// Publishes the session to the list server: the session name, then "GameOpts" (ports, max
// players, password flag, PvP, new players, signature, server id) and "GameDesc" (the
// description).
// Retail: 0x0040c6f0
bool CFLServerApp::UpdateGunReport()
{
    if (!m_ServerControl.ListServerReporting)
    {
        return true;
    }
    bool result = true;
    WaitForSingleObject(g_AppMutex, INFINITE);
    IGunHost* host = m_GunWrapper != NULL ? m_GunWrapper->GetHost() : NULL;
    if (host != NULL && host->CreateSession(m_ServerControl.ServerName.c_str()) == 0)
    {
        wchar_t text[0x400];
        wchar_t* cursor = text;
        std::vector<unsigned long> ports;
        GetRemoteClientPort(ports);
        std::vector<unsigned long>::iterator it = ports.begin();
        while (it != ports.end())
        {
            cursor += _swprintf(cursor, L"%u", *it);
            ++it;
            if (it == ports.end())
            {
                break;
            }
            wcscat(cursor, L",");
            cursor += 1;
        }
        const wchar_t* password = m_ServerControl.ServerPassword.c_str();
        _swprintf(cursor, L":%d:%d:%d:%d:%S:%d", m_ServerControl.GetStartupInfo().MaxPlayers,
            wcslen(password) > 0 ? 1 : 0, (int)m_ServerControl.GetAllowPvp(),
            (int)m_ServerControl.GetAllowNewPlayers(), g_Server.GetServerSig(), g_Server.GetServerID());
        host->SetProperty(GUN_SESSION_ITEM, "GameOpts", text);
        host->SetProperty(GUN_SESSION_ITEM, "GameDesc", m_ServerControl.ServerDescription.c_str());
    }
    else
    {
        result = false;
    }
    ReleaseMutex(g_AppMutex);
    return result;
}

LPCTSTR CFLServerApp::GetServerTitle() const
{
    return m_ServerControl.Title;
}

// Saves the frame size of the console, because the summary has a fixed size. Returns the old
// view.
// Retail: 0x0040d420
CView* CFLServerApp::SwitchView()
{
    CFrameWnd const* frame = static_cast<CFrameWnd*>(m_pMainWnd);
    CView* oldView = frame->GetActiveView();
    CView* newView = m_MainView;
    if (oldView == m_MainView)
    {
        GetWindowRect(m_pMainWnd->m_hWnd, &m_ConsoleFrameRect);
        newView = m_SummaryForm;
    }

    // The active view must have the id AFX_IDW_PANE_FIRST.
    LONG oldID = GetWindowLongA(oldView->m_hWnd, GWL_ID);
    LONG newID = GetWindowLongA(newView->m_hWnd, GWL_ID);
    SetWindowLongA(oldView->m_hWnd, GWL_ID, newID);
    SetWindowLongA(newView->m_hWnd, GWL_ID, oldID);
    oldView->ShowWindow(SW_HIDE);
    newView->ShowWindow(SW_SHOW);

    HWND frameWnd = m_pMainWnd->GetSafeHwnd();
    if (newView == m_SummaryForm)
    {
        SetWindowLongA(frameWnd, GWL_STYLE, GetWindowLongA(frameWnd, GWL_STYLE) & ~WS_THICKFRAME);
    }
    else
    {
        SetWindowLongA(frameWnd, GWL_STYLE, GetWindowLongA(frameWnd, GWL_STYLE) | WS_THICKFRAME);
    }

    static_cast<CFrameWnd*>(m_pMainWnd)->SetActiveView(newView, TRUE);
    static_cast<CFrameWnd*>(m_pMainWnd)->RecalcLayout(TRUE);
    InvalidateRect(newView->m_hWnd, NULL, TRUE);

    if (newView == m_SummaryForm)
    {
        m_SummaryForm->ResizeParentToFit(FALSE);
        return oldView;
    }
    m_pMainWnd->SetWindowPos(NULL, 0, 0, m_ConsoleFrameRect.right - m_ConsoleFrameRect.left,
        m_ConsoleFrameRect.bottom - m_ConsoleFrameRect.top, SWP_NOMOVE | SWP_NOZORDER);
    return oldView;
}

// Retail: 0x0040cae0
void CFLServerApp::OnAppAbout()
{
    CAboutDlg aboutDlg;
    aboutDlg.DoModal();
}

// Retail: 0x0040cf50
void CFLServerApp::OnDebugDebug()
{
}

// Retail: 0x0040cf40
void CFLServerApp::OnDebugAIDebugger()
{
}

// Retail: 0x0040cf60
void CFLServerApp::OnUpdateDisabled(CCmdUI* cmdUI)
{
    cmdUI->Enable(FALSE);
}

// Retail: 0x0040d050
void CFLServerApp::OnUpdateNeedsServer(CCmdUI* cmdUI)
{
    cmdUI->Enable(m_StartupThread == NULL);
}

// Retail: 0x0040d070
void CFLServerApp::OnEditAccounts()
{
    CAccountsDlg accountsDlg(NULL);
    accountsDlg.DoModal();
}

// Retail: 0x0040d1f0
void CFLServerApp::OnChatPlayer()
{
    if (g_ChoosePlayerDlg.m_hWnd != NULL)
    {
        g_ChoosePlayerDlg.ShowWindow(SW_SHOW);
        BringWindowToTop(g_ChoosePlayerDlg.m_hWnd);
        return;
    }
    g_ChoosePlayerDlg.Create(CChoosePlayerDlg::IDD, NULL);
    g_ChoosePlayerDlg.ShowWindow(SW_SHOW);
}

// Retail: 0x0040d250
void CFLServerApp::OnChatStarSystem()
{
    if (g_SelectStarSystemDlg.m_hWnd != NULL)
    {
        g_SelectStarSystemDlg.ShowWindow(SW_SHOW);
        BringWindowToTop(g_SelectStarSystemDlg.m_hWnd);
        return;
    }
    g_SelectStarSystemDlg.Create(CSelectStarSystemDlg::IDD, NULL);
    g_SelectStarSystemDlg.ShowWindow(SW_SHOW);
}

// Retail: 0x0040d2b0
void CFLServerApp::OnChatUniverse()
{
    if (g_UniverseChatDlg.m_hWnd != NULL)
    {
        g_UniverseChatDlg.ShowWindow(SW_SHOW);
        BringWindowToTop(g_UniverseChatDlg.m_hWnd);
        return;
    }
    g_UniverseChatDlg.Create(CUniverseChatDlg::IDD, NULL);
    g_UniverseChatDlg.ShowWindow(SW_SHOW);
}

// Retail: 0x0040d310
void CFLServerApp::OnServerNews()
{
    CServerNewsDlg newsDlg(NULL);
    newsDlg.DoModal();
}

// Retail: 0x0040d400
void CFLServerApp::OnDebugCrashMe()
{
    *(volatile char*)0 = 0;
}

// Retail: 0x0040d580
void CFLServerApp::OnUpdateViewConsole(CCmdUI* cmdUI)
{
    if (static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_MainView)
    {
        cmdUI->Enable(FALSE);
        cmdUI->SetCheck(1);
        return;
    }
    cmdUI->Enable(TRUE);
    cmdUI->SetCheck(0);
}

// Retail: 0x0040d5c0
void CFLServerApp::OnUpdateViewStatusSummary(CCmdUI* cmdUI)
{
    if (static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_SummaryForm)
    {
        cmdUI->Enable(FALSE);
        cmdUI->SetCheck(1);
        return;
    }
    cmdUI->Enable(TRUE);
    cmdUI->SetCheck(0);
}

// Retail: 0x0040d600
void CFLServerApp::OnSwitchView()
{
    SwitchView();
}
