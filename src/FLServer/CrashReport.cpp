// FLServer.exe crash reporting: the unhandled-exception filter. It closes a hosted DirectPlay
// session (CDPServer::CrashCleanup) and hands the crash report to Dr. Watson.
//
// Non-MFC translation unit on purpose: no StdAfx.h, so Net.h and ErrorHandler.h
// can be included without the MFC CObject clash. InstallCrashHandler is declared in
// CrashReport.h.
//
// Retail: FLServer.exe. freelancer.exe has the same code.

#include "CrashReport.h"

#include "DALib/Net.h"
#include "Common/ErrorHandler.h"
#include "SDK/DwSharedMem.h"

#include <windows.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
	// The application name handed to Dr. Watson (0x80 wchar, the last one forced to zero).
	wchar_t s_CrashAppName[0x80];

	// The shared block the crash reporter reads, in bytes.
	DWORD const CRASH_BLOCK_BYTES = sizeof(DwSharedMem);
	// PROCESS_ALL_ACCESS as the SDKs before Windows Vista define it.
	DWORD const PROCESS_ALL_ACCESS_XP = STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xfff;

	// Waits until dw15 is done: it signals done after an alive signal, the mutex wait times
	// out or is abandoned, or dw15 no longer signals alive while the mutex is held (done is
	// then set here). Returns 0 when dw15 says the process may continue (Result 0x10), else 1.
	LONG WaitForCrashReporter(DwSharedMem* block, HANDLE eventAlive, HANDLE eventDone,
		HANDLE mutex)
	{
		LONG result = 1;
		bool waiting = true;
		do
		{
			if (WaitForSingleObject(eventAlive, 20000) == WAIT_OBJECT_0)
			{
				if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
				{
					waiting = false;
					if (block->Result == 0x10)
					{
						result = 0;
					}
				}
			}
			else
			{
				DWORD mutexWait = WaitForSingleObject(mutex, 20000);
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

	// The last stage of CrashFilter: a process handle for dw15 in the block, the block's
	// fields, then "dw15.exe -x -s <mapping>" with inherited handles and the wait for it.
	// Returns 1 when the process handle cannot be duplicated, 0 when dw15 does not start,
	// else the result of the wait.
	LONG RunCrashReporter(EXCEPTION_POINTERS* info, HANDLE mapping, DwSharedMem* block,
		HANDLE eventAlive, HANDLE eventDone, HANDLE mutex)
	{
		if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
			&block->Process, PROCESS_ALL_ACCESS_XP, TRUE, 0) == 0)
		{
			return 1;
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
		wcscpy(block->FormalAppName, s_CrashAppName);
		strcpy(block->RegSubPath, "Microsoft\\PCHealth\\ErrorReporting\\DW");
		strcpy(block->PidRegKey,
			"HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\DigitalProductID");

		HKEY key;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
			"Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", 0, KEY_QUERY_VALUE,
			&key) == ERROR_SUCCESS)
		{
			DWORD langID;
			DWORD size = sizeof(langID);
			if (RegQueryValueExA(key, "LangID", NULL, NULL, (BYTE*)&langID, &size) == ERROR_SUCCESS)
			{
				block->LcidUI = langID + 0x400;
			}
			RegCloseKey(key);
		}

		block->BehaviorFlags = 0x100;
		memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

		char modulePath[MAX_PATH];
		GetModuleFileNameA(NULL, modulePath, MAX_PATH);
		MultiByteToWideChar(CP_UTF8, 0, modulePath, -1, block->ModuleFileName, MAX_PATH);

		// The original runs dxdiag.exe here (up to 60 s); the decomp skips it so a crash exits
		// without hanging on dxdiag.
		block->AdditionalFiles[0] = L'\0';

		ErrorHandler::Deactivate();

		STARTUPINFOA startupInfo;
		memset(&startupInfo, 0, sizeof(startupInfo));
		startupInfo.cb = sizeof(startupInfo);
		PROCESS_INFORMATION processInfo;
		processInfo.hProcess = NULL;
		processInfo.hThread = NULL;
		processInfo.dwProcessId = 0;
		processInfo.dwThreadId = 0;

		char arguments[0x104];
		wsprintfA(arguments, " -x -s %u", (UINT_PTR)mapping);
		if (CreateProcessA("dw15.exe", arguments, NULL, NULL, TRUE,
			CREATE_DEFAULT_ERROR_MODE | NORMAL_PRIORITY_CLASS, NULL, NULL, &startupInfo,
			&processInfo) == 0)
		{
			return 0;
		}
		return WaitForCrashReporter(block, eventAlive, eventDone, mutex);
	}

	// A stage of CrashFilter: the mutex shared with dw15, held while the filter checks on
	// dw15. Returns 1 without it, else RunCrashReporter's result; the mutex is closed after.
	LONG ReportWithMutex(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security, HANDLE mapping,
		DwSharedMem* block, HANDLE eventAlive, HANDLE eventDone)
	{
		HANDLE mutex = CreateMutexA(security, FALSE, NULL);
		if (mutex == NULL)
		{
			return 1;
		}
		LONG const result = RunCrashReporter(info, mapping, block, eventAlive, eventDone, mutex);
		CloseHandle(mutex);
		return result;
	}

	// A stage of CrashFilter: the event dw15 sets when it is done. Returns 1 without it, else
	// the next stage's result; the event is closed after.
	LONG ReportWithDoneEvent(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
		HANDLE mapping, DwSharedMem* block, HANDLE eventAlive)
	{
		HANDLE eventDone = CreateEventA(security, FALSE, FALSE, NULL);
		if (eventDone == NULL)
		{
			return 1;
		}
		LONG const result = ReportWithMutex(info, security, mapping, block, eventAlive, eventDone);
		CloseHandle(eventDone);
		return result;
	}

	// A stage of CrashFilter: the event dw15 sets while it is alive. Returns 1 without it,
	// else the next stage's result; the event is closed after.
	LONG ReportWithAliveEvent(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
		HANDLE mapping, DwSharedMem* block)
	{
		HANDLE eventAlive = CreateEventA(security, FALSE, FALSE, NULL);
		if (eventAlive == NULL)
		{
			return 1;
		}
		LONG const result = ReportWithDoneEvent(info, security, mapping, block, eventAlive);
		CloseHandle(eventAlive);
		return result;
	}

	// A stage of CrashFilter: the view of the shared block, zeroed. Returns 1 without it, else
	// the next stage's result; the view is unmapped after.
	LONG ReportInSharedBlock(EXCEPTION_POINTERS* info, SECURITY_ATTRIBUTES* security,
		HANDLE mapping)
	{
		DwSharedMem* block = static_cast<DwSharedMem*>(MapViewOfFile(mapping,
			FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0));
		if (block == NULL)
		{
			return 1;
		}
		memset(block, 0, sizeof(*block));
		LONG const result = ReportWithAliveEvent(info, security, mapping, block);
		UnmapViewOfFile(block);
		return result;
	}

	// The unhandled-exception filter. Breakpoint (0x80000003) and
	// single-step (0x80000004) go to the next handler. Everything else: close a hosted
	// DirectPlay session, then hand the crash to Dr. Watson (dw15.exe) through a 0x1c50-byte
	// shared block and wait for it. Returns EXCEPTION_EXECUTE_HANDLER unless dw15 says the
	// process may continue. The shared objects are acquired in stages (the mapping here, then
	// ReportInSharedBlock and the stages it calls) and released in reverse order.
	// Retail: 0x00408cc0
	LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info)
	{
		LONG result = 1;
		DWORD code = info->ExceptionRecord->ExceptionCode;
		if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
		{
			return 0;
		}

		__try
		{
			CDPServer::CrashCleanup();
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}

		SECURITY_ATTRIBUTES security;
		security.lpSecurityDescriptor = NULL;
		security.nLength = sizeof(security);
		security.bInheritHandle = TRUE;
		HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0,
			CRASH_BLOCK_BYTES, NULL);
		if (mapping == NULL)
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
	wcsncpy(s_CrashAppName, appName, 0x80);
	s_CrashAppName[0x7f] = L'\0';
	SetUnhandledExceptionFilter(CrashFilter);
}
