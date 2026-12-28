// FLServer.exe crash reporting: the unhandled-exception filter. It closes a hosted DirectPlay
// session (CDPServer::CrashCleanup) and hands the crash report to Dr. Watson.
//
// This file must not include StdAfx.h: Net.h and ErrorHandler.h declare a CObject that clashes
// with MFC's.
//
// Retail: FLServer.exe. freelancer.exe has the same code.

#include "CrashReport.h"

#include "DALib/Net.h"
#include "Common/ErrorHandler.h"
#include "Decomp/TextBuffer.h"
#include "SDK/DwSharedMem.h"

#include <windows.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
    wchar_t s_CrashAppName[0x80];

    // The wait for dw15's alive signal and for the mutex shared with it.
    DWORD const CRASH_REPORTER_WAIT_MILLISECONDS = 20000;

    DWORD const CRASH_BLOCK_BYTES = sizeof(DwSharedMem);
    // PROCESS_ALL_ACCESS as the SDKs before Windows Vista define it.
    DWORD const PROCESS_ALL_ACCESS_XP = STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xfff;

    // Waits until dw15 signals done, stops signalling alive, or the wait for the mutex fails.
    // Returns EXCEPTION_CONTINUE_SEARCH when dw15 says the process may continue (Result 0x10),
    // else EXCEPTION_EXECUTE_HANDLER.
    LONG WaitForCrashReporter(DwSharedMem const* block, HANDLE eventAlive, HANDLE eventDone,
        HANDLE mutex)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        bool waiting = true;
        do
        {
            if (WaitForSingleObject(eventAlive, CRASH_REPORTER_WAIT_MILLISECONDS) == WAIT_OBJECT_0)
            {
                if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
                {
                    waiting = false;
                    if (block->Result == 0x10)
                    {
                        result = EXCEPTION_CONTINUE_SEARCH;
                    }
                }
            }
            else
            {
                DWORD mutexWait = WaitForSingleObject(mutex, CRASH_REPORTER_WAIT_MILLISECONDS);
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
                    else if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
                    {
                        waiting = false;
                    }
                    ReleaseMutex(mutex);
                }
            }
        } while (waiting);
        return result;
    }

    // Fills the shared block, starts "dw15.exe -x -s <mapping>" with inherited handles and waits
    // for it. Returns EXCEPTION_CONTINUE_SEARCH when dw15 does not start.
    LONG RunCrashReporter(EXCEPTION_POINTERS* info, HANDLE mapping, DwSharedMem* block,
        HANDLE eventAlive, HANDLE eventDone, HANDLE mutex)
    {
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
            &block->Process, PROCESS_ALL_ACCESS_XP, TRUE, 0) == 0)
        {
            return EXCEPTION_EXECUTE_HANDLER;
        }

        block->ProcessID = GetCurrentProcessId();
        block->ThreadID = GetCurrentThreadId();
        block->EventAlive = eventAlive;
        block->EventDone = eventDone;
        block->Mutex = mutex;
        block->Size = CRASH_BLOCK_BYTES;
        block->ExceptionPointers = info;
        block->ExceptionAddress = info->ExceptionRecord->ExceptionAddress;
        block->OfferFlags = 1;
        block->LetRunFlags = 0x10;
        CopyToBuffer(block->FormalAppName, s_CrashAppName);
        CopyToBuffer(block->RegSubPath, "Microsoft\\PCHealth\\ErrorReporting\\DW");
        CopyToBuffer(block->PidRegKey,
            "HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\DigitalProductID");

        HKEY key;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
            "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", 0, KEY_QUERY_VALUE,
            &key) == ERROR_SUCCESS)
        {
            DWORD langID;
            DWORD size = sizeof(langID);
            if (RegQueryValueExA(key, "LangID", nullptr, nullptr, (BYTE*)&langID, &size) == ERROR_SUCCESS)
            {
                block->LcidUI = langID + 0x400;
            }
            RegCloseKey(key);
        }

        block->BehaviorFlags = 0x100;
        memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
        MultiByteToWideChar(CP_UTF8, 0, modulePath, -1, block->ModuleFileName, MAX_PATH);

        // dxdiag.exe is not run here: it can take up to 60 s.
        block->AdditionalFiles[0] = L'\0';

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
        FormatToBuffer(arguments, " -x -s %u", (UINT_PTR)mapping);
        if (CreateProcessA("dw15.exe", arguments, nullptr, nullptr, TRUE,
            CREATE_DEFAULT_ERROR_MODE | NORMAL_PRIORITY_CLASS, nullptr, nullptr, &startupInfo,
            &processInfo) == 0)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        return WaitForCrashReporter(block, eventAlive, eventDone, mutex);
    }

    // The mutex is shared with dw15.
    LONG ReportWithMutex(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security, HANDLE mapping,
        DwSharedMem* block, HANDLE eventAlive, HANDLE eventDone)
    {
        HANDLE mutex = CreateMutexA(security, FALSE, nullptr);
        if (mutex == nullptr)
        {
            return EXCEPTION_EXECUTE_HANDLER;
        }
        LONG const result = RunCrashReporter(info, mapping, block, eventAlive, eventDone, mutex);
        CloseHandle(mutex);
        return result;
    }

    // dw15 sets the event when it is done.
    LONG ReportWithDoneEvent(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
        HANDLE mapping, DwSharedMem* block, HANDLE eventAlive)
    {
        HANDLE eventDone = CreateEventA(security, FALSE, FALSE, nullptr);
        if (eventDone == nullptr)
        {
            return EXCEPTION_EXECUTE_HANDLER;
        }
        LONG const result = ReportWithMutex(info, security, mapping, block, eventAlive, eventDone);
        CloseHandle(eventDone);
        return result;
    }

    // dw15 sets the event while it is alive.
    LONG ReportWithAliveEvent(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
        HANDLE mapping, DwSharedMem* block)
    {
        HANDLE eventAlive = CreateEventA(security, FALSE, FALSE, nullptr);
        if (eventAlive == nullptr)
        {
            return EXCEPTION_EXECUTE_HANDLER;
        }
        LONG const result = ReportWithDoneEvent(info, security, mapping, block, eventAlive);
        CloseHandle(eventAlive);
        return result;
    }

    LONG ReportInSharedBlock(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
        HANDLE mapping)
    {
        DwSharedMem* block = static_cast<DwSharedMem*>(MapViewOfFile(mapping,
            FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0));
        if (block == nullptr)
        {
            return EXCEPTION_EXECUTE_HANDLER;
        }
        memset(block, 0, sizeof(*block));
        LONG const result = ReportWithAliveEvent(info, security, mapping, block);
        UnmapViewOfFile(block);
        return result;
    }

    // The unhandled-exception filter. Breakpoints and single steps go to the next handler. Any
    // other exception closes a hosted DirectPlay session, then hands the crash to Dr. Watson
    // (dw15.exe) through a shared block of 0x1c50 bytes and waits for it. Each stage from here to
    // RunCrashReporter acquires one shared object and returns EXCEPTION_EXECUTE_HANDLER when it
    // cannot.
    // Retail: 0x00408cc0
    LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        DWORD code = info->ExceptionRecord->ExceptionCode;
        if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }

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
            CRASH_BLOCK_BYTES, nullptr);
        if (mapping == nullptr)
        {
            return result;
        }

        result = ReportInSharedBlock(info, &security, mapping);
        CloseHandle(mapping);
        return result;
    }
} // namespace

// Retail: 0x004090f0
void InstallCrashHandler(const wchar_t* appName)
{
    CopyToBuffer(s_CrashAppName, appName);
    SetUnhandledExceptionFilter(CrashFilter);
}
