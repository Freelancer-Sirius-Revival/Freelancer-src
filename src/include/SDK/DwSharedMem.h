// The shared memory through which the crash filters of freelancer.exe (Client/Core/Main.cpp) and
// FLServer.exe (CrashReport.cpp) tell Dr. Watson (dw15.exe) about a crash. Members marked
// "not set" stay 0.
//
// Decomp-only: stands in for the dw15 SDK header, which the Windows SDK does not ship.

#pragma once

#include <stddef.h>
#include <windows.h>

struct DwSharedMem
{
    DWORD Size;                           // +0x00 0x1c50
    DWORD ProcessID;                      // +0x04
    DWORD ThreadID;                       // +0x08
    void* ExceptionAddress;               // +0x0c
    EXCEPTION_POINTERS* ExceptionPointers; // +0x10
    HANDLE EventDone;                     // +0x14 dw15 has finished, or does not answer any more
    HANDLE EventAppDone;                  // +0x18 not set; ends the wait for the program (WaitForAppFlags)
    HANDLE EventAlive;                    // +0x1c set by dw15 while it works; waited for up to 20 s
    HANDLE Mutex;                         // +0x20
    HANDLE Process;                       // +0x24 inheritable
    DWORD BehaviorFlags;                  // +0x28 0x100
    DWORD Result;                         // +0x2c written by dw15; 0x10 = continue the search
    DWORD UnusedZero;                     // +0x30 not set; dw15 does not read it
    DWORD OfferFlags;                     // +0x34 1
    DWORD WaitForAppFlags;                // +0x38 not set; the bits of Result for which dw15 waits for the program
    DWORD LetRunFlags;                    // +0x3c 0x10
    DWORD ProgressPos;                    // +0x40 not set; the progress bar during that wait
    DWORD ProgressMax;                    // +0x44 not set
    wchar_t FormalAppName[0x38];          // +0x48 the name shown to the user
    wchar_t ModuleFileName[MAX_PATH];        // +0xb8
    unsigned char OptionalTexts[0x1040 - 0x2c0]; // +0x2c0 not set; replace the texts and the report server of dw15
    char PidRegKey[0x104];                // +0x1040 the registry path of DigitalProductID
    DWORD LcidUI;                         // +0x1144 LangID + 0x400
    char RegSubPath[0xc8];                // +0x1148 "Microsoft\PCHealth\ErrorReporting\DW"
    wchar_t DotDataDlls[0x104];           // +0x1210 L"common.dll"
    wchar_t AdditionalFiles[(0x1c50 - 0x1418) / 2]; // +0x1418 the report files, separated by '|'
};

static_assert(sizeof(DwSharedMem) == 0x1c50, "dw15 shared block 0x1c50");
static_assert(offsetof(DwSharedMem, ExceptionAddress) == 0xc, "ExceptionAddress +0xc");
static_assert(offsetof(DwSharedMem, EventDone) == 0x14, "EventDone +0x14");
static_assert(offsetof(DwSharedMem, EventAlive) == 0x1c, "EventAlive +0x1c");
static_assert(offsetof(DwSharedMem, Mutex) == 0x20, "Mutex +0x20");
static_assert(offsetof(DwSharedMem, Process) == 0x24, "Process +0x24");
static_assert(offsetof(DwSharedMem, BehaviorFlags) == 0x28, "BehaviorFlags +0x28");
static_assert(offsetof(DwSharedMem, Result) == 0x2c, "Result +0x2c");
static_assert(offsetof(DwSharedMem, OfferFlags) == 0x34, "OfferFlags +0x34");
static_assert(offsetof(DwSharedMem, LetRunFlags) == 0x3c, "LetRunFlags +0x3c");
static_assert(offsetof(DwSharedMem, FormalAppName) == 0x48, "FormalAppName +0x48");
static_assert(offsetof(DwSharedMem, ModuleFileName) == 0xb8, "ModuleFileName +0xb8");
static_assert(offsetof(DwSharedMem, PidRegKey) == 0x1040, "PidRegKey +0x1040");
static_assert(offsetof(DwSharedMem, LcidUI) == 0x1144, "LcidUI +0x1144");
static_assert(offsetof(DwSharedMem, RegSubPath) == 0x1148, "RegSubPath +0x1148");
static_assert(offsetof(DwSharedMem, DotDataDlls) == 0x1210, "DotDataDlls +0x1210");
static_assert(offsetof(DwSharedMem, AdditionalFiles) == 0x1418, "AdditionalFiles +0x1418");
