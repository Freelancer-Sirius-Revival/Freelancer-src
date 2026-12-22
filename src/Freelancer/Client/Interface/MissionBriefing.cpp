// The CMissionBriefing client state: shows the briefing window with the CNNNavMap in
// briefing mode and returns to space once the player continues. Declared in
// MissionBriefing.h.
//
// Retail: freelancer.exe, class MissionBriefing.

#include "MissionBriefing.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Core/ClientState.h"
#include "NeuroNet/Chat/ChatInit.h"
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

// Types and helpers local to this file.
namespace
{
    char const BRIEFING_WINDOW_MESH[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";

    // The mission briefing client state; GetMissionBriefingState returns the singleton.
    struct CMissionBriefing : public IEnvironment  // retail: MissionBriefing
    {
        bool OnKeyMessage(unsigned param1, unsigned message, unsigned wParam,
                          unsigned lParam) override;
        bool Slot01(unsigned param1, unsigned param2, unsigned param3) override;
        bool OnMouseMove(unsigned param1, unsigned wParam, unsigned long packed) override;
        bool OnMouseButton(unsigned param1, unsigned message, unsigned wParam,
                           unsigned long packed) override;
        bool OnMouseWheel(unsigned param1, unsigned wParam, unsigned packed) override;
        void Slot05() override;
        void Slot06(unsigned param1) override;
        EnvironmentType GetEnvironmentType() override;
        void PreInit() override;
        void Shutdown() override;
        void OnEntryAnnounced() override;
        void Resize(int width, int height) override;
        bool Init(int param) override;
        void Destroy() override;
        ClientState Update(float deltaSeconds) override;

    private:
        // The exit both Destroy and Update take.
        void LeaveBriefing();

        // Zero until PreInit runs.
        bool m_FirstFramePending = false;
        CWin3D* m_ParentWindow = nullptr;        // the "BriefingParentWindow" CNNStaticControl
        // The nav-map flags g_MissionBriefingNavMapUp and g_MissionBriefingContinue and the
        // stored base are in GF.cpp.
        bool m_Idle = false;
    };

    // The frame both halves of Update draw.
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

    // The exit both Destroy and Update take.
    void CMissionBriefing::LeaveBriefing()
    {
        m_Idle = true;
        m_FirstFramePending = true;
        g_MissionBriefingContinue = false;
        m_ParentWindow->HideAndDeactivate();
        SetPlayerBaseID(0);
        NNSystemShutdown();
    }

    // Unless the chat input "CTID" is up, GetKeyState(VK_SHIFT) and GetKeyState(VK_CONTROL)
    // with their results dropped; true either way.
    // Retail: 0x0043d130
    bool CMissionBriefing::OnKeyMessage(unsigned param1, unsigned message, unsigned wParam,
                                        unsigned lParam)
    {
        (void)param1;
        (void)message;
        (void)wParam;
        (void)lParam;
        if (!ChatIsInputOpen())
        {
            GetKeyState(VK_SHIFT);
            GetKeyState(VK_CONTROL);
        }
        return true;
    }

    // Retail: 0x0043d160
    bool CMissionBriefing::Slot01(unsigned param1, unsigned param2, unsigned param3)
    {
        (void)param1;
        (void)param2;
        (void)param3;
        return true;
    }

    bool CMissionBriefing::OnMouseMove(unsigned param1, unsigned wParam, unsigned long packed)
    {
        (void)param1;
        (void)wParam;
        (void)packed;
        return true;
    }

    bool CMissionBriefing::OnMouseWheel(unsigned param1, unsigned wParam, unsigned packed)
    {
        (void)param1;
        (void)wParam;
        (void)packed;
        return true;
    }

    // Retail: 0x0043d150
    bool CMissionBriefing::OnMouseButton(unsigned param1, unsigned message, unsigned wParam,
                                         unsigned long packed)
    {
        (void)param1;
        (void)message;
        (void)wParam;
        (void)packed;
        return true;
    }

    // Retail: 0x00401e90
    void CMissionBriefing::Slot05()
    {
    }

    void CMissionBriefing::OnEntryAnnounced()
    {
    }

    // Retail: 0x0053e4a0
    void CMissionBriefing::Slot06(unsigned param1)
    {
        (void)param1;
    }

    // CGF answers ENVIRONMENT_GAMEFLOW, CIntroFocus ENVIRONMENT_INTRO.
    // Retail: 0x0043d2e0
    EnvironmentType CMissionBriefing::GetEnvironmentType()
    {
        return ENVIRONMENT_MISSION_BRIEFING;
    }

    // Create the hidden parent once. The first frame creates the map if the route needs it.
    // Retail: 0x0043d170
    void CMissionBriefing::PreInit()
    {
        CMissionBriefing* const state = this;
        state->m_FirstFramePending = true;
        g_MissionBriefingNavMapUp = false;
        g_MissionBriefingContinue = false;
        SetGameflowLocationBase(0);
        state->m_Idle = true;
        state->m_ParentWindow = WinFactoryCreate("BriefingParentWindow", "StaticControl", nullptr,
                                               nullptr);
        if (state->m_ParentWindow == nullptr)
            return;
        // Init flags: only NoWireRender and NoClearRender set.
        Vector const offset = {0.0f, 0.0f, 0.0f};
        Vector const halfExtents = {0.0f, 0.0f, 0.0f};
        Vector const startYpr = {0.0f, 0.0f, 0.0f};
        static_cast<CNNStaticControl*>(state->m_ParentWindow)
            ->Init(BRIEFING_WINDOW_MESH, &offset, nullptr, &halfExtents, false, false, false, true,
                   false, false, true, 0, 0, false, &startYpr);
        Vector const position = {-0.62f, 0.3f, -1.25f};
        state->m_ParentWindow->SetPosition(&position);
        // Hidden until the first frame.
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
    void CMissionBriefing::Resize(int width, int height)
    {
        (void)width;
        (void)height;
    }

    // The argument is not read.
    // Retail: 0x0043d2f0
    bool CMissionBriefing::Init(int param)
    {
        (void)param;
        m_Idle = false;
        return true;
    }

    // Tear down an active briefing and tell its map to hide.
    // Retail: 0x0043d300
    void CMissionBriefing::Destroy()
    {
        CMissionBriefing* const state = this;
        // Only while the briefing is up (first frame done) and the window exists.
        if (state->m_FirstFramePending || state->m_ParentWindow == nullptr)
            return;
        state->LeaveBriefing();
        StoryStarReset();
        // The window's first child, the CNNNavMap, gets WIN_MSG_HIDE.
        CWin3D* const navMap = state->m_ParentWindow->GetChildHead();
        if (navMap != nullptr)
            navMap->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    // Check the route on entry. After Continue, keep drawing until the UI sounds finish.
    // Retail: 0x0043d360
    ClientState CMissionBriefing::Update(float deltaSeconds)
    {
        CMissionBriefing* const state = this;

        // A NaN deltaSeconds does not count as 0.
        if (deltaSeconds == 0.0f || g_MissionBriefingContinue)
        {
            DrawBriefingFrame(deltaSeconds);
            // With the continue request up, wait while a UI sound plays.
            if (g_MissionBriefingContinue && IsAnyUISoundPlaying())
                return CLIENT_STATE_STAY;
        }

        if (state->m_Idle)
            return CLIENT_STATE_STAY;

        if (state->m_FirstFramePending)
        {
            // No route, an empty route list, or a route whose Text mad-lib ID is 1 or 2: no
            // briefing, back to space.
            if (BestPathGetWaypointCount() == 0)
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }
            if (g_BestPaths.empty())
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }
            unsigned const madLibID = g_BestPaths.begin()->second.Text.GetMadLibID();
            if (madLibID == 2 || madLibID == IDS_BLANK)
            {
                StoryStarReset();
                return CLIENT_STATE_SPACE;
            }

            // No NN_MainButton.
            state->m_FirstFramePending = false;
            NNSystemInit(false);
            state->m_ParentWindow->ShowAndActivate();
            SetPlayerBaseID(GetGameflowLocationBase());
            // The nav map's Create reads the "being built" flag.
            g_MissionBriefingNavMapUp = true;
            CWin3D* const navMap = WinFactoryCreate("NeuroNetNavMap", "NeuroNetNavMap",
                                                   state->m_ParentWindow, nullptr);
            navMap->ProcessMessage(WIN_MSG_SHOW, 0, 0);
            navMap->ShowAndActivate();
            g_MissionBriefingNavMapUp = false;
            MouseSetCursor("arrow", false);
            SetClientMouseCursorDrawFlag(true);
            // The player's system's space music; no system, no music change.
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            if (system != nullptr)
                SetClientBackgroundMusic(system->GetSpaceMusic(), 1, -1.0f);
        }

        DrawBriefingFrame(deltaSeconds);

        if (!g_MissionBriefingContinue)
        {
            CLoadingScreen::Reset();
            SetClientMouseCursorDrawFlag(true);
            return CLIENT_STATE_STAY;
        }

        // The nav map asked to continue.
        state->LeaveBriefing();
        StoryStarReset();
        return CLIENT_STATE_SPACE;
    }

    // Zero until PreInit runs.
    CMissionBriefing s_MissionBriefing;
} // namespace

// Retail: 0x0043d560
IEnvironment* GetMissionBriefingState()
{
    return &s_MissionBriefing;
}
