// The client's entry point: WinMain with the command line, the logs, the crash report and the main
// loop.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "Common/CliArch.h"
#include "Decomp/MsvcrtCompat.h"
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
#include "Common/Graphics/ALELib.h"
#include "Common/Graphics/EffectArch.h"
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

// "+G" or "-G" of the command line.
bool g_CommandLineG = false;

namespace
{
    constexpr DWORD CRASH_REPORTER_WAIT_MILLISECONDS = 20000;

    constexpr DWORD PROCESS_ALL_ACCESS_XP = STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xfff;

    // The registry has only the primary language.
    constexpr DWORD LANG_ID_DEFAULT_SUBLANGUAGE = SUBLANG_DEFAULT << 10;

    constexpr int SPEW_LOG_SEVERITY_LIMIT = 7;

    constexpr WORD GAME_WINDOW_ICON = 0x67;

    // For an executable whose version cannot be read.
    constexpr unsigned int FALLBACK_VERSION_MAJOR = 1;
    constexpr unsigned int FALLBACK_VERSION_MINOR = 0;
    constexpr unsigned int FALLBACK_VERSION_BUILD = 0xb;
} // namespace

namespace
{
    wchar_t s_CrashAppName[0x80];

    // The files for the crash report, separated by '|'.
    wchar_t s_CrashReportFiles[0x410];

    bool s_WriteSpewLog = true;
    char s_SpewFileName[0x40] = "FLSpew.txt";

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

    void AddConfiguredDirectServers()
    {
        char hostPort[0x80];
        char const* cursor = s_DirectServers;
        while ((cursor = DecompExtended::NextListItem(cursor, hostPort, sizeof(hostPort))) != nullptr)
            g_LoginMgr.AddDirectServer(hostPort);
    }

    void SetCrashReportLanguage(DwSharedMem* block)
    {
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
    }

    void FillCrashReport(DwSharedMem* block, EXCEPTION_POINTERS* info)
    {
        block->ProcessID = GetCurrentProcessId();
        block->ThreadID = GetCurrentThreadId();
        block->Size = sizeof(DwSharedMem);
        block->ExceptionPointers = info;
        block->ExceptionAddress = info->ExceptionRecord->ExceptionAddress;
        block->OfferFlags = 1;
        block->LetRunFlags = 0x10;
        wcscpy(block->FormalAppName, s_CrashAppName);
        strcpy(block->RegSubPath, "Microsoft\\PCHealth\\ErrorReporting\\DW");
        strcpy(block->PidRegKey,
               "HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\"
               "DigitalProductID");
        SetCrashReportLanguage(block);

        block->BehaviorFlags = 0x100;
        memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
        MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
                            block->ModuleFileName, MAX_PATH);

        memcpy(block->AdditionalFiles, s_CrashReportFiles,
               wcslen(s_CrashReportFiles) * sizeof(wchar_t) + sizeof(wchar_t));
    }

    // The reporter inherits the handle of the shared block.
    bool StartCrashReporter(HANDLE mapping)
    {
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
        return CreateProcessA("dw15.exe", arguments, nullptr, nullptr, TRUE,
                              CREATE_DEFAULT_ERROR_MODE | NORMAL_PRIORITY_CLASS, nullptr, nullptr,
                              &startupInfo, &processInfo) != 0;
    }

    // Until the reporter is done or no longer answers. Returns the result of the exception filter.
    LONG WaitForCrashReporter(DwSharedMem const* block, HANDLE eventAlive, HANDLE eventDone,
                              HANDLE mutex)
    {
        for (;;)
        {
            if (WaitForSingleObject(eventAlive, CRASH_REPORTER_WAIT_MILLISECONDS) == WAIT_OBJECT_0)
            {
                if (WaitForSingleObject(eventDone, 1) != WAIT_OBJECT_0)
                    continue;
                return block->Result == 0x10 ? EXCEPTION_CONTINUE_SEARCH
                                             : EXCEPTION_EXECUTE_HANDLER;
            }

            const DWORD mutexWait = WaitForSingleObject(mutex, CRASH_REPORTER_WAIT_MILLISECONDS);
            if (mutexWait == WAIT_TIMEOUT)
                return EXCEPTION_EXECUTE_HANDLER;

            // A reporter without a new sign of life is given up.
            bool finished = true;
            if (mutexWait != WAIT_ABANDONED)
            {
                if (WaitForSingleObject(eventAlive, 1) != WAIT_OBJECT_0)
                    SetEvent(eventDone);
                else
                    finished = WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0;
            }
            ReleaseMutex(mutex);
            if (finished)
                return EXCEPTION_EXECUTE_HANDLER;
        }
    }

    // Returns the result of the exception filter.
    LONG ReportCrash(SECURITY_ATTRIBUTES& security, HANDLE mapping, DwSharedMem* block,
                     EXCEPTION_POINTERS* info)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        HANDLE const eventAlive = CreateEventA(&security, FALSE, FALSE, nullptr);
        if (eventAlive == nullptr)
            return result;
        HANDLE const eventDone = CreateEventA(&security, FALSE, FALSE, nullptr);
        if (eventDone != nullptr)
        {
            HANDLE const mutex = CreateMutexA(&security, FALSE, nullptr);
            if (mutex != nullptr)
            {
                if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
                                    &block->Process, PROCESS_ALL_ACCESS_XP, TRUE, 0) != 0)
                {
                    block->EventAlive = eventAlive;
                    block->EventDone = eventDone;
                    block->Mutex = mutex;
                    FillCrashReport(block, info);
                    ErrorHandler::Deactivate();
                    result = StartCrashReporter(mapping)
                                 ? WaitForCrashReporter(block, eventAlive, eventDone, mutex)
                                 : EXCEPTION_CONTINUE_SEARCH;
                }
                CloseHandle(mutex);
            }
            CloseHandle(eventDone);
        }
        CloseHandle(eventAlive);
        return result;
    }

    // Hands a crash to Dr. Watson (dw15.exe beside freelancer.exe) through a shared block of memory
    // and waits for it.
    // Retail: 0x005a54e0
    LONG WINAPI ClientCrashFilter(EXCEPTION_POINTERS* info)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
            return EXCEPTION_CONTINUE_SEARCH;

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
            result = ReportCrash(security, mapping, block, info);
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

    // DALib::g_FatalErrorFn: shows the message and ends the program.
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

    // For DACOM_FatalError, which ends the program afterwards.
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

    // DALib::g_CriticalWarningFn. "No" ends the program.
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

    // EBUEula takes them as char*.
    char s_EulaFile[] = "..\\EULA.rtf";
    char s_WarrantyFile[] = "..\\Warranty.rtf";

    // The licence dialog of EBUEula.dll, a third-party DLL. An answer of 0 means that the player
    // did not accept. With checkFirstRun it is shown only until the player has accepted once.
    typedef int(__cdecl* EBUEulaFn)(const char* regKey, char* eulaFile, char* warrantyFile,
                                     int checkFirstRun);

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

    // False when the player does not accept the licence.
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

        int const result =
            eulaFn("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", s_EulaFile, warranty, 1);

        FreeLibrary(eula);
        return result != 0;
    }

    // The answer of ErrorHandler's asserts. In full screen the message is shown in the game.
    // Retail: 0x005b0b00
    int __cdecl ClientAssertHandler(const char* message, const char* caption, bool okCancel)
    {
        if (g_Display.Fullscreen != 0 && Win3DGetFirstRegistered() != nullptr)
            return CNNError::RunModalMessage(message) ? IDIGNORE : IDRETRY;
        const UINT flags = MB_ABORTRETRYIGNORE | (okCancel ? 0 : MB_ICONHAND);
        return MessageBoxA(nullptr, message, caption, flags);
    }

    // The words +G, +P<port> and +S<host:port>; - works like +.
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
                g_LoginMgr.AddDirectServer(token);
            }
        }
    }

    int ClientWinMainFilter()
    {
        ShutdownRenderMgr(true);
        ShowCursor(TRUE);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Runs after WinMain has returned.
    // Retail: 0x005b2190
    void __cdecl ClientAtExitTeardown()
    {
        CLoadingScreen::Shutdown();
        if (g_ClientGlobals.CurrentState != nullptr)
        {
            g_ClientGlobals.CurrentState->Destroy();
            g_ClientGlobals.CurrentState = nullptr;
        }
        ShutdownServerConnection();
        g_LoginMgr.Reset();
        // Frees gundll.dll here, on the main thread.
        g_LoginMgr.DestroyGun();
        GetIntroFocusState()->Shutdown();
        GetGameflowState()->Shutdown();
        GetSpaceState()->Shutdown();
        GetMissionBriefingState()->Shutdown();
        CharacterInfoDB::Shutdown();
        // Destroy does not free the object.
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
        // Always null (Globals.h).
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
        if (Reputation::Vibe::Count() != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %d REP_INSTANCE(s) orphaned\n",
                  __FILE__, __LINE__, Reputation::Vibe::Count());
        }
        Archetype::FlushMaterialCache();
        ALELibShutdown();
        DALib::CloseData();
        DALib::Shutdown(g_ClientGlobals.Window);
        g_LoginMgr.Cleanup();
        FreeLibrary(g_ClientGlobals.Resources);
        g_ClientGlobals.Resources = nullptr;
        ErrorHandler::Deactivate();
        FLIDMaker::Shutdown();
        StringShutdown();
        ReleaseClientIMEFocus();
        CoUninitialize();
    }
} // namespace

namespace
{
    const char DELIMITERS[] = " \t";

    // Cuts the next word out of the command line in place and moves cursor past it. Quotes are
    // removed; a part without a closing quote goes on to the end. The word is empty at the end of
    // the line.
    char* CutToken(char*& cursor)
    {
        cursor += strspn(cursor, DELIMITERS);
        char* const token = cursor;
        unsigned length = 0;
        bool quoted = false;
        while (*cursor != '\0')
        {
            const char ch = *cursor;
            ++cursor;
            if (ch == '"')
            {
                quoted = !quoted;
            }
            else if (!quoted && strchr(DELIMITERS, ch) != nullptr)
            {
                break;
            }
            else
            {
                token[length] = ch;
                ++length;
            }
        }
        token[length] = '\0';
        return token;
    }
} // namespace

// Retail: 0x005b33f0
ClientCommandLine::ClientCommandLine()
{
    Count = 0;
}

// An empty word "" also ends the scan.
// Retail: 0x005b3400
void ClientCommandLine::Parse(const char* commandLine)
{
    Count = 0;
    strncpy(Buffer, commandLine, sizeof(Buffer) - 1);
    Buffer[sizeof(Buffer) - 1] = '\0';

    char* cursor = Buffer;
    for (;;)
    {
        char* const token = CutToken(cursor);
        if (token[0] == '\0')
            return;
        if (Count >= _countof(Argv))
            return;
        Argv[Count] = token;
        ++Count;
    }
}

// With the trap, an invalid operation, a division by zero or an overflow ends the program.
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
        _control87(_MCW_EM, _MCW_EM);
    }
}

namespace
{
    // allow_multiple_instances of [Developer] in freelancer.ini. The other keys are read by
    // LoadDeveloperSwitches.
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

    void SetCurrentDirectoryToFolderOf(const char* filePath)
    {
        char drive[_MAX_DRIVE];
        char dir[_MAX_DIR];
        _splitpath(filePath, drive, dir, nullptr, nullptr);
        char folder[MAX_PATH];
        _makepath(folder, drive, dir, nullptr, nullptr);
        SetCurrentDirectoryA(folder);
    }

    void StartFLServer()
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
    }

    void RegisterGameWindowClass(HINSTANCE instance, const char* className)
    {
        WNDCLASSA windowClass;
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
    }
} // namespace

// Only a file that could be opened joins the crash report.
// Retail: 0x005b2800
void OpenSpewLog()
{
    if (s_SpewToConsole && AllocConsole() != FALSE)
        ErrorHandler::NewLog("CONOUT$", ALL_LOG_IDS, SPEW_LOG_SEVERITY_LIMIT, false,
                             false, s_SpewTimestamps, s_SpewCollapseRepeats);

    char path[MAX_PATH];
    if (!GetUserLocalDataPath(path) || !s_WriteSpewLog)
        return;
    if (strlen(path) + 1 + strlen(s_SpewFileName) >= sizeof(path))
        return;
    strcat(path, "\\");
    strcat(path, s_SpewFileName);
    if (ErrorHandler::NewLog(path, ALL_LOG_IDS, SPEW_LOG_SEVERITY_LIMIT, false, false,
                             s_SpewTimestamps, s_SpewCollapseRepeats) != nullptr)
        MultiByteToWideChar(CP_UTF8, 0, path, -1, s_CrashReportFiles, MAX_PATH);
}

// Retail: 0x005b2f50
int WINAPI WinMain(HINSTANCE instance, HINSTANCE /*prev*/, LPSTR cmd, int /*show*/)
{
    int exitCode = 1;

    // The filter releases the render device and shows the cursor, then lets the exception go on.
    __try
    {
        // Another client is only noted here. The decision comes after the change of the folder,
        // when freelancer.ini can be read (allow_multiple_instances, docs/developer_switches.md).
        HANDLE mutex = CreateMutexA(nullptr, FALSE, "FreelancerClient");
        const bool otherClient = mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS;

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
        SetCurrentDirectoryToFolderOf(modulePath);

        // Decomp-only: a second client ends here unless freelancer.ini allows it.
        if (otherClient && !ClientAllowsMultipleInstances("Freelancer.ini"))
        {
            if (mutex != nullptr)
                CloseHandle(mutex);
            return 1;
        }

        // Without this file the game's own server is started instead.
        if (_access("..\\DATA\\CHARACTERS\\ANIMATIONS\\FACIALMALE.ANM", ACCESS_EXISTS) != 0)
        {
            StartFLServer();
            return 1;
        }

        // Decomp-only: the decomp's own texts and a check for resources.dll of the game
        // installation, without which every text would be empty.
        DecompStrings::LoadAtStart();
        if (!DecompStrings::RequireResourceDll(L"resources.dll"))
            return 1;

        if (!RunEulaGate())
            return 1;

        g_FatalErrorFn = ClientFatalError;
        g_CriticalWarningFn = ClientCriticalWarning;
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
        // Decomp-only: decomp_extended.ini. It is in the data folder read above, in the folder of
        // the EXE or in the file that [Data] decomp_extended names.
        DecompExtended::LoadAtStart(g_Display.INIPath.CStr(), g_Display.DataPath.CStr());
        ErrorHandler::Activate(g_Display.INIPath.CStr(), ClientAssertHandler);
        OpenSpewLog();
        // The messages about decomp_extended.ini that were kept until the logs were open.
        DecompExtended::ReportCollected();
        // After LoadStartupConfig, which sets the defaults, and before the window, whose
        // WM_ACTIVATEAPP reads run_when_inactive.
        LoadDeveloperSwitches(g_Display.INIPath.CStr());
        g_LoginMgr.LoadConfig(g_Display.INIPath.CStr());
        AddConfiguredDirectServers();
        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        const char className[] = "Freelancer";
        RegisterGameWindowClass(instance, className);

        g_ClientGlobals.Window = CreateGameWindow(className, &g_Display, "Freelancer");
        ShowCursor(FALSE);

        if (InitializeEngine(&commandLine))
        {
            ClientNoteEngineReady(); // asks now about a close that came during the start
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
        // Never reached: the filter lets every exception go on.
    }

    // The process end frees the mutex; ClientAtExitTeardown does the rest.
    return exitCode;
}
