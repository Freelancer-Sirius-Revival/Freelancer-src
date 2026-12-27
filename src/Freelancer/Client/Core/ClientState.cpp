// The client states: how each one is entered, and the queued load of a game.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "ClientState.h"

#include "Common/INIReader.h"
#include "Interface/LoadingScreen.h"
#include "DataConfigProgress.h"
#include "Globals.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"
#include "Interface/Pages/PageAccountSelect.h"
#include "Interface/Pages/PageCharacterCreate.h"
#include "Interface/Pages/PageCharacterSelect.h"
#include "Interface/Pages/PageCharacterSelectSingle.h"
#include "Interface/Pages/PageServerSelect.h"
#include "Interface/Pages/PageOptions.h"
#include "Network/ServerConnect.h"
#include "Interface/Pages/TypeSelect.h"
#include "Interface/MissionBriefing.h"
#include "Network/ConnectFlow.h"
#include "GameFlow/GF.h"
#include "Space/SpaceApp.h"
#include "Player.h"
#include "MainCommandHandler.h"
#include "NeuroNet/NNModal.h"
#include "Space/PlayerSpawn.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/Thorn/Script.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "Common/Audio/SoundConfig.h"
#include "Interface/Win3D.h"

#include "Common/Universe.h"

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "DACOM/DACOM.h"
#include "Common/FLIDMaker.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    void DestroyPreviousState(IEnvironment* previousState)
    {
        if (previousState != nullptr)
            previousState->Destroy();
    }

    IEnvironment* InitSpaceStateTail()
    {
        IEnvironment* const space = GetSpaceState();
        if (!space->Init(0))
            return nullptr;
        return space;
    }

    IEnvironment* EnterInGameState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(true);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        return InitSpaceStateTail();
    }

    IEnvironment* EnterMenuState(IEnvironment* previousState)
    {
        DestroyPreviousState(previousState);
        IEnvironment* const intro = GetIntroFocusState();
        intro->Init(0);
        return intro;
    }

    IEnvironment* EnterBaseState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(true);
        LoadingScreenStart();

        if (Win3DFindByName("NN_Preferences") == nullptr)
            g_NNScreenUp = false;

        // Also true without a previous state.
        bool fromIntro = true;
        if (previousState != nullptr)
        {
            if (previousState->GetEnvironmentType() != ENVIRONMENT_INTRO)
                fromIntro = false;
            previousState->Destroy();
        }
        IEnvironment* const gameflow = GetGameflowState();
        if (!gameflow->Init(fromIntro ? 1 : 0))
            return nullptr;
        return gameflow;
    }

    IEnvironment* EnterMissionBriefingState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(true);
        LoadingScreenStart();
        DestroyPreviousState(previousState);

        IEnvironment* const briefing = GetMissionBriefingState();
        if (!briefing->Init(0))
            return nullptr;
        return briefing;
    }

    // The character that CLIENT_STATE_LOAD_GAME logs in.
    CharacterID s_LoadGameCharacterID;
    // Entered instead of the state that Update returns.
    ClientState s_PendingClientStateID = CLIENT_STATE_STAY;

    // Logs in s_LoadGameCharacterID through a new server connection.
    IEnvironment* EnterLoadGameState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(true);
        LoadingScreenStart();
        // The previous state is gone, so a failure below leads to the main menu.
        DestroyPreviousState(previousState);

        ShutdownServerConnection();
        if (!ConnectAndLogin(g_Display.INIPath.Text))
        {
            ShutdownServerConnection();
            return EnterMenuState(nullptr);
        }
        if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_FAILED)
        {
            ShutdownServerConnection();
            return EnterMenuState(nullptr);
        }

        if (!g_LoginMgr.SelectCharacterByID(s_LoadGameCharacterID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Selection of character id %s failed\n",
                  __FILE__, __LINE__,
                  s_LoadGameCharacterID.Buffer);
            SetClientQuitRequested(true);
            ShutdownServerConnection();
            return EnterMenuState(nullptr);
        }

        if (IsSetID(GetPlayerBaseID()))
        {
            IEnvironment* const gameflow = GetGameflowState();
            if (!gameflow->Init(1))
                return nullptr;
            return gameflow;
        }

        return InitSpaceStateTail();
    }
} // namespace

// The server gets the request about the autosave at once, before the state changes.
// Retail: 0x005b2c70
void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave)
{
    if (charID->Buffer[0] == 0)
        return;
    s_PendingClientStateID = CLIENT_STATE_LOAD_GAME;
    s_LoadGameCharacterID = *charID;
    if (skipAutosave)
        g_Server->CharacterSkipAutosave(GetPlayerConnectionID());
}

ClientState ConsumePendingClientState(ClientState stateID)
{
    if (s_PendingClientStateID != CLIENT_STATE_STAY)
    {
        stateID = s_PendingClientStateID;
        s_PendingClientStateID = CLIENT_STATE_STAY;
    }
    return stateID;
}

// Retail: 0x005b2a30
IEnvironment* EnterClientState(ClientState stateID, IEnvironment* previousState)
{
    RefreshLoadingProgress();

    IEnvironment* result = previousState;
    switch (stateID)
    {
    case CLIENT_STATE_QUIT:
        DestroyPreviousState(previousState);
        PostQuitMessage(0);
        result = nullptr;
        break;
    case CLIENT_STATE_SPACE:
        result = EnterInGameState(previousState);
        break;
    case CLIENT_STATE_BASE:
        result = EnterBaseState(previousState);
        break;
    case CLIENT_STATE_MENU:
        result = EnterMenuState(previousState);
        break;
    case CLIENT_STATE_LOAD_GAME:
        result = EnterLoadGameState(previousState);
        break;
    case CLIENT_STATE_MISSION_BRIEFING:
        result = EnterMissionBriefingState(previousState);
        break;
    default:
        // The other ids keep the state.
        break;
    }
    RefreshLoadingProgress();
    return result;
}

// Retail: 0x005b0880
bool IsClientIntroEnvironment()
{
    IEnvironment const* const current = g_ClientGlobals.CurrentState;
    if (current == nullptr)
        return false;
    return current->GetEnvironmentType() == ENVIRONMENT_INTRO;
}

void CallClientStateUpdateSlot(float deltaSeconds)
{
    IEnvironment* const current = g_ClientGlobals.CurrentState;
    if (current != nullptr)
        current->Update(deltaSeconds);
}
