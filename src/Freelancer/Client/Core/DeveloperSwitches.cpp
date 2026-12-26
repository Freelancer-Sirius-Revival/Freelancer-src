// The [Developer] section of freelancer.ini.
//
// Decomp-only: no retail counterpart.

#include "DeveloperSwitches.h"

#include "GameOptions.h"
#include "Globals.h"
#include "Interface/UIPage/UIPage.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"

#include <string.h>

bool g_DevNavMapTeleport = false;
bool g_DevNavMapZoneOutlines = false;

namespace
{
    // Two rows can have the same name. False when no row has it.
    bool SetGameOptionByName(const char* name, int value)
    {
        bool found = false;
        for (int row = 0; row < GAME_OPTION_DESC_COUNT; ++row)
        {
            if (_stricmp(GAME_OPTION_DESCS[row].Name, name) == 0)
            {
                g_Display.Options[GAME_OPTION_DESCS[row].Index] = value;
                found = true;
            }
        }
        return found;
    }

    bool ReadSwitch(const INIReader& reader)
    {
        return reader.GetValueBool(0);
    }

    void LogSwitchOn(bool on, const char* key)
    {
        if (on)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: %s is on\n",
                  __FILE__, __LINE__, key);
        }
    }
} // namespace

void LoadDeveloperSwitches(const char* iniPath)
{
    INIReader reader;
    if (!reader.Open(iniPath, false))
        return;
    if (!reader.ReadHeader())
        return;
    do
    {
        if (!reader.IsHeader("Developer"))
            continue;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nav_map_teleport"))
            {
                g_DevNavMapTeleport = ReadSwitch(reader);
            }
            else if (reader.IsValue("nav_map_zone_outlines"))
            {
                g_DevNavMapZoneOutlines = ReadSwitch(reader);
            }
            else if (reader.IsValue("run_when_inactive"))
            {
                g_Display.PresentWhenInactive = ReadSwitch(reader);
            }
            else if (reader.IsValue("menu_layout_frames"))
            {
                g_UIPageLayoutFrames = ReadSwitch(reader);
            }
            else if (reader.IsValue("option"))
            {
                // The string is valid only until the next GetValue call.
                char name[0x40];
                name[0] = '\0';
                CopyBoundedString(name, sizeof(name), reader.GetValueString(0));
                // A line without a value is ignored.
                bool applied = false;
                int value = 0;
                if (reader.GetNumParameters() >= 2 && reader.GetValueString(1)[0] != '\0')
                {
                    value = reader.GetValueInt(1);
                    applied = SetGameOptionByName(name, value);
                }
                if (applied)
                {
                    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: option %s is %d\n",
                          __FILE__, __LINE__, name, value);
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Developer: option \"%s\" ignored: no option of "
                          "that name, or no value\n",
                          __FILE__, __LINE__, name);
                }
            }
        }
    } while (reader.ReadHeader());

    LogSwitchOn(g_DevNavMapTeleport, "nav_map_teleport");
    LogSwitchOn(g_DevNavMapZoneOutlines, "nav_map_zone_outlines");
    LogSwitchOn(g_Display.PresentWhenInactive, "run_when_inactive");
    LogSwitchOn(g_UIPageLayoutFrames, "menu_layout_frames");
}
