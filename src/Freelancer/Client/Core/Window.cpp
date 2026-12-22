// The window procedure and what depends on the active window.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "Globals.h"
#include "EngineSettings.h"
#include "RenderMgr.h"
#include "IMEUI/IMEUI.h"
#include "Common/Mouse.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/Dialogs/NNExit.h"
#include "NeuroNet/Dialogs/NNNetworkOperation.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

DisplaySettings g_Display = {};
ClientGlobals g_ClientGlobals = {};

namespace
{
    void ReleaseRenderDeviceForDeactivate()
    {
        if (DALib::g_Pipeline == nullptr)
            return;
        DALib::g_Pipeline->DestroyGPUResources();
    }

    // WinMain runs a frame only while this is true.
    bool s_PresentAllowed = true;
    bool s_AppActive = true;
    bool s_DrawsFramesWhileInactive = false;
    bool s_DrawWhenInactive = false;

    const DecompExtended::Key WINDOW_KEYS[] = {
        DecompExtended::Bool("Display", "draw_when_inactive", &s_DrawWhenInactive, false,
                           DecompExtended::SIDE_CLIENT,
                           "Keep rendering while a windowed game is in "
                           "the background. Single player also keeps "
                           "simulating. Exclusive full screen still pauses. "
                           "The [Developer] run_when_inactive switch in "
                           "freelancer.ini affects single player only."),
    };

    DecompExtended::Registration s_WindowKeysRegistration(WINDOW_KEYS);
    // A close that comes during the start waits until the engine is ready.
    bool s_QuitDialogReady = false;
    bool s_QuitDialogPending = false;

    bool IsSinglePlayerSession()
    {
        return SinglePlayer();
    }

    // A single-player game waits while its window is not active, unless a setting says otherwise.
    void OnActivateApp(bool active)
    {
        const bool fullscreen = g_Display.Fullscreen != 0;
        const bool keepRunning =
            !fullscreen && (g_Display.PresentWhenInactive || s_DrawWhenInactive);
        if (!IsSinglePlayerSession() || keepRunning)
            s_PresentAllowed = true;
        else
            s_PresentAllowed = active;
        s_DrawsFramesWhileInactive = keepRunning && (s_DrawWhenInactive || IsSinglePlayerSession());

        // Only full screen locks the cursor in the window at all times.
        if (g_RenderSurfaceFullscreen && !s_AppActive && active)
            g_RenderPostCreate = false;
        s_AppActive = active;
        UpdateAudioFocus(active);
        MouseSetEnabled(active, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
        RenderMgrUpdateCursorClip();
    }

    bool OnSysCommandClose()
    {
        // Ignored while an error or a network message is open.
        if (!RenderMgrFrameReady())
            return false;
        if (CNNError::Find() != nullptr)
            return false;
        if (NNNetworkOperationIsOpen())
            return false;
        if (!s_QuitDialogReady)
        {
            s_QuitDialogPending = true;
            return true;
        }
        RequestClientQuitDialog();
        return true;
    }
} // namespace

bool ClientPresentAllowed()
{
    return s_PresentAllowed;
}

bool ClientAppIsActive()
{
    return s_AppActive;
}

bool ClientAppDrawsFrames()
{
    return s_AppActive || s_DrawsFramesWhileInactive;
}

void ClientNoteEngineReady()
{
    s_QuitDialogReady = true;
    if (s_QuitDialogPending)
    {
        s_QuitDialogPending = false;
        RequestClientQuitDialog();
    }
}

void RequestClientQuitDialog()
{
    // The dialog destroys the window when the player confirms.
    NNExitOpen(false);
}

// Retail: 0x005b2570
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    // The IME sees every message first.
    IMEFocus* const ime = IMEFocus::GetSingleton();
    if (ime != nullptr)
    {
        int handled = 0;
        if (ime->WndProc(g_ClientGlobals.Window, msg, wparam, lparam, &handled))
            return handled;
    }

    switch (msg)
    {
    case WM_SETFOCUS:
        ClientInputOnFocusGained();
        RenderMgrUpdateCursorClip();
        break;
    case WM_KILLFOCUS:
        ClientInputOnFocusLost();
        RenderMgrUpdateCursorClip();
        break;
    case WM_ACTIVATE:
    case WM_SIZE:
    case WM_MOVE:
        RenderMgrUpdateCursorClip();
        break;
    case WM_TIMER:
        if (wparam != CURSOR_CLIP_TIMER_ID)
            break;
        RenderMgrUpdateCursorClip();
        return 0;
    case WM_ERASEBKGND:
        // The renderer draws the whole surface.
        if (g_RenderPostCreate)
            return TRUE;
        break;
    case WM_ACTIVATEAPP:
        OnActivateApp(wparam == TRUE);
        if (!s_AppActive && g_Display.Fullscreen != 0)
        {
            ReleaseRenderDeviceForDeactivate();
        }
        break;
    case WM_NCHITTEST:
        if (g_Display.Fullscreen != 0)
            return HTCLIENT;
        break;
    case WM_SYSKEYUP:
        // Keeps Alt from opening the window menu.
        return 0;
    case WM_SYSCOMMAND:
        if (wparam == SC_CLOSE)
        {
            OnSysCommandClose();
            return 0;
        }
        if (wparam == SC_SCREENSAVE)
            return 0;
        break;
    case WM_MOUSEWHEEL:
        // With [Mouse] touchpad_scrolling.
        if (MouseOnWindowWheel(GET_WHEEL_DELTA_WPARAM(wparam)))
            return 0;
        break;
    case WM_MOUSEMOVE:
        // Mouse buttons arrive through DirectInput.
        ClientInputOnMouseMove();
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DISPLAYCHANGE:
        RenderMgrNoteDisplayChange();
        break;
    case WM_DESTROY:
        RenderMgrReleaseCursorClip();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wparam, lparam);
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}
