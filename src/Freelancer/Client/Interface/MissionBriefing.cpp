// The client state that shows the route of the mission on the nav map until the player continues.
//
// Retail: freelancer.exe, class MissionBriefing.

#include "MissionBriefing.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Core/ClientState.h"
#include "Core/RenderMgr.h"
#include "GameFlow/GF.h"
#include "Common/Mouse.h"
#include "LoadingScreen.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Resources/StringIDs.h"
#include "UISounds.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "WinFactory.h"

#include "Common/Universe.h"
#include "DACOM/DACOM.h"

#include <windows.h>

namespace
{
    char const BRIEFING_WINDOW_MESH[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";

    // The nav map of the briefing is being created.
    bool s_NavMapUp = false;
    // The player wants to continue.
    bool s_ContinueRequested = false;

    struct CMissionBriefing : public IEnvironment  // retail: MissionBriefing
    {
        EnvironmentType GetEnvironmentType() const override;
        void PreInit() override;
        void Shutdown() override;
        void Resize(int width, int height) override;
        bool Init(int param) override;
        void Destroy() override;
        ClientState Update(float deltaSeconds) override;

    private:
        void LeaveBriefing();

        bool m_FirstFramePending = false;
        CWin3D* m_ParentWindow = nullptr;
        bool m_Idle = false;
    };

    void DrawBriefingFrame(float deltaSeconds)
    {
        TickClientSoundMixer(nullptr, deltaSeconds);
        if (!BeginClientRenderFrame())
            return;
        unsigned char const black[4] = {0, 0, 0, 0xff};
        ClearWin3DBuffersToColor(black);
        Win3DDrawAll();
        EndClientRenderScene();
        PresentClientRenderFrame();
    }

    void CMissionBriefing::LeaveBriefing()
    {
        m_Idle = true;
        m_FirstFramePending = true;
        s_ContinueRequested = false;
        m_ParentWindow->HideAndDeactivate();
        SetPlayerBaseID(NO_BASE_ID);
        NNSystemShutdown();
    }

    // Retail: 0x0043d2e0
    EnvironmentType CMissionBriefing::GetEnvironmentType() const
    {
        return ENVIRONMENT_MISSION_BRIEFING;
    }

    // Retail: 0x0043d170
    void CMissionBriefing::PreInit()
    {
        CMissionBriefing* const state = this;
        state->m_FirstFramePending = true;
        s_NavMapUp = false;
        s_ContinueRequested = false;
        SetGameflowLocationBase(NO_BASE_ID);
        state->m_Idle = true;
        state->m_ParentWindow = WinFactoryCreate("BriefingParentWindow", "StaticControl", nullptr,
                                               nullptr);
        if (state->m_ParentWindow == nullptr)
            return;
        Vector const offset = {0.0f, 0.0f, 0.0f};
        Vector const halfExtents = {0.0f, 0.0f, 0.0f};
        Vector const startYpr = {0.0f, 0.0f, 0.0f};
        static_cast<CNNStaticControl*>(state->m_ParentWindow)
            ->Init(BRIEFING_WINDOW_MESH, &offset, nullptr, &halfExtents, false, false, false, true,
                   false, false, true, 0, 0, false, &startYpr);
        Vector const position = {-0.62f, 0.3f, -1.25f};
        state->m_ParentWindow->SetPosition(&position);
        state->m_ParentWindow->HideAndDeactivate();
    }

    // Retail: 0x0043d260
    void CMissionBriefing::Shutdown()
    {
        if (m_ParentWindow == nullptr)
            return;
        CWin3D::DeleteTree(m_ParentWindow);
        m_ParentWindow = nullptr;
    }

    // Retail: 0x0053aaa0
    void CMissionBriefing::Resize(int, int)
    {
    }

    // Retail: 0x0043d2f0
    bool CMissionBriefing::Init(int)
    {
        m_Idle = false;
        return true;
    }

    // Retail: 0x0043d300
    void CMissionBriefing::Destroy()
    {
        CMissionBriefing* const state = this;
        // The briefing is not visible.
        if (state->m_FirstFramePending || state->m_ParentWindow == nullptr)
            return;
        state->LeaveBriefing();
        StoryStarReset();
        // The nav map.
        CWin3D* const navMap = state->m_ParentWindow->GetChildHead();
        if (navMap != nullptr)
            navMap->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    // Retail: 0x0043d360
    ClientState CMissionBriefing::Update(float deltaSeconds)
    {
        CMissionBriefing* const state = this;

        if (deltaSeconds == 0.0f || s_ContinueRequested)
        {
            DrawBriefingFrame(deltaSeconds);
            // The sound of the button plays to its end.
            if (s_ContinueRequested && IsAnyUISoundPlaying())
                return CLIENT_STATE_STAY;
        }

        if (state->m_Idle)
            return CLIENT_STATE_STAY;

        if (state->m_FirstFramePending)
        {
            // Without a route or without a text for it there is no briefing.
            if (BestPathGetWaypointCount() == 0)
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }
            BestPath const* const path = BestPathGetFirst();
            if (path == nullptr)
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }
            unsigned const madLibID = path->Text.GetMadLibID();
            if (madLibID == 2 || madLibID == IDS_BLANK)
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }

            state->m_FirstFramePending = false;
            NNSystemInit(false);
            state->m_ParentWindow->ShowAndActivate();
            SetPlayerBaseID(GetGameflowLocationBase());
            // The nav map reads the flag when it is created.
            s_NavMapUp = true;
            CWin3D* const navMap = WinFactoryCreate("NeuroNetNavMap", "NeuroNetNavMap",
                                                   state->m_ParentWindow, nullptr);
            navMap->ProcessMessage(WIN_MSG_SHOW, 0, 0);
            navMap->ShowAndActivate();
            s_NavMapUp = false;
            MouseSetCursor("arrow", false);
            SetClientMouseCursorDrawFlag(true);
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            if (system != nullptr)
                SetClientBackgroundMusic(system->GetSpaceMusic(), 1, -1.0f);
        }

        DrawBriefingFrame(deltaSeconds);

        if (!s_ContinueRequested)
        {
            CLoadingScreen::Reset();
            SetClientMouseCursorDrawFlag(true);
            return CLIENT_STATE_STAY;
        }

        state->LeaveBriefing();
        StoryStarReset();
        return CLIENT_STATE_SPACE;
    }

    CMissionBriefing s_MissionBriefing;
} // namespace

// Retail: 0x0043d560
IEnvironment* GetMissionBriefingState()
{
    return &s_MissionBriefing;
}

// Retail: 0x0043d570
bool IsMissionBriefingNavMapUp()
{
    return s_NavMapUp;
}

// Retail: 0x0043d580
void RequestMissionBriefingContinue()
{
    s_ContinueRequested = true;
}
