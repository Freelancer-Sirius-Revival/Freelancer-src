// The client part of the single player console (console_client.dll): what its source files
// share.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Decomp/PluginClient.h"

namespace ConsoleClient
{
    // Text colours of the output, as the display list's TRA data (blue, green, red, flags).
    const unsigned int COLOUR_INFO = 0x80ffff00;
    const unsigned int COLOUR_TEXT = 0xffffff00;
    const unsigned int COLOUR_ERROR = 0x4040ff00;

    // The host's tables; valid while the plugin is attached.
    DecompPluginHost const& Host();
    DecompClientApi const& Client();

    // The chat text style of the universe channel.
    const unsigned short STYLE_CHAT_UNIVERSE = 0xd681;

    // One line in the chat window, in a colour or a registered text style.
    void Print(unsigned int colour, wchar_t const* text);
    void PrintStyled(unsigned short style, wchar_t const* text);
    void Printf(unsigned int colour, wchar_t const* format, ...);
    // One line in the game's log after "Plugin console: ".
    void Log(wchar_t const* text);

    // A client command: args is the text after the command word (blanks skipped).
    typedef void (*CommandFn)(wchar_t const* args);

    // The handler of a client command by its name in the shared table, null for a command the
    // client part does not run.
    CommandFn FindHandler(wchar_t const* name);

    // A new session: commands reset their state.
    void ResetSession();
    // Every frame, while the console is on.
    void UpdateFrame(float deltaSeconds);
} // namespace ConsoleClient
