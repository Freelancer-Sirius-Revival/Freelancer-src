// The client state for a player who is docked at a base: entering and leaving, the frame, and the
// hotspots under the mouse.
//
// Retail: freelancer.exe, Client\gf\Gameflow.cpp and Client\supt\Support.cpp.

#include "GF.h"

#include "CharacterInfoDB.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"
#include "Core/ClientState.h"
#include "Interface/EventHandler.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Space/Effects/FlashLight.h"
#include "CharacterObject.h"
#include "Hotspot.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Core/MainCommandHandler.h"
#include "Common/Audio/ClientSoundArch.h"
#include "LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/NNModal.h"
#include "RoomCamera.h"
#include "RoomControl.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/FLIDMaker.h"
#include "SDK/D3D8Min.h"

#include <math.h>
#include <stddef.h>
#include <windows.h>

// The hotspot handler below must register before the input handler of Win3D.cpp: handlers of one
// event run in reverse order, so windows get a click before the hotspots of the room. init_seg(lib)
// constructs the objects of this file before those of the other files. They must not use objects
// that other files construct.
#pragma warning(push)
#pragma warning(disable : 4073)
#pragma init_seg(lib)
#pragma warning(pop)

namespace
{
    constexpr unsigned HOLD_FRAME_COUNT = 2;

    // The next frame returns CLIENT_STATE_MISSION_BRIEFING.
    bool s_GameflowMissionBriefing = false;
    // The next frame returns CLIENT_STATE_LAUNCHING.
    bool s_GameflowLaunchPending = false;
    float s_GameflowMsRemainder = 0.0f;        // seconds that the last frame left over
    unsigned s_GameflowArrivalDelayMs = 0;
    unsigned s_GameflowHoldUntilFrame = 0;

    int s_HotspotLastCursor[2] = {0, 0};
    bool s_HotspotTracking = false;
    CHotspot* s_HoveredHotspot = nullptr;
    bool s_HotspotInputLock = false;

    unsigned s_GameflowLocationBase = 0;

    void MoveHotspotHover(int const* point)
    {
        CHotspot* hit = nullptr;
        FindHotspotAt(point, &hit);
        if (hit == s_HoveredHotspot)
            return;
        if (s_HoveredHotspot != nullptr)
        {
            s_HoveredHotspot->Hovered = false;
            s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
        }
        s_HoveredHotspot = hit;
        if (hit != nullptr)
        {
            hit->Hovered = true;
            s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_ENTER, point);
        }
    }

    // Also without a mouse movement, because the room moves under the cursor.
    // Retail: 0x00558f80
    void RefreshHoveredHotspot()
    {
        if (!s_HotspotTracking)
            return;
        if (s_HotspotInputLock)
            return;
        MoveHotspotHover(s_HotspotLastCursor);
    }

    class CGameflowHotspotHandler : public CEventHandler
    {
    public:
        // Retail: 0x00559050
        CGameflowHotspotHandler()
        {
            static unsigned const IDS[2] = {USER_MOVE, USER_BUTTON0};
            for (unsigned index = 0; index < sizeof(IDS) / sizeof(IDS[0]); ++index)
                RegisterEvent(IDS[index]);
        }

        // Retail: 0x005590c0
        bool OnEvent(unsigned msgID) override
        {
            int point[2] = {0, 0};
            int wheel = 0;
            GetClientSoftwareCursor(&point[0], &point[1], &wheel);

            if (msgID == USER_MOVE)
                return OnMove(point);
            if (msgID == USER_BUTTON0)
                return OnButton(point);
            return false;
        }

    private:
        bool OnMove(int const* point)
        {
            bool hovering = false;
            if (!s_HotspotInputLock)
            {
                s_HotspotLastCursor[0] = point[0];
                s_HotspotLastCursor[1] = point[1];
                s_HotspotTracking = true;
                MoveHotspotHover(point);
                hovering = s_HoveredHotspot != nullptr;
                if (hovering)
                    return true;
            }
            s_HotspotTracking = false;
            if (s_HoveredHotspot != nullptr)
            {
                int const zero[2] = {0, 0};
                s_HoveredHotspot->Hovered = false;
                s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
            }
            s_HoveredHotspot = nullptr;
            return hovering;
        }

        bool OnButton(int const* point)
        {
            if (!HUDCommandRecord()->KeyDown)
                return false;
            if (s_HotspotInputLock)
                return false;
            s_HotspotLastCursor[0] = point[0];
            s_HotspotLastCursor[1] = point[1];
            s_HotspotTracking = true;
            CHotspot* hit = nullptr;
            FindHotspotAt(point, &hit);
            if (hit != s_HoveredHotspot)
            {
                if (s_HoveredHotspot != nullptr)
                {
                    s_HoveredHotspot->Hovered = false;
                    s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
                }
                s_HoveredHotspot = hit;
                if (hit == nullptr)
                    return false;
                hit->Hovered = true;
                s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_ENTER, point);
            }
            if (s_HoveredHotspot == nullptr)
                return false;
            s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_CLICK, point);
            return true;
        }
    };

    CGameflowHotspotHandler s_GameflowHotspotHandler;

    // Retail: 0x00558ac0
    void TickGameflow(double deltaSeconds)
    {
        double const sum = s_GameflowMsRemainder + deltaSeconds;
        double const milliseconds = floor(sum * 1000.0);
        s_GameflowMsRemainder = (float)((float)sum - milliseconds * 0.001);
        g_GFScriptManager.Update((int)milliseconds);

        float const dt = (float)deltaSeconds;
        TickClientLocationController(dt);

        std::list<CRoomObject*>& objects = GetRoomObjectList();
        for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
        {
            CRoomObject* const object = *it;
            if (!object->NoUpdate)
                object->Update(deltaSeconds);
        }

        CRoomCamera::UpdateLetterbox(
            static_cast<CRoomCamera*>(GetClientRoomCamera()), dt);
        UpdateFade(dt);
        RefreshHoveredHotspot();

        // Shows the cursor again when no black bars, no fade and no camera movement are left.
        if (!(GetLetterboxTarget() == 0.0f))
            return;
        if (!(GetLetterboxAmount() == 0.0f))
            return;
        if (!(GetFadeTarget() == 0.0f))
            return;
        if (!(GetFadeLevel() == 0.0f))
            return;
        CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
        if (runtime == nullptr)
            return;
        if (runtime->IsCameraMoving())
            return;
        if (GetClientMouseCursorDrawFlag())
            return;
        SetClientMouseCursorDrawFlag(true);
    }

    // A launch goes before a mission briefing.
    // Retail: 0x00558c10
    ClientState UpdateGameflowBaseFrame()
    {
        double dt = GetClientFrameTimeCapped();
        if (!(GetClientFrameCount() > s_GameflowHoldUntilFrame))
            dt = 0.0;

        // The server does not run: the room stands still.
        if (!ShouldSkipLocalServerTick())
        {
            TickGameflow(dt);
            TickMaterialAnimationPlayback((float)dt);
        }
        else
        {
            ReleaseHoveredHotspot();
        }

        if (BeginClientRenderFrame())
        {
            Win3DSetViewport(nullptr, __FILE__, __LINE__);
            Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
            DrawClientLocation();
            ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);
            Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
            Win3DDrawAll();
            if (!IsClientServerTickPaused())
                DrawFade(GetClientRoomCamera());
            EndClientRenderScene();
            PresentClientRenderFrame();
        }

        CLoadingScreen::Reset();

        SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
        TickClientSoundMixer(GetClientRoomCamera(), (float)dt);

        ClientState result = CLIENT_STATE_STAY;
        if (s_GameflowMissionBriefing)
            result = CLIENT_STATE_MISSION_BRIEFING;
        if (s_GameflowLaunchPending)
        {
            s_GameflowLaunchPending = false;
            result = CLIENT_STATE_LAUNCHING;
        }
        return result;
    }

    struct CGF : public IEnvironment
    {
        EnvironmentType GetEnvironmentType() override;
        void PreInit() override;
        void Shutdown() override;
        void Resize(int width, int height) override;
        bool Init(int param) override;
        void Destroy() override;
        ClientState Update(float deltaSeconds) override;

    private:
        bool m_FirstFramePending = false;
        bool m_BaseEntered = false;
        bool m_FromIntro = false;
    };

    // Retail: 0x0051ca40
    EnvironmentType CGF::GetEnvironmentType()
    {
        return ENVIRONMENT_GAMEFLOW;
    }

    // Retail: 0x00437270
    void CGF::PreInit()
    {
        InitGameflowData();
        m_FirstFramePending = false;
        m_BaseEntered = false;
    }

    // Retail: 0x00437290
    void CGF::Shutdown()
    {
        ShutdownGameflow();
    }

    // Retail: 0x00437400
    void CGF::Resize(int, int)
    {
        ResetGameflowRoomLetterbox();
    }

    // Retail: 0x004372a0
    bool CGF::Init(int param)
    {
        m_FirstFramePending = true;
        m_BaseEntered = false;
        m_FromIntro = param != 0;
        return true;
    }

    // Retail: 0x004372c0
    void CGF::Destroy()
    {
        LeaveGameflowBase();
        NNSystemShutdown();
        m_FirstFramePending = false;
    }

    // Retail: 0x004372e0
    ClientState CGF::Update(float)
    {
        CGF* const state = this;
        if (state->m_FirstFramePending)
        {
            state->m_FirstFramePending = false;
            RefreshLoadingProgress();
            NNSystemInit(true);
            RefreshLoadingProgress();

            unsigned const base = GetPlayerBaseID();
            unsigned location = GetPlayerLocationID();
            if (!SinglePlayer() && location != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid non-empty location %d in multiplayer\n",
                      __FILE__, __LINE__, location);
                location = 0;
            }
            if (location != 0 && LookupClientLocationRoom(location) == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Location 0x%08x of the player is no room of any base; "
                      "the start room of base 0x%08x is used\n",
                      __FILE__, __LINE__, location, base);
                location = 0;
            }
            if (IsSetID(base))
                EnterGameflowBase(base, location, state->m_FromIntro);
            RefreshLoadingProgress();
            state->m_BaseEntered = true;
            // Decomp-only: single player gets the chat window too when ChatWindowAllowed allows it.
            if (ChatWindowAllowed() && !ClientQuitRequested())
            {
                ChatShowMsgWin(true);
            }
            RefreshLoadingProgress();
        }

        if (!ClientQuitRequested() && state->m_BaseEntered)
            return UpdateGameflowBaseFrame();

        // A black frame, with the windows of the 3D interface.
        unsigned char const black[4] = {0, 0, 0, 0xff};
        ClearWin3DBuffersToColor(black);
        if (BeginClientRenderFrame())
        {
            if (!ClientQuitRequested())
                Win3DDrawAll();
            EndClientRenderScene();
            PresentClientRenderFrame();
        }
        CLoadingScreen::Reset();
        return CLIENT_STATE_STAY;
    }

    CGF s_Gameflow;

    struct EngineInstanceCache
    {
        static const int CAPACITY = 256;

        // Retail: 0x00434920
        EngineInstanceCache()
        {
            for (int index = 0; index < CAPACITY; ++index)
            {
                Handles[index] = INVALID_ARCHETYPE_INDEX;
                Entries[index] = nullptr;
            }
            Count = 0;
        }

        // Retail: 0x00434950
        ~EngineInstanceCache()
        {
            Reset();
        }

        // Retail: 0x004348b0
        void Reset()
        {
            for (int index = 0; index < Count; ++index)
            {
                Archetype::ReleaseMaterialEntrySlot(&Entries[index]);
                DALib::g_Engine->ReleaseHandle(Handles[index]);
            }
            for (int index = 0; index < CAPACITY; ++index)
            {
                Handles[index] = INVALID_ARCHETYPE_INDEX;
                Entries[index] = nullptr;
            }
            Count = 0;
        }

        ArchetypeIndex Handles[CAPACITY];
        Archetype::CliMaterialEntry* Entries[CAPACITY];
        int Count;
    };

    EngineInstanceCache s_EngineInstanceCache;
} // namespace

void ResetEngineInstanceCache()
{
    s_EngineInstanceCache.Reset();
}

// Retail: 0x00437420
IEnvironment* GetGameflowState()
{
    return &s_Gameflow;
}

// Retail: 0x00558850
void InitGameflowData()
{
    BuildClientLocationMaps();
    LoadCharacterInfo();
    PreloadCharacterScripts();
}

// Retail: 0x00558870
bool ShutdownGameflow()
{
    CharacterInfoDB::Shutdown();
    ClearClientLocationMaps();
    ClearRoomObjectList();
    ResetEngineInstanceCache();
    return ReportLeakedHotspots();
}

// Retail: 0x005588a0
bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro)
{
    LoadingScreenStart();
    ResetClientLocationController();
    SetClientLocationInTransition();
    s_GameflowArrivalDelayMs = 0;
    SetPlayerBaseID(baseID);
    SetPlayerLocationID(locationID);
    SetGameflowLocationBase(baseID);
    LoadFlashlightTextures();
    PreloadClientSoundArchesByCategory(SOUND_PERSIST_GAMEFLOW);
    RefreshLoadingProgress();
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    RefreshLoadingProgress();
    SetFadeImmediate(FADE_LEVEL_COVERED);
    SetFadeTarget(FADE_LEVEL_CLEAR, 1.0f / GetFadeDuration());
    RefreshLoadingProgress();
    ResetHotspotTracking();
    MouseSetCursor("arrow", false);
    RefreshLoadingProgress();
    g_GFScriptManager.RegisterEvents();
    s_GameflowMsRemainder = 0.0f;
    RefreshLoadingProgress();
    s_GameflowMissionBriefing = false;
    s_GameflowLaunchPending = false;
    RoomControlSetLandingPending(!fromIntro);
    // The room change below keeps the music.
    SetClientLocationKeepAudio();
    RefreshLoadingProgress();

    if (locationID == 0)
    {
        EnterClientLocationBase(baseID);
    }
    else
    {
        SetClientLocationBase(baseID);
        ApplyClientLocationAudio(locationID);
        ChangeClientLocation(locationID);
    }
    RefreshLoadingProgress();

    // No text on arrival when the start script of the room has run. Without a landing script the
    // text appears at once.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    bool const showCaption = !fromIntro;
    if ((runtime == nullptr || !runtime->HasStartScriptRan()) && showCaption)
    {
        if (runtime != nullptr && !runtime->HasLandingScript())
            s_GameflowArrivalDelayMs = 0;
        NNArrivalTextShowBase(s_GameflowArrivalDelayMs * 0.001f);
    }
    RefreshLoadingProgress();
    // Decomp-only: the frame rate in bases is limited by max_fps.
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap());
    return true;
}

// Retail: 0x00558a30
void RequestGameflowMissionBriefing()
{
    SetFadeImmediate(FADE_LEVEL_COVERED);
    s_GameflowMissionBriefing = true;
}

// Retail: 0x00558a50
void LeaveGameflowBase()
{
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap());
    LeaveClientLocationBase();
    g_GFScriptManager.Shutdown();
    ReleaseSharedCharacterLOD();
    CharacterInfoDB::ResetScripts();
    StopAllClientSounds();
    UnloadClientSoundArchesByCategory(SOUND_PERSIST_GAMEFLOW);
    ReleaseFlashlightTextures();
    ResetEngineInstanceCache();
    SetPlayerBaseID(0);
    SetPlayerLocationID(0);
}

void SetGameflowArrivalDelayMs(unsigned delayMs)
{
    s_GameflowArrivalDelayMs = delayMs;
}

// Retail: 0x00558bf0
void HoldGameflowTime()
{
    s_GameflowHoldUntilFrame = GetClientFrameCount() + HOLD_FRAME_COUNT;
}

// Retail: 0x00558c00
void RequestGameflowLaunch()
{
    s_GameflowLaunchPending = true;
}

// Retail: 0x0043d590
void SetGameflowLocationBase(unsigned baseID)
{
    s_GameflowLocationBase = baseID;
}

unsigned GetGameflowLocationBase()
{
    return s_GameflowLocationBase;
}

bool g_MissionBriefingNavMapUp = false;
bool g_MissionBriefingContinue = false;

// Retail: 0x0043d570
bool IsMissionBriefingNavMapUp()
{
    return g_MissionBriefingNavMapUp;
}

// Retail: 0x0043d580
void RequestMissionBriefingContinue()
{
    g_MissionBriefingContinue = true;
}

// Retail: 0x00558d60
void ResetGameflowRoomLetterbox()
{
    ICamera* const camera = GetClientRoomCamera();
    if (camera == nullptr)
        return;
    ForgetLetterboxCamera();
    CRoomCamera::UpdateLetterbox(static_cast<CRoomCamera*>(camera), 0.0f);
}

// Retail: 0x00558db0
void ResetHotspotTracking()
{
    s_HotspotTracking = false;
    s_HoveredHotspot = nullptr;
    s_HotspotInputLock = false;
}

// Retail: 0x00558dd0
void ClearHoveredHotspot()
{
    s_HoveredHotspot = nullptr;
}

// Retail: 0x00558de0
void ClearHoveredHotspotIf(CHotspot* hotspot)
{
    if (hotspot == s_HoveredHotspot)
        s_HoveredHotspot = nullptr;
}

// Retail: 0x00558e90
void ReleaseHoveredHotspot()
{
    s_HotspotTracking = false;
    if (s_HoveredHotspot != nullptr)
    {
        int const zero[2] = {0, 0};
        s_HoveredHotspot->Hovered = false;
        s_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
    }
    s_HoveredHotspot = nullptr;
}

// Retail: 0x00559290
void LockHotspotInput()
{
    s_HotspotInputLock = true;
}

// Retail: 0x005592a0
void UnlockHotspotInput()
{
    s_HotspotInputLock = false;
}
