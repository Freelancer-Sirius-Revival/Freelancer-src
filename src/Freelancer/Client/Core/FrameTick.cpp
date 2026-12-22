// Client frame order and state changes. Each state draws and presents its own frame.
//
// Retail: freelancer.exe, Client\main.cpp (the frame function).

#include "FrameTick.h"

#include "Space/Effects/ClientEquipFX.h"
#include "ClientState.h"
#include "ClientPlugins.h"
#include "Space/CockpitLoad.h"
#include "GameFlow/GF.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "Common/Audio/SoundConfig.h"
#include "GameOptions.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Network/LoginMgr.h"
#include "MainCommandHandler.h"
#include "Interface/Pages/MenuNavState.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "Space/PlayerBehavior.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Common/Graphics/EngineLight.h"
#include "Space/Environment/StarSys.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "Common/AnimDB.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Resources/StringIDs.h"

#include <float.h>
#include <stdio.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // IMaterialAnimLibrary::TickAnimationInstances' filter that ticks every linked instance.
    constexpr int ALL_ANIMATION_INSTANCES = -1;
} // namespace

namespace
{
    IServer* s_FrameLastServer = nullptr;

    // A failed connection attempt returns to server selection without a connection-lost dialog.
    void HandleServerDisconnect()
    {
        if (ClientQuitRequested() || SinglePlayer() || !g_ServerDisconnected)
            return;

        if (g_ServerConnected)
            CNNError::RunModal(IDS_ERR_CONNECTION_LOST, false, nullptr);
        g_ServerDisconnected = false;
        g_ServerConnected = false;
        ShutdownServerConnection();
        if (!MenuNavIsServerSelectActive())
        {
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
            SetClientQuitRequested(true);
        }
    }

    // A quit requested before or during Update returns to the menu. A queued load wins
    // even when the previous state or its server connection has just gone away.
    void UpdateClientState(double deltaSeconds, bool serverChanged)
    {
        IEnvironment* currentState = g_ClientGlobals.CurrentState;
        ClientState nextState = CLIENT_STATE_STAY;
        bool returnToMenu = false;
        if (serverChanged && g_Server == nullptr && currentState != GetIntroFocusState())
        {
            if (!SinglePlayer())
                MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
            returnToMenu = true;
        }
        else
        {
            if (currentState != nullptr)
            {
                returnToMenu = ClientQuitRequested();
                if (!returnToMenu)
                {
                    nextState = currentState->Update((float)deltaSeconds);
                    // Update can replace the active state itself.
                    currentState = g_ClientGlobals.CurrentState;
                }
            }
            if (!returnToMenu)
                returnToMenu = ClientQuitRequested();
        }

        if (returnToMenu)
        {
            nextState = CLIENT_STATE_MENU;
            SetClientQuitRequested(false);
        }

        nextState = ConsumePendingClientState(nextState);
        if (nextState != CLIENT_STATE_STAY)
        {
            currentState = EnterClientState(nextState, currentState);
            g_ClientGlobals.CurrentState = currentState;
        }

        if (currentState == nullptr)
            PostQuitMessage(0);
    }
} // namespace

// Retail: 0x005b2890
void TickClientFrame(double deltaSeconds)
{
    if (!ShouldSkipLocalServerTick())
        Timing::UpdateGlobalTime(deltaSeconds);

    // Compare at frame entry. Disconnect handling and server callbacks can change g_Server.
    bool const serverChanged = s_FrameLastServer != g_Server;
    if (serverChanged)
        s_FrameLastServer = g_Server;

    HandleServerDisconnect();
    Win3DUpdateAll(deltaSeconds);
    TickLocalServer((float)deltaSeconds);
    UpdateClientState(deltaSeconds, serverChanged);
    // Decomp-only: the plugins' FRAME hooks (ClientPlugins.h).
    ClientPluginsFrame((float)deltaSeconds);
}

// Retail: 0x0041b2e0
void TickMaterialAnimationPlayback(float deltaSeconds)
{
    // Both DALib globals are live from engine init on.
    DALib::g_TextureLib->TickAllPlayback(0, deltaSeconds);
    DALib::g_MatAnimLibrary->TickAnimationInstances(ALL_ANIMATION_INSTANCES, deltaSeconds);
}
