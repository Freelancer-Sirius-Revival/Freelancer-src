// The game window, the display modes and the start and end of a frame. ClientPresentAllowed,
// ClientAppIsActive, ClientAppDrawsFrames, ClientNoteEngineReady, RequestClientQuitDialog and the
// window procedure are in Window.cpp, the rest is in RenderMgr.cpp.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp and the WinMain window flags beside it.

#pragma once

#include <windows.h>

struct DisplaySettings;
struct RenderMode;
struct PipelineDisplayMode;

// The style of the framed window ([Display] window_frame of decomp_extended.ini).
extern int g_GameWindowedStyle;

HWND CreateGameWindow(const char* className, DisplaySettings const* display, const char* title);
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height);

extern HWND g_RenderMgrWindow;
extern unsigned g_RenderSurfaceWidth;   // the size that the interface is laid out for
extern unsigned g_RenderSurfaceHeight;
extern bool g_RenderSurfaceFullscreen;
extern bool g_RenderMgrShuttingDown;
extern float g_RenderGamma;             // the gamma option plus [Graphics] gamma_min
extern bool g_RenderDither;
// The mip filter of the first texture stage, a D3DTEXTUREFILTERTYPE ([Graphics]
// texture_mip_filter).
extern int g_RenderMipFilter;
// The buffers are usable. False makes the next frame create them again.
extern bool g_RenderPostCreate;
// The current frame could be started.
extern bool g_RenderFrameBegun;
// The x87 precision in bits: frames are drawn with the one that Direct3D leaves behind, everything
// else runs with the wanted one.
extern int g_FpuPrecisionWanted;
extern int g_FpuPrecisionFound;

// False when the device has no gamma control.
bool RenderMgrApplyGamma();
void ApplyGammaRampOption(float value);
void ApplyDitherControlOption(float value);
void ApplyMipFilterControlOption(float value);

// False for a palette mode.
bool ReadDisplayMode(unsigned int index, PipelineDisplayMode& mode);

bool StartupRenderPipeline();
// restoreWindowedMode also leaves full screen first; it is for errors and crashes.
void ShutdownRenderMgr(bool restoreWindowedMode);
// out gets the mode that the device really uses. mode and out can be the same object.
bool RenderMgrCreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* out);
// Tries a window at 32, 24 and 16 bits, then the current mode.
bool SetRenderModeWithFallback(HWND hwnd, const RenderMode* mode);

// Decomp-only: the options for the display mode.
struct DisplayModeOptions
{
    bool Windowed;      // the framed window, else full screen
    bool Borderless;    // full screen is the borderless window, else exclusive
};
DisplayModeOptions RenderMgrGetModeOptions();
// Those of [Display] mode.
DisplayModeOptions RenderMgrGetDefaultModeOptions();
// Changes the display mode at once. False when the old one had to stay.
bool RenderMgrSetModeOptions(DisplayModeOptions const& options);
// PerfOptions.ini keeps the choice of the player. Until there is one, RenderMgrGetModeChoice
// returns false and the game starts with [Display] mode.
bool RenderMgrGetModeChoice(DisplayModeOptions* options);
void RenderMgrSetModeChoice(DisplayModeOptions const& options);
// Alt+Enter: turns the option Windowed on or off.
bool ToggleRenderFullscreen();
// Tries up to three modes. Without a size in mode, they depend on the adapter.
bool SelectInitialRenderMode(HWND hwnd, const RenderMode* mode, char fullscreen);

// From this amount of video memory on, an adapter uses 32-bit modes.
constexpr int BYTES_TO_MB_SHIFT = 20;
constexpr unsigned long MIN_32_BIT_VIDEO_MEMORY_MB = 17;

// Decomp-only: a value for Fullscreen of SelectStartRenderMode when the command line does not name
// a mode.
const unsigned char FULLSCREEN_FROM_DISPLAY_MODE_KEY = 0xff;
// The first display mode. mode->Fullscreen is 0 for the framed window, 1 for full screen or
// FULLSCREEN_FROM_DISPLAY_MODE_KEY for the choice of the player or [Display] mode. When a mode
// fails, the borderless window falls back to the framed window and that to full screen.
// mode->Fullscreen gets the last mode tried. False when none works.
bool SelectStartRenderMode(HWND hwnd, RenderMode* mode);
// A window without a frame covers the whole monitor of [Graphics] adapter.
bool RenderMgrIsBorderless();
// The resolution that the options show. It differs from the surface size only in the borderless
// window.
void RenderMgrGetResolutionSetting(int* width, int* height);
// Keeps the Windows cursor inside the borderless window as long as the game's cursor is. Call it
// whenever the focus, the layout or the frame changes.
void RenderMgrUpdateCursorClip();
// The timer checks the cursor again while no frame is drawn.
const UINT_PTR CURSOR_CLIP_TIMER_ID = 0x4442;
void RenderMgrReleaseCursorClip();
// The next frame lays the borderless window out again when the size of its monitor has changed.
void RenderMgrNoteDisplayChange();
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

// False while a single-player game waits because its window is not active.
bool ClientPresentAllowed();
bool ClientAppIsActive();
// Also true for a game that draws in an inactive window ([Developer] run_when_inactive, [Display]
// draw_when_inactive).
bool ClientAppDrawsFrames();
bool RenderMgrFrameReady();
bool RenderMgrFrameReadyToDraw();
// A close that came during the start raises the quit dialog now.
void ClientNoteEngineReady();
void RequestClientQuitDialog();

// Starts a frame. False when nothing can be drawn; then do not end it.
bool BeginClientRenderFrame();
// Ends the frame and shows it.
void EndClientRenderFrame();

// The two halves of EndClientRenderFrame.
void EndClientRenderScene();
void PresentClientRenderFrame();
