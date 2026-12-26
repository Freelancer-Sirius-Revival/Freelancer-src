// The client part of the single player console (console_client.dll): what its source files
// share.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "ConsoleOutput.h"
#include "Decomp/PluginClient.h"

namespace ConsoleClient
{
    using Console::COLOUR_ERROR;
    using Console::COLOUR_INFO;
    using Console::COLOUR_TEXT;
    using Console::Log;
    using Console::Print;
    using Console::Printf;

    // The host's tables; valid while the plugin is attached.
    const DecompPluginHost& Host();
    const DecompClientApi& Client();

    // The chat text style of the universe channel.
    const unsigned short STYLE_CHAT_UNIVERSE = 0xd681;

    // One line in the chat window, in a registered text style.
    void PrintStyled(unsigned short style, const wchar_t* text);

    // A client command: args is the text after the command word (blanks skipped).
    typedef void (*CommandFn)(const wchar_t* args);

    // The handler of a client command by its name in the shared table, null for a command the
    // client part does not run.
    CommandFn FindHandler(const wchar_t* name);

    // A new session: commands reset their state.
    void ResetSession();
    // Every frame, while the console is on.
    void UpdateFrame(float deltaSeconds);
} // namespace ConsoleClient
