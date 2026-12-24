// The keys of freelancer.ini that the client reads itself, and the settings of intro.ini.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "DataConfigProgress.h"

#include "Space/Objects/Debris.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Globals.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Graphics/GraphLibrary.h"
#include "Space/HUD/HUD.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Fonts/RichFonts.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/SoundConfig.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/EffectArch.h"
#include "Common/Audio/Voice.h"

#include <string.h>

namespace
{
    IntroConfigState s_IntroConfigState = {"", "", true, {}, false};

    void ReadIntroPathValue(INIReader& reader, char (&field)[IntroConfigState::PATH_CAPACITY])
    {
        const char* const value = reader.GetValueString();
        if (value == nullptr)
        {
            field[0] = '\0';
            return;
        }
        CopyBoundedString(field, sizeof(field), value);
    }

    // Entering an unknown base ends the game, so its line is left out.
    void ReadIntroBases(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                const UniverseBaseID baseID = Universe::GetBaseID(reader.GetValueString(0));
                if (baseID != NO_BASE_ID)
                    s_IntroConfigState.IntroBases.push_back(baseID);
                else
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Unknown intro base '%s'\n", __FILE__,
                          __LINE__, reader.GetFileName(), reader.GetValueString(0));
            }
            else if (reader.IsValue("random_intro_on_menu_visit"))
            {
                s_IntroConfigState.RandomIntroOnMenuVisit = reader.GetValueBool(0);
            }
        }
    }

    // A setting whose key is missing keeps its value.
    // Retail: 0x00564b30
    void LoadIntroConfigFromINI(const char* introINIPath)
    {
        INIReader reader;
        // The path has been resolved by the caller; this resolves it a second time.
        char resolvedPath[MAX_PATH];
        GetFileSysPath(resolvedPath, introINIPath, DALib::g_DataFileSystem);
        if (!reader.Open(resolvedPath, false))
            return;
        reader.WarnUnknownNames();

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("IntroBases"))
            {
                ReadIntroBases(reader);
                continue;
            }
            if (!reader.IsHeader("Images") || !reader.ReadValue())
                continue;

            do
            {
                if (reader.IsValue("TgaPath"))
                    ReadIntroPathValue(reader, s_IntroConfigState.TGAPath);
                else if (reader.IsValue("ScreenType") || reader.IsValue("ScreenExit") ||
                         reader.IsValue("ScreenReset") || reader.IsValue("Screen1") ||
                         reader.IsValue("Screen2") || reader.IsValue("Screen3") ||
                         reader.IsValue("Screen4"))
                {
                    // Known keys without an effect.
                }
                else if (reader.IsValue("bDrawScripts"))
                    s_IntroConfigState.DrawScripts = reader.GetValueBool(0);
            } while (reader.ReadValue());
        }

        CopyBoundedString(s_IntroConfigState.Logo, sizeof(s_IntroConfigState.Logo),
                          "FRONT_freelancerlogo.tga");
        if (s_IntroConfigState.IntroBases.empty())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: No intro base in [IntroBases], the main menu has no background\n",
                  __FILE__, __LINE__, resolvedPath);
        }
    }

    void LoadClientDataValue(INIReader& reader)
    {
        char path[MAX_PATH];
        if (reader.IsValue("fonts"))
        {
            LoadFonts(reader.GetValueString(), DALib::g_DataFileSystem);
        }
        else if (reader.IsValue("rich_fonts"))
        {
            LoadRichFontsFromINI(reader.GetValueString(), DALib::g_DataFileSystem);
        }
        else if (reader.IsValue("sounds"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            LoadClientSoundArchINI(path, false);
        }
        else if (reader.IsValue("voices"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            CVoiceProfile::LoadClientVoicesINI(path);
        }
        else if (reader.IsValue("effects"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            EffectArchLoadINI(path, false);
        }
        else if (reader.IsValue("effect_shapes"))
        {
            // WarmUpEffectShapes loads the file later.
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            AddEffectShapesFile(path);
        }
        else if (reader.IsValue("debris"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            LoadDebrisArchFile(path, false);
        }
        else if (reader.IsValue("intro"))
        {
            char introPath[MAX_PATH];
            GetFileSysPath(introPath, reader.GetValueString(), DALib::g_DataFileSystem);
            LoadIntroConfigFromINI(introPath);
        }
        else if (reader.IsValue("HUD"))
        {
            // LoadHUDElementsFromINI reads the file later.
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            SetHUDINIPath(path);
        }
        else if (reader.IsValue("igraph"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            GraphLibraryLoad(path);
        }
    }
} // namespace

const IntroConfigState* GetIntroConfigState()
{
    return &s_IntroConfigState;
}

// Without the file, SoundCFG.ini is not read either.
// Retail: 0x005b0c30
bool LoadClientINIData(const char* iniPath)
{
    INIReader reader;
    if (!reader.Open(iniPath, false))
        return true;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Data"))
        {
            while (reader.ReadValue())
            {
                LoadClientDataValue(reader);
            }
        }
        else if (reader.IsHeader("Resources"))
        {
            // A DLL that fails to load keeps its place in the list, so the ids of the DLLs after it
            // stay right.
            while (reader.ReadValue())
            {
                if (!reader.IsValue("DLL"))
                    continue;

                const HMODULE module = LoadLibraryA(reader.GetValueString());
                if (module == nullptr)
                {
                    const char* const name = reader.GetValueString();
                    const DWORD error = GetLastError();
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Couldn't load %s! Error code %d\n",
                          __FILE__, __LINE__, name, error);
                }
                RegisterIDsResourceModule(module);
            }
        }
    }

    char soundCfgPath[MAX_PATH];
    GetFileSysPath(soundCfgPath, "audio\\SoundCFG.ini", nullptr);
    LoadClientSoundCfgINI(soundCfgPath);
    return true;
}
