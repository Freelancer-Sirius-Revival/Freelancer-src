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
#include "Decomp/TextBuffer.h"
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

CFLServerApp* g_App = nullptr;

// Variables local to this file.
namespace
{
    CFLServerApp s_TheApp;

    // Guards m_GunWrapper and the gun thread's work.
    HANDLE const s_AppMutex = CreateMutexA(nullptr, FALSE, nullptr);
    // Nothing reads the handle; the named mutex only has to exist while the process runs.
    HANDLE const s_CoopMutex = CreateMutexA(nullptr, FALSE, "FreelancerCoopMutex");
    // Held by the server thread around IServerImpl::Update.
    HANDLE const s_ServerMutex = CreateMutexA(nullptr, FALSE, nullptr);

    HANDLE s_ServerThread = nullptr;
    DWORD s_ServerThreadID = 0;
    HANDLE s_GunThread = nullptr;
} // namespace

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
    WaitForSingleObject(s_AppMutex, INFINITE);
}

// Retail: 0x0040afb0
void UnlockApp()
{
    ReleaseMutex(s_AppMutex);
}

// Every thread but the server thread keeps its message queue pumped while it waits.
// Retail: 0x0040cf90
void LockServer()
{
    if (GetCurrentThreadId() == s_ServerThreadID)
    {
        WaitForSingleObject(s_ServerMutex, INFINITE);
        return;
    }
    if (MsgWaitForMultipleObjects(1, &s_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
        return;

    MSG msg;
    do
    {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
        {
            AfxGetApp()->PumpMessage();
        }
    } while (MsgWaitForMultipleObjects(1, &s_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1);
}

// Retail: 0x0040d040
void UnlockServer()
{
    ReleaseMutex(s_ServerMutex);
}

class CAboutDlg : public CDialog
{
public:
    enum { IDD = 100 };

    CAboutDlg() : CDialog(IDD, nullptr) {}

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
    : CWinApp(nullptr)
{
    g_App = this;
}

// Retail: 0x0040b420
CFLServerApp::~CFLServerApp()
{
    if (m_RichEditModule != nullptr)
    {
        FreeLibrary(m_RichEditModule);
        m_RichEditModule = nullptr;
    }
    g_App = nullptr;
}

// Helpers local to this file.
namespace
{
    // DALib's g_CriticalWarningFn. Any answer but Yes ends the process.
    // Retail: 0x0040b740
    bool __cdecl CriticalWarning(unsigned int code, const char* text)
    {
        wchar_t title[0x100];
        wchar_t warning[0x1000];
        if (LoadIDsString(IDS_FREELANCER_CRITICAL_WARNING, title, _countof(title)) == 0)
        {
            CopyToBuffer(title, L"Freelancer Critical Warning");
        }
        if (LoadIDsString(code, warning, _countof(warning)) == 0)
        {
            CopyToBuffer(warning, L"Freelancer has encountered an unknown issue.\n");
        }
        CStringW message(warning);
        if (text != nullptr)
        {
            message += L"\n\n";
            message += CStringW(text);
        }
        if (MessageBoxW(nullptr, message, title, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES)
        {
            exit(EXIT_FAILURE);
        }
        return true;
    }

    // Retail: 0x0040be90
    UINT __cdecl StartupThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(nullptr);
        UINT started = g_Server.Startup(s_TheApp.GetServerControl().GetStartupInfo()) ? STARTUP_SUCCEEDED : STARTUP_FAILED;
        if (result == S_OK || result == S_FALSE)
        {
            CoUninitialize();
        }
        return started;
    }

    // Retail: 0x0040b710
    UINT __cdecl ShutdownThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(nullptr);
        g_Server.Shutdown();
        if (result == S_OK || result == S_FALSE)
        {
            CoUninitialize();
        }
        return 1;
    }

    // Retail: 0x0040afc0
    DWORD WINAPI GunThreadProc(LPVOID)
    {
        HRESULT result = CoInitialize(nullptr);
        while (s_ServerRunning)
        {
            g_App->UpdateListServer();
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
        FILE* motdFile = fopen(g_Players.GetLocalUserPath("motd.dat").c_str(), "rb");
        if (motdFile == nullptr)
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
        if (g_App == nullptr)
            return nullptr;

        SetupServerFpu(g_App->GetServerControl().UnmaskFpuExceptions);
        AlwaysLogResourceString(g_App->GetServerControl(), IDS_SERVER_RUNNING);
        return static_cast<CFLServerDoc*>(g_App->GetMainDocument());
    }

    // The time is read before the sleep, so the time asleep counts for the next tick.
    // Retail: 0x0040cb40
    DWORD WINAPI ServerThreadProc(LPVOID)
    {
        HRESULT const result = CoInitialize(nullptr);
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
            ReleaseMutex(s_ServerMutex);

            Timing::Read();
            GiveClientRunPermission();
            DWORD const frameEnd = timeGetTime();
            // Decomp-only.
            ServerPluginsSetFrameTime(frameEnd - frameStart);
            if (document == nullptr)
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
        if (eulaModule == nullptr)
        {
            eulaModule = LoadLibraryA("EBUEula.dll");
            if (eulaModule == nullptr)
            {
                MessageBoxA(nullptr, "FreeLancer failed to attach to EBUEula.dll.", "Notice", MB_ICONHAND);
                return false;
            }
        }
        typedef int (__cdecl* EbuEulaFn)(const char* registryKey, const char* eulaPath,
            const char* warrantyPath, int checkFirstRun);
        EbuEulaFn ebuEula = (EbuEulaFn)GetProcAddress(eulaModule, "EBUEula");
        if (ebuEula == nullptr)
        {
            FreeLibrary(eulaModule);
            MessageBoxA(nullptr, "FreeLancer failed to find EBUEula entry point.", "Notice", MB_ICONHAND);
            return false;
        }
        const char* warrantyPath = GetFileAttributesA("..\\Warranty.rtf") != INVALID_FILE_ATTRIBUTES
            ? "..\\Warranty.rtf" : nullptr;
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
    static_cast<CWnd*>(m_SummaryForm)->Create(nullptr, name, WS_CHILD, rect, m_pMainWnd, AFX_IDW_PANE_FIRST + 1, &context);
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
    GetModuleFileNameA(GetModuleHandleA(nullptr), modulePath, MAX_PATH);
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
    if (resourceModule != nullptr)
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

    if (m_RichEditModule == nullptr)
    {
        m_RichEditModule = LoadLibraryA("RICHED20.DLL");
        if (m_RichEditModule == nullptr)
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
    if (m_SummaryForm != nullptr)
    {
        m_SummaryForm->ResizeParentToFit(FALSE);
    }
    m_pMainWnd->ShowWindow(SW_SHOW);
    commandLine.LogErrors();

    RegisterLoadingScreen(&s_ServerLoadingScreen);

    m_ServerControl.SetINIPath(modulePath);
    m_ServerControl.SetClientModulePath("RemoteClient.dll");
    AlwaysLogResourceString(m_ServerControl, IDS_LOADING_INITIAL_DATA);
    WriteServerTrafficPanesNotice();

    UpdateWindow(m_pMainWnd->m_hWnd);
    RedrawWindow(m_pMainWnd->m_hWnd, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    RedrawWindow(m_SummaryForm->m_hWnd, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);

    if (!DALib::Startup(nullptr, "DACOMsrv.ini"))
    {
        return FALSE;
    }
    ReadFreelancerINI(m_ServerControl.INIPath.c_str());
    ReadFreelancerINI(m_ServerControl.LocalServerINIPath.c_str());
    // Decomp-only: decomp_extended.ini from the data folder just opened and from beside the EXE,
    // or the file that [Data] decomp_extended names.
    DecompExtended::LoadAtStart(m_ServerControl.INIPath.c_str(), nullptr);

    CServerConfigDlg configDlg(nullptr);
    if (configDlg.DoModal() != IDOK)
    {
        return FALSE;
    }
    UpdateWindow(m_pMainWnd->m_hWnd);
    SetServerLogFunction(ServerLogf);
    DoWaitCursor(1);
    m_StartupThread = AfxBeginThread(StartupThreadProc, nullptr, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED, nullptr);
    if (m_StartupThread == nullptr)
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
    DALib::Shutdown(nullptr);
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
    if (WaitForSingleObject(s_ServerThread, SHUTDOWN_WAIT_MILLISECONDS) == WAIT_TIMEOUT)
    {
        for (;;)
        {
            MSG msg;
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
            {
                if (!PumpMessage())
                {
                    TerminateThread(s_ServerThread, 0);
                    break;
                }
            }
            if (--tries == 0)
            {
                TerminateThread(s_ServerThread, 0);
                break;
            }
            if (WaitForSingleObject(s_ServerThread, SHUTDOWN_WAIT_MILLISECONDS) != WAIT_TIMEOUT)
            {
                break;
            }
        }
    }
    CloseHandle(s_ServerThread);
    s_ServerThread = nullptr;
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
        if (s_ServerThread != nullptr)
        {
            WaitForServerThread();
        }
        if (s_GunThread != nullptr)
        {
            WaitForSingleObject(s_GunThread, INFINITE);
            CloseHandle(s_GunThread);
            s_GunThread = nullptr;
        }
    }

    LockApp();
    m_GunWrapper.reset();
    UnlockApp();

    m_ShutdownThread = AfxBeginThread(ShutdownThreadProc, nullptr, THREAD_PRIORITY_HIGHEST, 0, CREATE_SUSPENDED, nullptr);
    if (m_ShutdownThread != nullptr)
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
    if (m_ShutdownThread == nullptr)
        return true;

    if (WaitForSingleObject(m_ShutdownThread->m_hThread, 0) == WAIT_TIMEOUT)
    {
        return false;
    }
    delete m_ShutdownThread;
    m_ShutdownThread = nullptr;
    m_ShuttingDown = false;
    return true;
}

// Retail: 0x0040c100
bool CFLServerApp::PollStartupThread()
{
    if (m_StartupThread == nullptr)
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
        m_StartupThread = nullptr;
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
        s_ServerThread = ::CreateThread(nullptr, 0, ServerThreadProc, nullptr, 0, &s_ServerThreadID);
        if (s_ServerThread == nullptr)
        {
            s_ServerRunning = false;
            return false;
        }
        s_GunThread = m_ServerControl.ListServerReporting
            ? ::CreateThread(nullptr, 0, GunThreadProc, nullptr, 0, nullptr) : nullptr;
    }
    SetRemoteClientSessionName(m_ServerControl.ServerName.c_str());
    SetRemoteClientPassword(m_ServerControl.ServerPassword.c_str());
    SetRemoteClientResponseData(m_ServerControl.GetAllowPvp(), m_ServerControl.GetAllowNewPlayers(),
        (int)g_ServerVersion, m_ServerControl.ServerDescription.c_str(), g_Server.GetServerID(),
        g_Server.GetServerSig());
    static_cast<CMainFrame*>(m_pMainWnd)->OpenBandwidthLog(m_ServerControl.BandwidthLogPath.c_str());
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
                    // The result is null for the GUID of zeros, which is valid here.
                    ParseGUID(reader.GetValueString(), &guid);
                    m_ServerControl.SetAppGUID(guid);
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

// Creates the CGunWrapper when there is none, pumps it and logs its status changes. A lost
// connection, and one that is GUN_RECONNECT_SECONDS old, is deleted; the next call makes a new one.
void CFLServerApp::UpdateListServer()
{
    LockApp();
    if (m_GunWrapper == nullptr)
    {
        m_GunWrapper = std::make_unique<CGunWrapper>("gundll.dll", m_ServerControl.AppGUID,
            m_ServerControl.ListServerHost.c_str(), m_ServerControl.ListServerPort,
            std::to_wstring((int)g_ServerVersion).c_str());
    }
    m_GunWrapper->Update();
    m_GunWrapper->DispatchQueue();

    IGunConnection::ConnectStatus const status = m_GunWrapper->GetStatus();
    if (status != m_LastGunStatus)
    {
        m_LastGunStatus = status;
        OnListServerStatus(status);
    }
    if (status == IGunConnection::STATUS_CONNECTED &&
        timeGetTime() / 1000 - m_GunConnectTime > GUN_RECONNECT_SECONDS)
    {
        m_GunWrapper.reset();
    }
    UnlockApp();
}

void CFLServerApp::OnListServerStatus(IGunConnection::ConnectStatus status)
{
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
        m_GunWrapper.reset();
        break;
    case IGunConnection::STATUS_CONNECTED:
        m_GunConnectTime = timeGetTime() / 1000;
        LogResourceString(IDS_LIST_SERVER_CONNECTED);
        LogResourceString(IDS_LIST_SERVER_SENDING_INFO);
        UpdateGunReport();
        break;
    }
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
    WaitForSingleObject(s_AppMutex, INFINITE);
    IGunHost* host = m_GunWrapper != nullptr ? m_GunWrapper->GetHost() : nullptr;
    if (host != nullptr && host->CreateSession(m_ServerControl.ServerName.c_str()) == 0)
    {
        std::vector<unsigned long> ports;
        GetRemoteClientPort(ports);
        CStringW options;
        for (unsigned long const port : ports)
        {
            if (!options.IsEmpty())
            {
                options += L",";
            }
            options.AppendFormat(L"%u", port);
        }
        options.AppendFormat(L":%d:%d:%d:%d:%S:%d", m_ServerControl.GetStartupInfo().MaxPlayers,
            m_ServerControl.ServerPassword.empty() ? 0 : 1, (int)m_ServerControl.GetAllowPvp(),
            (int)m_ServerControl.GetAllowNewPlayers(), g_Server.GetServerSig(), g_Server.GetServerID());
        host->SetProperty(GUN_SESSION_ITEM, "GameOpts", options);
        host->SetProperty(GUN_SESSION_ITEM, "GameDesc", m_ServerControl.ServerDescription.c_str());
    }
    else
    {
        result = false;
    }
    ReleaseMutex(s_AppMutex);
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
    InvalidateRect(newView->m_hWnd, nullptr, TRUE);

    if (newView == m_SummaryForm)
    {
        m_SummaryForm->ResizeParentToFit(FALSE);
        return oldView;
    }
    m_pMainWnd->SetWindowPos(nullptr, 0, 0, m_ConsoleFrameRect.right - m_ConsoleFrameRect.left,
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
    cmdUI->Enable(m_StartupThread == nullptr);
}

// Retail: 0x0040d070
void CFLServerApp::OnEditAccounts()
{
    CAccountsDlg accountsDlg(nullptr);
    accountsDlg.DoModal();
}

// Helpers local to this file.
namespace
{
    // Opens the modeless dialog, or brings it to the front.
    void ShowModelessDialog(CDialog& dialog, UINT templateID)
    {
        if (dialog.m_hWnd != nullptr)
        {
            dialog.ShowWindow(SW_SHOW);
            BringWindowToTop(dialog.m_hWnd);
            return;
        }
        dialog.Create(templateID, nullptr);
        dialog.ShowWindow(SW_SHOW);
    }
} // namespace

// Retail: 0x0040d1f0
void CFLServerApp::OnChatPlayer()
{
    ShowModelessDialog(g_ChoosePlayerDlg, CChoosePlayerDlg::IDD);
}

// Retail: 0x0040d250
void CFLServerApp::OnChatStarSystem()
{
    ShowModelessDialog(g_SelectStarSystemDlg, CSelectStarSystemDlg::IDD);
}

// Retail: 0x0040d2b0
void CFLServerApp::OnChatUniverse()
{
    ShowModelessDialog(g_UniverseChatDlg, CUniverseChatDlg::IDD);
}

// Retail: 0x0040d310
void CFLServerApp::OnServerNews()
{
    CServerNewsDlg newsDlg(nullptr);
    newsDlg.DoModal();
}

// Retail: 0x0040d400
void CFLServerApp::OnDebugCrashMe()
{
    *(volatile char*)0 = 0;
}

// Helpers local to this file.
namespace
{
    // The menu item of the view that is shown is checked and cannot be chosen.
    void UpdateViewItem(CCmdUI* cmdUI, bool shown)
    {
        cmdUI->Enable(!shown);
        cmdUI->SetCheck(shown);
    }
} // namespace

// Retail: 0x0040d580
void CFLServerApp::OnUpdateViewConsole(CCmdUI* cmdUI)
{
    UpdateViewItem(cmdUI, static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_MainView);
}

// Retail: 0x0040d5c0
void CFLServerApp::OnUpdateViewStatusSummary(CCmdUI* cmdUI)
{
    UpdateViewItem(cmdUI, static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_SummaryForm);
}

// Retail: 0x0040d600
void CFLServerApp::OnSwitchView()
{
    SwitchView();
}
