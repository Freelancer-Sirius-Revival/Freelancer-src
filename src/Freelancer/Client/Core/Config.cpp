// Start-up configuration: reads freelancer.ini and the command line into the options object
// (DisplaySettings) and applies the command-line render mode overrides, plus the bounded string
// copy it uses.
//
// The structures are declared in Globals.h.
//
// Retail: freelancer.exe, Client\config.cpp (DisplaySettings and the command-line overrides).

#include "Globals.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "GameOptions.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// g_Display starts zero-initialised and LoadStartupConfig fills it. (The definition is in
// Window.cpp.)

bool g_FpExceptionTrap = false;

// Capacity includes the terminator and must be positive. A null source leaves dest untouched.
// Retail: 0x00417c50
unsigned CopyBoundedString(char* dest, unsigned capacity, const char* src)
{
    if (src == nullptr)
        return 0;

    unsigned length = (unsigned)strlen(src);
    if (length >= capacity)
        length = capacity - 1;
    memcpy(dest, src, length);
    dest[length] = '\0';
    return length;
}

// Helpers local to this file.
namespace
{
    // A null value empties the path.
    void SetPathString(ClientPathString& path, const char* value)
    {
        if (value == nullptr)
        {
            path.Length = 0;
            path.Text[0] = '\0';
        }
        else
        {
            path.Length = CopyBoundedString(path.Text, MAX_PATH, value);
        }
    }

    // A "+<letter><value>" or "-<letter><value>" word of the command line, the letter in upper
    // case. A word without a sign has the letter 0.
    struct CommandLineSwitch
    {
        char Letter;
        bool Plus;
        const char* Value;
    };

    CommandLineSwitch ParseSwitch(const char* token)
    {
        if (token[0] != '+' && token[0] != '-')
            return {0, false, token};
        return {(char)toupper(token[1]), token[0] == '+', token + 2};
    }

    // Set one of the 4:3 sizes by its width; any other width gives 640 x 480.
    void SetSizeByWidth(DisplaySettings& settings, int width)
    {
        static const int SIZES[][2] = {{320, 240}, {512, 384}, {800, 600}, {1024, 768}};

        settings.Width = 640;
        settings.Height = 480;
        for (const int(&size)[2] : SIZES)
        {
            if (size[0] == width)
            {
                settings.Width = size[0];
                settings.Height = size[1];
            }
        }
    }
} // namespace

// Called once from WinMain, on g_Display.
// Retail: 0x005621a0
void DisplaySettings::LoadStartupConfig(const ClientCommandLine* commandLine)
{
    // Scatter the descriptor defaults into Options. No bound check: every Index in the constant
    // table is in range.
    for (int row = 0; row < GAME_OPTION_DESC_COUNT; ++row)
        Options[GAME_OPTION_DESCS[row].Index] = GAME_OPTION_DESCS[row].DefaultValue;

    INIPath.Length = CopyBoundedString(INIPath.Text, MAX_PATH, "Freelancer.ini");
    DataPath.Length = CopyBoundedString(DataPath.Text, MAX_PATH, "..\\Data");

    PresentWhenInactive = false;
    ColorBpp = RENDER_MODE_DISPLAY_COLOR_BPP;
    DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
    StencilBpp = 0;
    Width = 1024;
    Height = 768;
    Interval = 1;
    BufferCount = 2;
    SwapFlip = true;
    RefreshRate = 60;
    ModeIndex = RENDER_MODE_SELECT_INDEX;
    Fullscreen = 1;

    // The movie_file counter is kept across every [Startup] section in the file.
    int movieCount = 0;

    INIReader reader;
    if (reader.Open(INIPath.Text, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Freelancer"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("data path"))
                        SetPathString(DataPath, reader.GetValueString());
                }
            }
            else if (reader.IsHeader("Startup"))
            {
                while (reader.ReadValue())
                {
                    // A null value uses up a slot too.
                    if (!reader.IsValue("movie_file") || movieCount >= (int)_countof(MovieFiles))
                        continue;

                    SetPathString(MovieFiles[movieCount], reader.GetValueString());
                    ++movieCount;
                }
            }
            else if (reader.IsHeader("Data"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("gate_tunnels"))
                        SetPathString(GateTunnels, reader.GetValueString());
                    else if (reader.IsValue("jump_effect"))
                        SetPathString(JumpEffect, reader.GetValueString());
                }
            }
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Unable to read Freelancer config file (%s)",
              __FILE__, __LINE__, INIPath.Text);
    }

    // "+X" enables the floating-point exception trap, "-X" switches it off.
    for (unsigned index = 0; index < commandLine->Count; ++index)
    {
        const CommandLineSwitch option = ParseSwitch(commandLine->Argv[index]);
        if (option.Letter == 'X')
            g_FpExceptionTrap = option.Plus;
    }
}

// Works on a render mode block that PerfOptions.ini has already filled.
// Retail: 0x004242e0
bool DisplaySettings::ApplyCmdlineOverrides(const ClientCommandLine* commandLine)
{
    bool found = false;

    for (unsigned index = 0; index < commandLine->Count; ++index)
    {
        const CommandLineSwitch option = ParseSwitch(commandLine->Argv[index]);
        switch (option.Letter)
        {
        case 'B':
            found = true;
            SwapFlip = !option.Plus;
            break;
        case 'F':
            found = true;
            Fullscreen = option.Plus ? 0 : 1;
            break;
        case 'M':
            found = true;
            SetSizeByWidth(*this, MsvcrtAtoi(option.Value));
            break;
        case 'W':
            found = true;
            Fullscreen = 0;
            break;
        default:
            break;
        }
    }

    return found;
}
