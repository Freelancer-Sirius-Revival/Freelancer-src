// The list server's program: start-up, the main loop over the transport's events and the
// once-a-second deadlines, and the clean shutdown on Ctrl+C or when the console closes. Exit code
// 0 after a clean stop, 1 when the server cannot start, 2 for a bad command line.
//
// Decomp-only: the original game has no list server program.

#include "KeyExchange.h"
#include "Log.h"
#include "ListServer.h"
#include "ServerSettings.h"
#include "Transport.h"

#include <windows.h>

#include <string>
#include <vector>

// Constants local to this file.
namespace
{
    // The exit codes.
    constexpr int EXIT_STOPPED = 0;
    constexpr int EXIT_CANNOT_START = 1;
    constexpr int EXIT_BAD_COMMAND_LINE = 2;

    // How long the console handler waits for the shutdown when the console closes.
    constexpr DWORD CLOSE_WAIT_MILLISECONDS = 4000;
    // The main loop wakes at least this often, and runs the deadlines once a second.
    constexpr DWORD WAKE_MILLISECONDS = 250;
    constexpr DWORD TICK_MILLISECONDS = 1000;
} // namespace

// Helpers local to this file.
namespace
{
    HANDLE s_StopEvent = nullptr;       // set by the console handler
    HANDLE s_StoppedEvent = nullptr;    // set when the shutdown is complete

    // Let the main thread stop the server. On console close, allow up to four seconds for cleanup.
    BOOL WINAPI HandleConsoleControl(DWORD type)
    {
        SetEvent(s_StopEvent);
        // Windows ends the process when the handler returns from these.
        if (type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT)
            WaitForSingleObject(s_StoppedEvent, CLOSE_WAIT_MILLISECONDS);
        return TRUE;
    }

    // QuickEdit off while the server runs: a selection in the console window would stop every
    // console write, and with it every thread that logs.
    HANDLE s_ConsoleInput = INVALID_HANDLE_VALUE;
    DWORD s_ConsoleInputMode = 0;
    bool s_ConsoleModeSaved = false;

    void SetConsoleQuickEditOff()
    {
        s_ConsoleInput = GetStdHandle(STD_INPUT_HANDLE);
        s_ConsoleModeSaved = GetConsoleMode(s_ConsoleInput, &s_ConsoleInputMode) != FALSE;
        if (s_ConsoleModeSaved)
            SetConsoleMode(s_ConsoleInput, (s_ConsoleInputMode & ~ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS);
    }

    void RestoreConsoleMode()
    {
        if (s_ConsoleModeSaved)
            SetConsoleMode(s_ConsoleInput, s_ConsoleInputMode);
    }
} // namespace

int main(int argCount, char** args)
{
    ServerSettings settings;
    if (!LoadSettings(argCount, args, &settings))
        return EXIT_BAD_COMMAND_LINE;
    SetConsoleQuickEditOff();
    if (!OpenLog(settings.LogFile, (unsigned long long)settings.MaxLogMegabytes * 1024 * 1024))
        LogLine("the log file %s cannot be opened; logging to the console only", settings.LogFile);
    LogLine("list server starting");
    LogSettings(settings);

    s_StopEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    s_StoppedEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int exitCode = EXIT_STOPPED;
    {
        std::string error;
        KeyExchange keys;
        Transport transport;
        if (!keys.Start(&error) || !transport.Start(settings, &error))
        {
            LogLine("cannot start: %s", error.c_str());
            exitCode = EXIT_CANNOT_START;
        }
        else
        {
            ListServer server(settings, &transport, &keys);
            SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
            LogLine("ready; Ctrl+C stops the server");
            const HANDLE handles[2] = {s_StopEvent, transport.GetWakeEvent()};
            std::vector<TransportEvent> events;
            DWORD lastTick = GetTickCount();
            while (WaitForMultipleObjects(_countof(handles), handles, FALSE, WAKE_MILLISECONDS) != WAIT_OBJECT_0)
            {
                transport.TakeEvents(&events);
                for (const TransportEvent& event : events)
                    server.HandleEvent(event);
                const DWORD now = GetTickCount();
                if (now - lastTick < TICK_MILLISECONDS)
                    continue;

                lastTick = now;
                server.Tick();
                transport.Tick();
                FlushLog();
            }
            LogLine("stopping");
            server.LogTotals();
            transport.Stop();
            const TransportCounts counts = transport.GetCounts();
            LogLine("totals: %lu connects refused, %lu messages above max_message_bytes, %lu messages dropped (queue full)", counts.Refused,
                    counts.Oversized, counts.Dropped);
        }
        transport.Stop();
        keys.Stop();
    }
    CoUninitialize();
    LogLine("stopped");
    CloseLog();
    RestoreConsoleMode();
    SetEvent(s_StoppedEvent);
    return exitCode;
}
