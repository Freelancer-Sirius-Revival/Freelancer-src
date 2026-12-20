// The global key-command handler of the client and the flags it keeps: quit, pause, reset,
// full screen and screen shot, plus the screen shot writer.
//
// The handler is described in MainCommandHandler.h.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "MainCommandHandler.h"
#include "Interface/EventHandler.h"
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
#include "NeuroNet/NNPause.h"
#include "Render/IRenderPipeline.h"

#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The separator AppendPlaceName puts before each name, without its terminator.
    constexpr size_t PLACE_SEPARATOR_LENGTH = 3;

    // Characters below this are control characters, which a file name cannot hold.
    constexpr unsigned char FIRST_PRINTABLE_CHARACTER = 0x20;

    // The characters of a screen shot path kept free of place names: the separator, "screen",
    // the number and the extension.
    constexpr size_t SCREEN_SHOT_NAME_RESERVE = 0x20;

    // _access mode that tests only whether the file exists.
    constexpr int ACCESS_EXISTS = 0;
} // namespace

// Types and helpers local to this file.
namespace
{
    bool s_ClientQuitRequested = false;
    int s_ScreenShotCounter = 0;

    // The file formats of a screen shot ([Screenshots] format) and their file extensions.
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

    // Whether a screen shot's file name carries the player's ship, base and system
    // ([Screenshots] name_with_place).
    bool s_ScreenShotNameWithPlace = false;

    const DecompExtended::Key SCREEN_SHOT_KEYS[] = {
        DecompExtended::Enum("Screenshots", "format", &s_ScreenShotFormat, SCREEN_SHOT_FORMAT_PNG,
                             SCREEN_SHOT_FORMAT_NAMES, DecompExtended::SIDE_CLIENT,
                             "File format of the screen shots: bmp, png or jpg."),
        DecompExtended::Bool("Screenshots", "name_with_place", &s_ScreenShotNameWithPlace, false,
                             DecompExtended::SIDE_CLIENT,
                             "The file name of a screen shot carries the player's ship, base and "
                             "system after the number (screen12 - Patriot - Manhattan - New "
                             "York); false names it screen12 only."),
    };

    DecompExtended::Registration s_ScreenShotKeysRegistration(SCREEN_SHOT_KEYS);

    // Appends " - " and the text of a string id to name, without the characters a file name
    // cannot hold; nothing for id 0 or a missing string. name holds size bytes.
    void AppendPlaceName(char* name, size_t size, int ids)
    {
        if (ids == 0)
            return;
        wchar_t wide[0x40];
        if (GetIDsStringW((unsigned)ids, wide, _countof(wide)) == 0)
            return;
        char narrow[0x40];
        if (WideCharToMultiByte(CP_ACP, 0, wide, -1, narrow, (int)sizeof(narrow), nullptr,
                                nullptr) == 0)
            return;
        size_t length = strlen(name);
        if (length + PLACE_SEPARATOR_LENGTH + 1 >= size)
            return;
        strcpy(name + length, " - ");
        length += PLACE_SEPARATOR_LENGTH;
        for (const char* source = narrow; *source != '\0' && length + 1 < size; ++source)
        {
            if (strchr("\\/:*?\"<>|", *source) != nullptr || (unsigned char)*source < FIRST_PRINTABLE_CHARACTER)
                continue;
            name[length] = *source;
            ++length;
        }
        name[length] = '\0';
    }

    // " - ship - base - system" of the player, as far as each is known.
    void BuildPlaceSuffix(char* suffix, size_t size)
    {
        suffix[0] = '\0';
        Archetype::CShipArchetype const* const ship =
            Archetype::GetShip(GetPlayerShipArchetypeID());
        if (ship != nullptr)
            AppendPlaceName(suffix, size, ship->IDsName);
        Universe::IBase const* const base = Universe::GetBase(GetPlayerBaseID());
        if (base != nullptr)
            AppendPlaceName(suffix, size, base->GetStridName());
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
            AppendPlaceName(suffix, size, system->GetStridName());
    }

    // The global key-command handler: a CEventHandler whose only function is OnEvent, which
    // DispatchKeyCommand calls through.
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
        // The ids are registered in this order.
        static unsigned const IDS[] = {USER_EXIT_GAME, USER_PAUSE, USER_RESET, USER_FULLSCREEN,
                                         USER_SCREEN_SHOT};
        for (unsigned index = 0; index < _countof(IDS); ++index)
            RegisterEvent(IDS[index]);
    }

    CMainCommandHandler::~CMainCommandHandler()
    {
        // The CEventHandler base destructor unregisters the ids.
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
            // Consumed, nothing else.
            return true;
        case USER_EXIT_GAME:
            s_ClientQuitRequested = true;
            return true;
        case USER_SCREEN_SHOT:
            TakeClientScreenShot();
            return true;
        case USER_FULLSCREEN:
            // Full screen and window swap places.
            ToggleRenderFullscreen();
            return true;
        default:
            return false;
        }
    }

    // Constructed by a static initializer and destroyed at exit.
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

// Return the chosen file number even if the renderer fails to capture the frame.
// Retail: 0x00425170
int TakeClientScreenShot()
{
    char shotDir[MAX_PATH];
    if (!GetScreenShotPath(shotDir))
        return -1;

    // With name_with_place the place names are cut so that the path fits;
    // SCREEN_SHOT_NAME_RESERVE characters stay for the separator, "screen", the number and the
    // extension.
    char placeSuffix[0x80];
    placeSuffix[0] = '\0';
    if (s_ScreenShotNameWithPlace)
    {
        BuildPlaceSuffix(placeSuffix, sizeof(placeSuffix));
        size_t const dirLength = strlen(shotDir);
        size_t const room = dirLength + SCREEN_SHOT_NAME_RESERVE < MAX_PATH
                                ? MAX_PATH - SCREEN_SHOT_NAME_RESERVE - dirLength
                                : 0;
        if (strlen(placeSuffix) > room)
            placeSuffix[room] = '\0';
    }

    char fileName[0x100];
    char fullPath[MAX_PATH];
    do
    {
        ++s_ScreenShotCounter;
        sprintf(fileName, "screen%d%s", s_ScreenShotCounter, placeSuffix);
        _makepath(fullPath, nullptr, shotDir, fileName, SCREEN_SHOT_EXTENSIONS[s_ScreenShotFormat]);
    } while (_access(fullPath, ACCESS_EXISTS) != -1);

    // Released whenever the out pointer is non-null, whatever QueryInterface answered.
    IRPTexture* texture = nullptr;
    IRenderPipeline* pipe = DALib::g_Pipeline;
    if (pipe->QueryInterface(IID_IRPTexture, reinterpret_cast<void**>(&texture)) == GR_OK)
        texture->PrintScreen(nullptr, fullPath);
    int const counter = s_ScreenShotCounter;
    if (texture != nullptr)
        texture->Release();
    return counter;
}
