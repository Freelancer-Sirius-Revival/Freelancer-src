// Engine start-up: InitializeEngine, which brings up the DACOM subsystems, the render device
// (through the render manager, Core/RenderMgr.cpp), fonts, input and the UI roots.
//
// WinMain (Core/Main.cpp) calls InitializeEngine once.
//
// Retail: freelancer.exe, Client\main.cpp InitializeEngine.

#include "Globals.h"
#include "RenderMgr.h"   // the device, the first render mode and the frame bracket
#include "FrameTimer.h"
#include "Interface/WinFactory.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Interface/ClientIMEFocus.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Movie/Movie.h"
#include "Alchemy/Alchemy.h"
#include "Common/CliArch.h"
#include "Common/Csys.h" // Acquire3DMathEngine (this module's own copy, defined below)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Async.h"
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
#include <wchar.h>
#include <windows.h>
#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

// Declared in Globals.h.
CWin3D* g_WinDebugRoot = nullptr;

// Constants local to this file.
namespace
{
    // The low-machine warning: less physical memory than this warns that the machine is below
    // the minimum, less free virtual memory than this that virtual memory is low.
    constexpr int MIN_PHYSICAL_MEMORY_MB = 120;
    constexpr int LOW_VIRTUAL_MEMORY_MB = 400;

    // The low-machine warning dialog of resources.dll and its controls.
    constexpr WORD LOW_MACHINE_WARNING_DIALOG = 0x82;
    constexpr int LOW_MACHINE_WARNING_TEXT = 0x83;
    constexpr int LOW_MACHINE_WARNING_CHECK_BOX = 0x84;
    constexpr int LOW_MACHINE_WARNING_QUESTION = 0x85;

    // The answers of the low-machine warning dialog.
    constexpr INT_PTR LOW_MACHINE_WARNING_ACCEPTED = IDOK;
    constexpr INT_PTR LOW_MACHINE_WARNING_DECLINED = IDCANCEL;

    // DataConfig::Startup's answers (ABORTED: the progress callback asked to stop), and the
    // progress callback's.
    constexpr int DATA_CONFIG_STARTUP_OK = 0;
    constexpr int DATA_CONFIG_STARTUP_ABORTED = 1;
    constexpr int DATA_CONFIG_PROGRESS_CONTINUE = 0;
    constexpr int DATA_CONFIG_PROGRESS_ABORT = 1;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Whether the [Startup] movies of freelancer.ini play ([Startup] play_movies).
    bool s_PlayStartupMovies = false;

    const DecompExtended::Key STARTUP_KEYS[] = {
        DecompExtended::Bool("Startup", "play_movies", &s_PlayStartupMovies, false,
                           DecompExtended::SIDE_CLIENT,
                           "Play the intro videos listed under [Startup] "
                           "as movie_file entries in freelancer.ini."),
    };

    DecompExtended::Registration s_StartupKeysRegistration(STARTUP_KEYS);

    // The message loop InitializeEngine inlines after every stage: the body of PumpMessages
    // except that WM_QUIT only makes InitializeEngine return 0 -- the exit code is not stored.
    bool PumpInitMessages()
    {
        // The DirectInput mouse queue is drained first.
        MouseDispatchEvents();
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
        {
            if (!GetMessageA(&msg, nullptr, 0, 0))
                return false;
            IMEFocus* const ime = IMEFocus::GetSingleton();
            if ((ime == nullptr || !ime->IgnoreHotKey(&msg)) &&
                !KeyMapRouteInputMessage(msg.message, (unsigned)msg.wParam,
                                         (unsigned)msg.lParam))
            {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
        }
        return true;
    }

    // The progress callback of DataConfig::Startup. No data members; InitializeEngine keeps one
    // on the stack.
    struct CDataConfigPump : public DataConfig::CProgressCB  // retail: DataConfigPump
    {
        // The value string is not read. The same loop as
        // PumpInitMessages; WM_QUIT returns 1, an empty queue 0.
        // Retail: 0x005b1fe0
        int OnProgress(char const* valueString) override
        {
            (void)valueString;
            return PumpInitMessages() ? DATA_CONFIG_PROGRESS_CONTINUE : DATA_CONFIG_PROGRESS_ABORT;
        }
    };

    // Inlined twice in InitializeEngine: IDS_ERR_DIRECTX_INIT_FAILED (pipeline startup) or
    // IDS_ERR_NO_3D_VIDEO_CARD (no display mode), with built-in fallbacks; drop the render device, force the cursor visible, show
    // the box and exit.
    __declspec(noreturn) void ShowEngineFatalError(unsigned int messageIDs)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, _countof(caption)) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");
        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(messageIDs, message, _countof(message)) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");
        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_ClientGlobals.Window, message, caption, MB_ICONWARNING | MB_SETFOREGROUND);
        exit(1);
    }

    // InitializeEngine's three [Startup] movies: movie.dll's MediaPlayer, linked through its
    // import library.
    bool PlayStartupMovies()
    {
        MediaPlayer::SetApproach(MediaPlayer::APPROACH_STANDARD);
        MediaPlayer::Startup();

        for (unsigned index = 0; index < _countof(g_Display.MovieFiles); ++index)
        {
            const ClientPathString& movie = g_Display.MovieFiles[index];
            if (movie.Length == 0 || !s_PlayStartupMovies)
                continue;

            // _vsnprintf into a 0x2000-byte buffer, "%s\%s" (data path, movie).
            char path[0x2000];
            _snprintf(path, sizeof(path), "%s\\%s", g_Display.DataPath.Text, movie.Text);
            MediaPlayer::PlayMovie(g_ClientGlobals.Window, g_Display.Fullscreen != 0, path);
            while (MediaPlayer::UpdateMovie())
            {
                if (!PumpInitMessages())
                {
                    // Stop the movie and fail; MediaPlayer is not shut down.
                    MediaPlayer::StopMovie();
                    return false;
                }
            }
            MediaPlayer::StopMovie();
        }

        MediaPlayer::Shutdown();
        return true;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // The inlined "append a wide string" block BuildLowMachineWarning repeats after every string
    // it fetches: nothing for an empty source, else grow the text to old + len + 1
    // (HUDWideText::Reserve), wcsncpy len chars after the old text, terminate.
    void LowMachineWarningAppend(HUDWideText* text, wchar_t const* source)
    {
        int const length = (int)wcslen(source);
        if (length <= 0)
            return;
        int const old = text->Text != nullptr ? (int)wcslen(text->Text) : 0;
        int const total = old + length;
        text->Reserve((unsigned)(total + 1));
        wcsncpy(text->Text + old, source, (size_t)length);
        text->Text[total] = 0;
    }

    // One warning line: the ids string (L"" when the lookup returns 0), then L"\n\n".
    void LowMachineWarningAppendIDs(HUDWideText* text, unsigned ids)
    {
        wchar_t line[0x100];
        if (GetIDsStringWWithRawFallback(ids, line, _countof(line)) == 0)
            wcscpy(line, L"");
        LowMachineWarningAppend(text, line);
        LowMachineWarningAppend(text, L"\n\n");
    }

    // The low-machine warning text for InitializeEngine. True when the
    // text is non-empty.
    // Retail: 0x005b0220
    bool BuildLowMachineWarning(HUDWideText* text)
    {
        // dwLength is never set before GlobalMemoryStatus.
        MEMORYSTATUS status;
        GlobalMemoryStatus(&status);
        int const totalPhysMb = (int)(status.dwTotalPhys >> BYTES_TO_MB_SHIFT);
        int const availVirtualMb = (int)(status.dwAvailVirtual >> BYTES_TO_MB_SHIFT);

        if (totalPhysMb < MIN_PHYSICAL_MEMORY_MB)
        {
            // Under the minimum memory. The skip flag ends it here.
            if (GetSkipMachineWarnings())
                goto Done;
            LowMachineWarningAppendIDs(text, IDS_WARN_BELOW_MINIMUM_MEMORY);
        }
        else if (availVirtualMb < LOW_VIRTUAL_MEMORY_MB)
        {
            LowMachineWarningAppendIDs(text, IDS_WARN_LOW_VIRTUAL_MEMORY);
        }

        // The pipeline's support level selects {none, 0xcd, 0xce, 0xcf}. A level above 3 (an
        // ability override in the renderer's settings) gives no warning.
        if (GetSkipMachineWarnings())
            goto Done;
        {
            unsigned long level = 0;
            DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_SUPPORT_LEVEL, &level);
            if (level != 0 && level < 4)
            {
                unsigned const levelIDs[4] = {0, 0xcd, 0xce, 0xcf};
                LowMachineWarningAppendIDs(text, levelIDs[level]);
            }
        }

    Done:
        return text->Text != nullptr && wcslen(text->Text) != 0;
    }

    // The DLGPROC of dialog LOW_MACHINE_WARNING_DIALOG.
    // Retail: 0x005b05a0
    INT_PTR CALLBACK LowMachineWarningDialogProc(HWND dialog, UINT message, WPARAM wParam,
                                                 LPARAM lParam)
    {
        if (message == WM_INITDIALOG)
        {
            // The check box is checked and enabled while warnings are not skipped. Each missing
            // string becomes L"".
            wchar_t buffer[0x100];
            if (GetIDsStringWWithRawFallback(IDS_FREELANCER_CRITICAL_WARNING, buffer, _countof(buffer)) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(dialog, buffer);
            SetWindowTextW(GetDlgItem(dialog, LOW_MACHINE_WARNING_TEXT), *reinterpret_cast<wchar_t**>(lParam));

            HWND const checkBox = GetDlgItem(dialog, LOW_MACHINE_WARNING_CHECK_BOX);
            if (GetIDsStringWWithRawFallback(IDS_STARTUP_CHECK_EVERY_TIME, buffer, _countof(buffer)) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(checkBox, buffer);
            SendMessageA(checkBox, BM_SETCHECK, GetSkipMachineWarnings() ? BST_UNCHECKED : BST_CHECKED, 0);
            EnableWindow(checkBox, GetSkipMachineWarnings() ? FALSE : TRUE);

            HWND const label = GetDlgItem(dialog, LOW_MACHINE_WARNING_QUESTION);
            if (GetIDsStringWWithRawFallback(IDS_STARTUP_CONTINUE_QUESTION, buffer, _countof(buffer)) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(label, buffer);

            HWND const yesButton = GetDlgItem(dialog, IDYES);
            if (GetIDsStringWWithRawFallback(IDS_YES, buffer, _countof(buffer)) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(yesButton, buffer);

            HWND const noButton = GetDlgItem(dialog, IDNO);
            if (GetIDsStringWWithRawFallback(IDS_NO, buffer, _countof(buffer)) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(noButton, buffer);
            return TRUE;
        }
        if (message != WM_COMMAND)
            return FALSE;

        // BM_GETCHECK first, then the whole wParam is switched on.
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

    // The ToolTip and Rollover objects the client pre-init creates. Both use the nickname as the
    // class name; the return values are ignored. WINFACTORY<ToolTip> is in NNToolTipControl.cpp,
    // WINFACTORY<Rollover> in NNRolloverControl.cpp.
    void MenuUIInitToolTipAndRollover()
    {
        WinFactoryCreate("ToolTip", "ToolTip", nullptr, nullptr);
        WinFactoryCreate("Rollover", "Rollover", nullptr, nullptr);
    }
} // namespace

// Pump messages between startup stages so a quit request can abort loading.
// Retail: 0x005b1300
bool InitializeEngine(const ClientCommandLine* commandLine)
{
    if (!DALib::Startup(g_ClientGlobals.Window, nullptr))
        return false;
    // Decomp-only: the engine DLLs are loaded now; decomp_extended.ini was read before them.
    SendEngineSettings();
    DALib::OpenData(g_Display.DataPath.CStr());
    if (!PumpInitMessages())
        return false;

    if (DALib::g_DataFileSystem == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not find DATA directory (%s)\n", __FILE__, __LINE__, g_Display.DataPath.Text);
        return false;
    }
    if (DALib::g_Hardpoint == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "IHardpoint");
        return false;
    }
    if (DALib::g_Renderer == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "IRenderer");
        return false;
    }
    if (DALib::g_TextureLib == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "ITextureLibrary");
        return false;
    }
    if (DALib::g_MaterialLib == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "IMaterialLibrary");
        return false;
    }
    if (DALib::g_VertexBuffer == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "IVertexBufferManager");
        return false;
    }
    if (DALib::g_Alchemy == nullptr)
    {
        // Reported, not fatal.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              "IAlchemy");
    }
    if (DALib::g_MaterialBatcher == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", __FILE__, __LINE__,
              IID_IMaterialBatcher2);
        return false;
    }
    if (!PumpInitMessages())
        return false;

    Async::Startup();
    Timing::Init();
    if (!StartupRenderPipeline())
        ShowEngineFatalError(IDS_ERR_DIRECTX_INIT_FAILED);

    // The local render mode PerfOptions.ini's [Display] may overwrite.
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
    mode.SwapFlip = 1;
    mode.Fullscreen = 1;
    const bool perfOptionsCurrent = LoadPerfOptions("PerfOptions.ini", &mode);

    // The low-machine warning. With text: show the cursor until visible (counting the extra
    // calls), run dialog LOW_MACHINE_WARNING_DIALOG, hide it extra + 1 times, free the text (not
    // zeroed); anything but LOW_MACHINE_WARNING_ACCEPTED from the dialog fails InitializeEngine.
    {
        HUDWideText warningText;
        warningText.Text = nullptr;
        warningText.Capacity = 0;
        if (!BuildLowMachineWarning(&warningText))
        {
            warningText.Free();
        }
        else
        {
            int extraShows = 0;
            while (ShowCursor(TRUE) < 0)
            {
                ++extraShows;
            }
            INT_PTR const result =
                DialogBoxParamA(g_ClientGlobals.Resources, MAKEINTRESOURCEA(LOW_MACHINE_WARNING_DIALOG),
                                g_ClientGlobals.Window,
                                LowMachineWarningDialogProc,
                                reinterpret_cast<LPARAM>(&warningText));
            if (extraShows >= 0)
            {
                ++extraShows;
                do
                {
                    ShowCursor(FALSE);
                    --extraShows;
                } while (extraShows != 0);
            }
            bool const accepted = result == LOW_MACHINE_WARNING_ACCEPTED;
            if (warningText.Text != nullptr)
                free(warningText.Text);
            if (!accepted)
                return false;
        }
    }

    // A window or full-screen letter on the command line sets Fullscreen; without one,
    // [Display] mode decides.
    mode.Fullscreen = FULLSCREEN_FROM_DISPLAY_MODE_KEY;
    mode.ApplyCmdlineOverrides(commandLine);
    if (!SelectStartRenderMode(g_ClientGlobals.Window, &mode))
        ShowEngineFatalError(IDS_ERR_NO_3D_VIDEO_CARD);

    if (!perfOptionsCurrent)
    {
        CNNPreferences::SeedGraphicsDefaults(); // result not read
        ApplyChangedPerfOptions();
    }
    // SavePerfOptions writes [Display] from the options object.
    SavePerfOptions("PerfOptions.ini");
    DALib::g_Alchemy->CreateVertexBuffer();

    if (!PlayStartupMovies())
        return false;

    // The startup picture: width (unsigned compare) and colour bits pick one of four.
    char const* splashPath = nullptr;
    if ((unsigned)g_Display.Width >= 1280)
    {
        if (g_Display.ColorBpp == 32)
            splashPath = "../Data/Interface/Intro/images/startupscreen_1280.tga";
        else
            splashPath = "../Data/Interface/Intro/images/startupscreen_1280_16.bmp";
    }
    else if (g_Display.ColorBpp == 32)
    {
        splashPath = "../Data/Interface/Intro/images/startupscreen.tga";
    }
    else
    {
        splashPath = "../Data/Interface/Intro/images/startupscreen_16.bmp";
    }

    // The loading screen is registered with Common.dll, gets the same picture as its Image,
    // and runs once.
    LoadingScreenRegister();
    CLoadingScreen::SetImage(splashPath);
    LoadingScreenStart();

    // A stack Image shows the picture for two frames, then drops its BigImage. The object
    // itself lives to the end of the function.
    CUIImage splash;
    Win3DSetViewport(nullptr, __FILE__, __LINE__);
    Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    if (splash.Load(splashPath))
    {
        if (BeginClientRenderFrame())
        {
            ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
            splash.Draw();
            EndClientRenderScene();
            PresentClientRenderFrame();
        }
        if (BeginClientRenderFrame())
        {
            ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
            splash.Draw();
            EndClientRenderScene();
            PresentClientRenderFrame();
        }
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
    // A stack CDataConfigPump pumps messages for every [Data] value DataConfig::Startup reads.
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
    // The frame-rate cap starts at RtcSlider's default, which [Graphics] max_fps of
    // decomp_extended.ini may have set during the startup.
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap());

    RefreshLoadingProgress();
    if (!PumpInitMessages())
        return false;

    // The compiled-in chat text styles.
    ChatRegisterTextStyles();
    // freelancer.ini's client [Data] keys, its [Resources] DLLs and
    // audio\SoundCFG.ini; the result is not read.
    LoadClientINIData(g_Display.INIPath.CStr());
    if (!PumpInitMessages())
        return false;

    RefreshLoadingProgress();
    Win3DStartupManager(g_Display.Width, g_Display.Height);
    InitUISoundTable();
    // No factory answers to "WinDebug", so this stores null (see Globals.h).
    g_WinDebugRoot = WinFactoryCreate("WinDebug", "WinDebug", nullptr, nullptr);
    if (!PumpInitMessages())
        return false;

    // PreInit of the four client state singletons, a message pump after the first two.
    // CIntroFocus's and CSpaceApp's are empty.
    GetIntroFocusState()->PreInit();
    if (!PumpInitMessages())
        return false;
    GetSpaceState()->PreInit();
    if (!PumpInitMessages())
        return false;
    // CGF's PreInit: the location maps, the gf\CharacterInfo.cpp script
    // database, the "preload =" scripts.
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

    // Its Delta is a CRT-constructed static that the first stop() starts by itself, and its
    // time base was seeded at CRT init -- nothing to start here.
    TickClientFrameTimer();
    CLoadingScreen::Reset();

    return true;
}

// The exe's own copy of the 3DMathEngine acquire -- Common.dll has a separate one
// and does not export it, so each module defines the function Csys.h declares. No cache here:
// the callers keep their own statics.
// Retail: 0x005b73e0
CI3DMathEngine* __cdecl Acquire3DMathEngine()
{
    return Create3DMathEngine();
}
