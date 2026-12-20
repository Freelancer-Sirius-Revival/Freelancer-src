// The commands the client part of the console runs (ConsoleClient.h).
//
// Decomp-only: no retail counterpart.

#include "ConsoleClient.h"
#include "ConsoleCommands.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>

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

        // ---- Values and settings ----

        // args as 8-bit text (the names and numbers the commands take are ASCII).
        void Narrow(wchar_t const* text, char* out, size_t capacity)
        {
            if (WideCharToMultiByte(CP_UTF8, 0, text, -1, out, (int)capacity, nullptr, nullptr) == 0)
                out[0] = '\0';
            out[capacity - 1] = '\0';
        }

        double ReadNumberValue(char const* name)
        {
            char text[64] = "";
            Client().GetValue(name, text, sizeof(text));
            return atof(text);
        }

        bool ReadSwitchValue(char const* name)
        {
            char text[16] = "";
            Client().GetValue(name, text, sizeof(text));
            return strcmp(text, "true") == 0;
        }

        void WriteNumberValue(char const* name, double value)
        {
            char text[64];
            sprintf_s(text, sizeof(text), "%.7g", value);
            Client().SetValue(name, text);
        }

        // Switches a value; returns its new state.
        bool ToggleValue(char const* name)
        {
            bool const on = !ReadSwitchValue(name);
            Client().SetValue(name, on ? "true" : "false");
            return on;
        }

        double ReadNumberSetting(char const* section, char const* key)
        {
            char text[64] = "";
            Host().GetSetting(section, key, text, sizeof(text));
            return atof(text);
        }

        bool WriteNumberSetting(char const* section, char const* key, double value)
        {
            char text[64];
            sprintf_s(text, sizeof(text), "%.7g", value);
            return Host().SetSetting(section, key, text) != 0;
        }

        // A number argument; prints the error and returns false for anything else.
        bool TakeNumber(wchar_t const* args, double& value)
        {
            if (Console::ParseNumber(args, value))
                return true;
            Printf(COLOUR_ERROR, L"Not a number: %s", args);
            return false;
        }

        void CommandCruiseSpeed(wchar_t const* args)
        {
            double speed = 0.0;
            if (*args != L'\0')
            {
                if (!TakeNumber(args, speed))
                    return;
                WriteNumberValue("cruise_speed", speed);
                // The physics limit stays above the new speed.
                if (ReadNumberValue("anomaly_max_velocity") < speed * 1.5)
                    WriteNumberValue("anomaly_max_velocity", speed * 1.5);
            }
            Printf(COLOUR_TEXT, L"Cruise speed: %g", ReadNumberValue("cruise_speed"));
        }

        void CommandCruiseAccel(wchar_t const* args)
        {
            double seconds = 0.0;
            if (*args != L'\0')
            {
                if (!TakeNumber(args, seconds))
                    return;
                WriteNumberValue("cruise_accel_time", seconds);
            }
            Printf(COLOUR_TEXT, L"Cruise acceleration time: %g s", ReadNumberValue("cruise_accel_time"));
        }

        void CommandGhost(wchar_t const* /*args*/)
        {
            Print(COLOUR_TEXT, ToggleValue("collisions_off") ? L"Collisions off." : L"Collisions on.");
        }

        void CommandGodmode(wchar_t const* /*args*/)
        {
            Print(COLOUR_TEXT, ToggleValue("no_damage")
                                   ? L"God mode on; takes effect on the next load."
                                   : L"God mode off; takes effect on the next load.");
        }

        void CommandShow(wchar_t const* args)
        {
            if (*args == L'\0')
            {
                Print(COLOUR_TEXT, ToggleValue("visit_all") ? L"Every object counts as visited."
                                                            : L"Only visited objects are shown.");
                return;
            }
            size_t const length = wcslen(args);
            if (_wcsnicmp(args, L"houses", length) == 0)
            {
                Print(COLOUR_TEXT, ToggleValue("house_labels") ? L"House labels shown."
                                                               : L"House labels hidden.");
                return;
            }
            if (_wcsnicmp(args, L"paths", length) == 0)
            {
                Print(COLOUR_TEXT, ToggleValue("patrol_path_filter")
                                       ? L"Map zones filtered by reputation."
                                       : L"Map zones of every faction shown.");
                return;
            }
            Printf(COLOUR_ERROR, L"show takes houses or paths, not %s", args);
        }

        void CommandZoom(wchar_t const* args)
        {
            double seconds = 0.0;
            if (*args != L'\0')
            {
                if (!TakeNumber(args, seconds))
                    return;
                if (seconds < 0.001)
                    seconds = 0.001;
                WriteNumberSetting("NavMap", "zoom_in_time", seconds);
                WriteNumberSetting("NavMap", "zoom_out_time", seconds);
            }
            Printf(COLOUR_TEXT, L"Nav map zoom time: %g s", ReadNumberSetting("NavMap", "zoom_in_time"));
        }

        // The fade of contact brackets before the first ntb.
        double s_LoadedBracketFade = -1.0;

        void CommandBrackets(wchar_t const* args)
        {
            if (s_LoadedBracketFade < 0.0)
                s_LoadedBracketFade = ReadNumberSetting("ContactMarkers", "alpha_loss_per_metre");
            if (*args != L'\0')
            {
                if (_wcsicmp(args, L"off") == 0)
                {
                    Host().SetSetting("ContactMarkers", "draw_markers", "false");
                }
                else if (_wcsicmp(args, L"on") == 0)
                {
                    Host().SetSetting("ContactMarkers", "draw_markers", "true");
                    WriteNumberSetting("ContactMarkers", "alpha_loss_per_metre", s_LoadedBracketFade);
                }
                else if (_wcsicmp(args, L"sight") == 0)
                {
                    // Brackets fade out within a metre: only the target and the contact under
                    // the mouse keep theirs.
                    Host().SetSetting("ContactMarkers", "draw_markers", "true");
                    WriteNumberSetting("ContactMarkers", "alpha_loss_per_metre", 1.0);
                }
                else
                {
                    Printf(COLOUR_ERROR, L"ntb takes on, off or sight, not %s", args);
                    return;
                }
            }
            char markers[16] = "";
            Host().GetSetting("ContactMarkers", "draw_markers", markers, sizeof(markers));
            wchar_t const* state = L"on";
            if (strcmp(markers, "true") != 0)
                state = L"off";
            else if (ReadNumberSetting("ContactMarkers", "alpha_loss_per_metre") >= 1.0)
                state = L"sight";
            Printf(COLOUR_TEXT, L"Brackets of other contacts: %s", state);
        }

        // ---- Game ----

        // The save file a slot or text names: one character qsave<C>.fl, longer text the hex
        // id of the text, nothing qsave.fl.
        void SaveFileName(wchar_t const* args, char* file, size_t capacity)
        {
            size_t const length = wcslen(args);
            if (length == 0)
            {
                strcpy_s(file, capacity, "qsave.fl");
            }
            else if (length == 1)
            {
                wchar_t slot = (wchar_t)towupper(args[0]);
                if (slot == L':')
                    slot = L'?';
                char narrow[8];
                wchar_t const text[2] = {slot, L'\0'};
                Narrow(text, narrow, sizeof(narrow));
                sprintf_s(file, capacity, "qsave%s.fl", narrow);
            }
            else
            {
                char narrow[0x200];
                Narrow(args, narrow, sizeof(narrow));
                sprintf_s(file, capacity, "%08x.fl", Client().NicknameID(narrow));
            }
        }

        void CommandLoad(wchar_t const* args)
        {
            char file[64];
            SaveFileName(args, file, sizeof(file));
            if (Client().LoadGame(file) == 0)
                Print(COLOUR_ERROR, L"Game not found.");
        }

        void CommandAutoload(wchar_t const* /*args*/)
        {
            if (Client().LoadGame(nullptr) == 0)
                Print(COLOUR_ERROR, L"Autosave not found.");
        }

        void CommandLaunch(wchar_t const* /*args*/)
        {
            if (Client().Launch() == 0)
                Print(COLOUR_ERROR, L"Cannot launch now.");
        }

        void CommandPlay(wchar_t const* args)
        {
            wchar_t const* word = nullptr;
            size_t length = 0;
            wchar_t const* rest = nullptr;
            if (!Console::SplitCommand(args, word, length, rest))
            {
                Print(COLOUR_ERROR, L"play sound [voice]");
                return;
            }
            wchar_t sound[128];
            wcsncpy_s(sound, sizeof(sound) / sizeof(sound[0]), word, length < 127 ? length : 127);
            char soundName[128];
            Narrow(sound, soundName, sizeof(soundName));
            if (*rest == L'\0')
            {
                if (Client().PlayGameSound(soundName, nullptr) == 0)
                    Print(COLOUR_ERROR, L"Sound not found.");
                return;
            }
            char voiceName[128];
            Narrow(rest, voiceName, sizeof(voiceName));
            if (Client().PlayGameSound(soundName, voiceName) == 0)
                Print(COLOUR_ERROR, L"Voice or message not found.");
        }

        // ---- Ship ----

        void CommandAnimation(wchar_t const* args)
        {
            DecompAnimationDirection direction = DECOMP_ANIMATION_TOGGLE;
            if (*args == L'>')
                direction = DECOMP_ANIMATION_FORWARD;
            else if (*args == L'<')
                direction = DECOMP_ANIMATION_BACKWARD;
            if (direction != DECOMP_ANIMATION_TOGGLE)
            {
                ++args;
                while (*args == L' ')
                    ++args;
            }
            if (*args == L'\0')
            {
                int const result = Client().ShipAnimation(nullptr, direction);
                if (result == 0)
                    Print(COLOUR_ERROR, L"No ship in space.");
                else
                    Print(COLOUR_TEXT, result == 1 ? L"Bay opens." : L"Bay closes.");
                return;
            }
            // "wings" names the wing script of the ships that have one.
            char script[128];
            if (_wcsicmp(args, L"wings") == 0)
                strcpy_s(script, sizeof(script), "Sc_extend wing");
            else
                Narrow(args, script, sizeof(script));
            int const result = Client().ShipAnimation(script, direction);
            if (result == 0)
            {
                Print(COLOUR_ERROR, L"Animation not found.");
                return;
            }
            Printf(COLOUR_TEXT, result == 1 ? L"Animation %s plays forward." : L"Animation %s plays backward.",
                   args);
        }

        struct Handler
        {
            wchar_t const* Name;
            CommandFn Run;
        };

        Handler const HANDLERS[] = {
            {L"about", CommandAbout},
            {L"anim", CommandAnimation},
            {L"autoload", CommandAutoload},
            {L"cacc", CommandCruiseAccel},
            {L"coin", CommandCoin},
            {L"commands", CommandCommands},
            {L"cspd", CommandCruiseSpeed},
            {L"dice", CommandDice},
            {L"ghost", CommandGhost},
            {L"godmode", CommandGodmode},
            {L"help", CommandHelp},
            {L"launch", CommandLaunch},
            {L"load", CommandLoad},
            {L"ntb", CommandBrackets},
            {L"ping", CommandPing},
            {L"play", CommandPlay},
            {L"print", CommandPrint},
            {L"show", CommandShow},
            {L"time", CommandTime},
            {L"zoom", CommandZoom},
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
