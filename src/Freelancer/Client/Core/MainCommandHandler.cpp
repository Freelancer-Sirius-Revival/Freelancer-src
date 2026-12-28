// The key commands for the whole game, and the screen shots.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "MainCommandHandler.h"
#include "Interface/EventHandler.h"
#include "Interface/Win3D.h"
#include "PerfOptions.h"
#include "RenderMgr.h"

#include "Player.h"
#include "Common/Fonts/IDsStrings.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/EqObjArchetype.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Decomp/TextBuffer.h"
#include "NeuroNet/NNPause.h"
#include "Render/IRenderPipeline.h"

#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include <algorithm>
#include <string>

namespace
{
    // Of the part of a screenshot's name after the number.
    constexpr size_t PLACE_SUFFIX_LENGTH_MAX = 0x7f;

    constexpr unsigned char FIRST_PRINTABLE_CHARACTER = 0x20;

    // For the separator, "screen", the number and the extension.
    constexpr size_t SCREEN_SHOT_NAME_RESERVE = 0x20;
} // namespace

namespace
{
    bool s_ClientQuitRequested = false;
    int s_ScreenShotCounter = 0;

    enum ScreenShotFormat
    {
        SCREEN_SHOT_FORMAT_BMP = 0,
        SCREEN_SHOT_FORMAT_PNG = 1,
        SCREEN_SHOT_FORMAT_JPG = 2
    };

    const DecompExtended::EnumName SCREEN_SHOT_FORMAT_NAMES[] = {
        {"bmp", SCREEN_SHOT_FORMAT_BMP},
        {"png", SCREEN_SHOT_FORMAT_PNG},
        {"jpg", SCREEN_SHOT_FORMAT_JPG},
    };

    const char* const SCREEN_SHOT_EXTENSIONS[] = {"BMP", "PNG", "JPG"};

    int s_ScreenShotFormat = SCREEN_SHOT_FORMAT_PNG;

    bool s_ScreenShotNameWithPlace = false;

    const DecompExtended::Key SCREEN_SHOT_KEYS[] = {
        DecompExtended::Enum("Screenshots", "format", &s_ScreenShotFormat, SCREEN_SHOT_FORMAT_PNG,
                             SCREEN_SHOT_FORMAT_NAMES, DecompExtended::SIDE_CLIENT,
                             "File format of the screenshots: bmp (the original), png or jpg."),
        DecompExtended::Bool("Screenshots", "name_with_place", &s_ScreenShotNameWithPlace, false,
                             DecompExtended::SIDE_CLIENT,
                             "The file name of a screenshot includes the player's ship, base and "
                             "system after the number (screen12 - Patriot - Manhattan - New "
                             "York); false names it screen12 only."),
    };

    DecompExtended::Registration s_ScreenShotKeysRegistration(SCREEN_SHOT_KEYS);

    // " - " and the string, without the characters that a file name cannot hold. Empty for id 0 or a
    // missing string.
    std::string PlaceNamePart(int ids)
    {
        if (ids == 0)
            return std::string();
        wchar_t wide[0x40];
        if (GetIDsStringW((unsigned)ids, wide, _countof(wide)) == 0)
            return std::string();
        char narrow[0x40];
        if (WideCharToMultiByte(CP_ACP, 0, wide, -1, narrow, (int)sizeof(narrow), nullptr,
                                nullptr) == 0)
            return std::string();

        std::string part = " - ";
        for (char const* source = narrow; *source != '\0'; ++source)
        {
            bool const allowed = strchr("\\/:*?\"<>|", *source) == nullptr &&
                                 (unsigned char)*source >= FIRST_PRINTABLE_CHARACTER;
            if (allowed)
                part += *source;
        }
        return part;
    }

    // " - ship - base - system", as far as each is known.
    std::string BuildPlaceSuffix()
    {
        std::string suffix;
        Archetype::CShipArchetype const* const ship =
            Archetype::GetShip(GetPlayerShipArchetypeID());
        if (ship != nullptr)
            suffix += PlaceNamePart(ship->IDsName);
        Universe::IBase const* const base = Universe::GetBase(GetPlayerBaseID());
        if (base != nullptr)
            suffix += PlaceNamePart(base->GetStridName());
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
            suffix += PlaceNamePart(system->GetStridName());
        return suffix;
    }

    class CMainCommandHandler : public CEventHandler
    {
    public:
        CMainCommandHandler();
        ~CMainCommandHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x005b23c0
    CMainCommandHandler::CMainCommandHandler()
    {
        static unsigned const IDS[] = {USER_EXIT_GAME, USER_PAUSE, USER_RESET, USER_FULLSCREEN,
                                         USER_SCREEN_SHOT};
        for (unsigned index = 0; index < _countof(IDS); ++index)
            RegisterEvent(IDS[index]);
    }

    CMainCommandHandler::~CMainCommandHandler()
    {
        // The base class unregisters the ids.
    }

    // Retail: 0x005b2440
    bool CMainCommandHandler::OnEvent(unsigned msgID)
    {
        switch (msgID)
        {
        case USER_PAUSE:
            NNPauseOpen();
            return true;
        case USER_RESET:
            // Has no effect.
            return true;
        case USER_EXIT_GAME:
            s_ClientQuitRequested = true;
            return true;
        case USER_SCREEN_SHOT:
            TakeClientScreenShot();
            return true;
        case USER_FULLSCREEN:
            // The options window saves when the player keeps the settings.
            if (ToggleRenderFullscreen() && Win3DFindByName("NN_Preferences") == nullptr)
                SavePerfOptions("PerfOptions.ini");
            return true;
        default:
            return false;
        }
    }

    CMainCommandHandler s_MainCommandHandler;
} // namespace

bool ClientQuitRequested()
{
    return s_ClientQuitRequested;
}

void SetClientQuitRequested(bool quit)
{
    s_ClientQuitRequested = quit;
}

// Retail: 0x00425170
int TakeClientScreenShot()
{
    char shotDir[MAX_PATH];
    if (!GetScreenShotPath(shotDir))
        return -1;

    // The place names are cut so that the path fits.
    std::string placeSuffix;
    if (s_ScreenShotNameWithPlace)
    {
        size_t const dirLength = strlen(shotDir);
        size_t const room = dirLength + SCREEN_SHOT_NAME_RESERVE < MAX_PATH
                                ? MAX_PATH - SCREEN_SHOT_NAME_RESERVE - dirLength
                                : 0;
        placeSuffix = BuildPlaceSuffix().substr(0, std::min<size_t>(room, PLACE_SUFFIX_LENGTH_MAX));
    }

    char fileName[0x100];
    char fullPath[MAX_PATH];
    do
    {
        ++s_ScreenShotCounter;
        FormatToBuffer(fileName, "screen%d%s", s_ScreenShotCounter, placeSuffix.c_str());
        _makepath(fullPath, nullptr, shotDir, fileName, SCREEN_SHOT_EXTENSIONS[s_ScreenShotFormat]);
    } while (_access(fullPath, ACCESS_EXISTS) != -1);

    IRPTexture* texture = nullptr;
    IRenderPipeline* pipe = DALib::g_Pipeline;
    if (pipe->QueryInterface(IID_IRPTexture, reinterpret_cast<void**>(&texture)) == GR_OK)
        texture->PrintScreen(nullptr, fullPath);
    int const counter = s_ScreenShotCounter;
    if (texture != nullptr)
        texture->Release();
    return counter;
}
