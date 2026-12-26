// The output both parts of the single player console share: a line in the chat window and in the
// game's log.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Decomp/Plugin.h"

namespace Console
{
    // Text colours of the output, as the display list's TRA data (blue, green, red, flags).
    const unsigned int COLOUR_INFO = 0x80ffff00;
    const unsigned int COLOUR_TEXT = 0xffffff00;
    const unsigned int COLOUR_ERROR = 0x4040ff00;

    // Shows a binary display list in the player's chat window; each part has its own way there.
    typedef void (*PostDisplayListFn)(const void* rdl, unsigned int size);

    // The host and the chat window the functions below write to; host is null after a detach.
    void SetOutput(const DecompPluginHost* host, PostDisplayListFn post);

    // One line in the chat window, in a colour; and in the game's log.
    void Print(unsigned int colour, const wchar_t* text);
    void Printf(unsigned int colour, const wchar_t* format, ...);
    // As Print, with the display list tags that set the look of the text.
    void PrintTagged(const wchar_t* tags, const wchar_t* text);
    // One line in the game's log after "Plugin console: ".
    void Log(const wchar_t* text);
} // namespace Console
