// The game window, the display modes and the start and end of a frame.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp.

#include "RenderMgr.h"
#include "Globals.h"
#include "IEnvironment.h"
#include "Widescreen.h"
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

namespace
{
    constexpr unsigned FALLBACK_SURFACE_WIDTH = 640;
    constexpr unsigned FALLBACK_SURFACE_HEIGHT = 480;

    constexpr unsigned SHUTDOWN_WINDOW_SIZE = 10;

    // The wait before the buffers are created again.
    constexpr DWORD DEVICE_RECOVERY_WAIT_MILLISECONDS = 1000;

    constexpr double DITHER_OPTION_ON = 0.3;

    // The first mode when no resolution is saved.
    constexpr unsigned START_MODE_WIDTH = 800;
    constexpr unsigned START_MODE_HEIGHT = 600;
    constexpr unsigned HARDWARE_GEOMETRY_MODE_WIDTH = 1024;
    constexpr unsigned HARDWARE_GEOMETRY_MODE_HEIGHT = 768;

    // The x87 precision in bits. Frames are drawn with the one that Direct3D leaves behind,
    // everything else runs with FPU_PRECISION_WANTED.
    constexpr int FPU_PRECISION_WANTED = 53;
    int s_FpuPrecisionFound = 24;

    HWND s_RenderMgrWindow = nullptr;
    bool s_SurfaceFullscreen = false;
    bool s_ShuttingDown = false;
    // The buffers are usable. False makes the next frame create them again.
    bool s_BuffersReady = true;
    // The current frame could be started.
    bool s_FrameBegun = false;
    // The gamma option plus [Graphics] gamma_min.
    float s_RenderGamma = 1.3f;
    bool s_RenderDither = true;
    // The style of the framed window.
    int s_FramedWindowStyle = WS_CLIPCHILDREN | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
} // namespace

unsigned g_RenderSurfaceWidth = FALLBACK_SURFACE_WIDTH;
unsigned g_RenderSurfaceHeight = FALLBACK_SURFACE_HEIGHT;
int g_RenderMipFilter = D3DTEXF_LINEAR;

namespace
{
    // The slider of the options adds 0 to 1.
    double s_GammaMin = 0.75;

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
                             "setting; the slider adds 0 to 1. Takes effect in full screen and in "
                             "a window. Original: 1.")
            .AtLeast(0.1),
        DecompExtended::Enum("Display", "window_frame", &s_FramedWindowStyle,
                           WINDOW_FRAME_TITLE_BAR, WINDOW_FRAME_NAMES, DecompExtended::SIDE_CLIENT,
                           "Frame of the framed window ([Display] mode = window, -w). title_bar: "
                           "title bar with window menu and minimise button. none: no frame. "
                           "none_with_menu: no frame, but window menu and minimising still work."),
    };

    DecompExtended::Registration s_RenderMgrKeysRegistration(RENDER_MGR_KEYS);

    const int DISPLAY_MODE_FULLSCREEN = 0;
    const int DISPLAY_MODE_WINDOW = 1;
    const int DISPLAY_MODE_BORDERLESS = 2;

    const DecompExtended::EnumName DISPLAY_MODE_NAMES[] = {
        {"fullscreen", DISPLAY_MODE_FULLSCREEN},
        {"window", DISPLAY_MODE_WINDOW},
        {"borderless", DISPLAY_MODE_BORDERLESS},
    };

    int s_DisplayMode = DISPLAY_MODE_BORDERLESS;

    const DecompExtended::Key DISPLAY_MODE_KEYS[] = {
        DecompExtended::Enum("Display", "mode", &s_DisplayMode, DISPLAY_MODE_BORDERLESS,
                           DISPLAY_MODE_NAMES, DecompExtended::SIDE_CLIENT,
                           "Display mode at start, until the player changes WINDOWED or BORDERLESS "
                           "FULL SCREEN in Options or presses Alt+Enter; PerfOptions.ini keeps "
                           "that choice. borderless: whole monitor at the desktop's "
                           "resolution, no mode switch. window: framed, at the resolution of the "
                           "options. fullscreen: exclusive, at the resolution of the options, as "
                           "in the original. Command line: -w or +f window, -f full screen."),
    };

    DecompExtended::Registration s_DisplayModeKeysRegistration(DISPLAY_MODE_KEYS);

    // The window menu and the minimize style let the taskbar and Windows minimize it.
    const DWORD BORDERLESS_WINDOW_STYLE = WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX;

    // False: a window has a frame.
    bool s_BorderlessWindow = false;
    // The window is laid out without a frame now.
    bool s_BorderlessLaidOut = false;
    // Full screen is the borderless window, else exclusive.
    bool s_BorderlessFullscreen = true;
    // Valid when s_ModeChosen is set.
    DisplayModeOptions s_ModeChoice = {false, true};
    bool s_ModeChosen = false;
    // The resolution of the options while the borderless window has the size of its monitor. 0 when
    // it is not known.
    int s_ResolutionWidth = 0;
    int s_ResolutionHeight = 0;
    // A resolution that did not fit on the desktop, and the size of the framed window that the game
    // got instead. Exclusive full screen has the resolution again.
    SIZE s_UnfitResolution = {0, 0};
    SIZE s_SmallerWindow = {0, 0};
    bool s_CursorClipped = false;
    RECT s_ClipRect = {0, 0, 0, 0};
    const UINT CURSOR_CLIP_CHECK_MS = 250;
    bool s_DisplayChanged = false;

    void LogDisplayFallback(const char* text)
    {
        g_Fdump(FDUMP_WARNING, "RenderMgr: %s\n", text);
    }

    // Falls back to the monitor of the window.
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

    bool GetAdapterMonitorInfo(HWND hwnd, MONITORINFO* info)
    {
        info->cbSize = sizeof(*info);
        if (!GetMonitorInfoA(AdapterMonitor(hwnd), info))
            return false;
        return info->rcMonitor.right > info->rcMonitor.left &&
               info->rcMonitor.bottom > info->rcMonitor.top;
    }

    // Below the topmost windows of other programs.
    void LayOutBorderlessWindow(HWND hwnd, const RECT& monitor, int width, int height)
    {
        g_RenderSurfaceWidth = (unsigned)width;
        g_RenderSurfaceHeight = (unsigned)height;
        s_SurfaceFullscreen = false;
        s_BorderlessLaidOut = true;

        const LONG visible = GetWindowLongA(hwnd, GWL_STYLE) & WS_VISIBLE;
        SetWindowLongA(hwnd, GWL_STYLE, (LONG)BORDERLESS_WINDOW_STYLE | visible);
        SetWindowPos(hwnd, HWND_NOTOPMOST, monitor.left, monitor.top, monitor.right - monitor.left,
                     monitor.bottom - monitor.top, SWP_FRAMECHANGED | SWP_NOCOPYBITS);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        SetTimer(hwnd, CURSOR_CLIP_TIMER_ID, CURSOR_CLIP_CHECK_MS, nullptr);
    }

    // The resolution of the options when it fits on the monitor, else three quarters of the
    // monitor. width and height stay as they are when the monitor is unknown.
    void FramedWindowSize(HWND hwnd, int* width, int* height)
    {
        MONITORINFO info;
        if (!GetAdapterMonitorInfo(hwnd, &info))
            return;
        const SIZE frame = RenderMgrWindowFrameSize();
        const int fitWidth = (info.rcWork.right - info.rcWork.left) - frame.cx;
        const int fitHeight = (info.rcWork.bottom - info.rcWork.top) - frame.cy;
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
        // Even sizes keep the interface on whole pixels.
        *width = framedWidth & ~1;
        *height = framedHeight & ~1;
    }

    // The resolution of the options. A size that the monitor does not have becomes that of the
    // desktop.
    void ExclusiveSize(HWND hwnd, int* width, int* height)
    {
        RenderMgrGetResolutionSetting(width, height);
        if (*width == s_SmallerWindow.cx && *height == s_SmallerWindow.cy)
        {
            *width = s_UnfitResolution.cx;
            *height = s_UnfitResolution.cy;
        }
        unsigned int count = 0;
        DALib::g_Pipeline->GetDisplayModeCount(&count);
        for (unsigned int index = 0; index < count; ++index)
        {
            PipelineDisplayMode mode;
            if (ReadDisplayMode(index, mode) && mode.Width == *width && mode.Height == *height)
                return;
        }
        MONITORINFO info;
        if (!GetAdapterMonitorInfo(hwnd, &info))
            return;
        *width = info.rcMonitor.right - info.rcMonitor.left;
        *height = info.rcMonitor.bottom - info.rcMonitor.top;
    }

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

    void RefreshBorderlessLayout()
    {
        if (!s_DisplayChanged)
            return;
        s_DisplayChanged = false;
        if (!s_BorderlessLaidOut)
            return;
        MONITORINFO info;
        RECT window;
        if (!GetAdapterMonitorInfo(s_RenderMgrWindow, &info) ||
            !GetWindowRect(s_RenderMgrWindow, &window) || EqualRect(&window, &info.rcMonitor))
            return;
        RenderMgrCreateBuffers(s_RenderMgrWindow, &g_Display, &g_Display);
    }

    IRenderPipeline* FramePipeline()
    {
        return DALib::g_Pipeline;
    }

    // 24 or 53 bits; any other value changes nothing.
    void SetFpuPrecision(int bits)
    {
        if (bits == 24)
            _control87(_PC_24, _MCW_PC);
        else if (bits == 53)
            _control87(_PC_53, _MCW_PC);
    }

    // Retail: 0x00424f30
    bool TryBeginFrame()
    {
        s_FrameBegun = false;
        if (!ClientAppDrawsFrames())
            return false;

        RefreshBorderlessLayout();
        RenderMgrUpdateCursorClip();

        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(false);

        // Draw with the precision that Direct3D uses.
        if (s_FpuPrecisionFound != FPU_PRECISION_WANTED)
            SetFpuPrecision(s_FpuPrecisionFound);

        if (s_BuffersReady)
            s_FrameBegun = FramePipeline()->BeginScene() >= 0;

        if (!s_FrameBegun)
        {
            // The device was lost or the last frame failed: create the buffers again.
            Sleep(DEVICE_RECOVERY_WAIT_MILLISECONDS);
            if (RenderMgrCreateBuffers(s_RenderMgrWindow, &g_Display, &g_Display))
            {
                FramePipeline()->ClearBuffers(D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, nullptr);
                if (FramePipeline()->SwapBuffers() >= 0)
                    s_FrameBegun = FramePipeline()->BeginScene() >= 0;
            }
            if (!s_FrameBegun)
                return false;
        }

        const int ditherEnable = (g_Display.ColorBpp == 16 && s_RenderDither) ? 1 : 0;
        FramePipeline()->SetRenderState(D3DRS_DITHERENABLE, ditherEnable);
        FramePipeline()->SetTextureStageState(0, D3DTSS_MIPFILTER, g_RenderMipFilter);

        return s_FrameBegun;
    }

    // Only after TryBeginFrame returned true.
    // Retail: 0x00425080
    void EndSceneHalf()
    {
        DALib::g_MaterialBatcher->FlushAll(true);

        FramePipeline()->EndScene();

        // The state that the next frame starts with.
        Win3DDisable(WIN3D_FOG);
        Win3DSetDepthWrite(true);
        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
        Win3DEnable(WIN3D_CULL_FACE);

        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        // Back to the precision of the rest of the game.
        if (s_FpuPrecisionFound != FPU_PRECISION_WANTED)
            SetFpuPrecision(FPU_PRECISION_WANTED);
    }

    // Retail: 0x00425140
    void PresentHalf()
    {
        Win3DOnPresentFrame();
        // Even a success code other than 0 makes the next frame create the buffers again.
        s_BuffersReady = FramePipeline()->SwapBuffers() == 0;
    }

    void ShrinkToDesktop(RenderMode& mode)
    {
        RECT desktop;
        GetWindowRect(GetDesktopWindow(), &desktop);
        const unsigned desktopRight = (unsigned)desktop.right;
        if (desktopRight < (unsigned)mode.Width ||
            (unsigned)desktop.bottom < (unsigned)mode.Height)
        {
            mode.Width = (int)desktopRight;
            mode.Height = (int)((desktopRight * 3) >> 2);
        }
    }

    void RestoreFpuPrecision()
    {
        const unsigned int control = _control87(0, 0);
        s_FpuPrecisionFound = ((control & _MCW_PC) == _PC_24) ? 24 : 53;
        if (s_FpuPrecisionFound != FPU_PRECISION_WANTED)
            SetFpuPrecision(FPU_PRECISION_WANTED);
    }
} // namespace

// Retail: 0x00424510
bool RenderMgrApplyGamma()
{
    bool ok = false;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (pipe == nullptr)
        return ok;

    IGammaControl* gamma = nullptr;
    if (pipe->QueryInterface(IID_IGammaControl, reinterpret_cast<void**>(&gamma)) == 0)
    {
        gamma->SetGammaEnable((unsigned char)g_Display.Fullscreen);
        ok = gamma->SetGammaFunction(RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE, s_RenderGamma,
                                      0.0f, 1.0f, 0.0f) >= 0;
    }
    if (gamma != nullptr)
        gamma->Release();
    return ok;
}

// Retail: 0x004244e0
void ApplyGammaRampOption(float value)
{
    if (value < 0.0f)
        return;
    s_RenderGamma = (float)(value + s_GammaMin);
    RenderMgrApplyGamma();
}

// Retail: 0x00424630
void ApplyDitherControlOption(float value)
{
    s_RenderDither = value >= DITHER_OPTION_ON;
}

// Retail: 0x004246d0
void ApplyMipFilterControlOption(float)
{
    // [Graphics] texture_mip_filter sets the mip filter instead.
}

bool ReadDisplayMode(unsigned int index, PipelineDisplayMode& mode)
{
    return DALib::g_Pipeline->GetDisplayModeEnum(index, &mode) == GR_OK &&
           mode.Format != TEXTURE_FORMAT_P8;
}

// Retail: 0x004249c0
bool RenderMgrCreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* out)
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    if (mode->Width == 0 || mode->Height == 0)
        return false;

    RenderMode local = *mode;
    s_BuffersReady = false;

    // Decomp-only: the borderless window has the size of its monitor.
    const bool borderless = local.Fullscreen == 0 && s_BorderlessWindow;
    MONITORINFO monitor = {};
    if (borderless && !GetAdapterMonitorInfo(hwnd, &monitor))
        return false;

    if (local.Fullscreen == 0)
    {
        // A window has the colour depth of the desktop and is not larger than it.
        local.ColorBpp = RENDER_MODE_DISPLAY_COLOR_BPP;
        local.DepthBpp = RENDER_MODE_ANY_DEPTH_BPP;
        if (borderless)
        {
            local.Width = monitor.rcMonitor.right - monitor.rcMonitor.left;
            local.Height = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
        }
        else
        {
            ShrinkToDesktop(local);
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

    RenderMgrApplyGamma();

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

    RestoreFpuPrecision();

    Win3DSetViewportRect(0, 0, (int)g_RenderSurfaceWidth,
                         (int)g_RenderSurfaceHeight,
                         __FILE__, __LINE__);
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    Win3DResetState();
    FontDeviceReset();
    {
        int viewRect[VIEW_RECT_EDGE_COUNT];
        viewRect[VIEW_RECT_LEFT] = 0;
        viewRect[VIEW_RECT_TOP] = 0;
        viewRect[VIEW_RECT_RIGHT] = (int)g_RenderSurfaceWidth - 1;
        viewRect[VIEW_RECT_BOTTOM] = (int)g_RenderSurfaceHeight - 1;
        Win3DGetCamera()->SetViewport(viewRect);
    }
    if (g_ClientGlobals.CurrentState != nullptr)
    {
        g_ClientGlobals.CurrentState->Resize((int)g_RenderSurfaceWidth,
                                       (int)g_RenderSurfaceHeight);
    }
    RenderMgrUpdateMouse();
    s_BuffersReady = true;
    return true;
}

SIZE RenderMgrWindowFrameSize()
{
    RECT frame = {0, 0, 0, 0};
    AdjustWindowRectEx(&frame, (DWORD)s_FramedWindowStyle, FALSE, 0);
    return {frame.right - frame.left, frame.bottom - frame.top};
}

bool RenderMgrBuffersReady()
{
    return s_BuffersReady;
}

void RenderMgrOnReactivated()
{
    if (s_SurfaceFullscreen)
        s_BuffersReady = false;
}

void RenderMgrUpdateMouse()
{
    // Only full screen locks the cursor in the window at all times.
    MouseSetEnabled(ClientAppIsActive(), (int)g_RenderSurfaceWidth, (int)g_RenderSurfaceHeight,
                    s_SurfaceFullscreen);
    RenderMgrUpdateCursorClip();
}

// Retail: 0x004247c0
void ShutdownRenderMgr(bool restoreWindowedMode)
{
    if (s_ShuttingDown)
    {
        s_ShuttingDown = false;
        return;
    }

    HWND const hwnd = s_RenderMgrWindow;
    s_ShuttingDown = true;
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
    s_ShuttingDown = false;
}

// Retail: 0x004246e0
HWND CreateGameWindow(const char* className, DisplaySettings const* display, const char* title)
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
        if (AdjustWindowRect(&rc, (DWORD)s_FramedWindowStyle, FALSE))
            width = rc.right - rc.left;
        height = rc.bottom - rc.top;
    }

    s_RenderMgrWindow = CreateWindowExA(0, className, title, (DWORD)s_FramedWindowStyle, x, y, width,
                                        height, nullptr, nullptr, instance, nullptr);
    return s_RenderMgrWindow;
}

// Retail: 0x00424870
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height)
{
    g_RenderSurfaceWidth = width;
    g_RenderSurfaceHeight = height;
    s_SurfaceFullscreen = fullscreen;
    s_BorderlessLaidOut = false;
    KillTimer(hwnd, CURSOR_CLIP_TIMER_ID);

    if (fullscreen)
    {
        // The window covers at least the desktop.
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

    SetWindowLongA(hwnd, GWL_STYLE, (LONG)s_FramedWindowStyle);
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
    ShowWindow(hwnd, s_ShuttingDown ? SW_HIDE : SW_SHOWNORMAL);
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
    return ClientAppIsActive() && s_BuffersReady && s_FrameBegun;
}

bool RenderMgrFrameReadyToDraw()
{
    return ClientAppDrawsFrames() && s_BuffersReady && s_FrameBegun;
}

namespace
{
    bool EnterFramedWindow(HWND hwnd)
    {
        int width = 0;
        int height = 0;
        RenderMgrGetResolutionSetting(&width, &height);
        RenderMode mode = g_Display;
        if (mode.Fullscreen == 0)
            FramedWindowSize(hwnd, &mode.Width, &mode.Height);
        mode.Fullscreen = 0;
        s_BorderlessWindow = false;
        bool switched = SetRenderModeWithFallback(hwnd, &mode);
        // Only after exclusive full screen does the desktop have its own resolution again.
        FramedWindowSize(hwnd, &mode.Width, &mode.Height);
        if (switched && (mode.Width != g_Display.Width || mode.Height != g_Display.Height))
            switched = SetRenderModeWithFallback(hwnd, &mode);
        CentreOnWorkArea(hwnd);
        if (g_Display.Width != width || g_Display.Height != height)
        {
            s_UnfitResolution = {width, height};
            s_SmallerWindow = {g_Display.Width, g_Display.Height};
        }
        return switched;
    }

    bool EnterBorderlessWindow(HWND hwnd)
    {
        const RenderMode old = g_Display;
        RenderMode mode = old;
        mode.Fullscreen = 0;
        s_BorderlessWindow = true;
        if (SetRenderModeWithFallback(hwnd, &mode))
        {
            // Exclusive full screen can have had another resolution than the desktop. The next
            // frame compares the window with the monitor.
            s_DisplayChanged = true;
            return true;
        }
        s_BorderlessWindow = false;
        LogDisplayFallback("the borderless window could not be created; the display mode stays");
        SetRenderModeWithFallback(hwnd, &old);
        return false;
    }

    bool EnterExclusiveFullscreen(HWND hwnd)
    {
        const RenderMode old = g_Display;
        const bool fromBorderless = s_BorderlessWindow;
        RenderMode mode = old;
        mode.Fullscreen = 1;
        ExclusiveSize(hwnd, &mode.Width, &mode.Height);
        // A window has the colour depth of the desktop; full screen needs one of its own.
        if (mode.ColorBpp <= 0)
            mode.ColorBpp = 32;
        s_BorderlessWindow = false;
        if (SetRenderModeWithFallback(hwnd, &mode) && g_Display.Fullscreen != 0)
            return true;
        LogDisplayFallback("exclusive full screen could not be set; the display mode stays");
        s_BorderlessWindow = fromBorderless;
        SetRenderModeWithFallback(hwnd, &old);
        return false;
    }
} // namespace

DisplayModeOptions RenderMgrGetModeOptions()
{
    return {g_Display.Fullscreen == 0 && !s_BorderlessWindow, s_BorderlessFullscreen};
}

DisplayModeOptions RenderMgrGetDefaultModeOptions()
{
    return {s_DisplayMode == DISPLAY_MODE_WINDOW, s_DisplayMode != DISPLAY_MODE_FULLSCREEN};
}

bool RenderMgrSetModeOptions(DisplayModeOptions const& options)
{
    if (DALib::g_Pipeline == nullptr || g_Display.Width == 0 || g_Display.Height == 0)
        return false;
    const DisplayModeOptions old = RenderMgrGetModeOptions();
    if (options.Windowed == old.Windowed && options.Borderless == old.Borderless)
        return true;

    HWND const hwnd = g_ClientGlobals.Window;
    bool switched = true;
    if (options.Windowed)
        switched = old.Windowed || EnterFramedWindow(hwnd);
    else if (options.Borderless)
        switched = EnterBorderlessWindow(hwnd);
    else
        switched = EnterExclusiveFullscreen(hwnd);
    if (!switched)
        return false;

    s_BorderlessFullscreen = options.Borderless;
    RenderMgrSetModeChoice(options);
    return true;
}

bool RenderMgrGetModeChoice(DisplayModeOptions* options)
{
    *options = s_ModeChoice;
    return s_ModeChosen;
}

void RenderMgrSetModeChoice(DisplayModeOptions const& options)
{
    s_ModeChoice = options;
    s_ModeChosen = true;
}

bool ToggleRenderFullscreen()
{
    DisplayModeOptions options = RenderMgrGetModeOptions();
    options.Windowed = !options.Windowed;
    return RenderMgrSetModeOptions(options);
}

// Without a current size only the window is laid out, without buffers.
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

// Retail: 0x00424dd0
bool SelectInitialRenderMode(HWND hwnd, const RenderMode* mode, char fullscreen)
{
    RenderMode local;
    local.ModeIndex = RENDER_MODE_SELECT_INDEX;
    local.RefreshRate = 60;
    local.StencilBpp = 0;
    local.Interval = 1;
    local.BufferCount = 2;
    local.SwapFlip = true;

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
        // Decomp-only: a widescreen monitor starts at its own resolution instead of a stretched 4:3
        // one.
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
    PresentHalf();
}

bool BeginClientRenderFrame()
{
    return TryBeginFrame();
}

void EndClientRenderFrame()
{
    EndSceneHalf();
    PresentHalf();
}

bool SelectStartRenderMode(HWND hwnd, RenderMode* mode)
{
    DisplayModeOptions options = s_ModeChosen ? s_ModeChoice : RenderMgrGetDefaultModeOptions();
    if (mode->Fullscreen == 0)
        options.Windowed = true;
    else if (mode->Fullscreen == 1)
        options = {false, false};
    s_BorderlessFullscreen = options.Borderless;
    s_ResolutionWidth = mode->Width;
    s_ResolutionHeight = mode->Height;

    const char* fallback = nullptr;
    if (!options.Windowed && options.Borderless)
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
    else if (options.Windowed)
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
    // This looks at the window itself, not at the activation messages: Windows can activate a
    // window without bringing it to the front, and it can drop the limit at any time.
    HWND const window = s_RenderMgrWindow;
    RECT rect;
    const bool hold = s_BorderlessLaidOut && !s_ShuttingDown && window != nullptr &&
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
    // Another program may have set its own limit by now.
    RECT current;
    if (GetClipCursor(&current) && EqualRect(&current, &s_ClipRect))
        ClipCursor(nullptr);
}

void RenderMgrNoteDisplayChange()
{
    if (s_BorderlessLaidOut)
        s_DisplayChanged = true;
}
