// The command table of the single player console, shared by its client part and its server
// part, so a typed abbreviation names the same command on both sides; and the parsing rules of
// arguments both parts use.
//
// Decomp-only: no retail counterpart.

#pragma once

#include <cstddef>

namespace Console
{
    // The part that runs a command.
    enum CommandSide
    {
        SIDE_CLIENT,
        SIDE_SERVER,
    };

    struct CommandInfo
    {
        wchar_t const* Name;
        // A second name, or null.
        wchar_t const* Alias;
        CommandSide Side;
        // The help topic (game, base, move, ship, hud, player, misc).
        wchar_t const* Group;
        // The arguments as the help shows them, and what the command does.
        wchar_t const* Usage;
    };

    extern CommandInfo const COMMANDS[];
    extern unsigned int const COMMAND_COUNT;

    // The help topics in the order the help lists them.
    extern wchar_t const* const GROUPS[];
    extern unsigned int const GROUP_COUNT;

    const int COMMAND_UNKNOWN = -1;
    const int COMMAND_AMBIGUOUS = -2;

    // The command a word names, case ignored: a name or alias that equals the word, else the
    // one command with a name or alias that starts with it. Returns its index in COMMANDS, or
    // COMMAND_UNKNOWN / COMMAND_AMBIGUOUS.
    int FindCommand(wchar_t const* word, size_t length);

    // Splits a line into its first word (begin, length) and the rest after the blanks that
    // follow it (args). Returns false for a line of blanks.
    bool SplitCommand(wchar_t const* line, wchar_t const*& word, size_t& length,
                      wchar_t const*& args);

    // A number with an optional k (times 1000) at its end; blanks around it are skipped. False
    // when the text is not such a number.
    bool ParseNumber(wchar_t const* text, double& out);

    // The match a name search takes: "*" the second, "**" the third, "*N" the Nth (N from 1).
    // Cuts the marker off the end of text (a writable copy) and returns the index from 0.
    unsigned int TakeMatchIndex(wchar_t* text);

    // Text with &, <, > and " written as XML entities, appended to out (capacity in characters,
    // out always zero-terminated).
    void AppendXmlEscaped(wchar_t* out, size_t capacity, wchar_t const* text);
} // namespace Console
