// The client's pass over freelancer.ini: the [Data] keys the client loads itself (fonts, sounds,
// voices, effects, shapes, debris, intro screens, HUD, curves), the [Resources] DLLs, the audio
// config, and the intro.ini [Images] reader.
//
// The entry points and the intro state are declared in DataConfigProgress.h.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "DataConfigProgress.h"

#include "Space/Objects/Debris.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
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
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Audio/Voice.h"

#include <stdlib.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // The capacity CopyBoundedString gets for an intro.ini string field.
    constexpr unsigned INTRO_PATH_CAPACITY = 0x40;

    // The stock intro bases Intro1_Base to Intro3_Base the start-up pick chooses from.
    constexpr int STOCK_INTRO_BASE_COUNT = 3;
} // namespace

// Helpers local to this file.
namespace
{
    // Every string field starts {0, ""}; DrawScripts starts true.
    IntroConfigState s_IntroConfigState = {
        {0u, {0}}, {0u, {0}}, {0u, {0}}, {0u, {0}},
        {{0u, {0}}, {0u, {0}}, {0u, {0}}, {0u, {0}}},
        {0u, {0}}, 0, true};

    // LoadIntroConfigFromINI's per-key store: a null value clears the field, otherwise
    // CopyBoundedString copies at most INTRO_PATH_CAPACITY - 1 chars and the length is stored
    // in front.
    void ReadIntroPathValue(INIReader& reader, IntroPathString& field)
    {
        char const* const value = reader.GetValueString();
        if (value == nullptr)
        {
            field.Length = 0;
            field.Text[0] = '\0';
            return;
        }
        field.Length = CopyBoundedString(field.Text, INTRO_PATH_CAPACITY, value);
    }

    // Called from LoadClientINIData. No reset on entry: a key the file does
    // not carry keeps its previous value. An open failure only runs the reader's cleanup: no
    // logo, no pick.
    // Retail: 0x00564b30
    void LoadIntroConfigFromINI(char const* introINIPath)
    {
        INIReader reader;
        // The argument -- already resolved by the caller -- goes through GetFileSysPath against
        // DALib::g_DataFileSystem a second time.
        char resolvedPath[MAX_PATH];
        GetFileSysPath(resolvedPath, introINIPath, DALib::g_DataFileSystem);
        if (!reader.Open(resolvedPath, false))
            return;

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Images") || !reader.ReadValue())
                continue;

            do
            {
                if (reader.IsValue("TgaPath"))
                    ReadIntroPathValue(reader, s_IntroConfigState.TGAPath);
                else if (reader.IsValue("ScreenType"))
                    ReadIntroPathValue(reader, s_IntroConfigState.ScreenType);
                else if (reader.IsValue("ScreenExit"))
                    ReadIntroPathValue(reader, s_IntroConfigState.ScreenExit);
                else if (reader.IsValue("ScreenReset"))
                    ReadIntroPathValue(reader, s_IntroConfigState.ScreenReset);
                else if (reader.IsValue("Screen1"))
                    ReadIntroPathValue(reader, s_IntroConfigState.Screen[0]);
                else if (reader.IsValue("Screen2"))
                    ReadIntroPathValue(reader, s_IntroConfigState.Screen[1]);
                else if (reader.IsValue("Screen3"))
                    ReadIntroPathValue(reader, s_IntroConfigState.Screen[2]);
                else if (reader.IsValue("Screen4"))
                    ReadIntroPathValue(reader, s_IntroConfigState.Screen[3]);
                else if (reader.IsValue("bDrawScripts"))
                    s_IntroConfigState.DrawScripts = reader.GetValueBool(0);
                else
                    reader.LogLink("unknown ini parameter");
            } while (reader.ReadValue());
        }

        s_IntroConfigState.Logo.Length =
            CopyBoundedString(s_IntroConfigState.Logo.Text, INTRO_PATH_CAPACITY, "FRONT_freelancerlogo.tga");
        // 0, 1 or 2.
        s_IntroConfigState.IntroBasePick = (rand() * STOCK_INTRO_BASE_COUNT) / (RAND_MAX + 1);
    }

    // One [Data] value of LoadClientINIData: an IsValue chain. Every key but fonts / rich_fonts /
    // intro resolves the value with GetFileSysPath(path, value, 0) first; intro resolves against
    // DALib::g_DataFileSystem into a second buffer. Loader results are dropped.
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
            // Queued; WarmUpEffectShapes drains it at the end of InitializeEngine.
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
            // SetHUDINIPath stores the path only; LoadHUDElementsFromINI instantiates the elements
            // later.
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

IntroConfigState const* GetIntroConfigState()
{
    return &s_IntroConfigState;
}

// A failed open still reports success but skips the separate audio configuration.
// Retail: 0x005b0c30
bool LoadClientINIData(char const* iniPath)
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
            // A failed DLL is reported and the null handle is still pushed onto the ids
            // module list, so the ids of the DLLs after it keep their index.
            while (reader.ReadValue())
            {
                if (!reader.IsValue("DLL"))
                    continue;

                HMODULE const module = LoadLibraryA(reader.GetValueString());
                if (module == nullptr)
                {
                    char const* const name = reader.GetValueString();
                    DWORD const error = GetLastError();
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Couldn't load %s! Error code %d\n",
                          __FILE__, __LINE__, name, error);
                }
                RegisterIDsResourceModule(module);
            }
        }
    }

    // Only after a successful open.
    char soundCfgPath[MAX_PATH];
    GetFileSysPath(soundCfgPath, "audio\\SoundCFG.ini", nullptr);
    LoadClientSoundCfgINI(soundCfgPath);
    return true;
}
