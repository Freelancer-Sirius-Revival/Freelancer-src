// The client entry point: WinMain, with the command-line split, the spew log, the developer
// FPU-exception trap, and the main loop that pumps messages and ticks the frame until quit.
//
// The engine start-up is InitializeEngine (Core/EngineInit.cpp); the frame is
// TickClientFrame (FrameTick.cpp).
//
// Retail: freelancer.exe, Client\main.cpp.

#include "Common/CliArch.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "FrameTick.h"
#include "Interface/ClientIMEFocus.h"
#include "ClientState.h"
#include "ClientPlugins.h"
#include "Interface/Pages/MenuNavState.h"
#include "DeveloperSwitches.h"
#include "Network/IntroConnect.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Async.h"
#include "Common/DataConfig.h"
#include "Common/ErrorHandler.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "GameFlow/CharacterInfoDB.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Space/Objects/Debris.h"
#include "Network/ConnectFlow.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Fonts/FontImp.h"
#include "GameFlow/GF.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Common/Graphics/GraphLibrary.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "DALib/Net.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/LoadingScreen.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Network/LoginMgr.h"
#include "Interface/MissionBriefing.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Space/SpaceApp.h"
#include "Interface/Win3D.h"
#include "Network/ServerConnect.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/UIPage/UIScroll.h"
#include "Common/Audio/Voice.h"
#include "Resources/StringIDs.h"
#include "SDK/DwSharedMem.h"

#include <ctype.h>
#include <float.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// "+G"/"-G" (ApplyClientCommandLineFlags); read by CLoginMgr::Login, hence outside the
// anonymous namespace (declared in LoginMgr.h).
bool g_CommandLineG = false;

// Constants local to this file.
namespace
{
    // How long the crash filter waits for one ping of dw15 and for its mutex.
    constexpr DWORD CRASH_REPORTER_WAIT_MILLISECONDS = 20000;

    // The registry's LangID is a primary language; the crash report takes the language with its
    // default sublanguage (MAKELANGID).
    constexpr DWORD LANG_ID_DEFAULT_SUBLANGUAGE = SUBLANG_DEFAULT << 10;

    // The spew log channels: every log id and every FDUMP severity up to this nibble.
    constexpr int SPEW_LOG_ALL_LOG_IDS = -1;
    constexpr int SPEW_LOG_SEVERITY_LIMIT = 7;

    // The icon of the game window in freelancer.exe's resources.
    constexpr WORD GAME_WINDOW_ICON = 0x67;

    // The version WinMain packs when the executable's version cannot be read: 1.0, build 11.
    constexpr unsigned int FALLBACK_VERSION_MAJOR = 1;
    constexpr unsigned int FALLBACK_VERSION_MINOR = 0;
    constexpr unsigned int FALLBACK_VERSION_BUILD = 0xb;

    // _access mode that tests only whether the file exists.
    constexpr int ACCESS_EXISTS = 0;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The application name InstallClientCrashFilter hands Dr. Watson (0x80 wchar, the last one
    // forced to zero).
    wchar_t s_CrashAppName[0x80];

    // The '|'-separated list of files Dr. Watson attaches: OpenSpewLog puts the spew log path
    // here, AppendDxDiagReport appends the dxdiag report. 0x410 wchar.
    wchar_t s_CrashReportFiles[0x410];

    // Whether OpenSpewLog opens the spew log ([Log] spew_log), and its file name in the user's
    // local data folder ([Log] spew_file).
    bool s_WriteSpewLog = true;
    char s_SpewFileName[0x40] = "FLSpew.txt";

    // Whether OpenSpewLog opens a console window that shows the log as well ([Log]
    // spew_to_console).
    bool s_SpewToConsole = false;
    bool s_SpewTimestamps = true;
    bool s_SpewCollapseRepeats = true;

    const DecompExtended::Key SPEW_LOG_KEYS[] = {
        DecompExtended::Bool("Log", "spew_log", &s_WriteSpewLog, true, DecompExtended::SIDE_CLIENT,
                           "The game writes its log FLSpew.txt into the user's local data folder; "
                           "false writes none, and crash reports then carry no log."),
        DecompExtended::Text("Log", "spew_file", s_SpewFileName, "FLSpew.txt",
                           DecompExtended::SIDE_CLIENT,
                           "File name of the game's log in the user's local data folder.")
            .FileName(),
        DecompExtended::Bool("Log", "spew_collapse_repeats", &s_SpewCollapseRepeats, true,
                           DecompExtended::SIDE_CLIENT,
                           "Summarise repeated messages or pairs in FLSpew.txt and the optional "
                           "console. Errors and fatal messages always appear in full."),
        DecompExtended::Bool("Log", "spew_timestamps", &s_SpewTimestamps, true,
                           DecompExtended::SIDE_CLIENT,
                           "Prefix each client log message in FLSpew.txt and the optional console "
                           "with the local date and time, including milliseconds."),
        DecompExtended::Bool("Log", "spew_to_console", &s_SpewToConsole, false,
                           DecompExtended::SIDE_CLIENT,
                           "The game opens a console window at start and writes its log lines "
                           "there too, whether or not spew_log writes the file. Closing that "
                           "window ends the game."),
    };

    DecompExtended::Registration s_SpewLogKeysRegistration(SPEW_LOG_KEYS);

    // The servers the multiplayer server list shows at every start, host:port separated by
    // commas ([ServerList] direct_servers).
    char s_DirectServers[0x200] = "127.0.0.1:2302";

    const DecompExtended::Key DIRECT_SERVER_KEYS[] = {
        DecompExtended::Text("ServerList", "direct_servers", s_DirectServers, "127.0.0.1:2302",
                           DecompExtended::SIDE_CLIENT,
                           "Comma-separated host:port entries to query directly "
                           "whenever the multiplayer server browser starts. The "
                           "-s command-line switch specifies a single server.")
            .List(),
    };

    DecompExtended::Registration s_DirectServerKeysRegistration(DIRECT_SERVER_KEYS);

    // Hands every server of [ServerList] direct_servers to the login manager, as the -s switch
    // does.
    void AddConfiguredDirectServers()
    {
        char hostPort[0x80];
        char const* cursor = s_DirectServers;
        while ((cursor = DecompExtended::NextListItem(cursor, hostPort, sizeof(hostPort))) != nullptr)
            g_LoginMgr.AddDirectServer(hostPort);
    }

    // The unhandled-exception filter InstallClientCrashFilter installs. Breakpoint and
    // single-step are left to the next handler. Everything else: close a hosted DirectPlay
    // session, then hand the crash to Dr. Watson (dw15.exe, shipped next to freelancer.exe)
    // through a 0x1c50-byte shared block and wait for it. Returns EXCEPTION_EXECUTE_HANDLER
    // unless dw15 says the process may continue.
    // Retail: 0x005a54e0
    LONG WINAPI ClientCrashFilter(EXCEPTION_POINTERS* info)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
            return EXCEPTION_CONTINUE_SEARCH;

        // Guarded by its own __try with a filter that returns 1.
        __try
        {
            CDPServer::CrashCleanup();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        SECURITY_ATTRIBUTES security;
        security.lpSecurityDescriptor = nullptr;
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;
        // PROCESS_ALL_ACCESS as the SDKs before Windows Vista define it.
        DWORD const PROCESS_ALL_ACCESS_XP = STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xfff;
        HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0,
                                            sizeof(DwSharedMem), nullptr);
        if (mapping == nullptr)
            return result;

        DwSharedMem* const block =
            static_cast<DwSharedMem*>(MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0,
                                                     0, 0));
        if (block != nullptr)
        {
            memset(block, 0, sizeof(*block));
            HANDLE const eventAlive = CreateEventA(&security, FALSE, FALSE, nullptr);
            if (eventAlive != nullptr)
            {
                HANDLE const eventDone = CreateEventA(&security, FALSE, FALSE, nullptr);
                if (eventDone != nullptr)
                {
                    HANDLE const mutex = CreateMutexA(&security, FALSE, nullptr);
                    if (mutex != nullptr)
                    {
                        if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(),
                                            GetCurrentProcess(),
                                            &block->Process, PROCESS_ALL_ACCESS_XP, TRUE, 0) != 0)
                        {
                            block->ProcessID = GetCurrentProcessId();
                            block->ThreadID = GetCurrentThreadId();
                            block->EventAlive = eventAlive;
                            block->EventDone = eventDone;
                            block->Mutex = mutex;
                            block->Size = sizeof(DwSharedMem);
                            block->ExceptionPointers = info;
                            block->ExceptionAddress =
                                info->ExceptionRecord->ExceptionAddress;
                            block->OfferFlags = 1;
                            block->LetRunFlags = 0x10;
                            wcscpy(block->FormalAppName, s_CrashAppName);
                            strcpy(block->RegSubPath,
                                   "Microsoft\\PCHealth\\ErrorReporting\\DW");
                            strcpy(block->PidRegKey,
                                   "HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\"
                                   "DigitalProductID");

                            HKEY key;
                            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                                              "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0",
                                              0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
                            {
                                DWORD langID;
                                DWORD size = sizeof(langID);
                                if (RegQueryValueExA(key, "LangID", nullptr, nullptr,
                                                     reinterpret_cast<BYTE*>(&langID),
                                                     &size) == ERROR_SUCCESS)
                                    block->LcidUI = langID + LANG_ID_DEFAULT_SUBLANGUAGE;
                                RegCloseKey(key);
                            }

                            block->BehaviorFlags = 0x100;
                            memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

                            char modulePath[MAX_PATH];
                            GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
                            MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
                                                block->ModuleFileName, MAX_PATH);

                            // dxdiag.exe is not run here, so a crash exits without hanging on
                            // dxdiag (up to 60 s).
                            memcpy(block->AdditionalFiles, s_CrashReportFiles,
                                   wcslen(s_CrashReportFiles) * sizeof(wchar_t) + sizeof(wchar_t));

                            ErrorHandler::Deactivate();

                            STARTUPINFOA startupInfo;
                            memset(&startupInfo, 0, sizeof(startupInfo));
                            startupInfo.cb = sizeof(startupInfo);
                            PROCESS_INFORMATION processInfo;
                            processInfo.hProcess = nullptr;
                            processInfo.hThread = nullptr;
                            processInfo.dwProcessId = 0;
                            processInfo.dwThreadId = 0;

                            char arguments[0x104];
                            wsprintfA(arguments, " -x -s %u", reinterpret_cast<UINT_PTR>(mapping));
                            if (CreateProcessA("dw15.exe", arguments, nullptr, nullptr, TRUE,
                                               CREATE_DEFAULT_ERROR_MODE | NORMAL_PRIORITY_CLASS,
                                               nullptr, nullptr, &startupInfo,
                                               &processInfo) == 0)
                            {
                                result = EXCEPTION_CONTINUE_SEARCH;
                            }
                            else
                            {
                                bool waiting = true;
                                do
                                {
                                    if (WaitForSingleObject(eventAlive,
                                                            CRASH_REPORTER_WAIT_MILLISECONDS) ==
                                        WAIT_OBJECT_0)
                                    {
                                        if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
                                        {
                                            waiting = false;
                                            if (block->Result == 0x10)
                                                result = EXCEPTION_CONTINUE_SEARCH;
                                        }
                                    }
                                    else
                                    {
                                        const DWORD mutexWait =
                                            WaitForSingleObject(mutex, CRASH_REPORTER_WAIT_MILLISECONDS);
                                        if (mutexWait == WAIT_TIMEOUT)
                                        {
                                            waiting = false;
                                        }
                                        else if (mutexWait == WAIT_ABANDONED)
                                        {
                                            waiting = false;
                                            ReleaseMutex(mutex);
                                        }
                                        else
                                        {
                                            if (WaitForSingleObject(eventAlive, 1) != WAIT_OBJECT_0)
                                            {
                                                SetEvent(eventDone);
                                                waiting = false;
                                            }
                                            else if (WaitForSingleObject(eventDone, 1) ==
                                                     WAIT_OBJECT_0)
                                            {
                                                waiting = false;
                                            }
                                            ReleaseMutex(mutex);
                                        }
                                    }
                                } while (waiting);
                            }
                        }
                        CloseHandle(mutex);
                    }
                    CloseHandle(eventDone);
                }
                CloseHandle(eventAlive);
            }
            UnmapViewOfFile(block);
        }
        CloseHandle(mapping);
        return result;
    }

    // Retail: 0x005a5910
    void InstallClientCrashFilter(const wchar_t* appName)
    {
        wcsncpy(s_CrashAppName, appName, _countof(s_CrashAppName));
        s_CrashAppName[_countof(s_CrashAppName) - 1] = L'\0';
        SetUnhandledExceptionFilter(ClientCrashFilter);
    }

    // Installed into DALib::g_FatalErrorFn by WinMain. Loads caption IDS_FREELANCER_FATAL_ERROR
    // and the message id from the resources, appends text, drops the render device
    // (ShutdownRenderMgr(true)), forces the cursor visible, shows the message box and exits.
    // Retail: 0x005b08a0
    void __cdecl ClientFatalError(unsigned int id, const char* text)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, _countof(caption)) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(id, message, _countof(message)) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");

        if (text != nullptr)
        {
            wcscat(message, L"\n\n");
            const size_t length = wcslen(message);
            MultiByteToWideChar(CP_ACP, 0, text, -1, message + length,
                                (int)(_countof(message) - length));
        }

        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_ClientGlobals.Window, message, caption, MB_ICONWARNING | MB_SETFOREGROUND);
        exit(1);
    }

    // Decomp-only. Installed with DACOM_SetFatalErrorDisplay by WinMain: drops the render device,
    // forces the cursor visible and shows the text under caption IDS_FREELANCER_FATAL_ERROR.
    // DACOM_FatalError ends the process after it.
    void __cdecl ClientShowFatalError(const char* text)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, _countof(caption)) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");

        wchar_t message[0x1000];
        if (MultiByteToWideChar(CP_ACP, 0, text, -1, message, _countof(message)) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");

        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_ClientGlobals.Window, message, caption, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }

    // Installed into DALib::g_CriticalWarningFn. Same text assembly
    // with caption IDS_FREELANCER_CRITICAL_WARNING; a Yes/No box. "No" drops the render device and exits; "Yes" puts the
    // cursor count back and returns true.
    // Retail: 0x005b09b0
    bool __cdecl ClientCriticalWarning(unsigned int id, const char* text)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_CRITICAL_WARNING, caption, _countof(caption)) == 0)
            wcscpy(caption, L"Freelancer Critical Warning");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(id, message, _countof(message)) == 0)
            wcscpy(message, L"Freelancer has encountered an unknown issue.\n");

        if (text != nullptr)
        {
            wcscat(message, L"\n\n");
            const size_t length = wcslen(message);
            MultiByteToWideChar(CP_ACP, 0, text, -1, message + length,
                                (int)(_countof(message) - length));
        }

        int extraShows = 0;
        while (ShowCursor(TRUE) < 0)
        {
            ++extraShows;
        }

        const bool continueFlag =
            MessageBoxW(g_ClientGlobals.Window, message, caption,
                        MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) == IDYES;
        if (!continueFlag)
        {
            ShutdownRenderMgr(true);
            exit(1);
        }

        if (extraShows >= 0)
        {
            for (int count = extraShows + 1; count != 0; --count)
                ShowCursor(FALSE);
        }
        return continueFlag;
    }

    // Writable char arrays (only RunEulaGate reads them), handed to EBUEula as-is.
    char s_EulaFile[] = "..\\EULA.rtf";
    char s_WarrantyFile[] = "..\\Warranty.rtf";

    // EBUEula.dll's "EBUEula" export as RunEulaGate calls it: four arguments, an int result
    // tested for non-zero. EBUEula.dll is the third-party binary shipped in bin\ (not Digital
    // Anvil code, not ported).
    typedef int(__cdecl* EBUEulaFn)(const char* regKey, char* eulaFile, char* warrantyFile,
                                     int param4);

    // The failure tail RunEulaGate carries twice (after both LoadLibraryA calls fail, and after
    // GetProcAddress fails): caption IDS_FREELANCER_FATAL_ERROR and message IDS_ERR_EULA_MISSING
    // with the built-in fallbacks, the render device dropped, the cursor forced visible, the
    // message box, exit(1). No text is appended.
    __declspec(noreturn) void EulaLoadFailureExit()
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, _countof(caption)) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(IDS_ERR_EULA_MISSING, message, _countof(message)) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");

        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_ClientGlobals.Window, message, caption, MB_ICONWARNING | MB_SETFOREGROUND);
        exit(1);
    }

    // The EULA gate WinMain runs after the ..\DATA probe. False (EBUEula returned
    // 0) makes WinMain return 1.
    // Retail: 0x005b2d60
    bool RunEulaGate()
    {
        HMODULE eula = LoadLibraryA("..\\EBUEula.dll");
        if (eula == nullptr)
        {
            eula = LoadLibraryA("EBUEula.dll");
            if (eula == nullptr)
                EulaLoadFailureExit();
        }

        EBUEulaFn const eulaFn = reinterpret_cast<EBUEulaFn>(GetProcAddress(eula, "EBUEula"));
        if (eulaFn == nullptr)
        {
            FreeLibrary(eula);
            EulaLoadFailureExit();
        }

        char* const warranty =
            (GetFileAttributesA(s_WarrantyFile) != INVALID_FILE_ATTRIBUTES) ? s_WarrantyFile : nullptr;

        // The registry key is the string g_FreelancerRegKey points to.
        int const result =
            eulaFn("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", s_EulaFile, warranty, 1);

        FreeLibrary(eula);
        return result != 0;
    }

    // The assert callback WinMain hands ErrorHandler::Activate. In a fullscreen session with a
    // registered Win3D the message goes to the NN_Error modal (CNNError::RunModalMessage) and the
    // result is IDIGNORE when it answers true, IDRETRY otherwise; else MessageBoxA.
    // Retail: 0x005b0b00
    int __cdecl ClientAssertHandler(const char* message, const char* caption, bool okCancel)
    {
        if (g_Display.Fullscreen != 0 && Win3DGetFirstRegistered() != nullptr)
            return CNNError::RunModalMessage(message) ? IDIGNORE : IDRETRY;
        const UINT flags =
            (okCancel ? MB_ABORTRETRYIGNORE : (MB_ICONHAND | MB_ABORTRETRYIGNORE)) |
            MB_ABORTRETRYIGNORE;
        return MessageBoxA(nullptr, message, caption, flags);
    }

    // "+G"/"-G", "+P<port>" and "+S<host:port>" in either case, the sign ignored. A token
    // without a sign matches nothing.
    // Retail: 0x005b2cb0
    void ApplyClientCommandLineFlags(const ClientCommandLine* commandLine)
    {
        for (unsigned index = 0; index < commandLine->Count; ++index)
        {
            const char* token = commandLine->Argv[index];
            char letter = 0;
            if (token[0] == '+' || token[0] == '-')
            {
                letter = (char)toupper(token[1]);
                token += 2;
            }

            if (letter == 'G' || letter == 'g')
            {
                g_CommandLineG = true;
            }
            else if (letter == 'P' || letter == 'p')
            {
                const int port = MsvcrtAtoi(token);
                if (port != 0)
                    CDPClient::SetSourcePort((unsigned long)port);
            }
            else if (letter == 'S' || letter == 's')
            {
                // Its answer is not read.
                g_LoginMgr.AddDirectServer(token);
            }
        }
    }

    // WinMain's exception filter: ShutdownRenderMgr(true), ShowCursor(TRUE),
    // EXCEPTION_CONTINUE_SEARCH.
    int ClientWinMainFilter()
    {
        ShutdownRenderMgr(true);
        ShowCursor(TRUE);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Registered with atexit right after CoInitialize, so it runs after WinMain
    // has returned.
    // Retail: 0x005b2190
    void __cdecl ClientAtExitTeardown()
    {
        // Delete the loading screen's Image and its progress bar tree, set its shut-down flag.
        CLoadingScreen::Shutdown();
        Async::Shutdown();
        if (g_ClientGlobals.CurrentState != nullptr)
        {
            g_ClientGlobals.CurrentState->Destroy();
            g_ClientGlobals.CurrentState = nullptr;
        }
        ShutdownServerConnection();
        g_LoginMgr.Reset();
        // Releases the list-server objects and frees gundll.dll here, on the main thread.
        g_LoginMgr.DestroyGun();
        // Shutdown of each singleton; CIntroFocus's is empty.
        GetIntroFocusState()->Shutdown();
        GetGameflowState()->Shutdown();
        GetSpaceState()->Shutdown();
        GetMissionBriefingState()->Shutdown();
        CharacterInfoDB::Shutdown();
        // The ToolTip singleton -- Destroy, then, re-read and still set, the deleting destructor
        // (which clears the singleton when it is this tooltip).
        if (GetNNToolTipSingleton() != nullptr)
        {
            GetNNToolTipSingleton()->Destroy();
            CNNToolTipControl* const tip = GetNNToolTipSingleton();
            delete tip;
        }
        NNRolloverDestroyGlobal();
        ChatShutdown();
        NNSystemShutdown();
        ClearButtonMontage();
        // The g_WinDebugRoot tree. The root is always null (Globals.h).
        CWin3D::DeleteTree(g_WinDebugRoot);
        CWin3D::ShutdownManager();
        ShutdownUISoundTable();
        StopAllClientSounds();
        DataConfig::Shutdown();
        GraphLibraryShutdown();
        EffectSystemShutdown();
        ClearEffectShapesFiles();
        UIScrollClearShapes();
        FontShutdown();
        ShutdownRichText();
        ShutdownDebrisArchDB();
        EffectArchShutdown();
        ClearClientVoices();
        ShutdownClientSoundArch();
        ShutdownRenderMgr(false);
        // The PerfOptions registry is the static s_Options table (PerfOptions.cpp), so there is
        // nothing to free.
        if (Reputation::Vibe::Count() != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %d REP_INSTANCE(s) orphaned\n",
                  __FILE__, __LINE__, Reputation::Vibe::Count());
        }
        Archetype::FlushMaterialCache(); // result discarded
        ALELibShutdown();
        DALib::CloseData();
        DALib::Shutdown(g_ClientGlobals.Window);
        g_LoginMgr.Cleanup(); // CDPClient::Cleanup on the login manager's client
        FreeLibrary(g_ClientGlobals.Resources);
        g_ClientGlobals.Resources = nullptr;
        ErrorHandler::Deactivate();
        FLIDMaker::Shutdown();
        StringShutdown();
        ReleaseClientIMEFocus();
        CoUninitialize();
    }
} // namespace

// Retail: 0x005b33f0
ClientCommandLine::ClientCommandLine()
{
    Count = 0;
}

// Argv points into Buffer. An empty token ends the scan, even inside a longer command line.
// Retail: 0x005b3400
void ClientCommandLine::Parse(const char* commandLine)
{
    static const char DELIMITERS[] = " \t";

    Count = 0;
    // A command line longer than the buffer is cut at its end.
    strncpy(Buffer, commandLine, sizeof(Buffer) - 1);
    Buffer[sizeof(Buffer) - 1] = '\0';

    char* cursor = Buffer;
    for (;;)
    {
        cursor += strspn(cursor, DELIMITERS);
        char* const token = cursor;
        unsigned length = 0;
        char ch = *cursor;
        while (ch != '\0')
        {
            ++cursor;
            if (strchr(DELIMITERS, ch) != nullptr)
                break;
            if (ch == '"')
            {
                // Copy up to the closing quote; a missing one ends the token (and the scan).
                char inner = *cursor;
                if (inner == '\0')
                    break;
                bool closed = false;
                do
                {
                    ++cursor;
                    if (inner == '"')
                    {
                        closed = true;
                        break;
                    }
                    token[length] = inner;
                    ++length;
                    inner = *cursor;
                } while (inner != '\0');
                if (!closed)
                    break;
            }
            else
            {
                token[length] = ch;
                ++length;
            }
            ch = *cursor;
        }

        token[length] = '\0';
        if (token[0] == '\0')
            return;
        // Words past the sixteenth are ignored.
        if (Count >= _countof(Argv))
            return;
        Argv[Count] = token;
        ++Count;
    }
}

// Enabling unmasks FP exceptions (crash on NaN/overflow/etc.).
// Retail: 0x005b27c0
void SetFpuExceptionTrap(bool enable)
{
    if (enable)
    {
        _clearfp();
        const unsigned int prev = _controlfp(0, 0);
        _control87(prev & ~(unsigned)(_EM_INVALID | _EM_ZERODIVIDE | _EM_OVERFLOW), _MCW_EM);
    }
    else
    {
        _control87(0x9001f, _MCW_EM);
    }
}

// Helpers local to this file.
namespace
{
    // Decomp-only: [Developer] allow_multiple_instances of freelancer.ini, false when the file, the
    // section or the key is absent. The test runs right after WinMain's change of directory.
    // The other [Developer] keys of the client are read by LoadDeveloperSwitches.
    bool ClientAllowsMultipleInstances(const char* iniPath)
    {
        bool allowed = false;
        INIReader reader;
        if (!reader.Open(iniPath, false))
            return false;
        if (!reader.ReadHeader())
            return false;
        do
        {
            if (reader.IsHeader("Developer"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("allow_multiple_instances"))
                        allowed = reader.GetValueBool(0);
                }
            }
        } while (reader.ReadHeader());
        return allowed;
    }
} // namespace

// The console can run independently. Only a log file opened successfully joins the crash report.
// Retail: 0x005b2800
void OpenSpewLog()
{
    // spew_to_console: a log channel on the console's output.
    if (s_SpewToConsole && AllocConsole() != FALSE)
        ErrorHandler::NewLog("CONOUT$", SPEW_LOG_ALL_LOG_IDS, SPEW_LOG_SEVERITY_LIMIT, false,
                             false, s_SpewTimestamps, s_SpewCollapseRepeats);

    char path[MAX_PATH];
    if (!GetUserLocalDataPath(path) || !s_WriteSpewLog)
        return;
    // A path that does not fit gets no log.
    if (strlen(path) + 1 + strlen(s_SpewFileName) >= sizeof(path))
        return;
    strcat(path, "\\");
    strcat(path, s_SpewFileName);
    if (ErrorHandler::NewLog(path, SPEW_LOG_ALL_LOG_IDS, SPEW_LOG_SEVERITY_LIMIT, false, false,
                             s_SpewTimestamps, s_SpewCollapseRepeats) != nullptr)
        MultiByteToWideChar(CP_UTF8, 0, path, -1, s_CrashReportFiles, MAX_PATH);
}

// Client/main.cpp WinMain.
// Retail: 0x005b2f50
int WINAPI WinMain(HINSTANCE instance, HINSTANCE /*prev*/, LPSTR cmd, int /*show*/)
{
    int exitCode = 1;

    // The whole body runs under a frame handler whose filter drops the render device and shows
    // the cursor, then lets the exception go on.
    __try
    {
        // The single-instance guard: the mutex is created here. An existing one is only noted; the
        // decision comes after the change of directory below, where freelancer.ini can be read
        // (ClientAllowsMultipleInstances, deviations.md "Client: single-instance guard can be
        // switched off in freelancer.ini").
        HANDLE mutex = CreateMutexA(nullptr, FALSE, "FreelancerClient");
        const bool otherClient = mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS;

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
        char drive[_MAX_DRIVE];
        char dir[_MAX_DIR];
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        char folder[MAX_PATH];
        _makepath(folder, drive, dir, nullptr, nullptr);
        SetCurrentDirectoryA(folder);

        // Decomp-only: the guard's verdict. "Freelancer.ini" in the exe folder is the file
        // LoadStartupConfig names below (INIPath); nothing in between can change
        // it. Between the mutex and this point only the folder path is built and the directory
        // changed, so a refused second client does nothing else.
        if (otherClient && !ClientAllowsMultipleInstances("Freelancer.ini"))
        {
            if (mutex != nullptr)
                CloseHandle(mutex);
            return 1;
        }

        // ..\DATA is probed after the chdir above (DebugASan runs from binasan\, a sibling of
        // bin\).
        if (_access("..\\DATA\\CHARACTERS\\ANIMATIONS\\FACIALMALE.ANM", ACCESS_EXISTS) != 0)
        {
            STARTUPINFOA startupInfo;
            memset(&startupInfo, 0, sizeof(startupInfo));
            startupInfo.cb = sizeof(startupInfo);
            PROCESS_INFORMATION processInfo;
            memset(&processInfo, 0, sizeof(processInfo));
            if (CreateProcessA("FLServer.exe", nullptr, nullptr, nullptr, FALSE,
                               NORMAL_PRIORITY_CLASS, nullptr, nullptr, &startupInfo, &processInfo))
            {
                CloseHandle(processInfo.hProcess);
                CloseHandle(processInfo.hThread);
            }
            return 1;
        }

        // Decomp-only: the decomp's own texts, then the test for the original's resources.dll,
        // which is taken from the game installation. Without it the interface texts are empty, so
        // the start ends here with a message that names the file.
        DecompStrings::LoadAtStart();
        if (!DecompStrings::RequireResourceDll(L"resources.dll"))
            return 1;

        if (!RunEulaGate())
            return 1;

        // Global DALib data exports (not in namespace DALib).
        g_FatalErrorFn = ClientFatalError;
        g_CriticalWarningFn = ClientCriticalWarning;
        // Decomp-only: the message box of DACOM_FatalError.
        DACOM_SetFatalErrorDisplay(ClientShowFatalError);
        CoInitialize(nullptr);
        atexit(ClientAtExitTeardown);
        g_ClientGlobals.Instance = instance;
        g_ClientGlobals.Resources = LoadLibraryA("resources.dll");
        RegisterIDsResourceModule(g_ClientGlobals.Resources);

        unsigned int major;
        unsigned int minor;
        unsigned int build;
        if (DACOM_GetDllVersion(modulePath, &major, &minor, &build) == 0)
        {
            InstallClientCrashFilter(L"Freelancer");
        }
        else
        {
            major = FALLBACK_VERSION_MAJOR;
            minor = FALLBACK_VERSION_MINOR;
            build = FALLBACK_VERSION_BUILD;
        }
        g_ClientGlobals.PackedVersion = (((minor & 0xFF) | (major << 8)) << 16) | (build & 0xFFFF);

        ClientCommandLine commandLine;
        commandLine.Parse(cmd);
        ApplyClientCommandLineFlags(&commandLine);
        g_Display.LoadStartupConfig(&commandLine);
        // Decomp-only: decomp_extended.ini in the data path just read and beside the EXE, or the
        // file [Data] decomp_extended names; its keys hold their values from here on. Its log
        // lines are kept until the ReportCollected below.
        DecompExtended::LoadAtStart(g_Display.INIPath.CStr(), g_Display.DataPath.CStr());
        ErrorHandler::Activate(g_Display.INIPath.CStr(), ClientAssertHandler);
        OpenSpewLog();
        // Decomp-only: the decomp_extended error lines kept so far go to the [Error] logs and the
        // spew log, which OpenSpewLog has just created; later ones go out at once.
        DecompExtended::ReportCollected();
        // Decomp-only: freelancer.ini [Developer] (DeveloperSwitches.h). After the option scatter
        // of LoadStartupConfig and with the spew log open; before the first option reader and
        // before the window (its WM_ACTIVATEAPP reads PresentWhenInactive).
        LoadDeveloperSwitches(g_Display.INIPath.CStr());
        // [Freelancer] local_server / AppGUID, [ListServer]
        // hostname / port and [Login] name / pwd / char into the connect context. The command
        // line argument is not read.
        g_LoginMgr.LoadConfig(g_Display.INIPath.CStr());
        AddConfiguredDirectServers();
        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        WNDCLASSA windowClass;
        char className[] = "Freelancer";
        windowClass.style = CS_DBLCLKS;
        windowClass.lpfnWndProc = ClientWndProc;
        windowClass.cbClsExtra = 0;
        windowClass.cbWndExtra = 0;
        windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(GAME_WINDOW_ICON));
        windowClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszMenuName = nullptr;
        windowClass.lpszClassName = className;
        RegisterClassA(&windowClass);

        g_ClientGlobals.Window = CreateGameWindow(className, &g_Display, "Freelancer");
        ShowCursor(FALSE);

        if (InitializeEngine(&commandLine))
        {
            ClientNoteEngineReady(); // a close that came early raises the quit dialog now
            // Decomp-only: the plugins of [Plugins] game (ClientPlugins.h).
            ClientPluginsAttach();

            g_ClientGlobals.CurrentState = EnterClientState(ComputeInitialEnvironment(), nullptr);

            RegisterAcceleratorGroup("IDR_ALWAYS_PRESENT");

            for (;;)
            {
                UpdateClientTiming();
                const double deltaSeconds = GetClientFrameTimeCapped();
                if (!PumpMessages(&exitCode))
                    break;
                if (ClientPresentAllowed())
                    TickClientFrame(deltaSeconds);
            }
            ClientPluginsDetach();
        }
    }
    __except (ClientWinMainFilter())
    {
        // Unreachable: the filter never accepts.
    }

    // WinMain returns straight away; the mutex is left to process exit and the teardown
    // runs from atexit (ClientAtExitTeardown).
    return exitCode;
}
