// The FLServer.exe application: InitInstance parses the command line, loads freelancer.ini and
// the resource DLLs, creates the frame, document and views, and starts the startup thread;
// ExitInstance and BeginShutdown stop the server.
//
// Also here: the server thread (IServerImpl::Update / ElapseTime at 30 Hz), the list-server
// ("gun") thread, the startup and shutdown threads, the server and app locks, and the menu
// command handlers. The class is declared in FLServerApp.h.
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
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "Common/Timing.h"
#include "Resources/StringIDs.h"
#include "DACOM/FdumpSeverity.h"

#include <afxpriv.h>
#include <float.h>
#include <stdio.h>
#include <wchar.h>
#include <mmsystem.h>
#include <vector>

// FLServer.exe application TU.

CFLServerApp g_TheApp;
CFLServerApp* g_App = NULL;

// Guards m_GunWrapper and the gun thread's work.
HANDLE g_AppMutex = CreateMutexA(NULL, FALSE, NULL);
// The named "FreelancerCoopMutex". Nothing reads the handle; holding the named mutex for the
// process lifetime is its only effect.
HANDLE g_CoopMutex = CreateMutexA(NULL, FALSE, "FreelancerCoopMutex");
// Held by the server thread around IServerImpl::Update; LockServer / UnlockServer below.
HANDLE g_ServerMutex = CreateMutexA(NULL, FALSE, NULL);

int g_ServerRunning = 0;         // server and gun thread loop while set
HANDLE g_ServerThread = NULL;
DWORD g_ServerThreadID = 0;
HANDLE g_GunThread = NULL;

// Constants local to this file.
namespace
{
    // The resource ids of ServerResources.dll the AppWizard names: the main frame's menu and
    // icon, the in-place container menu and the "OLE initialization failed" string.
    constexpr UINT IDR_MAINFRAME = 128;
    constexpr UINT IDR_CNTR_INPLACE = 6;
    constexpr UINT IDP_OLE_INIT_FAILED = 100;

    // The exit code of StartupThreadProc when IServerImpl::Startup succeeded.
    constexpr UINT STARTUP_SUCCEEDED = 1;
    constexpr UINT STARTUP_FAILED = 0;

    // The gun thread runs once a second and re-makes a list server connection after 13 hours.
    constexpr DWORD GUN_THREAD_PERIOD_MILLISECONDS = 1000;
    constexpr unsigned int GUN_RECONNECT_SECONDS = 13 * 60 * 60;
    // The gun host's item of the session.
    constexpr unsigned long GUN_SESSION_ITEM = 0;

    // The control word bits _control87 sets without unmasked exceptions: every bit below the
    // denormal control.
    constexpr unsigned int FPU_CONTROL_LOW_BITS = 0xfffff;

    // BeginShutdown waits for the server thread at most this many times this long.
    constexpr int SHUTDOWN_WAIT_TRIES = 600;
    constexpr DWORD SHUTDOWN_WAIT_MILLISECONDS = 100;
} // namespace

// Variables local to this file.
namespace
{
    // The CGunWrapper status the gun thread last logged.
    IGunConnection::ConnectStatus s_LastGunStatus = IGunConnection::STATUS_NONE;
    // Server frames run since startup (incremented by the server thread, no reader).
    unsigned int s_ServerFrameCount = 0;
    // The server thread's frame period in seconds (1/30). Nothing writes it.
    float s_ServerFramePeriod = 1.0f / 30.0f;
} // namespace

// The loading screen InitInstance registers with Common: both functions are empty, so
// Common's progress refreshes do nothing in the server.
class CServerLoadingScreen : public ILoadingScreen
{
public:
	// Retail: 0x0040b350
	virtual void Refresh() override {}
	// Retail: 0x0040b360
	virtual void Start() override {}    // never called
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

// Takes the server mutex; a thread other than the server thread keeps its
// message queue pumped while it waits.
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

// The wizard's About box, with an empty DoDataExchange and an empty message map.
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

// The menu command ids of ServerResources.dll's menu 128 that have no MFC name.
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

// Ids from ServerResources.dll's menu 128.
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
    // Installed as DALib's g_CriticalWarningFn by InitInstance. Shows the warning
    // with Yes/No; anything but Yes ends the process.
    // Retail: 0x0040b740
    bool __cdecl CriticalWarning(unsigned int code, const char* text)
    {
    	wchar_t title[0x100];
    	wchar_t message[0x1000];
    	if (LoadIDsString(NULL, IDS_FREELANCER_CRITICAL_WARNING, title, _countof(title)) == 0)
    	{
    		wcscpy(title, L"Freelancer Critical Warning");
    	}
    	if (LoadIDsString(NULL, code, message, _countof(message)) == 0)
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

    // Runs IServerImpl::Startup; exit code STARTUP_SUCCEEDED when it succeeded.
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

    // Runs IServerImpl::Shutdown.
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

    // The list-server (gun) thread: once a second, under g_AppMutex, creates the
    // CGunWrapper when there is none, pumps it and logs its status changes.
    // Retail: 0x0040afc0
    DWORD WINAPI GunThreadProc(LPVOID)
    {
    	HRESULT result = CoInitialize(NULL);
    	unsigned int connectTime = 0;
    	wchar_t versionText[0x400];
    	while (g_ServerRunning != 0)
    	{
    		WaitForSingleObject(g_AppMutex, INFINITE);
    		CGunWrapper* wrapper = g_App->GetGunWrapper();
    		if (wrapper == NULL)
    		{
    			_swprintf(versionText, L"%d", g_ServerVersion);
    			ServerControl& control = g_App->GetServerControl();
    			wrapper = new CGunWrapper("..\\exe\\gundll.dll", control.AppGUID,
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
    				CString text;
    				switch (status)
    				{
    				case IGunConnection::STATUS_CONNECTING:
    					LoadStringChecked(text, IDS_LIST_SERVER_CONNECTING);
    					ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
    					break;
    				case IGunConnection::STATUS_FAILED:
    					LoadStringChecked(text, IDS_LIST_SERVER_CONNECT_FAILED);
    					ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
    					break;
    				case IGunConnection::STATUS_DISCONNECTED:
    					LoadStringChecked(text, IDS_LIST_SERVER_CONNECTION_LOST);
    					ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
    					delete wrapper;
    					g_App->SetGunWrapper(NULL);
    					break;
    				case IGunConnection::STATUS_CONNECTED:
    					connectTime = timeGetTime() / 1000;
    					LoadStringChecked(text, IDS_LIST_SERVER_CONNECTED);
    					ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
    					LoadStringChecked(text, IDS_LIST_SERVER_SENDING_INFO);
    					ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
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

    // The FPU setup of InitInstance and the server thread:
    // "unmask FPU exceptions" clears the zero-divide / overflow / invalid masks of the current
    // control word, otherwise every exception is masked with 53-bit precision.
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
        int const savedLevel = g_App->GetServerControl().LogLevel;
        g_App->GetServerControl().SetLogLevel(LOG_LEVEL_TRACE1);
        CString text;
        LoadStringChecked(text, IDS_SERVER_RUNNING);
        ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
        g_App->GetServerControl().SetLogLevel(savedLevel);
        return static_cast<CFLServerDoc*>(g_App->GetMainDocument());
    }

    // Sample before sleeping. Time spent asleep contributes to the next tick.
    // Retail: 0x0040cb40
    DWORD WINAPI ServerThreadProc(LPVOID)
    {
        HRESULT const result = CoInitialize(NULL);
        CFLServerDoc* const document = InitializeServerThread();
        long long lastTicks = Timing::ReadTicks();
        srand(timeGetTime());
        while (g_ServerRunning != 0)
        {
            long long const ticks = Timing::ReadTicks();
            double const elapsed = Timing::Seconds(ticks - lastTicks);
            if ((double)s_ServerFramePeriod > elapsed)
                SleepEx((DWORD)(long)(((double)s_ServerFramePeriod - elapsed) * 1000.0), FALSE);

            // The load display includes the permission wait, but excludes the frame cap.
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
            ++s_ServerFrameCount;
            GiveClientRunPermission();
            DWORD const frameEnd = timeGetTime();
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


// Show the frame before loading game data. Start the server asynchronously after configuration.
// Retail: 0x0040b840
BOOL CFLServerApp::InitInstance()
{
	HMODULE eulaModule = LoadLibraryA("..\\EBUEula.dll");
	if (eulaModule == NULL)
	{
		eulaModule = LoadLibraryA("EBUEula.dll");
		if (eulaModule == NULL)
		{
			MessageBoxA(NULL, "FreeLancer failed to attach to EBUEula.dll.", "Notice", MB_ICONHAND);
			return FALSE;
		}
	}
	typedef int (__cdecl* EbuEulaFn)(const char* registryKey, const char* eulaPath,
		const char* warrantyPath, int flag);
	EbuEulaFn ebuEula = (EbuEulaFn)GetProcAddress(eulaModule, "EBUEula");
	if (ebuEula == NULL)
	{
		FreeLibrary(eulaModule);
		MessageBoxA(NULL, "FreeLancer failed to find EBUEula entry point.", "Notice", MB_ICONHAND);
		return FALSE;
	}
	const char* warrantyPath = GetFileAttributesA("..\\Warranty.rtf") != INVALID_FILE_ATTRIBUTES
		? "..\\Warranty.rtf" : NULL;
	int accepted = ebuEula("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0",
		"..\\EULA.rtf", warrantyPath, 1);
	FreeLibrary(eulaModule);
	if (accepted == 0)
	{
		return FALSE;
	}

	g_CriticalWarningFn = CriticalWarning;

	char modulePath[MAX_PATH] = {};
	GetModuleFileNameA(GetModuleHandleA(NULL), modulePath, MAX_PATH);
	unsigned int major;
	unsigned int minor;
	unsigned int build;
	if (DACOM_GetDllVersion(modulePath, &major, &minor, &build) != 0)
	{
		major = 1;
		minor = 0;
		build = 0xb;
	}
	g_ServerVersion = (((minor & 0xff) | (major << 8)) << 16) | (build & 0xffff);

	// Decomp-only: the decomp's own texts, then the test for the two resource DLLs the server
	// loads below, which are taken from the game installation. Without
	// ServerResources.dll the window has no menus and dialogs, without resources.dll the game
	// texts the server shows are empty; the start ends here with a message that names the file.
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

	CFrameWnd* frame = static_cast<CFrameWnd*>(m_pMainWnd);
	m_MainView = frame->GetActiveView();
	m_SummaryForm = new CFLSummaryForm;
	m_MainDocument = frame->GetActiveDocument();

	CCreateContext context;
	context.m_pCurrentDoc = m_MainDocument;
	CRect rect(0, 0, 0, 0);
	{
		CString name;
		LoadStringChecked(name, IDS_FREELANCER_SERVER);
		// CFormView::Create is protected in MFC 14, so the call goes through the public virtual
		// CWnd::Create.
		static_cast<CWnd*>(m_SummaryForm)->Create(NULL, name, WS_CHILD, rect, m_pMainWnd, AFX_IDW_PANE_FIRST + 1, &context);
		SendMessageA(m_SummaryForm->m_hWnd, WM_INITIALUPDATE, 0, 0);
	}
	SwitchView();
	if (m_SummaryForm != NULL)
	{
		m_SummaryForm->ResizeParentToFit(FALSE);
	}
	m_pMainWnd->ShowWindow(SW_SHOW);

	RegisterLoadingScreen(&s_ServerLoadingScreen);

	m_ServerControl.SetINIPath(modulePath);
	m_ServerControl.SetClientModulePath("RemoteClient.dll");
	{
		int savedLevel = m_ServerControl.LogLevel;
		m_ServerControl.SetLogLevel(LOG_LEVEL_TRACE1);
		CString text;
		LoadStringChecked(text, IDS_LOADING_INITIAL_DATA);
		ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
		m_ServerControl.SetLogLevel(savedLevel);
	}
	// The notice of [Developer] server_traffic_panes, read by the frame's OnCreate.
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
	// Decomp-only: decomp_extended.ini in the data folder just opened and beside the EXE, or the
	// file [Data] decomp_extended names; its keys hold their values from here on. Its log lines
	// wait for DataConfig.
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

// Runs PollStartupThread and ignores its result.
// Retail: 0x0040d670
BOOL CFLServerApp::OnIdle(LONG count)
{
	PollStartupThread();
	return CWinApp::OnIdle(count);
}

// Pumping messages while waiting for the server can reenter shutdown. Mark it in progress before
// the first wait.
// Retail: 0x0040b510
bool CFLServerApp::BeginShutdown()
{
	if (m_ShuttingDown)
	{
		return true;
	}
	m_ShuttingDown = true;
	if (g_ServerRunning != 0)
	{
		g_ServerRunning = 0;
		if (g_ServerThread != NULL)
		{
			// Up to SHUTDOWN_WAIT_TRIES waits, pumping the UI between them; a failed pump or the
			// last wait kills the server thread.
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

// Release the worker and clear the shutdown flag once the wait stops timing out.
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

// Both the idle loop and the shutdown dialog can finish startup and launch the worker threads.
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

// Only a successful startup launches the workers. Even a failed startup sets the session
// information and opens the bandwidth log.
// Retail: 0x0040bf50
bool CFLServerApp::OnServerStartupFinished(bool started)
{
	if (started)
	{
		g_ServerRunning = 1;
		int savedLevel = m_ServerControl.LogLevel;
		m_ServerControl.SetLogLevel(LOG_LEVEL_TRACE1);
		{
			CString text;
			LoadStringChecked(text, IDS_STARTING_LOGIC_THREAD);
			ServerLogf(ErrorCode{ FDUMP_TRACE1 }, (LPCTSTR)text);
		}
		m_ServerControl.SetLogLevel(savedLevel);
		// KERNEL32 CreateThread; the CWinThread member hides the name here.
		g_ServerThread = ::CreateThread(NULL, 0, ServerThreadProc, NULL, 0, &g_ServerThreadID);
		if (g_ServerThread == NULL)
		{
			g_ServerRunning = 0;
			return false;
		}
		g_GunThread = m_ServerControl.ListServerReporting
			? ::CreateThread(NULL, 0, GunThreadProc, NULL, 0, NULL) : NULL;
	}
	SetRemoteClientSessionName(m_ServerControl.ServerName.c_str());
	SetRemoteClientPassword(m_ServerControl.ServerPassword.c_str());
	SetRemoteClientResponseData(m_ServerControl.GetAllowPvp() != 0, m_ServerControl.GetAllowNewPlayers() != 0,
		(int)g_ServerVersion, m_ServerControl.ServerDescription.c_str(), g_Server.GetServerID(),
		g_Server.GetServerSig());
	static_cast<CMainFrame*>(m_pMainWnd)->OpenBandwidthLog(m_ServerControl.BandwidthLogPath);
	return true;
}

// Returns whether a [Freelancer] "Data path" was found and passed to DALib::OpenData.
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
		else if (reader.IsHeader("Server"))
		{
			// "death_penalty" is tested, and the answer is ignored.
			while (reader.ReadValue())
			{
				reader.IsValue("death_penalty");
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

// Publishes the session description to the list server through the gun
// host: the session name, then "GameOpts" (ports, max players, password flag, PvP, new
// players, signature, server id) and "GameDesc" (the description).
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

// Save the console frame size while the fixed-size summary is visible. Return the old view.
// Retail: 0x0040d420
CView* CFLServerApp::SwitchView()
{
	CFrameWnd* frame = static_cast<CFrameWnd*>(m_pMainWnd);
	CView* oldView = frame->GetActiveView();
	CView* newView = m_MainView;
	if (oldView == m_MainView)
	{
		GetWindowRect(m_pMainWnd->m_hWnd, &m_ConsoleFrameRect);
		newView = m_SummaryForm;
	}

	// The two views swap control ids so the active one is always AFX_IDW_PANE_FIRST.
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

// Enabled once the startup thread has finished.
// Retail: 0x0040d050
void CFLServerApp::OnUpdateNeedsServer(CCmdUI* cmdUI)
{
	cmdUI->Enable(m_StartupThread == NULL);
}

// Modal "Manage Accounts & Characters".
// Retail: 0x0040d070
void CFLServerApp::OnEditAccounts()
{
	CAccountsDlg accountsDlg(NULL);
	accountsDlg.DoModal();
}

// The modeless "Choose A Player" box: brought to the front when it already
// exists, created otherwise.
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

// The modeless "Select A Star System" box, as OnChatPlayer.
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

// The modeless universe chat box (dialog 0x92), as OnChatPlayer.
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

// Modal "Edit Server News".
// Retail: 0x0040d310
void CFLServerApp::OnServerNews()
{
	CServerNewsDlg newsDlg(NULL);
	newsDlg.DoModal();
}

// "Crash Me": a deliberate write through a null pointer.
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
