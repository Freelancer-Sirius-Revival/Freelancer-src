// The render manager: the game window's creation and layout for a windowed or full-screen
// surface, the device buffers and the fallback ladders of render modes, the device shutdown,
// the gamma, dither and mip-filter options, and the render frame bracket (begin scene, end
// scene, present).
//
// Declared in Core/RenderMgr.h. InitializeEngine (Core/EngineInit.cpp) starts the pipeline and
// selects the first mode; the window procedure (Core/Window.cpp) keeps the activation state
// read here through ClientAppIsActive and ClientAppDrawsFrames.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp.

#include "RenderMgr.h"
#include "Globals.h"
#include "IEnvironment.h"   // the current state's Resize
#include "Widescreen.h"   // decomp-only (widescreen)
#include "Common/Fonts/FontAtlas.h"
#include "Common/Graphics/OpenGL.h"
#include "Common/Mouse.h"
#include "Interface/Win3D.h"
#include "Space/Cameras/SpaceCamera.h"

#include "Common/DecompExtended.h"
#include "Common/TextRenderContext.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Decomp/EngineSettings.h"
#include "Render/IRenderPipeline.h"
#include "Render/PixelFormat.h"
#include "Render/Slots.h"
#include "Shading/Shading.h"

#include <float.h>
#include <stddef.h>
#include <string.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The window size used when no surface size is known.
    constexpr unsigned FALLBACK_SURFACE_WIDTH = 640;
    constexpr unsigned FALLBACK_SURFACE_HEIGHT = 480;

    // The size the window shrinks to when the render device is shut down.
    constexpr unsigned SHUTDOWN_WINDOW_SIZE = 10;

    // The wait before a failed frame start rebuilds the buffers.
    constexpr DWORD DEVICE_RECOVERY_WAIT_MILLISECONDS = 1000;

    // A "DitherControl" option value at or above this turns dithering on.
    constexpr double DITHER_OPTION_ON = 0.3;

    // SelectInitialRenderMode: the first mode without a saved size, and a larger one on an
    // adapter with hardware geometry.
    constexpr unsigned START_MODE_WIDTH = 800;
    constexpr unsigned START_MODE_HEIGHT = 600;
    constexpr unsigned HARDWARE_GEOMETRY_MODE_WIDTH = 1024;
    constexpr unsigned HARDWARE_GEOMETRY_MODE_HEIGHT = 768;
} // namespace

// RenderMgr.cpp globals (declared in RenderMgr.h).
int g_FpuPrecisionWanted = 53;
int g_FpuPrecisionFound = 24;
HWND g_RenderMgrWindow = nullptr;          // written by CreateGameWindow
unsigned g_RenderSurfaceWidth = FALLBACK_SURFACE_WIDTH;
unsigned g_RenderSurfaceHeight = FALLBACK_SURFACE_HEIGHT;
bool g_RenderSurfaceFullscreen = false;
bool g_RenderMgrShuttingDown = false;     // ShutdownRenderMgr's re-entry latch
bool g_RenderPostCreate = true;
bool g_RenderFrameBegun = false;
float g_RenderGamma = 1.3f;
int g_RenderDither = 1;
int g_RenderMipFilter = D3DTEXF_LINEAR;
int g_GameWindowedStyle = WS_CLIPCHILDREN | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

// Helpers local to this file.
namespace
{
    // The gamma with the gamma option at 0; the option adds 0 to 1 ([Graphics] gamma_min).
    double s_GammaMin = 0.75;

    // The window styles [Display] window_frame names.
    const int WINDOW_FRAME_TITLE_BAR = WS_CLIPCHILDREN | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const int WINDOW_FRAME_NONE = 0;
    const int WINDOW_FRAME_NONE_WITH_MENU = WS_SYSMENU | WS_MINIMIZEBOX;

    const DecompExtended::EnumName WINDOW_FRAME_NAMES[] = {
        {"title_bar", WINDOW_FRAME_TITLE_BAR},
        {"none", WINDOW_FRAME_NONE},
        {"none_with_menu", WINDOW_FRAME_NONE_WITH_MENU},
    };

    const DecompExtended::Key RENDER_MGR_KEYS[] = {
        DecompExtended::Double("Graphics", "gamma_min", &s_GammaMin, 0.75, DecompExtended::SIDE_CLIENT,
                             "gamma",
                             "Display gamma with the gamma slider of the options at its lowest "
                             "setting; the slider adds 0 to 1. Takes effect in full screen and "
                             "in a window.")
            .AtLeast(0.1),
        DecompExtended::Enum("Display", "window_frame", &g_GameWindowedStyle,
                           WINDOW_FRAME_TITLE_BAR, WINDOW_FRAME_NAMES, DecompExtended::SIDE_CLIENT,
                           "Frame of the game window when it runs in a framed window ([Display] "
                           "mode = window, -w): title_bar (a "
                           "title bar with the window menu and the minimise button), none (no "
                           "frame), none_with_menu (no frame; the window keeps its window menu "
                           "and minimise styles)."),
    };

    DecompExtended::Registration s_RenderMgrKeysRegistration(RENDER_MGR_KEYS);

    // The display modes [Display] mode names.
    const int DISPLAY_MODE_FULLSCREEN = 0;
    const int DISPLAY_MODE_WINDOW = 1;
    const int DISPLAY_MODE_BORDERLESS = 2;

    const DecompExtended::EnumName DISPLAY_MODE_NAMES[] = {
        {"fullscreen", DISPLAY_MODE_FULLSCREEN},
        {"window", DISPLAY_MODE_WINDOW},
        {"borderless", DISPLAY_MODE_BORDERLESS},
    };

    // The display mode the game starts in when the command line names none ([Display] mode).
    int s_DisplayMode = DISPLAY_MODE_BORDERLESS;

    const DecompExtended::Key DISPLAY_MODE_KEYS[] = {
        DecompExtended::Enum("Display", "mode", &s_DisplayMode, DISPLAY_MODE_BORDERLESS,
                           DISPLAY_MODE_NAMES, DecompExtended::SIDE_CLIENT,
                           "Display mode at start. borderless: a window without a frame that "
                           "covers the whole monitor of [Graphics] adapter at the desktop's "
                           "resolution; the display mode is not switched and other programs are "
                           "one Alt+Tab away. window: a window with a frame at the resolution "
                           "of the options. fullscreen: exclusive full screen at the resolution "
                           "of the options, the original's mode. -w or +f on the command line "
                           "start in the framed window, -f in full screen. Alt+Enter switches "
                           "between the framed window and borderless, or between the framed "
                           "window and full screen when this says fullscreen or the game "
                           "started in full screen."),
    };

    DecompExtended::Registration s_DisplayModeKeysRegistration(DISPLAY_MODE_KEYS);

    // The style of the borderless window: no frame; the window menu and the minimize style let
    // the taskbar and Windows minimize it.
    const DWORD BORDERLESS_WINDOW_STYLE = WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX;

    // A windowed surface is shown in the borderless window; false: in the framed window. Set
    // at start and by Alt+Enter.
    bool s_BorderlessWindow = false;
    // The window is laid out as the borderless window (LayOutBorderlessWindow); every
    // ApplyGameWindowLayout clears it.
    bool s_BorderlessLaidOut = false;
    // Alt+Enter in the framed window goes to exclusive full screen; false: to the borderless
    // window.
    bool s_AltEnterToFullscreen = false;
    // The resolution of the options while the borderless window runs at its monitor's size: the
    // size of the last framed window or full-screen surface, before that PerfOptions.ini's; 0
    // when neither is known.
    int s_ResolutionWidth = 0;
    int s_ResolutionHeight = 0;
    // ClipCursor holds the cursor in s_ClipRect, the borderless window's rectangle
    // (RenderMgrUpdateCursorClip).
    bool s_CursorClipped = false;
    RECT s_ClipRect = {0, 0, 0, 0};
    // The period of the borderless window's timer that checks the confinement again
    // (CURSOR_CLIP_TIMER_ID).
    const UINT CURSOR_CLIP_CHECK_MS = 250;
    // The display settings changed while the borderless window was laid out (WM_DISPLAYCHANGE).
    bool s_DisplayChanged = false;

    void LogDisplayFallback(const char* text)
    {
        g_Fdump(FDUMP_WARNING, "RenderMgr: %s\n", text);
    }

    // The monitor of the adapter the render pipeline started on ([Graphics] adapter), else the
    // window's.
    HMONITOR AdapterMonitor(HWND hwnd)
    {
        HMODULE const rp9 = GetModuleHandleA("RP9.dll");
        if (rp9 != nullptr)
        {
            decltype(&Rp9GetAdapterMonitor) const query =
                reinterpret_cast<decltype(&Rp9GetAdapterMonitor)>(
                    GetProcAddress(rp9, "Rp9GetAdapterMonitor"));
            HMONITOR const monitor = query != nullptr ? query() : nullptr;
            if (monitor != nullptr)
                return monitor;
        }
        return MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    }

    // False when the monitor's rectangles cannot be read or its rectangle is empty.
    bool GetAdapterMonitorInfo(HWND hwnd, MONITORINFO* info)
    {
        info->cbSize = sizeof(*info);
        if (!GetMonitorInfoA(AdapterMonitor(hwnd), info))
            return false;
        return info->rcMonitor.right > info->rcMonitor.left &&
               info->rcMonitor.bottom > info->rcMonitor.top;
    }

    // Records a width x height surface in the borderless window and lays the window out over
    // the monitor rectangle, below other programs' topmost windows.
    void LayOutBorderlessWindow(HWND hwnd, const RECT& monitor, int width, int height)
    {
        g_RenderSurfaceWidth = (unsigned)width;
        g_RenderSurfaceHeight = (unsigned)height;
        g_RenderSurfaceFullscreen = false;
        s_BorderlessLaidOut = true;

        const LONG visible = GetWindowLongA(hwnd, GWL_STYLE) & WS_VISIBLE;
        SetWindowLongA(hwnd, GWL_STYLE, (LONG)BORDERLESS_WINDOW_STYLE | visible);
        SetWindowPos(hwnd, HWND_NOTOPMOST, monitor.left, monitor.top, monitor.right - monitor.left,
                     monitor.bottom - monitor.top, SWP_FRAMECHANGED | SWP_NOCOPYBITS);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        SetTimer(hwnd, CURSOR_CLIP_TIMER_ID, CURSOR_CLIP_CHECK_MS, nullptr);
    }

    // The size of the framed window the borderless one gives way to: the resolution of the
    // options when the window with its frame fits the monitor's work area, else three quarters
    // of the monitor in each direction, made smaller to fit. Without the monitor's rectangles
    // the size stays as given.
    void FramedWindowSize(HWND hwnd, int* width, int* height)
    {
        MONITORINFO info;
        if (!GetAdapterMonitorInfo(hwnd, &info))
            return;
        RECT frame = {0, 0, 0, 0};
        AdjustWindowRectEx(&frame, (DWORD)g_GameWindowedStyle, FALSE, 0);
        const int fitWidth =
            (info.rcWork.right - info.rcWork.left) - (frame.right - frame.left);
        const int fitHeight =
            (info.rcWork.bottom - info.rcWork.top) - (frame.bottom - frame.top);
        if (s_ResolutionWidth > 0 && s_ResolutionHeight > 0 && s_ResolutionWidth <= fitWidth &&
            s_ResolutionHeight <= fitHeight)
        {
            *width = s_ResolutionWidth;
            *height = s_ResolutionHeight;
            return;
        }

        int framedWidth = (info.rcMonitor.right - info.rcMonitor.left) * 3 / 4;
        int framedHeight = (info.rcMonitor.bottom - info.rcMonitor.top) * 3 / 4;
        if (framedWidth > fitWidth && fitWidth > 0)
        {
            framedHeight = framedHeight * fitWidth / framedWidth;
            framedWidth = fitWidth;
        }
        if (framedHeight > fitHeight && fitHeight > 0)
        {
            framedWidth = framedWidth * fitHeight / framedHeight;
            framedHeight = fitHeight;
        }
        // Even sizes keep the interface's half-size positions on whole pixels.
        *width = framedWidth & ~1;
        *height = framedHeight & ~1;
    }

    // Moves the window to the middle of its monitor's work area.
    void CentreOnWorkArea(HWND hwnd)
    {
        MONITORINFO info;
        info.cbSize = sizeof(info);
        RECT window;
        if (!GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info) ||
            !GetWindowRect(hwnd, &window))
            return;
        int x = info.rcWork.left +
                ((info.rcWork.right - info.rcWork.left) - (window.right - window.left)) / 2;
        int y = info.rcWork.top +
                ((info.rcWork.bottom - info.rcWork.top) - (window.bottom - window.top)) / 2;
        if (x < info.rcWork.left)
            x = info.rcWork.left;
        if (y < info.rcWork.top)
            y = info.rcWork.top;
        SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // After a change of the display settings the borderless window is laid out again over its
    // monitor, with buffers of the monitor's new size, when it no longer covers the monitor
    // exactly.
    void RefreshBorderlessLayout()
    {
        if (!s_DisplayChanged)
            return;
        s_DisplayChanged = false;
        if (!s_BorderlessLaidOut)
            return;
        MONITORINFO info;
        RECT window;
        if (!GetAdapterMonitorInfo(g_RenderMgrWindow, &info) ||
            !GetWindowRect(g_RenderMgrWindow, &window) || EqualRect(&window, &info.rcMonitor))
            return;
        RenderMgrCreateBuffers(g_RenderMgrWindow, &g_Display, &g_Display);
    }

    IRenderPipeline* FramePipeline()
    {
        // Every pipeline call in TryBeginFrame / EndSceneHalf / PresentHalf re-reads the DALib
        // global.
        return DALib::g_Pipeline;
    }

    // A failed scene start or swap forces a buffer rebuild before the next attempt.
    // Retail: 0x00424f30
    bool TryBeginFrame()
    {
        g_RenderFrameBegun = false;
        // No frame is drawn while the application is inactive. ClientAppDrawsFrames also lets an
        // inactive windowed single-player game with [Developer] run_when_inactive draw; without
        // that switch it is ClientAppIsActive.
        if (!ClientAppDrawsFrames())
            return false;

        RefreshBorderlessLayout();
        RenderMgrUpdateCursorClip();

        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(false);

        // When the device changed the precision (g_FpuPrecisionFound differs from
        // g_FpuPrecisionWanted), the frame runs with the one the device left.
        if (g_FpuPrecisionFound != g_FpuPrecisionWanted)
        {
            if (g_FpuPrecisionFound == 24)
                _control87(_PC_24, _MCW_PC);
            else if (g_FpuPrecisionFound == 53)
                _control87(_PC_53, _MCW_PC);
            else
                _control87(0, 0);
        }

        if (g_RenderPostCreate)
            g_RenderFrameBegun = FramePipeline()->BeginScene() >= 0;

        if (!g_RenderFrameBegun)
        {
            // Device recovery: RenderMgrCreateBuffers recreates the buffers; only a non-negative swap is
            // followed by BeginScene.
            Sleep(DEVICE_RECOVERY_WAIT_MILLISECONDS);
            if (RenderMgrCreateBuffers(g_RenderMgrWindow, &g_Display, &g_Display))
            {
                FramePipeline()->ClearBuffers(D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, nullptr);
                if (FramePipeline()->SwapBuffers() >= 0)
                    g_RenderFrameBegun = FramePipeline()->BeginScene() >= 0;
            }
            if (!g_RenderFrameBegun)
                return false;
        }

        const int ditherEnable = (g_Display.ColorBpp == 16 && g_RenderDither != 0) ? 1 : 0;
        FramePipeline()->SetRenderState(D3DRS_DITHERENABLE, ditherEnable);
        FramePipeline()->SetTextureStageState(0, D3DTSS_MIPFILTER, g_RenderMipFilter);

        return g_RenderFrameBegun;
    }

    // Flush the material batcher, EndScene, put the render states the next frame starts from
    // back, re-arm the FP trap, restore the FPU precision. Unconditional: TryBeginFrame must have
    // returned true.
    // Retail: 0x00425080
    void EndSceneHalf()
    {
        DALib::g_MaterialBatcher->FlushAll(1);

        FramePipeline()->EndScene(); // result not read

        // The state the next frame starts from, through the OpenGL.cpp layer.
        Win3DDisable(WIN3D_FOG);
        Win3DSetDepthWrite(1);
        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
        Win3DEnable(WIN3D_CULL_FACE);

        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        // When the precision RenderMgrCreateBuffers found differs from the one the renderer
        // wants, put the wanted one back: 24-bit, 53-bit, or the (0, 0) query for anything else.
        if (g_FpuPrecisionFound == g_FpuPrecisionWanted)
            return;

        if (g_FpuPrecisionWanted == 24)
            _control87(_PC_24, _MCW_PC);
        else if (g_FpuPrecisionWanted == 53)
            _control87(_PC_53, _MCW_PC);
        else
            _control87(0, 0);
    }

    // Only an exact success code lets the next frame start without device recovery.
    // Retail: 0x00425140
    void PresentHalf()
    {
        Win3DOnPresentFrame();
        // g_RenderPostCreate = (result == 0), not (result >= 0).
        g_RenderPostCreate = FramePipeline()->SwapBuffers() == 0;
    }
} // namespace

// Retail: 0x00424510
bool RenderMgrApplyGamma()
{
    // A null pipeline returns false.
    bool ok = false;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (pipe == nullptr)
        return ok;

    // A failed QueryInterface skips straight to the release test.
    IGammaControl* gamma = nullptr;
    if (pipe->QueryInterface(IID_IGammaControl, reinterpret_cast<void**>(&gamma)) == 0)
    {
        // Result unread.
        gamma->SetGammaEnable((unsigned char)g_Display.Fullscreen);
        ok = gamma->SetGammaFunction(RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE, g_RenderGamma,
                                      0.0f, 1.0f, 0.0f) >= 0;
    }
    if (gamma != nullptr)
        gamma->Release();
    return ok;
}

// Retail: 0x004244e0
void ApplyGammaRampOption(float value)
{
    // A value below 0 (or unordered) does nothing; the add is done in double.
    if (!(value >= 0.0f))
        return;
    g_RenderGamma = (float)((double)value + s_GammaMin);
    RenderMgrApplyGamma();
}

// Retail: 0x00424630
void ApplyDitherControlOption(float value)
{
    // Below DITHER_OPTION_ON (or unordered) stores 0; the compare is in double.
    g_RenderDither = 1;
    if (!((double)value >= DITHER_OPTION_ON))
        g_RenderDither = 0;
}

// Retail: 0x004246d0
void ApplyMipFilterControlOption(float value)
{
    // The mip filter stays the one [Graphics] texture_mip_filter sets, whatever the value.
    (void)value;
}

bool ReadDisplayMode(unsigned int index, PipelineDisplayMode& mode)
{
    return DALib::g_Pipeline->GetDisplayModeEnum(index, &mode) == GR_OK &&
           mode.Format != TEXTURE_FORMAT_P8;
}

// The requested and actual modes may share storage. Resize the UI after the buffers exist.
// Retail: 0x004249c0
bool RenderMgrCreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* out)
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    if (mode->Width == 0 || mode->Height == 0)
        return false;

    RenderMode local = *mode;
    g_RenderPostCreate = false;

    // Decomp-only: the borderless window's surface is its whole monitor, whatever size the
    // mode names.
    const bool borderless = local.Fullscreen == 0 && s_BorderlessWindow;
    MONITORINFO monitor = {};
    if (borderless && !GetAdapterMonitorInfo(hwnd, &monitor))
        return false;

    if (local.Fullscreen == 0)
    {
        // Windowed -- adapter format and depth, and never larger than the desktop.
        local.ColorBpp = RENDER_MODE_DISPLAY_COLOR_BPP;
        local.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
        if (borderless)
        {
            local.Width = monitor.rcMonitor.right - monitor.rcMonitor.left;
            local.Height = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
        }
        else
        {
            RECT desktop;
            GetWindowRect(GetDesktopWindow(), &desktop);
            const unsigned desktopRight = (unsigned)desktop.right;
            if (desktopRight < (unsigned)local.Width ||
                (unsigned)desktop.bottom < (unsigned)local.Height)
            {
                local.Width = (int)desktopRight;
                local.Height = (int)((desktopRight * 3) >> 2);
            }
        }
    }

    local.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
    local.ModeIndex = RENDER_MODE_SELECT_INDEX;
    bool laidOut = false;
    if (local.Fullscreen != 0)
    {
        ApplyGameWindowLayout(hwnd, true, (unsigned)local.Width,
                              (unsigned)local.Height);
        laidOut = true;
    }

    if (pipeline->CreateBuffers(hwnd, &local, out) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: RenderMgr - failed to create_buffers(%d,%d) %d,%d\n",
              __FILE__, __LINE__, local.Width, local.Height, local.ColorBpp,
              local.DepthBpp);
        return false;
    }

    RenderMgrApplyGamma(); // result unread

    if (DALib::g_VertexBuffer->VBMgrInit(reinterpret_cast<void*>(1), reinterpret_cast<void*>(0x252),
                                       reinterpret_cast<void*>(0xfc00), nullptr) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "unable to initialize VertexBuffer manager\n");
        return false;
    }

    if (borderless)
        LayOutBorderlessWindow(hwnd, monitor.rcMonitor, out->Width, out->Height);
    else if (!laidOut)
        ApplyGameWindowLayout(hwnd, out->Fullscreen != 0, (unsigned)out->Width,
                              (unsigned)out->Height);
    if (!borderless)
    {
        s_ResolutionWidth = out->Width;
        s_ResolutionHeight = out->Height;
    }

    // Restore the FPU precision the renderer wants if the device changed it.
    const unsigned int control = _control87(0, 0);
    g_FpuPrecisionFound = ((control & _MCW_PC) == _PC_24) ? 24 : 53;
    if (g_FpuPrecisionFound != g_FpuPrecisionWanted)
    {
        if (g_FpuPrecisionWanted == 24)
            _control87(_PC_24, _MCW_PC);
        else if (g_FpuPrecisionWanted == 53)
            _control87(_PC_53, _MCW_PC);
        else
            _control87(0, 0);
    }

    // The full-surface viewport.
    Win3DSetViewportRect(0, 0, (int)g_RenderSurfaceWidth,
                         (int)g_RenderSurfaceHeight,
                         __FILE__, __LINE__);
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    // Render-state defaults.
    Win3DResetState();
    // Font device reset (layout generation bump, number-face glyphs dropped, GDI scratch
    // rebuilt).
    FontDeviceReset();
    // The UI scene camera viewport {0, 0, w - 1, h - 1}.
    {
        int viewRect[VIEW_RECT_EDGE_COUNT];
        viewRect[VIEW_RECT_LEFT] = 0;
        viewRect[VIEW_RECT_TOP] = 0;
        viewRect[VIEW_RECT_RIGHT] = (int)g_RenderSurfaceWidth - 1;
        viewRect[VIEW_RECT_BOTTOM] = (int)g_RenderSurfaceHeight - 1;
        Win3DGetCamera()->SetViewportEx(viewRect, 1);
    }
    // The current client state's Resize: CSpaceApp, CGF / CIntroFocus (a shared body),
    // CMissionBriefing.
    if (g_ClientGlobals.CurrentState != nullptr)
    {
        g_ClientGlobals.CurrentState->Resize((int)g_RenderSurfaceWidth,
                                       (int)g_RenderSurfaceHeight);
    }
    MouseSetEnabled(ClientAppIsActive(), (int)g_RenderSurfaceWidth,
                    (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
    RenderMgrUpdateCursorClip();
    g_RenderPostCreate = true;
    return true;
}

// Only the restore path explicitly tears down GPU resources.
// Retail: 0x004247c0
void ShutdownRenderMgr(bool restoreWindowedMode)
{
    if (g_RenderMgrShuttingDown)
    {
        // A nested call only clears the latch.
        g_RenderMgrShuttingDown = false;
        return;
    }

    HWND const hwnd = g_RenderMgrWindow;
    g_RenderMgrShuttingDown = true;
    RenderMgrReleaseCursorClip();
    ApplyGameWindowLayout(hwnd, false, SHUTDOWN_WINDOW_SIZE, SHUTDOWN_WINDOW_SIZE);
    if (DALib::g_Pipeline != nullptr && restoreWindowedMode)
    {
        if (g_Display.Width != 0 && g_Display.Height != 0 && g_Display.Fullscreen != 0)
        {
            RenderMode windowed = g_Display;
            windowed.Fullscreen = 0;
            SetRenderModeWithFallback(hwnd, &windowed);
        }
        DALib::g_VertexBuffer->VBMgrReleaseAll();
        DALib::g_Pipeline->DestroyGPUResources();
    }
    g_RenderMgrShuttingDown = false;
}

// A zero width or height in the options object is replaced by FALLBACK_SURFACE_WIDTH /
// FALLBACK_SURFACE_HEIGHT locally only -- it is never written back. The window handle is also stored in g_RenderMgrWindow.
// Retail: 0x004246e0
HWND CreateGameWindow(const char* className, DisplaySettings* display, const char* title)
{
    const HINSTANCE instance = GetModuleHandleA(nullptr);
    int width = display->Width;
    if (width == 0)
        width = FALLBACK_SURFACE_WIDTH;
    int height = display->Height;
    if (height == 0)
        height = FALLBACK_SURFACE_HEIGHT;

    int x = 0;
    int y = 0;
    if (display->Fullscreen == 0)
    {
        RECT rc = {0, 0, width, height};
        x = CW_USEDEFAULT;
        y = CW_USEDEFAULT;
        if (AdjustWindowRect(&rc, (DWORD)g_GameWindowedStyle, FALSE))
            width = rc.right - rc.left;
        // The height is taken from the rect whether or not the call succeeded.
        height = rc.bottom - rc.top;
    }

    g_RenderMgrWindow = CreateWindowExA(0, className, title, (DWORD)g_GameWindowedStyle, x, y, width,
                                        height, nullptr, nullptr, instance, nullptr);
    return g_RenderMgrWindow;
}

// Records the surface size and mode, then restyles and resizes the window for it.
// Retail: 0x00424870
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height)
{
    g_RenderSurfaceWidth = width;
    g_RenderSurfaceHeight = height;
    g_RenderSurfaceFullscreen = fullscreen;
    s_BorderlessLaidOut = false;
    KillTimer(hwnd, CURSOR_CLIP_TIMER_ID);

    if (fullscreen)
    {
        // Never smaller than the desktop (unsigned compares).
        RECT desktop;
        GetWindowRect(GetDesktopWindow(), &desktop);
        if (width < (unsigned)desktop.right)
            width = (unsigned)desktop.right;
        if (height < (unsigned)desktop.bottom)
            height = (unsigned)desktop.bottom;

        SetWindowLongA(hwnd, GWL_STYLE, (LONG)WS_POPUP);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, (int)width, (int)height, SWP_NOCOPYBITS);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        return;
    }

    SetWindowLongA(hwnd, GWL_STYLE, (LONG)g_GameWindowedStyle);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    RECT frame;
    frame.left = 0;
    frame.top = 0;
    frame.right = (LONG)width;
    frame.bottom = (LONG)height;
    const DWORD exStyle = (DWORD)GetWindowLongA(hwnd, GWL_EXSTYLE);
    const BOOL menu = GetMenu(hwnd) != nullptr ? TRUE : FALSE;
    const DWORD style = (DWORD)GetWindowLongA(hwnd, GWL_STYLE);
    AdjustWindowRectEx(&frame, style, menu, exStyle);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                 SWP_NOMOVE | SWP_NOCOPYBITS);
    ShowWindow(hwnd, g_RenderMgrShuttingDown ? SW_HIDE : SW_SHOWNORMAL);
    InvalidateRect(nullptr, nullptr, TRUE);
}

// Retail: 0x004247a0
bool StartupRenderPipeline()
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    return pipeline->Startup(nullptr) >= 0;
}

// Retail: 0x00424cb0
bool RenderMgrFrameReady()
{
    return ClientAppIsActive() && g_RenderPostCreate && g_RenderFrameBegun;
}

bool RenderMgrFrameReadyToDraw()
{
    // Decomp-only: RenderMgrFrameReady with ClientAppDrawsFrames in place of ClientAppIsActive.
    return ClientAppDrawsFrames() && g_RenderPostCreate && g_RenderFrameBegun;
}

bool ToggleRenderFullscreen()
{
    if (DALib::g_Pipeline == nullptr || g_Display.Width == 0 || g_Display.Height == 0)
        return false;
    HWND const hwnd = g_ClientGlobals.Window;
    RenderMode mode = g_Display;

    // Full screen or the borderless window: to the framed window. The borderless window's
    // monitor-sized surface gives way to the resolution of the options when it fits.
    if (mode.Fullscreen != 0 || s_BorderlessWindow)
    {
        const bool fromBorderless = mode.Fullscreen == 0;
        mode.Fullscreen = 0;
        if (fromBorderless)
        {
            FramedWindowSize(hwnd, &mode.Width, &mode.Height);
            s_BorderlessWindow = false;
        }
        const bool switched = SetRenderModeWithFallback(hwnd, &mode);
        if (fromBorderless)
            CentreOnWorkArea(hwnd);
        return switched;
    }

    // The framed window: to exclusive full screen when the game started in it or [Display]
    // mode says fullscreen.
    if (s_AltEnterToFullscreen)
    {
        mode.Fullscreen = 1;
        // A window runs at the desktop's colour depth; full screen needs one of its own.
        if (mode.ColorBpp <= 0)
            mode.ColorBpp = 32;
        return SetRenderModeWithFallback(hwnd, &mode);
    }

    // Otherwise to the borderless window; one the device refuses gives the framed window back.
    s_BorderlessWindow = true;
    if (SetRenderModeWithFallback(hwnd, &mode))
        return true;
    s_BorderlessWindow = false;
    LogDisplayFallback("the borderless window could not be created; the game stays in a framed "
                       "window");
    SetRenderModeWithFallback(hwnd, &g_Display);
    return false;
}

// Retry a windowed request at each colour depth, then try the current mode if sized.
// A missing current size falls back to a FALLBACK_SURFACE_WIDTH x FALLBACK_SURFACE_HEIGHT layout
// without creating buffers.
// Retail: 0x00424ce0
bool SetRenderModeWithFallback(HWND hwnd, const RenderMode* mode)
{
    RenderMode local = *mode;
    bool ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
    if (ok)
        return true;

    if (local.Fullscreen == 0)
    {
        if (g_Display.Width == 0)
        {
            ApplyGameWindowLayout(hwnd, false, FALLBACK_SURFACE_WIDTH, FALLBACK_SURFACE_HEIGHT);
            return ok;
        }
        if (g_Display.Height != 0)
        {
            const int COLOR_BITS[] = {32, 24, 16};
            for (unsigned index = 0; index < _countof(COLOR_BITS); ++index)
            {
                local.ColorBpp = COLOR_BITS[index];
                local.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
                ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
                if (ok)
                    return true;
            }
        }
    }

    if (g_Display.Width != 0 && g_Display.Height != 0)
        return RenderMgrCreateBuffers(hwnd, &g_Display, &g_Display);
    ApplyGameWindowLayout(hwnd, false, FALLBACK_SURFACE_WIDTH, FALLBACK_SURFACE_HEIGHT);
    return ok;
}

// Choose a starting size and colour depth from the settings or the adapter capabilities.
// Retry at START_MODE_WIDTH x START_MODE_HEIGHT in the same colour depth, then at 16 bits.
// Retail: 0x00424dd0
bool SelectInitialRenderMode(HWND hwnd, const RenderMode* mode, char fullscreen)
{
    RenderMode local;
    local.ModeIndex = RENDER_MODE_SELECT_INDEX;
    local.RefreshRate = 60;
    local.StencilBpp = 0;
    local.Interval = 1;
    local.BufferCount = 2;
    local.SwapFlip = 1;

    unsigned width;
    unsigned height;
    int format;
    if (mode->Width != 0 && mode->Height != 0)
    {
        local = *mode;
        width = (unsigned)local.Width;
        height = (unsigned)local.Height;
        format = local.ColorBpp;
    }
    else
    {
        // local.Width/Height/ColorBpp stay unset: every rung below writes them.
        local.Fullscreen = fullscreen;
        unsigned long videoMemory = 0;
        DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
        width = START_MODE_WIDTH;
        height = START_MODE_HEIGHT;
        format = 16;
        videoMemory >>= BYTES_TO_MB_SHIFT;
        if (videoMemory >= MIN_32_BIT_VIDEO_MEMORY_MB)
        {
            unsigned long hardwareGeometry = 0;
            DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_GEOMETRY, &hardwareGeometry);
            format = 32;
            if (hardwareGeometry != 0)
            {
                width = HARDWARE_GEOMETRY_MODE_WIDTH;
                height = HARDWARE_GEOMETRY_MODE_HEIGHT;
            }
        }
        // Decomp-only: full screen with no saved [Display] size on a 32-bit capable adapter,
        // the first rung is the desktop's own size when it is at least START_MODE_WIDTH x
        // START_MODE_HEIGHT and at least as wide as 4:3 -- a widescreen monitor starts native
        // instead of stretching HARDWARE_GEOMETRY_MODE_WIDTH x HARDWARE_GEOMETRY_MODE_HEIGHT.
        int desktopWidth = 0;
        int desktopHeight = 0;
        if (fullscreen != 0 && format == 32 && WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) &&
            desktopWidth >= (int)START_MODE_WIDTH && desktopHeight >= (int)START_MODE_HEIGHT &&
            desktopWidth * 3 >= desktopHeight * 4)
        {
            width = (unsigned)desktopWidth;
            height = (unsigned)desktopHeight;
        }
    }

    const unsigned modes[][3] = {
        {width, height, (unsigned)format},
        {START_MODE_WIDTH, START_MODE_HEIGHT, (unsigned)format},
        {START_MODE_WIDTH, START_MODE_HEIGHT, 16},
    };
    local.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
    bool ok = false;
    for (unsigned index = 0; index < _countof(modes); ++index)
    {
        local.Width = (int)modes[index][0];
        local.Height = (int)modes[index][1];
        local.ColorBpp = (int)modes[index][2];
        ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
        if (ok)
            break;
    }
    return ok;
}

void EndClientRenderScene()
{
    EndSceneHalf();
}

void PresentClientRenderFrame()
{
    // BeginClientRenderFrame must have succeeded.
    PresentHalf();
}

bool BeginClientRenderFrame()
{
    // The result is g_RenderFrameBegun.
    return TryBeginFrame();
}

void EndClientRenderFrame()
{
    EndSceneHalf();
    PresentHalf();
}

// Apply command-line overrides before trying borderless, framed and exclusive modes in order.
bool SelectStartRenderMode(HWND hwnd, RenderMode* mode)
{
    // The command line's -w / +f or -f, else [Display] mode.
    int displayMode = s_DisplayMode;
    if (mode->Fullscreen == 0)
        displayMode = DISPLAY_MODE_WINDOW;
    else if (mode->Fullscreen == 1)
        displayMode = DISPLAY_MODE_FULLSCREEN;
    s_AltEnterToFullscreen =
        displayMode == DISPLAY_MODE_FULLSCREEN || s_DisplayMode == DISPLAY_MODE_FULLSCREEN;
    s_ResolutionWidth = mode->Width;
    s_ResolutionHeight = mode->Height;

    // Borderless falls back to the framed window, the framed window to full screen.
    const char* fallback = nullptr;
    if (displayMode == DISPLAY_MODE_BORDERLESS)
    {
        mode->Fullscreen = 0;
        s_BorderlessWindow = true;
        if (SelectInitialRenderMode(hwnd, mode, 0))
            return true;
        s_BorderlessWindow = false;
        if (SelectInitialRenderMode(hwnd, mode, 0))
        {
            LogDisplayFallback("the borderless window could not be created; the game runs in a "
                               "framed window");
            return true;
        }
        fallback = "neither the borderless window nor a framed window could be created; the "
                   "game runs in full screen";
    }
    else if (displayMode == DISPLAY_MODE_WINDOW)
    {
        mode->Fullscreen = 0;
        if (SelectInitialRenderMode(hwnd, mode, 0))
            return true;
        fallback = "a framed window could not be created; the game runs in full screen";
    }

    mode->Fullscreen = 1;
    if (fallback != nullptr)
        LogDisplayFallback(fallback);
    return SelectInitialRenderMode(hwnd, mode, 1);
}

bool RenderMgrIsBorderless()
{
    return s_BorderlessLaidOut;
}

void RenderMgrGetResolutionSetting(int* width, int* height)
{
    *width = g_Display.Width;
    *height = g_Display.Height;
    if (!s_BorderlessLaidOut || s_ResolutionWidth <= 0 || s_ResolutionHeight <= 0)
        return;
    *width = s_ResolutionWidth;
    *height = s_ResolutionHeight;
}

void RenderMgrUpdateCursorClip()
{
    // Decided from the window's real state, not from the activation messages: a window that is
    // activated without becoming the foreground window, or loses the clip to Windows, is put
    // right at the next check.
    HWND const window = g_RenderMgrWindow;
    RECT rect;
    const bool hold = s_BorderlessLaidOut && !g_RenderMgrShuttingDown && window != nullptr &&
                      GetForegroundWindow() == window && !IsIconic(window) && MouseConfinedInWindow() &&
                      GetWindowRect(window, &rect);
    if (!hold)
    {
        RenderMgrReleaseCursorClip();
        return;
    }
    RECT current;
    if (s_CursorClipped && EqualRect(&rect, &s_ClipRect) && GetClipCursor(&current) &&
        EqualRect(&current, &rect))
        return;
    s_CursorClipped = ClipCursor(&rect) != FALSE;
    s_ClipRect = rect;
}

void RenderMgrReleaseCursorClip()
{
    if (!s_CursorClipped)
        return;
    s_CursorClipped = false;
    // A confinement another program set after Windows dropped this one stays.
    RECT current;
    if (GetClipCursor(&current) && EqualRect(&current, &s_ClipRect))
        ClipCursor(nullptr);
}

void RenderMgrNoteDisplayChange()
{
    if (s_BorderlessLaidOut)
        s_DisplayChanged = true;
}
