// The server part of the single player console (console_server.dll): what its source files
// share.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/IDTypes.h"
#include "ConsoleOutput.h"
#include "Decomp/PluginServer.h"

#include <cstddef>

namespace ConsoleServer
{
    using Console::COLOUR_ERROR;
    using Console::COLOUR_INFO;
    using Console::COLOUR_TEXT;
    using Console::Log;
    using Console::Print;
    using Console::Printf;

    // Reputation colours: friendly, neutral, hostile.
    const unsigned int COLOUR_FRIENDLY = 0x40ff4000;
    const unsigned int COLOUR_NEUTRAL = 0xffffff00;
    const unsigned int COLOUR_HOSTILE = 0x4040ff00;

    // The host's tables; valid while the plugin is attached.
    DecompPluginHost const& Host();
    DecompServerApi const& Server();

    // The client id of the player whose command runs.
    GameClientID Player();

    // A server command: args is the text after the command word (blanks skipped).
    typedef void (*CommandFn)(wchar_t const* args);

    // The handler of a server command by its name in the shared table, null for a command the
    // server part does not run. ServerCommands.cpp and MoveCommands.cpp.
    CommandFn FindHandler(wchar_t const* name);
    CommandFn FindMoveHandler(wchar_t const* name);

    // A new session: the bookmarks and the stored reputation are forgotten.
    void ResetSession();
    void ResetMoveSession();

    // A move to an object of another system that waits for the ship to arrive (MoveCommands.cpp):
    // the client id of its player, NO_CLIENT_ID when none waits; and the step that ends it, run as
    // a command of that player after each server update.
    GameClientID PendingMovePlayer();
    void RunPendingMove();

    // The text of a string resource id of the game's resource DLLs (ResourceText.cpp). False,
    // and an empty buffer, when there is none.
    void LoadResourceText();
    void FreeResourceText();
    bool GetResourceText(unsigned int ids, wchar_t* buffer, size_t capacity);

    // The nickname id of a typed word (CreateID of its characters).
    unsigned int NicknameID(wchar_t const* text);
    // The first word of text into word (at most capacity - 1 characters); text moves past the
    // word and the blanks after it.
    void TakeWord(wchar_t const*& text, wchar_t* word, size_t capacity);
    // Text converted to the ANSI code page into out (always zero-terminated).
    void Narrow(wchar_t const* text, char* out, size_t capacity);
} // namespace ConsoleServer
