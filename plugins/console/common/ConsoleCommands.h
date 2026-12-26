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
        const wchar_t* Name;
        // A second name, or null.
        const wchar_t* Alias;
        CommandSide Side;
        // The help topic (game, base, move, ship, hud, player, misc).
        const wchar_t* Group;
        // The arguments as the help shows them, and what the command does.
        const wchar_t* Usage;
    };

    extern const CommandInfo COMMANDS[];
    extern const unsigned int COMMAND_COUNT;

    // The help topics in the order the help lists them.
    extern const wchar_t* const GROUPS[];
    extern const unsigned int GROUP_COUNT;

    const int COMMAND_UNKNOWN = -1;
    const int COMMAND_AMBIGUOUS = -2;

    // The command a word names, case ignored: a name or alias that equals the word, else the
    // one command with a name or alias that starts with it. Returns its index in COMMANDS, or
    // COMMAND_UNKNOWN / COMMAND_AMBIGUOUS.
    int FindCommand(const wchar_t* word, size_t length);

    // Splits a line into its first word (begin, length) and the rest after the blanks that
    // follow it (args). Returns false for a line of blanks.
    bool SplitCommand(const wchar_t* line, const wchar_t*& word, size_t& length,
                      const wchar_t*& args);

    // A number with an optional k (times 1000) at its end; blanks around it are skipped. False
    // when the text is not such a number.
    bool ParseNumber(const wchar_t* text, double& out);

    // The match a name search takes: "*" the second, "**" the third, "*N" the Nth (N from 1).
    // Cuts the marker off the end of text (a writable copy) and returns the index from 0.
    unsigned int TakeMatchIndex(wchar_t* text);

    // Text with &, <, > and " written as XML entities, appended to out (capacity in characters,
    // out always zero-terminated).
    void AppendXmlEscaped(wchar_t* out, size_t capacity, const wchar_t* text);
} // namespace Console
