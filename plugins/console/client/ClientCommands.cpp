// The commands the client part of the console runs (ConsoleClient.h).
//
// Decomp-only: no retail counterpart.

#include "ConsoleClient.h"
#include "ConsoleCommands.h"

#include <windows.h>

#include <cstdlib>
#include <cwchar>

namespace ConsoleClient
{
    // Helpers local to this file.
    namespace
    {
        void CommandPing(wchar_t const* /*args*/)
        {
            Print(COLOUR_TEXT, L"Pong!");
        }

        void CommandCoin(wchar_t const* /*args*/)
        {
            Print(COLOUR_TEXT, (rand() & 1) != 0 ? L"Flipped heads." : L"Flipped tails.");
        }

        void CommandDice(wchar_t const* /*args*/)
        {
            Printf(COLOUR_TEXT, L"Rolled %d.", rand() % 6 + 1);
        }

        void CommandPrint(wchar_t const* args)
        {
            PrintStyled(STYLE_CHAT_UNIVERSE, args);
        }

        void CommandTime(wchar_t const* /*args*/)
        {
            SYSTEMTIME now;
            GetLocalTime(&now);
            Printf(COLOUR_TEXT, L"%02u:%02u:%02u, %04u-%02u-%02u", (unsigned int)now.wHour,
                   (unsigned int)now.wMinute, (unsigned int)now.wSecond, (unsigned int)now.wYear,
                   (unsigned int)now.wMonth, (unsigned int)now.wDay);
        }

        void CommandAbout(wchar_t const* /*args*/)
        {
            Print(COLOUR_INFO, L"Single player console, after the console of Freelancer: HD Edition.");
            Print(COLOUR_TEXT, L"Type help for the commands.");
        }

        // The names of the commands of a group (all groups for null), as lines of the chat
        // window's width.
        void PrintNames(wchar_t const* group)
        {
            wchar_t line[0x100] = L"";
            for (unsigned int index = 0; index < Console::COMMAND_COUNT; ++index)
            {
                Console::CommandInfo const& command = Console::COMMANDS[index];
                if (group != nullptr && wcscmp(command.Group, group) != 0)
                    continue;
                wchar_t name[48];
                if (command.Alias != nullptr)
                    swprintf(name, sizeof(name) / sizeof(name[0]), L"%s (%s)", command.Name, command.Alias);
                else
                    swprintf(name, sizeof(name) / sizeof(name[0]), L"%s", command.Name);
                if (line[0] != L'\0' && wcslen(line) + wcslen(name) + 2 > 70)
                {
                    Print(COLOUR_TEXT, line);
                    line[0] = L'\0';
                }
                if (line[0] != L'\0')
                    wcscat(line, L", ");
                wcscat(line, name);
            }
            if (line[0] != L'\0')
                Print(COLOUR_TEXT, line);
        }

        void CommandCommands(wchar_t const* /*args*/)
        {
            PrintNames(nullptr);
        }

        void CommandHelp(wchar_t const* args)
        {
            if (*args == L'\0')
            {
                Print(COLOUR_INFO, L"help topic | help command. Topics:");
                for (unsigned int group = 0; group < Console::GROUP_COUNT; ++group)
                {
                    Printf(COLOUR_INFO, L"%s:", Console::GROUPS[group]);
                    PrintNames(Console::GROUPS[group]);
                }
                return;
            }
            size_t const length = wcslen(args);
            for (unsigned int group = 0; group < Console::GROUP_COUNT; ++group)
            {
                if (_wcsnicmp(Console::GROUPS[group], args, length) != 0)
                    continue;
                for (unsigned int index = 0; index < Console::COMMAND_COUNT; ++index)
                {
                    if (wcscmp(Console::COMMANDS[index].Group, Console::GROUPS[group]) == 0)
                        Print(COLOUR_TEXT, Console::COMMANDS[index].Usage);
                }
                return;
            }
            int const index = Console::FindCommand(args, length);
            if (index < 0)
            {
                Printf(COLOUR_ERROR, L"No help topic or command: %s", args);
                return;
            }
            Print(COLOUR_TEXT, Console::COMMANDS[index].Usage);
            if (Console::COMMANDS[index].Alias != nullptr)
                Printf(COLOUR_TEXT, L"Also: %s", Console::COMMANDS[index].Alias);
        }

        struct Handler
        {
            wchar_t const* Name;
            CommandFn Run;
        };

        Handler const HANDLERS[] = {
            {L"about", CommandAbout},
            {L"coin", CommandCoin},
            {L"commands", CommandCommands},
            {L"dice", CommandDice},
            {L"help", CommandHelp},
            {L"ping", CommandPing},
            {L"print", CommandPrint},
            {L"time", CommandTime},
        };
    } // namespace

    CommandFn FindHandler(wchar_t const* name)
    {
        for (Handler const& handler : HANDLERS)
        {
            if (wcscmp(handler.Name, name) == 0)
                return handler.Run;
        }
        return nullptr;
    }

    void ResetSession()
    {
    }

    void UpdateFrame(float /*deltaSeconds*/)
    {
    }
} // namespace ConsoleClient
