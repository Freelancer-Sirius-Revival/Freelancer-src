// The shared command table and argument rules of the console (ConsoleCommands.h).
//
// Decomp-only: no retail counterpart.

#include "ConsoleCommands.h"

#include <cstdlib>
#include <cwchar>
#include <cwctype>

namespace Console
{
    CommandInfo const COMMANDS[] = {
        // Game
        {L"autosave", L"as", SIDE_SERVER, L"game", L"autosave - write the autosave"},
        {L"autoload", L"al", SIDE_CLIENT, L"game", L"autoload - load the autosave"},
        {L"save", nullptr, SIDE_SERVER, L"game",
         L"save [slot|text] - save as qsave<slot>.fl (one character), a file named after the "
         L"text, or qsave.fl"},
        {L"load", nullptr, SIDE_CLIENT, L"game", L"load [slot|text] - load a game saved by save"},
        {L"play", nullptr, SIDE_CLIENT, L"game",
         L"play sound [voice] - play a sounds.ini sound, or a message of a voice"},
        // Base
        {L"launch", L"l", SIDE_CLIENT, L"base", L"launch - launch from the base"},
        {L"setship", nullptr, SIDE_SERVER, L"base",
         L"setship loadout [ship] - take a ship with the equipment of a loadout"},
        // Movement
        {L"jump", nullptr, SIDE_SERVER, L"move",
         L"jump [z[, x[, y]]] | [object] - move ahead by metres, or to the target or an object"},
        {L"pos", nullptr, SIDE_SERVER, L"move",
         L"pos [x, y, z[, pitch, yaw, roll]] | =N | N | = | copy | clip - show or set the "
         L"position; bookmarks 1 to 9"},
        {L"posr", nullptr, SIDE_SERVER, L"move", L"posr x, y, z[, pitch, yaw, roll] - move by"},
        {L"rot", nullptr, SIDE_SERVER, L"move",
         L"rot [pitch[, yaw[, roll]]] - show or set the rotation in degrees"},
        {L"rotr", nullptr, SIDE_SERVER, L"move", L"rotr pitch[, yaw[, roll]] - turn by"},
        {L"base", nullptr, SIDE_SERVER, L"move",
         L"base [base|.] - show the base, or go to a base"},
        {L"system", L"s", SIDE_SERVER, L"move",
         L"system [system|. [object|x, y, z[, pitch, yaw, roll]]] - show the system, or go to "
         L"a system"},
        // Ship
        {L"cspd", nullptr, SIDE_CLIENT, L"ship", L"cspd [speed] - show or set the cruise speed"},
        {L"cacc", nullptr, SIDE_CLIENT, L"ship",
         L"cacc [seconds] - show or set the time to reach cruise speed"},
        {L"anim", nullptr, SIDE_CLIENT, L"ship",
         L"anim [[>|<]wings|script] - open or close the bay, or play a ship animation"},
        {L"ghost", nullptr, SIDE_CLIENT, L"ship", L"ghost - switch the ship's collisions"},
        {L"godmode", nullptr, SIDE_CLIENT, L"ship", L"godmode - switch damage to the player"},
        {L"drainself", nullptr, SIDE_SERVER, L"ship", L"drainself - drain the own shield"},
        {L"draintgt", nullptr, SIDE_SERVER, L"ship", L"draintgt - drain the target's shield"},
        {L"killself", nullptr, SIDE_SERVER, L"ship", L"killself - destroy the own ship"},
        {L"killtgt", nullptr, SIDE_SERVER, L"ship", L"killtgt - destroy the target ship"},
        // HUD
        {L"ntb", nullptr, SIDE_CLIENT, L"hud",
         L"ntb [on|off|sight] - brackets of contacts other than the target"},
        {L"show", nullptr, SIDE_CLIENT, L"hud",
         L"show [houses|paths] - switch: every object as visited on the map, house labels, "
         L"patrol paths of every faction"},
        {L"zoom", nullptr, SIDE_CLIENT, L"hud",
         L"zoom [seconds] - show or set the nav map zoom time"},
        {L"mark", nullptr, SIDE_SERVER, L"hud", L"mark - mark the target"},
        {L"unmark", nullptr, SIDE_SERVER, L"hud", L"unmark - unmark the target"},
        // Player
        {L"cash", nullptr, SIDE_SERVER, L"player",
         L"cash [[+|-]amount] - show, set or change the cash"},
        {L"rep", nullptr, SIDE_SERVER, L"player",
         L"rep faction [value] | = [faction|value] | undo - show or set reputation"},
        {L"cargo", L"addcargo", SIDE_SERVER, L"player",
         L"cargo good [count] - add goods to the cargo hold"},
        {L"monkey", nullptr, SIDE_SERVER, L"player", L"monkey - give Trent a monkey head"},
        {L"robot", nullptr, SIDE_SERVER, L"player", L"robot - give Trent the robot costume"},
        {L"trent", nullptr, SIDE_SERVER, L"player", L"trent - give Trent his costume back"},
        {L"costume", nullptr, SIDE_SERVER, L"player",
         L"costume character - wear a character's costume"},
        {L"voice", nullptr, SIDE_SERVER, L"player",
         L"voice [[!]voice] - show or set the player's voice"},
        // Miscellaneous
        {L"commands", nullptr, SIDE_CLIENT, L"misc", L"commands - list the command names"},
        {L"help", nullptr, SIDE_CLIENT, L"misc", L"help [topic|command] - show help"},
        {L"about", nullptr, SIDE_CLIENT, L"misc", L"about - about the console"},
        {L"coin", nullptr, SIDE_CLIENT, L"misc", L"coin - flip a coin"},
        {L"dice", nullptr, SIDE_CLIENT, L"misc", L"dice - roll a die"},
        {L"ping", nullptr, SIDE_CLIENT, L"misc", L"ping - answer pong"},
        {L"print", L"say", SIDE_CLIENT, L"misc", L"print text - show a text in the chat window"},
        {L"time", nullptr, SIDE_CLIENT, L"misc", L"time - show the local time and date"},
    };

    unsigned int const COMMAND_COUNT = (unsigned int)(sizeof(COMMANDS) / sizeof(COMMANDS[0]));

    wchar_t const* const GROUPS[] = {L"game", L"base", L"move", L"ship",
                                     L"hud",  L"player", L"misc"};
    unsigned int const GROUP_COUNT = (unsigned int)(sizeof(GROUPS) / sizeof(GROUPS[0]));

    // Helpers local to this file.
    namespace
    {
        bool IsBlank(wchar_t character)
        {
            return character == L' ' || character == L'\t';
        }

        bool Equals(wchar_t const* name, wchar_t const* word, size_t length)
        {
            return name != nullptr && wcslen(name) == length && _wcsnicmp(name, word, length) == 0;
        }

        bool StartsWith(wchar_t const* name, wchar_t const* word, size_t length)
        {
            return name != nullptr && wcslen(name) >= length && _wcsnicmp(name, word, length) == 0;
        }
    } // namespace

    int FindCommand(wchar_t const* word, size_t length)
    {
        if (length == 0)
            return COMMAND_UNKNOWN;
        for (unsigned int index = 0; index < COMMAND_COUNT; ++index)
        {
            if (Equals(COMMANDS[index].Name, word, length) ||
                Equals(COMMANDS[index].Alias, word, length))
            {
                return (int)index;
            }
        }
        int found = COMMAND_UNKNOWN;
        for (unsigned int index = 0; index < COMMAND_COUNT; ++index)
        {
            if (!StartsWith(COMMANDS[index].Name, word, length) &&
                !StartsWith(COMMANDS[index].Alias, word, length))
            {
                continue;
            }
            if (found != COMMAND_UNKNOWN)
                return COMMAND_AMBIGUOUS;
            found = (int)index;
        }
        return found;
    }

    bool SplitCommand(wchar_t const* line, wchar_t const*& word, size_t& length,
                      wchar_t const*& args)
    {
        while (IsBlank(*line))
            ++line;
        word = line;
        while (*line != L'\0' && !IsBlank(*line))
            ++line;
        length = (size_t)(line - word);
        while (IsBlank(*line))
            ++line;
        args = line;
        return length != 0;
    }

    bool ParseNumber(wchar_t const* text, double& out)
    {
        while (IsBlank(*text))
            ++text;
        wchar_t* end = nullptr;
        double value = wcstod(text, &end);
        if (end == text)
            return false;
        if (*end == L'k' || *end == L'K')
        {
            value *= 1000.0;
            ++end;
        }
        while (IsBlank(*end))
            ++end;
        if (*end != L'\0')
            return false;
        out = value;
        return true;
    }

    unsigned int TakeMatchIndex(wchar_t* text)
    {
        size_t length = wcslen(text);
        while (length > 0 && IsBlank(text[length - 1]))
            text[--length] = L'\0';
        size_t star = length;
        while (star > 0 && text[star - 1] != L'*' && iswdigit(text[star - 1]))
            --star;
        if (star == 0 || text[star - 1] != L'*')
            return 0;
        unsigned int index = 0;
        if (star < length)
        {
            // "*N": the Nth match.
            index = (unsigned int)wcstoul(text + star, nullptr, 10);
            index = index > 0 ? index - 1 : 0;
            text[star - 1] = L'\0';
        }
        else
        {
            // "*", "**": one more match per star.
            size_t first = star;
            while (first > 0 && text[first - 1] == L'*')
                --first;
            index = (unsigned int)(star - first);
            text[first] = L'\0';
        }
        length = wcslen(text);
        while (length > 0 && IsBlank(text[length - 1]))
            text[--length] = L'\0';
        return index;
    }

    void AppendXmlEscaped(wchar_t* out, size_t capacity, wchar_t const* text)
    {
        size_t length = wcslen(out);
        for (; *text != L'\0'; ++text)
        {
            wchar_t const* replacement = nullptr;
            switch (*text)
            {
            case L'&':
                replacement = L"&amp;";
                break;
            case L'<':
                replacement = L"&lt;";
                break;
            case L'>':
                replacement = L"&gt;";
                break;
            case L'"':
                replacement = L"&quot;";
                break;
            default:
                break;
            }
            size_t const needed = replacement != nullptr ? wcslen(replacement) : 1;
            if (length + needed + 1 > capacity)
                break;
            if (replacement != nullptr)
                wmemcpy(out + length, replacement, needed);
            else
                out[length] = *text;
            length += needed;
        }
        out[length] = L'\0';
    }
} // namespace Console
