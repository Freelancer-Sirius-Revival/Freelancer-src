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

#include <cstdio>
#include <cwchar>

DECOMP_PLUGIN_DECLARE("console", DECOMP_BUILD_STAMP);

// Variables local to this file.
namespace
{
    DecompPluginHost const* s_Host = nullptr;
    // The client id of the player whose command runs.
    GameClientID s_Player = NO_CLIENT_ID;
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

    GameClientID Player()
    {
        return s_Player;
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

    // Shows a display list in the chat window of the player whose command runs.
    void PostToPlayer(void const* rdl, unsigned int size)
    {
        s_Host->Server->SendChat((unsigned int)s_Player, 0, rdl, size);
    }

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

        s_Player = (GameClientID)sender;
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
        s_Player = NO_CLIENT_ID;
        return DECOMP_SKIP;
    }

    // After each server update: a move to an object of another system goes on once the ship has
    // arrived there.
    int __cdecl OnUpdate(void* /*context*/, void* /*args*/)
    {
        GameClientID const player = PendingMovePlayer();
        if (player == NO_CLIENT_ID)
            return DECOMP_CONTINUE;
        s_Player = player;
        RunPendingMove();
        s_Player = NO_CLIENT_ID;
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
    Console::SetOutput(host, PostToPlayer);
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
    Console::SetOutput(nullptr, nullptr);
    s_Host = nullptr;
    s_Player = NO_CLIENT_ID;
}
