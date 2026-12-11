// The main window procedure with the activation and quit-dialog state it keeps, and the
// definitions of the display and client global objects.
//
// The globals are declared in Core/Globals.h, the window procedure and the activation tests in
// Core/RenderMgr.h; the window itself is created and laid out by Core/RenderMgr.cpp.
//
// Retail: freelancer.exe, Client\main.cpp (the window procedure), with the activation latch of
// Client\cmn\RenderMgr.cpp.

#include "Globals.h"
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

// Helpers local to this file.
namespace
{
    void ReleaseRenderDeviceForDeactivate()
    {
        // What the window procedure calls before handing the deactivation on to DefWindowProc.
        if (DALib::g_Pipeline == nullptr)
            return;
        DALib::g_Pipeline->DestroyGPUResources();
    }

    // Window procedure state.
    //
    // The WinMain loop's present gate: `if (s_PresentAllowed) TickClientFrame(dt);`.
    // WM_ACTIVATEAPP is its only writer.
    bool s_PresentAllowed = true;
    // "Application is active", latched by OnActivateApp.
    bool s_AppActive = true;
    // Decomp-only, for [Developer] run_when_inactive: frames are drawn while the application is
    // inactive. Set by OnActivateApp for a windowed single-player game with the switch on and
    // for every windowed game with [Display] draw_when_inactive; false otherwise.
    bool s_DrawsFramesWhileInactive = false;
    // [Display] draw_when_inactive of decomp_extended.ini: run_when_inactive for every windowed
    // game, single player and multiplayer.
    bool s_DrawWhenInactive = false;

    const DecompExtended::Key WINDOW_KEYS[] = {
        DecompExtended::Bool("Display", "draw_when_inactive", &s_DrawWhenInactive, false,
                           DecompExtended::SIDE_CLIENT,
                           "A game in a window keeps drawing while the window is inactive, in "
                           "single player and multiplayer; single player keeps its simulation "
                           "running as well. A full-screen game stops as before. freelancer.ini "
                           "[Developer] run_when_inactive does the same for single player only; "
                           "a multiplayer picture stops with it."),
    };

    DecompExtended::Registration s_WindowKeysRegistration(WINDOW_KEYS);
    // WinMain sets the first once InitializeEngine returns, and SC_CLOSE sets the second when it
    // arrives before that.
    bool s_QuitDialogReady = false;
    bool s_QuitDialogPending = false;

    bool IsSinglePlayerSession()
    {
        // COMMON.DLL's SinglePlayer — true by default.
        return SinglePlayer();
    }

    void OnActivateApp(bool active)
    {
        // The gate s_PresentAllowed stays true whenever the app is not a fullscreen
        // single-player session (there is nothing to release then). PresentWhenInactive is only
        // ever cleared in the original, so its branch never runs there; the decomp sets it from
        // freelancer.ini [Developer] run_when_inactive (LoadDeveloperSwitches). In the original
        // that branch keeps the frame loop running, but TryBeginFrame still draws no frame while
        // s_AppActive is clear.
        // [Display] draw_when_inactive acts like the switch for every windowed game.
        const bool fullscreen = g_Display.Fullscreen != 0;
        const bool keepRunning =
            !fullscreen && (g_Display.PresentWhenInactive != 0 || s_DrawWhenInactive);
        if (!IsSinglePlayerSession() || keepRunning)
            s_PresentAllowed = true;
        else
            s_PresentAllowed = active;
        // Decomp-only: under the same single-player condition the frames are drawn as well
        // (ClientAppDrawsFrames); with draw_when_inactive in multiplayer too.
        s_DrawsFramesWhileInactive = keepRunning && (s_DrawWhenInactive || IsSinglePlayerSession());

        // A fullscreen surface re-activated after it was inactive clears g_RenderPostCreate;
        // then s_AppActive latches the new state and MouseSetEnabled(active, w, h, hold)
        // takes or releases the mouse. Full screen and the borderless window hold the cursor
        // on the surface; the borderless window also confines the Windows cursor while it is
        // active. Its device stays as it is.
        if (g_RenderSurfaceFullscreen && !s_AppActive && active)
            g_RenderPostCreate = false;
        s_AppActive = active;
        MouseSetEnabled(active, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight, RenderMgrHoldsCursor());
        RenderMgrUpdateCursorClip();
    }

    bool OnSysCommandClose()
    {
        // An open NN_Error or NN_NetworkOperation swallows the close; otherwise
        // RequestClientQuitDialog raises NN_Exit.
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
    // Decomp-only: s_AppActive, or the run_when_inactive drawing (s_DrawsFramesWhileInactive).
    return s_AppActive || s_DrawsFramesWhileInactive;
}

void ClientNoteEngineReady()
{
    // Inlined in WinMain: the ready flag set, then a pending quit dialog raised.
    s_QuitDialogReady = true;
    if (s_QuitDialogPending)
    {
        s_QuitDialogPending = false;
        RequestClientQuitDialog();
    }
}

void RequestClientQuitDialog()
{
    // Raise the NN_Exit confirmation. Its confirm paths call DestroyWindow on the game window
    // themselves.
    NNExitOpen(false);
}

// Retail: 0x005b2570
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    // The IME gets first refusal on every message; a true return means it consumed it, and the
    // LRESULT comes back through the out parameter. The IME's WndProc gets the global window
    // handle (g_ClientGlobals.Window) rather than the hwnd this was called with, as in the original.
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
    // The borderless window's cursor confinement follows the foreground and minimised state
    // (RenderMgrUpdateCursorClip); the timer checks it again while no frame is drawn.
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
        // g_RenderPostCreate set means "the engine owns the surface, do not let GDI erase it".
        if (g_RenderPostCreate)
            return 1;
        break;
    // Retail has no WM_PAINT case: it goes to DefWindowProcA.
    case WM_ACTIVATEAPP:
        OnActivateApp(wparam == 1);
        if (!s_AppActive && g_Display.Fullscreen != 0)
        {
            // Release the device while minimised.
            ReleaseRenderDeviceForDeactivate();
        }
        break;
    case WM_NCHITTEST:
        // A fullscreen window claims every pixel as client area.
        if (g_Display.Fullscreen != 0)
            return HTCLIENT;
        break;
    case WM_SYSKEYUP:
        // Swallowed so Alt releases never reach DefWindowProc's menu handling.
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
        // Taken by the mouse with [Mouse] touchpad_scrolling; otherwise DefWindowProcA.
        if (MouseOnWindowWheel(GET_WHEEL_DELTA_WPARAM(wparam)))
            return 0;
        break;
    case WM_MOUSEMOVE:
        // ClientInputOnMouseMove, then DefWindowProcA. The original has no WM_LBUTTONDOWN /
        // WM_LBUTTONUP case: buttons arrive through the DirectInput queue (MouseDispatchEvents)
        // and the Win3D handler.
        ClientInputOnMouseMove();
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DISPLAYCHANGE:
        // The borderless window follows a changed desktop resolution.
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
