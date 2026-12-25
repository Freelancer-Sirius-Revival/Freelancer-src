// The start of the engine: DACOM, the renderer, the data files, the fonts and the interface.
//
// Retail: freelancer.exe, Client\main.cpp InitializeEngine.

#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Interface/WinFactory.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Interface/ClientIMEFocus.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Movie/Movie.h"
#include "Alchemy/Alchemy.h"
#include "Common/CliArch.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DataConfig.h"
#include "Common/DecompExtended.h"
#include "Common/RTCSlider.h"
#include "Common/Timing.h"
#include "DACOM/DACOM.h"
#include "DataConfigProgress.h"
#include "EngineSettings.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontString.h"
#include "GameFlow/GF.h"
#include "Interface/Pages/MenuNavState.h"
#include "Space/SpaceApp.h"
#include "Common/Fonts/IDsStrings.h"
#include "IMEUI/IMEUI.h"
#include "Common/Mouse.h"
#include "Interface/Pages/Image.h"
#include "Interface/LoadingScreen.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Common/Graphics/ShapeDB.h"
#include "GameFlow/LocationController.h"
#include "Interface/MissionBriefing.h"
#include "NeuroNet/NNPreferences.h"
#include "PerfOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "Resources/StringIDs.h"
#include "X86Math/X86Math.h"

#include <float.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <wchar.h>
#include <windows.h>
#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

CWin3D* g_WinDebugRoot = nullptr;

namespace
{
    constexpr int MIN_PHYSICAL_MEMORY_MB = 120;
    constexpr int LOW_VIRTUAL_MEMORY_MB = 400;

    // In resources.dll.
    constexpr WORD LOW_MACHINE_WARNING_DIALOG = 0x82;
    constexpr int LOW_MACHINE_WARNING_TEXT = 0x83;
    constexpr int LOW_MACHINE_WARNING_CHECK_BOX = 0x84;
    constexpr int LOW_MACHINE_WARNING_QUESTION = 0x85;

    constexpr INT_PTR LOW_MACHINE_WARNING_ACCEPTED = IDOK;
    constexpr INT_PTR LOW_MACHINE_WARNING_DECLINED = IDCANCEL;

    // ABORTED: the progress callback asked to stop.
    constexpr int DATA_CONFIG_STARTUP_OK = 0;
    constexpr int DATA_CONFIG_STARTUP_ABORTED = 1;
    constexpr int DATA_CONFIG_PROGRESS_CONTINUE = 0;
    constexpr int DATA_CONFIG_PROGRESS_ABORT = 1;
} // namespace

namespace
{
    bool s_PlayStartupMovies = false;

    const DecompExtended::Key STARTUP_KEYS[] = {
        DecompExtended::Bool("Startup", "play_movies", &s_PlayStartupMovies, false,
                           DecompExtended::SIDE_CLIENT,
                           "Play the intro videos at start, as the original does. They are the "
                           "movie_file entries under [Startup] in freelancer.ini."),
    };

    DecompExtended::Registration s_StartupKeysRegistration(STARTUP_KEYS);

    // False when the player has closed the window.
    bool PumpInitMessages()
    {
        int exitCode = 0;
        return PumpMessages(&exitCode);
    }

    // Handles window messages while the data files load.
    struct CDataConfigPump : public DataConfig::CProgressCB
    {
        // Retail: 0x005b1fe0
        int OnProgress(char const*) override
        {
            return PumpInitMessages() ? DATA_CONFIG_PROGRESS_CONTINUE : DATA_CONFIG_PROGRESS_ABORT;
        }
    };

    bool PlayStartupMovies()
    {
        for (unsigned index = 0; index < _countof(g_Display.MovieFiles); ++index)
        {
            const ClientPathString& movie = g_Display.MovieFiles[index];
            if (movie.Length == 0 || !s_PlayStartupMovies)
                continue;

            char path[0x2000];
            _snprintf(path, sizeof(path), "%s\\%s", g_Display.DataPath.Text, movie.Text);
            MediaPlayer::PlayMovie(g_ClientGlobals.Window, g_Display.Fullscreen != 0, path);
            while (MediaPlayer::UpdateMovie())
            {
                if (!PumpInitMessages())
                {
                    MediaPlayer::StopMovie();
                    return false;
                }
            }
            MediaPlayer::StopMovie();
        }

        return true;
    }
} // namespace

namespace
{
    // Empty when there is no such string.
    std::wstring StartupText(unsigned ids)
    {
        wchar_t text[0x100];
        if (GetIDsStringWWithRawFallback(ids, text, _countof(text)) == 0)
            return std::wstring();
        return text;
    }

    // Empty when there is no reason for a warning.
    // Retail: 0x005b0220
    std::wstring BuildLowMachineWarning()
    {
        std::wstring text;
        MEMORYSTATUS status;
        GlobalMemoryStatus(&status);
        int const totalPhysMb = (int)(status.dwTotalPhys >> BYTES_TO_MB_SHIFT);
        int const availVirtualMb = (int)(status.dwAvailVirtual >> BYTES_TO_MB_SHIFT);

        if (totalPhysMb < MIN_PHYSICAL_MEMORY_MB)
        {
            if (!GetSkipMachineWarnings())
                text = StartupText(IDS_WARN_BELOW_MINIMUM_MEMORY) + L"\n\n";
        }
        else if (availVirtualMb < LOW_VIRTUAL_MEMORY_MB)
        {
            text = StartupText(IDS_WARN_LOW_VIRTUAL_MEMORY) + L"\n\n";
        }

        if (GetSkipMachineWarnings())
            return text;
        // The levels 1 to 3 are too low. An override in the renderer's settings can give a level
        // above 3.
        unsigned long level = 0;
        DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_SUPPORT_LEVEL, &level);
        if (level != 0 && level < 4)
        {
            unsigned const levelIDs[4] = {0, 0xcd, 0xce, 0xcf};
            text += StartupText(levelIDs[level]) + L"\n\n";
        }
        return text;
    }

    // lParam of WM_INITDIALOG is the text of the warning.
    // Retail: 0x005b05a0
    INT_PTR CALLBACK LowMachineWarningDialogProc(HWND dialog, UINT message, WPARAM wParam,
                                                 LPARAM lParam)
    {
        if (message == WM_INITDIALOG)
        {
            SetWindowTextW(dialog, StartupText(IDS_FREELANCER_CRITICAL_WARNING).c_str());
            SetWindowTextW(GetDlgItem(dialog, LOW_MACHINE_WARNING_TEXT), reinterpret_cast<wchar_t const*>(lParam));
            SetWindowTextW(GetDlgItem(dialog, LOW_MACHINE_WARNING_QUESTION),
                           StartupText(IDS_STARTUP_CONTINUE_QUESTION).c_str());
            SetWindowTextW(GetDlgItem(dialog, IDYES), StartupText(IDS_YES).c_str());
            SetWindowTextW(GetDlgItem(dialog, IDNO), StartupText(IDS_NO).c_str());

            // The box is checked while the warning is shown at every start.
            HWND const checkBox = GetDlgItem(dialog, LOW_MACHINE_WARNING_CHECK_BOX);
            SetWindowTextW(checkBox, StartupText(IDS_STARTUP_CHECK_EVERY_TIME).c_str());
            SendMessageA(checkBox, BM_SETCHECK, GetSkipMachineWarnings() ? BST_UNCHECKED : BST_CHECKED, 0);
            EnableWindow(checkBox, GetSkipMachineWarnings() ? FALSE : TRUE);
            return TRUE;
        }
        if (message != WM_COMMAND)
            return FALSE;

        LRESULT const checked =
            SendMessageA(GetDlgItem(dialog, LOW_MACHINE_WARNING_CHECK_BOX), BM_GETCHECK, 0, 0);
        switch (wParam)
        {
        case IDOK:
        case IDYES:
            SetSkipMachineWarnings(checked == BST_UNCHECKED);
            EndDialog(dialog, LOW_MACHINE_WARNING_ACCEPTED);
            return TRUE;
        case IDCANCEL:
        case IDNO:
            EndDialog(dialog, LOW_MACHINE_WARNING_DECLINED);
            return TRUE;
        default:
            return FALSE;
        }
        return FALSE;
    }

    void MenuUIInitToolTipAndRollover()
    {
        WinFactoryCreate("ToolTip", "ToolTip", nullptr, nullptr);
        WinFactoryCreate("Rollover", "Rollover", nullptr, nullptr);
    }

    void ReportMissingComponent(char const* name)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              name);
    }

    // False when a component is missing that the game needs.
    bool HasEngineComponents()
    {
        if (DALib::g_DataFileSystem == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not find DATA directory (%s)\n", __FILE__, __LINE__, g_Display.DataPath.Text);
            return false;
        }
        if (DALib::g_Hardpoint == nullptr)
        {
            ReportMissingComponent("IHardpoint");
            return false;
        }
        if (DALib::g_Renderer == nullptr)
        {
            ReportMissingComponent("IRenderer");
            return false;
        }
        if (DALib::g_TextureLib == nullptr)
        {
            ReportMissingComponent("ITextureLibrary");
            return false;
        }
        if (DALib::g_MaterialLib == nullptr)
        {
            ReportMissingComponent("IMaterialLibrary");
            return false;
        }
        if (DALib::g_VertexBuffer == nullptr)
        {
            ReportMissingComponent("IVertexBufferManager");
            return false;
        }
        if (DALib::g_Alchemy == nullptr)
        {
            // The game runs without it.
            ReportMissingComponent("IAlchemy");
        }
        if (DALib::g_MaterialBatcher == nullptr)
        {
            ReportMissingComponent(IID_IMaterialBatcher2);
            return false;
        }
        return true;
    }

    // False when the player does not want to go on.
    bool ConfirmLowMachineWarning()
    {
        std::wstring const warningText = BuildLowMachineWarning();
        if (warningText.empty())
            return true;

        // ShowCursor counts its calls, so each one is undone below.
        int shows = 1;
        while (ShowCursor(TRUE) < 0)
        {
            ++shows;
        }
        INT_PTR const result =
            DialogBoxParamA(g_ClientGlobals.Resources, MAKEINTRESOURCEA(LOW_MACHINE_WARNING_DIALOG),
                            g_ClientGlobals.Window, LowMachineWarningDialogProc,
                            reinterpret_cast<LPARAM>(warningText.c_str()));
        for (; shows > 0; --shows)
        {
            ShowCursor(FALSE);
        }
        return result == LOW_MACHINE_WARNING_ACCEPTED;
    }

    char const* StartupPicturePath()
    {
        bool const trueColor = g_Display.ColorBpp == 32;
        if ((unsigned)g_Display.Width >= 1280)
        {
            return trueColor ? "../Data/Interface/Intro/images/startupscreen_1280.tga"
                             : "../Data/Interface/Intro/images/startupscreen_1280_16.bmp";
        }
        return trueColor ? "../Data/Interface/Intro/images/startupscreen.tga"
                         : "../Data/Interface/Intro/images/startupscreen_16.bmp";
    }

    void PresentSplashFrame(CUIImage& splash)
    {
        if (!BeginClientRenderFrame())
            return;
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
        splash.Draw();
        EndClientRenderScene();
        PresentClientRenderFrame();
    }
} // namespace

// Handles window messages between the steps, so the player can quit.
// Retail: 0x005b1300
bool InitializeEngine(const ClientCommandLine* commandLine)
{
    if (!DALib::Startup(g_ClientGlobals.Window, nullptr))
        return false;
    // decomp_extended.ini was read before the engine DLLs were loaded.
    SendEngineSettings();
    DALib::OpenData(g_Display.DataPath.CStr());
    if (!PumpInitMessages())
        return false;

    if (!HasEngineComponents())
        return false;
    if (!PumpInitMessages())
        return false;

    Timing::Init();
    if (!StartupRenderPipeline())
        ClientFatalError(IDS_ERR_DIRECTX_INIT_FAILED, nullptr);

    // PerfOptions.ini can change these values.
    DisplaySettings mode;
    mode.ModeIndex = RENDER_MODE_SELECT_INDEX;
    mode.RefreshRate = 60;
    mode.Width = 0;
    mode.Height = 0;
    mode.ColorBpp = RENDER_MODE_DISPLAY_COLOR_BPP;
    mode.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
    mode.StencilBpp = 0;
    mode.Interval = 1;
    mode.BufferCount = 2;
    mode.SwapFlip = true;
    mode.Fullscreen = 1;
    const bool perfOptionsCurrent = LoadPerfOptions("PerfOptions.ini", &mode);

    if (!ConfirmLowMachineWarning())
        return false;

    // Without a word for it on the command line, PerfOptions.ini decides between window and full
    // screen.
    mode.Fullscreen = FULLSCREEN_FROM_DISPLAY_MODE_KEY;
    mode.ApplyCmdlineOverrides(commandLine);
    if (!SelectStartRenderMode(g_ClientGlobals.Window, &mode))
        ClientFatalError(IDS_ERR_NO_3D_VIDEO_CARD, nullptr);

    if (!perfOptionsCurrent)
    {
        CNNPreferences::SeedGraphicsDefaults();
        ApplyChangedPerfOptions();
    }
    // This also writes the display mode.
    SavePerfOptions("PerfOptions.ini");
    DALib::g_Alchemy->CreateVertexBuffer();

    if (!PlayStartupMovies())
        return false;

    char const* const splashPath = StartupPicturePath();

    LoadingScreenRegister();
    CLoadingScreen::SetImage(splashPath);
    LoadingScreenStart();

    CUIImage splash;
    Win3DSetViewport(nullptr, __FILE__, __LINE__);
    Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    if (splash.Load(splashPath))
    {
        PresentSplashFrame(splash);
        PresentSplashFrame(splash);
    }
    splash.Release();

    RefreshLoadingProgress();
    if (!PumpInitMessages())
        return false;
    RefreshLoadingProgress();
    srand(timeGetTime());
    if (CreateID("Freelancer") == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Failed to initialize global ID maker instance.\n");
        return false;
    }

    RefreshLoadingProgress();
    CDataConfigPump pump;
    const int configResult = DataConfig::Startup(g_Display.INIPath.CStr(),
                                                 &Archetype::g_CliObjFactory, &pump);
    if (configResult == DATA_CONFIG_STARTUP_ABORTED)
        return false;
    if (configResult != DATA_CONFIG_STARTUP_OK)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Config::startup() failed.\n");
        return false;
    }
    // [Graphics] max_fps of decomp_extended.ini may have changed the default.
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap());

    RefreshLoadingProgress();
    if (!PumpInitMessages())
        return false;

    ChatRegisterTextStyles();
    LoadClientINIData(g_Display.INIPath.CStr());
    if (!PumpInitMessages())
        return false;

    RefreshLoadingProgress();
    Win3DStartupManager(g_Display.Width, g_Display.Height);
    InitUISoundTable();
    // Always null: there is no window class "WinDebug".
    g_WinDebugRoot = WinFactoryCreate("WinDebug", "WinDebug", nullptr, nullptr);
    if (!PumpInitMessages())
        return false;

    GetIntroFocusState()->PreInit();
    if (!PumpInitMessages())
        return false;
    GetSpaceState()->PreInit();
    if (!PumpInitMessages())
        return false;
    GetGameflowState()->PreInit();
    GetMissionBriefingState()->PreInit();

    EnsureClientIMEFocus();
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    CDeviceTRC::SetImageRoot(g_Display.DataPath.CStr());
    ChatInit();
    MenuUIInitToolTipAndRollover();
    RefreshLoadingProgress();
    WarmUpEffectShapes();
    RefreshLoadingProgress();

    // The first tick starts the timer.
    TickClientFrameTimer();
    CLoadingScreen::Reset();

    return true;
}
