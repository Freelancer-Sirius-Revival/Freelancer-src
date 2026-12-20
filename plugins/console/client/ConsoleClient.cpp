// The client part of the single player console (console_client.dll): attach and detach, the
// hooks, the line dispatch and the output.
//
// Every line typed into the chat input in single player is a command; the first word names it
// (ConsoleCommands.h). A client command runs here and the line is not sent; a server command goes
// to the server's console channel (chat id 0), where the server part runs it. In multiplayer every
// line goes on as chat.
//
// Decomp-only: no retail counterpart.

#include "ConsoleClient.h"
#include "ConsoleCommands.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>

DECOMP_PLUGIN_DECLARE("console", "");

// Variables local to this file.
namespace
{
    DecompPluginHost const* s_Host = nullptr;
    // A single player session is running.
    bool s_SinglePlayer = false;
} // namespace

namespace ConsoleClient
{
    DecompPluginHost const& Host()
    {
        return *s_Host;
    }

    DecompClientApi const& Client()
    {
        return *s_Host->Client;
    }

    // Helpers local to this file.
    namespace
    {
        // One line in the chat window: the opening tags, the text, the closing tags.
        void PostLine(wchar_t const* open, wchar_t const* text)
        {
            // The log gets every line, so a run without a screen shows the output.
            wchar_t logged[0x400];
            swprintf(logged, sizeof(logged) / sizeof(logged[0]), L"> %s", text);
            Log(logged);

            wchar_t const CLOSE[] = L"</TEXT><POP/></RDL>";
            size_t const capacity = 0x800;
            wchar_t xml[capacity];
            swprintf(xml, capacity, L"<RDL><PUSH/>%s<TEXT>", open);
            Console::AppendXmlEscaped(xml, capacity - sizeof(CLOSE) / sizeof(CLOSE[0]), text);
            wcscat(xml, CLOSE);
            unsigned char rdl[0x1000];
            unsigned int size = 0;
            if (s_Host->RdlFromXml(xml, rdl, sizeof(rdl), &size) != 0)
                s_Host->Client->PostChat(rdl, size);
        }
    } // namespace

    void Print(unsigned int colour, wchar_t const* text)
    {
        wchar_t open[64];
        swprintf(open, sizeof(open) / sizeof(open[0]),
                 L"<TRA data=\"0x%08x\" mask=\"0xffffff00\"/>", colour);
        PostLine(open, text);
    }

    void PrintStyled(unsigned short style, wchar_t const* text)
    {
        wchar_t open[32];
        swprintf(open, sizeof(open) / sizeof(open[0]), L"<STYLE id=\"%u\"/>", (unsigned int)style);
        PostLine(open, text);
    }

    void Printf(unsigned int colour, wchar_t const* format, ...)
    {
        wchar_t text[0x400];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(text, sizeof(text) / sizeof(text[0]), _TRUNCATE, format, args);
        va_end(args);
        Print(colour, text);
    }

    void Log(wchar_t const* text)
    {
        char line[0x400];
        if (WideCharToMultiByte(CP_UTF8, 0, text, -1, line, sizeof(line), nullptr, nullptr) == 0)
            line[0] = '\0';
        line[sizeof(line) - 1] = '\0';
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, line);
    }
} // namespace ConsoleClient

// Helpers local to this file.
namespace
{
    using namespace ConsoleClient;

    int __cdecl OnChatSubmit(void* /*context*/, void* args)
    {
        DecompChatSubmitArgs* const submit = static_cast<DecompChatSubmitArgs*>(args);
        if (!s_SinglePlayer || submit->Text == nullptr)
            return DECOMP_CONTINUE;

        wchar_t const* word = nullptr;
        size_t length = 0;
        wchar_t const* rest = nullptr;
        if (!Console::SplitCommand(submit->Text, word, length, rest))
            return DECOMP_SKIP;

        int const index = Console::FindCommand(word, length);
        if (index < 0)
        {
            Printf(COLOUR_ERROR, L"%s command: %.*s (commands lists them)",
                   index == Console::COMMAND_AMBIGUOUS ? L"Ambiguous" : L"Unknown", (int)length,
                   word);
            return DECOMP_SKIP;
        }
        Console::CommandInfo const& command = Console::COMMANDS[index];
        if (command.Side == Console::SIDE_SERVER)
        {
            // A waypoint exists only on the client: jump to a targeted waypoint goes to its
            // position.
            DecompClientPlayerState state = {sizeof(state)};
            if (wcscmp(command.Name, L"jump") == 0 && *rest == L'\0')
            {
                Client().GetPlayerState(&state);
                if (state.TargetIsWaypoint != 0)
                {
                    wchar_t move[0x80];
                    swprintf(move, sizeof(move) / sizeof(move[0]), L"pos %.2f, %.2f, %.2f",
                             (double)state.Waypoint[0], (double)state.Waypoint[1],
                             (double)state.Waypoint[2]);
                    Client().SubmitChat(0, move);
                    return DECOMP_SKIP;
                }
            }
            // The server part logs and runs it.
            submit->Target = 0;
            return DECOMP_CONTINUE;
        }

        wchar_t line[0x200];
        swprintf(line, sizeof(line) / sizeof(line[0]), *rest != L'\0' ? L"%s %s" : L"%s",
                 command.Name, rest);
        Log(line);
        CommandFn const handler = FindHandler(command.Name);
        if (handler != nullptr)
            handler(rest);
        else
            Printf(COLOUR_ERROR, L"%s is not available.", command.Name);
        return DECOMP_SKIP;
    }

    int __cdecl OnSessionStart(void* /*context*/, void* args)
    {
        DecompSessionArgs const* const session = static_cast<DecompSessionArgs const*>(args);
        s_SinglePlayer = session->SinglePlayer != 0;
        ResetSession();
        return DECOMP_CONTINUE;
    }

    int __cdecl OnSessionEnd(void* /*context*/, void* /*args*/)
    {
        ResetSession();
        s_SinglePlayer = false;
        return DECOMP_CONTINUE;
    }

    int __cdecl OnFrame(void* /*context*/, void* args)
    {
        if (s_SinglePlayer)
            UpdateFrame(static_cast<DecompFrameArgs const*>(args)->DeltaSeconds);
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    // The console exists in the game only; its server part is console_server.dll.
    if (host->Host != DECOMP_HOST_GAME || host->Client == nullptr ||
        host->Client->Size < sizeof(DecompClientApi))
    {
        return 0;
    }
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_CHAT_SUBMIT, DECOMP_HOOK_BEFORE, 0,
                       OnChatSubmit, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, 0,
                       OnSessionStart, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_SESSION_END, DECOMP_HOOK_BEFORE, 0,
                       OnSessionEnd, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, 0, OnFrame, nullptr);
    host->Client->SetChatInSinglePlayer(1);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    if (s_Host != nullptr)
        s_Host->Client->SetChatInSinglePlayer(0);
    s_Host = nullptr;
    s_SinglePlayer = false;
}

// For the server part's base command while docked: only the client can leave a base without
// launching. The single player server runs in the game's process, so console_server.dll finds
// this export with GetProcAddress.
extern "C" __declspec(dllexport) int __cdecl ConsoleClientEnterBase(unsigned int baseID)
{
    return s_Host != nullptr ? s_Host->Client->EnterBase(baseID) : 0;
}
