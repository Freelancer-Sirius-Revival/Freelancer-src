// The server part of the single player console (console_server.dll): attach and detach, the chat
// hook, the line dispatch and the output.
//
// The client part sends a server command (ConsoleCommands.h) unchanged to the console channel
// (chat id 0). The server part takes such a line from a player before the server routes it, runs
// the command for that player, answers in the player's chat window and drops the line. Every
// command line and every output line also goes to the game's log.
//
// Decomp-only: no retail counterpart.

#include "ConsoleServer.h"
#include "ConsoleCommands.h"

#include "DecompBuildStamp.h"
#include "Common/FLIDMaker.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>

DECOMP_PLUGIN_DECLARE("console", DECOMP_BUILD_STAMP);

// Variables local to this file.
namespace
{
    DecompPluginHost const* s_Host = nullptr;
    // The client id of the player whose command runs.
    unsigned int s_Player = 0;
} // namespace

namespace ConsoleServer
{
    DecompPluginHost const& Host()
    {
        return *s_Host;
    }

    DecompServerApi const& Server()
    {
        return *s_Host->Server;
    }

    unsigned int Player()
    {
        return s_Player;
    }

    void Print(unsigned int colour, wchar_t const* text)
    {
        wchar_t logged[0x400];
        _snwprintf_s(logged, sizeof(logged) / sizeof(logged[0]), _TRUNCATE, L"> %s", text);
        Log(logged);

        wchar_t const CLOSE[] = L"</TEXT><POP/></RDL>";
        size_t const capacity = 0x800;
        wchar_t xml[capacity];
        swprintf(xml, capacity, L"<RDL><PUSH/><TRA data=\"0x%08x\" mask=\"0xffffff00\"/><TEXT>",
                 colour);
        Console::AppendXmlEscaped(xml, capacity - sizeof(CLOSE) / sizeof(CLOSE[0]), text);
        wcscat(xml, CLOSE);
        unsigned char rdl[0x1000];
        unsigned int size = 0;
        if (s_Host->RdlFromXml(xml, rdl, sizeof(rdl), &size) != 0)
            s_Host->Server->SendChat(s_Player, 0, rdl, size);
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

    unsigned int NicknameID(wchar_t const* text)
    {
        char name[0x100];
        Narrow(text, name, sizeof(name));
        return CreateID(name);
    }

    void TakeWord(wchar_t const*& text, wchar_t* word, size_t capacity)
    {
        size_t length = 0;
        while (*text != L'\0' && *text != L' ' && *text != L'\t')
        {
            if (length + 1 < capacity)
                word[length++] = *text;
            ++text;
        }
        word[length] = L'\0';
        while (*text == L' ' || *text == L'\t')
            ++text;
    }

    void Narrow(wchar_t const* text, char* out, size_t capacity)
    {
        if (WideCharToMultiByte(CP_ACP, 0, text, -1, out, (int)capacity, nullptr, nullptr) == 0)
            out[0] = '\0';
        out[capacity - 1] = '\0';
    }
} // namespace ConsoleServer

// Helpers local to this file.
namespace
{
    using namespace ConsoleServer;

    int __cdecl OnSubmitChat(void* /*context*/, void* args)
    {
        DecompServerSubmitChatArgs const* const chat =
            static_cast<DecompServerSubmitChatArgs const*>(args);
        // A player's line to the console channel.
        unsigned int const sender = chat->Sender;
        if (chat->Target != 0 || sender == 0 || (sender & 0xffff0000) != 0 || chat->Text == nullptr)
            return DECOMP_CONTINUE;
        DecompPlayerInfo player = {sizeof(player)};
        if (s_Host->Server->GetPlayer(sender, &player) == 0)
            return DECOMP_CONTINUE;

        wchar_t const* word = nullptr;
        size_t length = 0;
        wchar_t const* rest = nullptr;
        if (!Console::SplitCommand(chat->Text, word, length, rest))
            return DECOMP_CONTINUE;
        int const index = Console::FindCommand(word, length);
        if (index < 0 || Console::COMMANDS[index].Side != Console::SIDE_SERVER)
            return DECOMP_CONTINUE;
        Console::CommandInfo const& command = Console::COMMANDS[index];

        s_Player = sender;
        wchar_t line[0x200];
        _snwprintf_s(line, sizeof(line) / sizeof(line[0]), _TRUNCATE,
                     *rest != L'\0' ? L"%s %s" : L"%s", command.Name, rest);
        Log(line);
        CommandFn handler = FindHandler(command.Name);
        if (handler == nullptr)
            handler = FindMoveHandler(command.Name);
        if (handler != nullptr)
            handler(rest);
        else
            Printf(COLOUR_ERROR, L"%s is not available.", command.Name);
        s_Player = 0;
        return DECOMP_SKIP;
    }

    // After each server update: a move to an object of another system goes on once the ship has
    // arrived there.
    int __cdecl OnUpdate(void* /*context*/, void* /*args*/)
    {
        unsigned int const player = PendingMovePlayer();
        if (player == 0)
            return DECOMP_CONTINUE;
        s_Player = player;
        RunPendingMove();
        s_Player = 0;
        return DECOMP_CONTINUE;
    }

    // A player joins: a new game or a loaded one, so the bookmarks and the stored reputation
    // belong to the last one.
    int __cdecl OnConnect(void* /*context*/, void* /*args*/)
    {
        ResetSession();
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    // The console exists in single player only; its client part is console_client.dll.
    if (host->Host != DECOMP_HOST_LOCAL_SERVER || host->Server == nullptr ||
        host->Server->Size < sizeof(DecompServerApi))
    {
        return 0;
    }
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE, 0,
                       OnSubmitChat, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_SERVER_CONNECT, DECOMP_HOOK_AFTER, 0, OnConnect,
                       nullptr);
    host->RegisterHook(host->Plugin, DECOMP_SERVER_UPDATE, DECOMP_HOOK_AFTER, 0, OnUpdate,
                       nullptr);
    LoadResourceText();
    ResetSession();
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    FreeResourceText();
    s_Host = nullptr;
    s_Player = 0;
}
