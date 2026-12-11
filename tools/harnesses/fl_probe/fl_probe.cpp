// fl_probe.cpp -- In-game DACOM [Libraries] probe DLL for automated rendering,
// wireframe toggling, in-process virtual mouse/keyboard input, PNG screenshot
// capture, Media Foundation MP4 video capture, a game-event trace of Content.dll's
// Server.dll calls, JSONL logging, and clean exit.
//
// Built as a 32-bit x86 DLL matching Freelancer's DACOM/IRenderPipeline/DirectInput8
// ABI without depending on src/ headers or modifying any game binaries.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <d3d9.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <objbase.h>
#include <wincodec.h>
#pragma warning(push)
#pragma warning(disable : 4091)
#include <dbghelp.h>
#include <intrin.h>
#include <iphlpapi.h>
#include <psapi.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "null_d3d9.h"

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

// ---------------------------------------------------------------------------
// Minimal DACOM & IRenderPipeline ABI definitions (32-bit x86 __stdcall)
// ---------------------------------------------------------------------------

using Genresult = long;
constexpr Genresult kGrOk = 0;
constexpr Genresult kGrInterfaceUnsupported = static_cast<Genresult>(0xFFFFFFFD);

struct IDAComponent {
    virtual Genresult __stdcall QueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long __stdcall AddRef() = 0;
    virtual unsigned long __stdcall Release() = 0;
};

struct Aggdesc {
    unsigned long Size;
    const char* InterfaceName;
};

struct IComponentFactory : IDAComponent {
    virtual Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) = 0;
};

using ComponentEnumCallback = int(__cdecl*)(IDAComponent* factory, const char* name, void* priority,
                                          void* context);

struct ICOManager : IDAComponent {
    virtual Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) = 0;
    virtual Genresult __stdcall RegisterComponent(IDAComponent* factory, const char* name,
                                                  void* priority) = 0;
    virtual Genresult __stdcall UnregisterComponent(IDAComponent* factory, const char* name) = 0;
    virtual Genresult __stdcall EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult __stdcall AddLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall RemoveLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall Shutdown() = 0;
    virtual Genresult __stdcall SetINIConfig(const char* iniPath, unsigned int flags) = 0;
};

using DacomAcquireFn = ICOManager*(__cdecl*)();

// Matches RP9::LockBuffer 5-dword out buffer (Width, Height, Pitch, Bits, PixelFormatID).
struct RpLockData {
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint8_t* bits;
    uint32_t pfId;
};
static_assert(sizeof(RpLockData) == 20, "RpLockData must be 20 bytes");

// Matches RenderMode (0x28 bytes).
struct RenderModeBlob {
    int modeIndex;
    int refreshRate;
    int width;
    int height;
    int colorBpp;
    int depthBpp;
    int stencilBpp;
    int interval;
    int bufferCount;
    unsigned char swapFlip;
    unsigned char fullscreen;
    unsigned char pad[2];
};
static_assert(sizeof(RenderModeBlob) == 0x28, "RenderModeBlob must be 0x28 bytes");

// Matches Render::Transform (12 floats: 3x3 row-major rotation + translation).
struct RpTransform12 {
    float e[3][3];
    float tx;
    float ty;
    float tz;
};
static_assert(sizeof(RpTransform12) == 48, "RpTransform12 must be 48 bytes");

// Verified 0-based IRenderPipeline vtable slot indices (src/include/Render/IRenderPipeline.h).
constexpr size_t kSlotGetPipelineState = 6;
constexpr size_t kSlotCreateBuffers = 12;
constexpr size_t kSlotDestroyGpuResources = 14;
constexpr size_t kSlotClearBuffers = 15;
constexpr size_t kSlotSwapBuffers = 16;
constexpr size_t kSlotLockBuffer = 17;
constexpr size_t kSlotUnlockBuffer = 18;
constexpr size_t kSlotSetViewportRect = 21;
constexpr size_t kSlotGetViewportRect = 22;
constexpr size_t kSlotSetDepthRange = 23;
constexpr size_t kSlotGetDepthRange = 24;
constexpr size_t kSlotSetWorld = 27;
constexpr size_t kSlotGetWorld = 28;
constexpr size_t kSlotSetView = 29;
constexpr size_t kSlotGetView = 30;
constexpr size_t kSlotSetModelview = 31;
constexpr size_t kSlotSetProjection = 33;
constexpr size_t kSlotGetProjection = 34;
constexpr size_t kSlotSetLookat = 35;
constexpr size_t kSlotSetOrtho = 36;
constexpr size_t kSlotSetPerspective = 37;
constexpr size_t kSlotDestroyTexture = 46;
constexpr size_t kSlotGetTextureFormat = 50;
constexpr size_t kSlotGetTextureDim = 51;
constexpr size_t kSlotSetRenderTarget = 55;
constexpr size_t kSlotBeginScene = 57;
constexpr size_t kSlotEndScene = 58;
constexpr size_t kSlotResetRenderStates = 59;
constexpr size_t kSlotSetRenderState = 60;
constexpr size_t kSlotGetRenderState = 61;
constexpr size_t kSlotSetTextureStageState = 62;
constexpr size_t kSlotGetTextureStageState = 63;
constexpr size_t kSlotSetTextureStageTexture = 66;
constexpr size_t kSlotGetTextureStageTexture = 67;
constexpr size_t kSlotDrawPrimitive = 69;
constexpr size_t kSlotDrawIndexedPrimitiveUp = 70;
constexpr size_t kSlotDrawPrimitiveVB = 71;
constexpr size_t kSlotDrawIndexedPrimitiveVB = 72;
constexpr size_t kSlotSetWorldN = 76;

// Verified 0-based secondary interface vtable slot indices.
constexpr size_t kRpDrawSlotDrawIndexedPrimitive = 3;
constexpr size_t kRpVbSlotCreateVB = 3;
constexpr size_t kRpVbSlotDestroyVB = 4;
constexpr size_t kRpVbSlotCopyVertices = 6;
constexpr size_t kRpVbSlotSelectVB = 10;
constexpr size_t kRpVbSlotGetVBInfo = 11;

constexpr unsigned int kD3dRsFillMode = 8;
constexpr int kD3dFillWireframe = 2;
constexpr int kD3dFillSolid = 3;

using FnGetPipelineState = Genresult(__stdcall*)(void* self, int id, int* out);
using FnCreateBuffers = Genresult(__stdcall*)(void* self, HWND hwnd, const RenderModeBlob* mode,
                                              RenderModeBlob* outMode);
using FnDestroyGpuResources = Genresult(__stdcall*)(void* self);
using FnClearBuffers = Genresult(__stdcall*)(void* self, unsigned long flags, const void* rects);
using FnSwapBuffers = Genresult(__stdcall*)(void* self);
using FnLockBuffer = Genresult(__stdcall*)(void* self, void* outData);
using FnUnlockBuffer = Genresult(__stdcall*)(void* self);
using FnSetViewportRect = Genresult(__stdcall*)(void* self, int x, int y, int w, int h);
using FnGetViewportRect = Genresult(__stdcall*)(void* self, int* outX, int* outY, int* outW,
                                                int* outH);
using FnSetDepthRange = Genresult(__stdcall*)(void* self, float minZ, float maxZ);
using FnGetDepthRange = Genresult(__stdcall*)(void* self, float* outMinZ, float* outMaxZ);
using FnSetWorld = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnGetWorld = Genresult(__stdcall*)(void* self, RpTransform12* out12);
using FnSetView = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnGetView = Genresult(__stdcall*)(void* self, RpTransform12* out12);
using FnSetModelview = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnSetProjection = Genresult(__stdcall*)(void* self, const float* m16);
using FnGetProjection = Genresult(__stdcall*)(void* self, float* out16);
using FnSetLookat = Genresult(__stdcall*)(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                          float atY, float atZ, float upX, float upY, float upZ);
using FnSetOrtho = Genresult(__stdcall*)(void* self, float left, float right, float bottom,
                                         float top, float nearPlane, float farPlane);
using FnSetPerspective = Genresult(__stdcall*)(void* self, float fovDeg, float aspect,
                                               float nearPlane, float farPlane);
using FnDestroyTexture = Genresult(__stdcall*)(void* self, void* handle);
using FnGetTextureFormat = Genresult(__stdcall*)(void* self, void* handle, int* outFormat);
using FnGetTextureDim = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outW,
                                             unsigned int* outH, int* outLevels);
using FnSetRenderTarget = Genresult(__stdcall*)(void* self, void* handle, void* unusedA,
                                                void* unusedB);
using FnBeginScene = Genresult(__stdcall*)(void* self);
using FnEndScene = Genresult(__stdcall*)(void* self);
using FnResetRenderStates = Genresult(__stdcall*)(void* self);
using FnSetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int value);
using FnGetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int* out);
using FnSetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int value);
using FnGetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int* out);
using FnSetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, void* handle);
using FnGetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, void** outHandle);
using FnDrawPrimitive = Genresult(__stdcall*)(void* self, unsigned long prim, unsigned int fvf,
                                              const void* verts, unsigned int count, void* unused);
using FnDrawIndexedPrimitiveUp = Genresult(__stdcall*)(void* self, unsigned long prim,
                                                       unsigned int fvf, const void* verts,
                                                       unsigned int vertCount, const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused);
using FnDrawPrimitiveVB = Genresult(__stdcall*)(void* self, unsigned long prim, void* vb,
                                                unsigned int startVertex, unsigned int count,
                                                void* unused);
using FnDrawIndexedPrimitiveVB = Genresult(__stdcall*)(void* self, unsigned long prim, void* vb,
                                                       unsigned int baseVertex,
                                                       unsigned int numVerts, const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused);
using FnSetWorldN = Genresult(__stdcall*)(void* self, int worldIndex, const RpTransform12* m12);

using FnRpDraw_DrawIndexedPrimitive = Genresult(__stdcall*)(void* self, unsigned long prim,
                                                             unsigned int minIndex,
                                                             unsigned int numVertices,
                                                             unsigned int startIndex,
                                                             unsigned int count);
using FnRpVb_CreateVB = Genresult(__stdcall*)(void* self, unsigned int fvf, unsigned int count,
                                              unsigned int** out, unsigned int flags);
using FnRpVb_DestroyVB = Genresult(__stdcall*)(void* self, void** handle);
using FnRpVb_CopyVertices = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outOffset,
                                                  const void* srcData, unsigned int startVertex,
                                                  unsigned int count);
using FnRpVb_SelectVB = Genresult(__stdcall*)(void* self, void* handle);
using FnRpVb_GetVBInfo = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outFvf,
                                               unsigned int* outCount);

// ---------------------------------------------------------------------------
// Scenario model & INI parser
// ---------------------------------------------------------------------------

enum class StepAction {
    Wait,
    FillMode,
    Screenshot,
    FrameDissect,
    VideoStart,
    VideoStop,
    KeyDown,
    KeyUp,
    KeyTap,
    MouseDown,
    MouseUp,
    MouseClick,
    MouseMove,
    WaitEvent,
    DumpControls,
    WaitControl,
    TypeText,
    WaitState,
    Scene,  // camera, marker, annotate, pop_sphere (RunSceneStep)
    Quit
};

enum class CoordMode {
    Auto,
    Normalized,
    Pixel
};

enum class MoveCurve {
    Smoothstep,
    Linear
};

struct KeyCombo {
    int modifiers = 0;  // bit 0: shift, bit 1: ctrl, bit 2: alt
    int vk = 0;
};

struct ProbeStep {
    int order = 0;
    StepAction action = StepAction::Wait;
    int minSceneFrames = 0;
    int frames = 0;
    int sceneFrames = 0;
    double seconds = 0.0;
    int fillMode = kD3dFillSolid;
    std::string fillModeName = "solid";
    std::string path;

    // Video capture parameters (0 = inherit [probe] defaults)
    uint32_t videoWidth = 0;
    uint32_t videoHeight = 0;
    uint32_t videoFps = 0;
    uint32_t videoBitrate = 0;

    // frame_dissect parameters
    uint32_t thumbWidth = 384;
    uint32_t thumbHeight = 216;
    int thumbQuality = 60;
    bool assemblyVideo = true;

    // Virtual input parameters
    std::string keySpec;
    std::vector<KeyCombo> keys;
    int mouseButton = 0;  // 0=left, 1=right, 2=middle
    bool hasFrom = false;
    double fromX = 0.5;
    double fromY = 0.5;
    bool hasTo = false;
    double toX = 0.5;
    double toY = 0.5;
    CoordMode coordMode = CoordMode::Auto;
    MoveCurve curve = MoveCurve::Smoothstep;

    // type_text: the characters and the frames from one character to the next
    std::string text;
    int charFrames = 2;

    // wait_event parameters: the game-event counter name, the count to reach, the time limit
    // (also the limit of mouse_click with a selector and of wait_control; default 30 s there)
    std::string eventName;
    int eventCount = 1;
    double timeout = 60.0;
    bool hasTimeout = false;
    // on_timeout = continue (wait_event, wait_state): the time limit ends the step without a
    // failure, for a wait that also checks that nothing comes within the time (the step ends
    // early when the event does come).
    bool timeoutContinues = false;

    // wait_control: wait for the selected control to be there (state = present) or gone
    // (absent); after a timeout, go back to step retry_from (if set) at most `retries` times.
    bool expectAbsent = false;
    int retryFrom = -1;
    int retries = 5;
    // wait_control on a table (CUIFastTable): present only once it holds at least min_rows
    // selectable rows below its header.
    int minRows = 0;
    // mouse_click with a selector: the press waits until the control's screen point is the same
    // at two lookups in a row and no animation runs (settle = true, default).
    bool settle = true;

    // wait_state: every given condition must hold. animation = none: no letterboxed script
    // sequence, no room camera move and no main menu animation. hud_pick = free: the space HUD takes picks and clicks
    // (HUDIsMousePickBlocked false). target = set / none: the player's ship has a selected target
    // or none (IObjInspect::GetTarget). The player's ship: speed_below / speed_above in m/s, near =
    // x, y, z, radius, moved = metres from where the ship was when the step started (in a
    // multiplayer client the ship object's position, the speed from its change between frames).
    bool waitNoAnimation = false;
    bool waitHudPickFree = false;
    int waitTarget = -1;  // 1 set, 0 none, -1 not checked
    // npc_comm = unmuted: no NPC ship traced by trace_npc_comm has its comm muted (a directive
    // mutes it for a while).
    bool waitNpcUnmuted = false;
    double speedBelow = -1.0;
    double speedAbove = -1.0;
    bool hasNear = false;
    double nearPoint[4] = {};
    double moved = -1.0;
    // effects = <type> >= <n>, ...: at least n live effects of the type (a name, EFT_ prefix
    // optional, a trailing * for a prefix, several names joined by |) have their centre on the
    // screen (EvaluateEffectConditions).
    std::string waitEffects;

    // Control selector of mouse_click (and the grid of dump_controls): the target is found by
    // the game's own pick (Win3DPick) on a grid of cursor positions.
    bool hasSelector = false;
    std::string controlName;    // Win3D name of the picked object
    std::string controlClass;   // its class (RTTI name without decoration)
    std::string controlParent;  // the Win3D name of one of its ancestors
    bool hasControlData = false;
    long long controlData = 0;  // CWinControl user data (the nav bar tabs: tooltip ids)
    int grid = 16;            // grid spacing in pixels
    double region[4] = {0.0, 0.0, 1.0, 1.0};  // swept area, normalized x0, y0, x1, y1

    // info = <text>: the step's line in the run overlay.
    std::string info;

    // The scene actions (camera, marker, annotate, pop_sphere) and every key of the step in file
    // order, read by RunSceneStep and the screenshot's `annotate`.
    std::string sceneAction;
    std::vector<std::pair<std::string, std::string>> rawKeys;
};

struct ProbeConfig {
    bool valid = false;
    bool virtualInput = false;
    bool virtualInputExplicit = false;
    double maxSeconds = 45.0;
    uint32_t videoWidth = 960;
    uint32_t videoHeight = 540;
    uint32_t videoFps = 30;
    uint32_t videoBitrate = 2500000;
    double tracePositionsSec = 0.0;  // 0 = off
    // trace_npc_comm = <m_CommMuted offset>, <m_CommLinesLeft offset> of CContentNpcShip in the
    // staged Content.dll build; 0 = off.
    uint32_t npcCommMutedOffset = 0;
    uint32_t npcCommLinesOffset = 0;
    // trace_npc_comm = pdb: both offsets come from the staged Content.pdb.
    bool npcCommOffsetsFromPdb = false;
    // virtual_clock = <steps per second>: the game's clocks advance 1 / steps per SwapBuffers
    // (more for a late frame with realtime pace); 0 = the real clocks.
    double virtualClockFps = 0.0;
    // virtual_clock_pace = realtime (game time follows real time: no frame shorter than a step,
    // a late frame advances the clock by the time it took; StepVirtualClock) or none (as fast as
    // the game runs).
    bool virtualClockPaced = true;
    // render_device = auto (the device the session offers) or null (the null device of
    // null_d3d9.h even on a display: nothing drawn, no compositor holding Present back).
    bool forceNullDevice = false;
    // control_lookup = fast (registry lookup, spiral, scans) or full (every point of the step's
    // grid).
    bool controlLookupFast = true;
    // on_failure = quit (a failed step ends the scenario) or continue (the step is skipped and
    // the next step runs).
    bool quitOnFailure = true;
    // seed = <n>: the value srand gets in freelancer.exe and Server.dll; seed = off keeps the
    // game's own. Default with the virtual clock: 1.
    bool seedFixed = false;
    bool seedExplicit = false;
    unsigned int seed = 1;
    // trace = true: the gameplay trace file (FL_PROBE_TRACE); trace_interval in game seconds
    // between `state` samples, trace_radius in metres around the player (negative: every ship
    // of the system).
    bool trace = false;
    double traceInterval = 1.0;
    double traceRadius = 10000.0;
    // fault_log = true: a vectored exception handler logs fatal exceptions (heap corruption,
    // access violation, ...) with the stack, symbols from the staged PDBs.
    bool faultLog = false;
    // heap_check = <frames>: HeapValidate on every heap of the process every that many frames
    // and at the quit step; 0 = off.
    int heapCheckFrames = 0;
    // input_isolation = true (default): only the probe's input reaches the game (window
    // messages, key state, cursor and DirectInput mouse are virtual; real input messages are
    // dropped) and the game window is shown and kept without activation.
    bool inputIsolation = true;
    // quit_grace = <seconds>: real time after the quit until the probe ends the process itself
    // (the logs written), when the game has not ended by then (a prompt's modal loop can take the
    // WM_QUIT).
    double quitGraceSec = 5.0;
    // skip_animations = true: a skippable letterboxed script sequence (launch, landing, room
    // entry) is skipped with one Escape press as soon as it plays.
    bool skipAnimations = false;
    // run_permission_wait = false: the server role skips WaitForServerRunPermission and the client
    // role RemoteServer.dll's WaitForClientRunPermission, so neither process waits for the other's
    // frame (the run-permission events are shared by every game process of the session).
    bool runPermissionWait = true;
    // server_busy_ms = <ms>: the server role busy-waits that long at the end of every other
    // server frame (in ServerTick), so the next frame's elapsed time exceeds the frame period,
    // that frame does not sleep, and the one after it is short; 0 = off.
    double serverBusyMs = 0.0;
    // missile_test = <launches>: the server role fires that many lock-on missiles from the first
    // player's ship and traces their guidance (MissileTestTick); 0 = off. missile_trace = true
    // traces the guidance of every missile without firing any.
    int missileTestLaunches = 0;
    bool missileTrace = false;
    double missileTestRange = 700.0;      // metres from the ship to the target crate
    double missileTestAngle = 30.0;       // degrees right of the ship's nose
    double missileTestTargetSpeed = 0.0;  // m/s of the crate, at right angles to the line of sight
    double missileTestMaxTurn = 2.90333;
    // light_count = true: a `light_count` line every second with the most lights on at a draw.
    bool lightCount = false;  // rad/s: the missile's max_angular_velocity (missile01_mark01)
    double missileTestInterval = 16.0;    // real seconds between launches
    double missileTestDelay = 15.0;       // real seconds from the launch into space to the first
    std::string missileTestLoadout = "MP_ge_fighter";
    std::string missileTestHardpoint = "HpWeapon02";
    std::string missileTestLauncher = "missile01_mark01";
    std::string missileTestAmmo = "missile01_mark01_ammo";
    int missileTestAmmoCount = 60;
    // random_population = false: the process that runs the server keeps Content.dll's population
    // switch off (KeepRandomPopulationOff). player_invulnerable = true: every new ship of player 1
    // is made invulnerable (KeepPlayerInvulnerable).
    bool randomPopulationOff = false;
    bool playerInvulnerable = false;
    // solar_spawn = true: the server role (or single player) spawns a solar in front of the first
    // player's ship as a random mission does (SolarSpawnTick). projectile_count = true (implied by
    // solar_spawn): every role counts the beams it creates per owner (CBeam Init hook).
    // mp_connect_loopback = true: the client's DirectPlay connect goes to 127.0.0.1 whatever host
    // the server list gave (HookClientConnect); the server's answer to the enumeration names its
    // own address.
    bool mpConnectLoopback = false;
    // log_present = true: `present_params` at every device creation and reset (D3D9 display).
    bool logPresent = false;
    // log_hover = true: `hover` at every change of the interface object under the cursor.
    bool logHover = false;
    // log_throttle = true: `ship_throttle` at every change; log_window = true: `window_state`
    // and `fps` (ThrottleLogTick, WindowLogTick).
    bool logThrottle = false;
    bool logWindow = false;
    // ship_position_log = <ms>: `ship_pos` trace lines with the player ship's position every
    // that many real milliseconds, stamped with the wall clock (ShipPositionLogTick).
    int shipPositionLogMs = 0;
    // server_objects = true: the server writes the position of every ship into shared memory
    // each tick (ServerObjectsTick), which the client's markers and places read.
    bool serverObjects = false;
    // hold_updates = <s> (client): an UPDATEOBJECT is dropped unless the last one sent is at
    // least that old (HookDpClientSend).
    double holdUpdatesSeconds = 0.0;
    // receive_delay_ms = <ms> (client): every received DirectPlay message reaches the game that
    // much later, in order (HookDpnMessageHandler, ReceiveDelayThread).
    int receiveDelayMs = 0;
    // server_window_capture = <s>: FLServer's window and status bar every that many real
    // seconds (ServerWindowWatchThread).
    double serverWindowCaptureSeconds = 0.0;
    bool solarSpawn = false;
    bool projectileCount = false;
    std::string solarSpawnArch = "wplatform";
    std::string solarSpawnLoadout = "weapon_platform_li_01";
    std::string solarSpawnNickname = "probe_wplatform_01";
    std::string solarSpawnFaction = "fc_x_grp";
    int solarSpawnHitPts = 1600;
    double solarSpawnDistance = 500.0;      // metres in front of the ship
    double solarSpawnSide = 0.0;            // metres along the ship's x axis
    double solarSpawnSpeed = 5.0;           // the ship's speed below which the solar comes
    double solarSpawnWait = 20.0;           // real seconds after the launch at the latest
    double solarSpawnSeconds = 30.0;        // real seconds from the spawn to solar_test_done
    double solarSpawnAttitude = -1.0;       // the solar's attitude towards the player
    // watch_object = <label>, <object> (repeatable; server role and single player): the hull
    // and position of an object, logged as `watch` at every change (WatchObjectsTick). <object>
    // is `player` (the first player's ship), `id:<nickname>` or a number.
    struct WatchObject {
        std::string label;
        std::string object;
    };
    std::vector<WatchObject> watchObjects;
    // group_feeling = <label>, <group>, <group> (repeatable; needs trace): the feeling of the first
    // reputation group towards the second, logged when the player first enters a base or space.
    struct GroupFeeling {
        std::string label;
        std::string from;
        std::string to;
    };
    std::vector<GroupFeeling> groupFeelings;
    // read_value = <label>, <module>, <symbol>, <type> (repeatable): a global read from the
    // module's PDB address every frame (ReadValuesTick).
    struct ReadValue {
        std::string label;
        std::string module;
        std::string symbol;
        std::string type;
    };
    std::vector<ReadValue> readValues;
    // The run overlay: title, purpose (repeatable), on or off, drawn into captures or not, its
    // place (auto, right, inside) and the server events it counts in a multiplayer client.
    std::string title;
    std::vector<std::string> purposeLines;
    // The comment lines above the first section, joined: the overlay's purpose when the scenario
    // has no purpose key (its first sentence).
    std::string headerText;
    bool overlay = true;
    bool overlayInCapture = false;
    std::string overlayPosition = "auto";
    std::vector<std::string> overlayServerEvents = {"entered_base", "launched", "docked", "despawn"};
    std::vector<ProbeStep> steps;
};

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string ToLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string StripInlineComment(const std::string& s) {
    const size_t pos = s.find(';');
    if (pos == std::string::npos) {
        return s;
    }
    return s.substr(0, pos);
}

// The path without the extension of its file name; a dot in a folder name is not an extension.
std::string PathWithoutExtension(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of("\\/");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return path;
    }
    return path.substr(0, dot);
}

bool IsAbsolutePath(const std::string& p) {
    if (p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':') {
        return true;
    }
    if (p.size() >= 2 && ((p[0] == '\\' && p[1] == '\\') || (p[0] == '/' && p[1] == '/'))) {
        return true;
    }
    return !p.empty() && (p[0] == '\\' || p[0] == '/');
}

bool ParseBool(const std::string& val, bool fallback = false) {
    const std::string v = ToLower(Trim(val));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

int ParseMouseButtonName(const std::string& val) {
    const std::string v = ToLower(Trim(val));
    if (v == "right" || v == "rmb" || v == "button1" || v == "1") {
        return 1;
    }
    if (v == "middle" || v == "mmb" || v == "button2" || v == "2") {
        return 2;
    }
    return 0;  // left / lmb / button0 / 0
}

bool ParseCoordPair(const std::string& raw, double& outX, double& outY, bool& outHasDecimal) {
    const size_t comma = raw.find(',');
    if (comma == std::string::npos) {
        return false;
    }
    const std::string sx = Trim(raw.substr(0, comma));
    const std::string sy = Trim(raw.substr(comma + 1));
    if (sx.empty() || sy.empty()) {
        return false;
    }
    char* ex = nullptr;
    char* ey = nullptr;
    const double vx = std::strtod(sx.c_str(), &ex);
    const double vy = std::strtod(sy.c_str(), &ey);
    if (ex == sx.c_str() || ey == sy.c_str()) {
        return false;
    }
    outHasDecimal = (sx.find('.') != std::string::npos) || (sy.find('.') != std::string::npos);
    outX = vx;
    outY = vy;
    return true;
}

int ParseSingleVirtualKey(const std::string& rawTok) {
    const std::string tok = ToLower(Trim(rawTok));
    if (tok.empty()) {
        return 0;
    }
    if (tok.size() == 1) {
        const unsigned char ch = static_cast<unsigned char>(tok[0]);
        if (ch >= 'a' && ch <= 'z') {
            return 'A' + (ch - 'a');
        }
        if (ch >= '0' && ch <= '9') {
            return ch;
        }
    }
    if (tok == "space" || tok == "spacebar") return VK_SPACE;
    if (tok == "tab") return VK_TAB;
    if (tok == "enter" || tok == "return") return VK_RETURN;
    if (tok == "esc" || tok == "escape") return VK_ESCAPE;
    if (tok == "back" || tok == "backspace") return VK_BACK;
    if (tok == "shift") return VK_SHIFT;
    if (tok == "lshift") return VK_LSHIFT;
    if (tok == "rshift") return VK_RSHIFT;
    if (tok == "ctrl" || tok == "control") return VK_CONTROL;
    if (tok == "lctrl" || tok == "lcontrol") return VK_LCONTROL;
    if (tok == "rctrl" || tok == "rcontrol") return VK_RCONTROL;
    if (tok == "alt" || tok == "menu") return VK_MENU;
    if (tok == "lalt") return VK_LMENU;
    if (tok == "ralt") return VK_RMENU;
    if (tok == "up") return VK_UP;
    if (tok == "down") return VK_DOWN;
    if (tok == "left") return VK_LEFT;
    if (tok == "right") return VK_RIGHT;
    if (tok == "home") return VK_HOME;
    if (tok == "end") return VK_END;
    if (tok == "pageup" || tok == "pgup" || tok == "prior") return VK_PRIOR;
    if (tok == "pagedown" || tok == "pgdn" || tok == "next") return VK_NEXT;
    if (tok == "insert" || tok == "ins") return VK_INSERT;
    if (tok == "delete" || tok == "del") return VK_DELETE;
    if (tok == "pause") return VK_PAUSE;
    if (tok == "printscreen" || tok == "snapshot" || tok == "prtsc") return VK_SNAPSHOT;
    if (tok == "apostrophe" || tok == "quote") return VK_OEM_7;
    if (tok[0] == 'f' && tok.size() <= 3) {
        const int fnum = std::atoi(tok.c_str() + 1);
        if (fnum >= 1 && fnum <= 12) {
            return VK_F1 + (fnum - 1);
        }
    }
    if (tok.rfind("vk_", 0) == 0) {
        const long v = std::strtol(tok.c_str() + 3, nullptr, 0);
        if (v > 0 && v < 256) return static_cast<int>(v);
    }
    if (tok.rfind("0x", 0) == 0 || std::isdigit(static_cast<unsigned char>(tok[0]))) {
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 0);
        if (end != tok.c_str() && *end == '\0' && v > 0 && v < 256) {
            return static_cast<int>(v);
        }
    }
    return 0;
}

std::vector<KeyCombo> ParseKeySpecList(const std::string& raw) {
    std::vector<KeyCombo> result;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t comma = raw.find(',', start);
        if (comma == std::string::npos) {
            comma = raw.size();
        }
        std::string item = Trim(raw.substr(start, comma - start));
        if (!item.empty()) {
            KeyCombo combo;
            size_t pstart = 0;
            while (pstart <= item.size()) {
                size_t plus = item.find('+', pstart);
                if (plus == std::string::npos) {
                    plus = item.size();
                }
                const std::string part = ToLower(Trim(item.substr(pstart, plus - pstart)));
                if (plus < item.size()) {
                    if (part == "shift") combo.modifiers |= 1;
                    else if (part == "ctrl" || part == "control") combo.modifiers |= 2;
                    else if (part == "alt" || part == "menu") combo.modifiers |= 4;
                } else {
                    combo.vk = ParseSingleVirtualKey(part);
                }
                pstart = plus + 1;
            }
            if (combo.vk != 0) {
                result.push_back(combo);
            }
        }
        start = comma + 1;
    }
    return result;
}

std::string GetExeDir() {
    char buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return ".";
    }
    std::string full(buf, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? "." : full.substr(0, slash);
}

std::string GetEnvString(const char* name) {
    DWORD needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed == 0) {
        return "";
    }
    std::string out(needed, '\0');
    DWORD written = GetEnvironmentVariableA(name, &out[0], needed);
    if (written == 0) {
        return "";
    }
    if (!out.empty() && out.back() == '\0') {
        out.pop_back();
    }
    out.resize(written);
    return out;
}

std::string JoinPath(const std::string& dir, const std::string& leaf) {
    if (dir.empty()) {
        return leaf;
    }
    if (dir.back() == '\\' || dir.back() == '/') {
        return dir + leaf;
    }
    return dir + "\\" + leaf;
}

void EnsureParentDirectories(const std::string& filePath) {
    std::string path = filePath;
    for (char& c : path) {
        if (c == '/') {
            c = '\\';
        }
    }
    size_t pos = 0;
    while ((pos = path.find('\\', pos)) != std::string::npos) {
        if (pos > 0 && !(pos == 2 && path[1] == ':')) {
            std::string sub = path.substr(0, pos);
            CreateDirectoryA(sub.c_str(), nullptr);
        }
        ++pos;
    }
}

bool ParseStepIndex(const std::string& sectionLower, int& outIdx) {
    if (sectionLower.rfind("step_", 0) != 0) {
        return false;
    }
    const char* p = sectionLower.c_str() + 5;
    if (*p == '\0') {
        return false;
    }
    char* end = nullptr;
    long v = std::strtol(p, &end, 10);
    if (end == p || *end != '\0' || v < 0) {
        return false;
    }
    outIdx = static_cast<int>(v);
    return true;
}

bool IsInputAction(StepAction act) {
    switch (act) {
    case StepAction::KeyDown:
    case StepAction::KeyUp:
    case StepAction::KeyTap:
    case StepAction::MouseDown:
    case StepAction::MouseUp:
    case StepAction::MouseClick:
    case StepAction::MouseMove:
    case StepAction::DumpControls:
    case StepAction::WaitControl:
    case StepAction::TypeText:
        return true;
    default:
        return false;
    }
}

// One [probe] setting; also used for the FL_PROBE_SET overrides.
void ApplyProbeSetting(ProbeConfig& cfg, const std::string& key, const std::string& val) {
    if (key == "max_seconds") {
        cfg.maxSeconds = std::atof(val.c_str());
    } else if (key == "virtual_input") {
        cfg.virtualInput = ParseBool(val, true);
        cfg.virtualInputExplicit = true;
    } else if (key == "video_width") {
        const int w = std::atoi(val.c_str());
        if (w >= 64) cfg.videoWidth = static_cast<uint32_t>(w);
    } else if (key == "video_height") {
        const int h = std::atoi(val.c_str());
        if (h >= 64) cfg.videoHeight = static_cast<uint32_t>(h);
    } else if (key == "video_fps") {
        const int fps = std::atoi(val.c_str());
        if (fps >= 1 && fps <= 120) cfg.videoFps = static_cast<uint32_t>(fps);
    } else if (key == "video_bitrate") {
        const int br = std::atoi(val.c_str());
        if (br >= 100000) cfg.videoBitrate = static_cast<uint32_t>(br);
    } else if (key == "trace_positions") {
        cfg.tracePositionsSec = std::atof(val.c_str());
    } else if (key == "virtual_clock") {
        const double fps = std::atof(val.c_str());
        cfg.virtualClockFps = (fps >= 1.0 && fps <= 1000.0) ? fps : 0.0;
    } else if (key == "virtual_clock_pace") {
        cfg.virtualClockPaced = ToLower(val) != "none";
    } else if (key == "render_device") {
        cfg.forceNullDevice = ToLower(val) == "null";
    } else if (key == "control_lookup") {
        cfg.controlLookupFast = ToLower(val) != "full";
    } else if (key == "on_failure") {
        cfg.quitOnFailure = ToLower(val) != "continue";
    } else if (key == "seed") {
        cfg.seedExplicit = true;
        if (ToLower(val) == "off") {
            cfg.seedFixed = false;
        } else {
            cfg.seedFixed = true;
            cfg.seed = static_cast<unsigned int>(std::strtoul(val.c_str(), nullptr, 0));
        }
    } else if (key == "trace") {
        cfg.trace = ParseBool(val, false);
    } else if (key == "trace_interval") {
        const double sec = std::atof(val.c_str());
        if (sec > 0.0) cfg.traceInterval = sec;
    } else if (key == "trace_radius") {
        cfg.traceRadius = std::atof(val.c_str());
    } else if (key == "fault_log") {
        cfg.faultLog = ParseBool(val, false);
    } else if (key == "heap_check") {
        const int frames = std::atoi(val.c_str());
        cfg.heapCheckFrames = frames > 0 ? frames : 0;
    } else if (key == "input_isolation") {
        cfg.inputIsolation = ParseBool(val, true);
    } else if (key == "quit_grace") {
        const double sec = std::atof(val.c_str());
        if (sec >= 1.0) cfg.quitGraceSec = sec;
    } else if (key == "skip_animations") {
        cfg.skipAnimations = ParseBool(val, false);
    } else if (key == "run_permission_wait") {
        cfg.runPermissionWait = ParseBool(val, true);
    } else if (key == "server_busy_ms") {
        cfg.serverBusyMs = std::atof(val.c_str());
    } else if (key == "missile_test") {
        const int launches = std::atoi(val.c_str());
        cfg.missileTestLaunches = launches > 0 ? launches : 0;
    } else if (key == "missile_trace") {
        cfg.missileTrace = ParseBool(val, false);
    } else if (key == "missile_test_range") {
        cfg.missileTestRange = std::atof(val.c_str());
    } else if (key == "missile_test_angle") {
        cfg.missileTestAngle = std::atof(val.c_str());
    } else if (key == "missile_test_target_speed") {
        cfg.missileTestTargetSpeed = std::atof(val.c_str());
    } else if (key == "light_count") {
        cfg.lightCount = ToLower(val) == "true";
    } else if (key == "missile_test_max_turn") {
        cfg.missileTestMaxTurn = std::atof(val.c_str());
    } else if (key == "missile_test_interval") {
        cfg.missileTestInterval = std::atof(val.c_str());
    } else if (key == "missile_test_delay") {
        cfg.missileTestDelay = std::atof(val.c_str());
    } else if (key == "missile_test_loadout") {
        cfg.missileTestLoadout = val;
    } else if (key == "missile_test_hardpoint") {
        cfg.missileTestHardpoint = val;
    } else if (key == "missile_test_launcher") {
        cfg.missileTestLauncher = val;
    } else if (key == "missile_test_ammo") {
        cfg.missileTestAmmo = val;
    } else if (key == "missile_test_ammo_count") {
        cfg.missileTestAmmoCount = std::atoi(val.c_str());
    } else if (key == "random_population") {
        cfg.randomPopulationOff = !ParseBool(val, true);
    } else if (key == "player_invulnerable") {
        cfg.playerInvulnerable = ParseBool(val, false);
    } else if (key == "log_throttle") {
        cfg.logThrottle = ParseBool(val, false);
    } else if (key == "log_window") {
        cfg.logWindow = ParseBool(val, false);
    } else if (key == "ship_position_log") {
        const int ms = std::atoi(val.c_str());
        cfg.shipPositionLogMs = ms > 0 ? ms : 0;
    } else if (key == "server_objects") {
        cfg.serverObjects = ParseBool(val, false);
    } else if (key == "hold_updates") {
        const double seconds = std::atof(val.c_str());
        cfg.holdUpdatesSeconds = seconds > 0.0 ? seconds : 0.0;
    } else if (key == "receive_delay_ms") {
        const int ms = std::atoi(val.c_str());
        cfg.receiveDelayMs = ms > 0 ? ms : 0;
    } else if (key == "server_window_capture") {
        const double seconds = std::atof(val.c_str());
        cfg.serverWindowCaptureSeconds = seconds > 0.0 ? seconds : 0.0;
    } else if (key == "log_hover") {
        cfg.logHover = ParseBool(val, false);
    } else if (key == "log_present") {
        cfg.logPresent = ParseBool(val, false);
    } else if (key == "mp_connect_loopback") {
        cfg.mpConnectLoopback = ParseBool(val, false);
    } else if (key == "solar_spawn") {
        cfg.solarSpawn = ParseBool(val, false);
    } else if (key == "projectile_count") {
        cfg.projectileCount = ParseBool(val, false);
    } else if (key == "solar_spawn_arch") {
        cfg.solarSpawnArch = val;
    } else if (key == "solar_spawn_loadout") {
        cfg.solarSpawnLoadout = val;
    } else if (key == "solar_spawn_nickname") {
        cfg.solarSpawnNickname = val;
    } else if (key == "solar_spawn_faction") {
        cfg.solarSpawnFaction = val;
    } else if (key == "solar_spawn_hitpts") {
        cfg.solarSpawnHitPts = std::atoi(val.c_str());
    } else if (key == "solar_spawn_distance") {
        cfg.solarSpawnDistance = std::atof(val.c_str());
    } else if (key == "solar_spawn_side") {
        cfg.solarSpawnSide = std::atof(val.c_str());
    } else if (key == "solar_spawn_speed") {
        cfg.solarSpawnSpeed = std::atof(val.c_str());
    } else if (key == "solar_spawn_wait") {
        cfg.solarSpawnWait = std::atof(val.c_str());
    } else if (key == "solar_spawn_seconds") {
        cfg.solarSpawnSeconds = std::atof(val.c_str());
    } else if (key == "solar_spawn_attitude") {
        cfg.solarSpawnAttitude = std::atof(val.c_str());
    } else if (key == "group_feeling") {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            parts.push_back(Trim(val.substr(start, end - start)));
            start = end + 1;
        }
        if (parts.size() == 3) {
            cfg.groupFeelings.push_back({parts[0], parts[1], parts[2]});
        }
    } else if (key == "watch_object") {
        const size_t comma = val.find(',');
        if (comma != std::string::npos) {
            cfg.watchObjects.push_back({Trim(val.substr(0, comma)), Trim(val.substr(comma + 1))});
        }
    } else if (key == "read_value") {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            parts.push_back(Trim(val.substr(start, end - start)));
            start = end + 1;
        }
        if (parts.size() >= 3 && !parts[0].empty() && !parts[1].empty() && !parts[2].empty()) {
            ProbeConfig::ReadValue spec;
            spec.label = parts[0];
            spec.module = ToLower(parts[1]);
            spec.symbol = parts[2];
            spec.type = parts.size() >= 4 && !parts[3].empty() ? ToLower(parts[3]) : "float";
            cfg.readValues.push_back(spec);
        }
    } else if (key == "title") {
        cfg.title = val;
    } else if (key == "purpose") {
        cfg.purposeLines.push_back(val);
    } else if (key == "overlay") {
        cfg.overlay = ParseBool(val, true);
    } else if (key == "overlay_in_capture") {
        cfg.overlayInCapture = ParseBool(val, false);
    } else if (key == "overlay_position") {
        cfg.overlayPosition = ToLower(val);
    } else if (key == "overlay_server_events") {
        cfg.overlayServerEvents.clear();
        size_t start = 0;
        while (start <= val.size()) {
            const size_t comma = val.find(',', start);
            const size_t end = comma == std::string::npos ? val.size() : comma;
            const std::string name = Trim(val.substr(start, end - start));
            if (!name.empty()) {
                cfg.overlayServerEvents.push_back(name);
            }
            start = end + 1;
        }
    } else if (key == "trace_npc_comm" && ToLower(val) == "pdb") {
        cfg.npcCommOffsetsFromPdb = true;
    } else if (key == "trace_npc_comm") {
        const size_t comma = val.find(',');
        if (comma != std::string::npos) {
            cfg.npcCommMutedOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(0, comma)).c_str(), nullptr, 0));
            cfg.npcCommLinesOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(comma + 1)).c_str(), nullptr, 0));
        }
    }
}

ProbeConfig LoadScenario(const std::string& iniPath) {
    ProbeConfig cfg;
    FILE* f = std::fopen(iniPath.c_str(), "rb");
    if (!f) {
        return cfg;
    }

    std::string curSection;
    ProbeStep* curStep = nullptr;
    char lineBuf[2048];
    bool inHeader = true;
    while (std::fgets(lineBuf, sizeof(lineBuf), f)) {
        if (inHeader) {
            const std::string raw = Trim(lineBuf);
            if (!raw.empty() && raw[0] == ';') {
                const std::string text = Trim(raw.substr(1));
                if (!text.empty()) {
                    cfg.headerText += (cfg.headerText.empty() ? "" : " ") + text;
                }
                continue;
            }
            if (!raw.empty()) {
                inHeader = false;
            }
        }
        std::string line = Trim(StripInlineComment(lineBuf));
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            curSection = ToLower(Trim(line.substr(1, line.size() - 2)));
            curStep = nullptr;
            int stepIdx = -1;
            if (ParseStepIndex(curSection, stepIdx)) {
                ProbeStep st;
                st.order = stepIdx;
                cfg.steps.push_back(st);
                curStep = &cfg.steps.back();
            }
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string val = Trim(line.substr(eq + 1));

        if (curSection == "probe") {
            ApplyProbeSetting(cfg, key, val);
        } else if (curStep != nullptr) {
            curStep->rawKeys.emplace_back(key, val);
            if (key == "action") {
                const std::string act = ToLower(val);
                if (act == "wait") curStep->action = StepAction::Wait;
                else if (act == "fill_mode") curStep->action = StepAction::FillMode;
                else if (act == "screenshot") curStep->action = StepAction::Screenshot;
                else if (act == "frame_dissect") curStep->action = StepAction::FrameDissect;
                else if (act == "video_start") curStep->action = StepAction::VideoStart;
                else if (act == "video_stop") curStep->action = StepAction::VideoStop;
                else if (act == "key_down") curStep->action = StepAction::KeyDown;
                else if (act == "key_up") curStep->action = StepAction::KeyUp;
                else if (act == "key_tap") curStep->action = StepAction::KeyTap;
                else if (act == "mouse_down") curStep->action = StepAction::MouseDown;
                else if (act == "mouse_up") curStep->action = StepAction::MouseUp;
                else if (act == "mouse_click") curStep->action = StepAction::MouseClick;
                else if (act == "mouse_move") curStep->action = StepAction::MouseMove;
                else if (act == "wait_event") curStep->action = StepAction::WaitEvent;
                else if (act == "dump_controls") curStep->action = StepAction::DumpControls;
                else if (act == "wait_control") curStep->action = StepAction::WaitControl;
                else if (act == "type_text") curStep->action = StepAction::TypeText;
                else if (act == "wait_state") curStep->action = StepAction::WaitState;
                else if (act == "quit") curStep->action = StepAction::Quit;
                else if (act == "camera" || act == "marker" || act == "annotate" || act == "pop_sphere" ||
                         act == "pair" || act == "client_report" || act == "window" || act == "ids_text" ||
                         act == "server_window") {
                    curStep->action = StepAction::Scene;
                    curStep->sceneAction = act;
                }
            } else if (key == "info") {
                curStep->info = val;
            } else if (key == "min_scene_frames") {
                curStep->minSceneFrames = std::atoi(val.c_str());
            } else if (key == "frames") {
                curStep->frames = std::atoi(val.c_str());
            } else if (key == "scene_frames") {
                curStep->sceneFrames = std::atoi(val.c_str());
            } else if (key == "seconds") {
                curStep->seconds = std::atof(val.c_str());
            } else if (key == "mode") {
                const std::string m = ToLower(val);
                if (m == "wireframe") {
                    curStep->fillMode = kD3dFillWireframe;
                    curStep->fillModeName = "wireframe";
                } else {
                    curStep->fillMode = kD3dFillSolid;
                    curStep->fillModeName = "solid";
                }
            } else if (key == "path") {
                curStep->path = val;
            } else if (key == "width" || key == "video_width") {
                const int w = std::atoi(val.c_str());
                if (w >= 64) curStep->videoWidth = static_cast<uint32_t>(w);
            } else if (key == "height" || key == "video_height") {
                const int h = std::atoi(val.c_str());
                if (h >= 64) curStep->videoHeight = static_cast<uint32_t>(h);
            } else if (key == "fps" || key == "video_fps") {
                const int fps = std::atoi(val.c_str());
                if (fps >= 1 && fps <= 120) curStep->videoFps = static_cast<uint32_t>(fps);
            } else if (key == "bitrate" || key == "video_bitrate") {
                const int br = std::atoi(val.c_str());
                if (br >= 100000) curStep->videoBitrate = static_cast<uint32_t>(br);
            } else if (key == "thumb_width") {
                const int tw = std::atoi(val.c_str());
                if (tw >= 64) curStep->thumbWidth = static_cast<uint32_t>(tw);
            } else if (key == "thumb_height") {
                const int th = std::atoi(val.c_str());
                if (th >= 64) curStep->thumbHeight = static_cast<uint32_t>(th);
            } else if (key == "thumb_quality") {
                const int tq = std::atoi(val.c_str());
                if (tq >= 10 && tq <= 100) curStep->thumbQuality = tq;
            } else if (key == "assembly_video" || key == "video") {
                curStep->assemblyVideo = ParseBool(val, true);
            } else if (key == "key" || key == "keys") {
                curStep->keySpec = val;
                curStep->keys = ParseKeySpecList(val);
            } else if (key == "button") {
                curStep->mouseButton = ParseMouseButtonName(val);
            } else if (key == "text") {
                curStep->text = val;
            } else if (key == "char_frames") {
                curStep->charFrames = (std::max)(1, std::atoi(val.c_str()));
            } else if (key == "from") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->fromX, curStep->fromY, dec)) {
                    curStep->hasFrom = true;
                }
            } else if (key == "to" || key == "pos" || key == "at") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->toX, curStep->toY, dec)) {
                    curStep->hasTo = true;
                }
            } else if (key == "coords") {
                const std::string cm = ToLower(val);
                if (cm == "pixel" || cm == "pixels") curStep->coordMode = CoordMode::Pixel;
                else if (cm == "norm" || cm == "normalized") curStep->coordMode = CoordMode::Normalized;
                else curStep->coordMode = CoordMode::Auto;
            } else if (key == "curve") {
                const std::string cv = ToLower(val);
                curStep->curve = (cv == "linear") ? MoveCurve::Linear : MoveCurve::Smoothstep;
            } else if (key == "event") {
                curStep->eventName = ToLower(val);
            } else if (key == "count") {
                const int n = std::atoi(val.c_str());
                if (n >= 1) curStep->eventCount = n;
            } else if (key == "timeout") {
                curStep->timeout = std::atof(val.c_str());
                curStep->hasTimeout = true;
            } else if (key == "state") {
                curStep->expectAbsent = ToLower(val) == "absent";
            } else if (key == "retry_from") {
                curStep->retryFrom = std::atoi(val.c_str());
            } else if (key == "retries") {
                curStep->retries = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "min_rows") {
                curStep->minRows = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "settle") {
                curStep->settle = ParseBool(val, true);
            } else if (key == "animation") {
                curStep->waitNoAnimation = ToLower(val) == "none";
            } else if (key == "hud_pick") {
                curStep->waitHudPickFree = ToLower(val) == "free";
            } else if (key == "on_timeout") {
                curStep->timeoutContinues = ToLower(val) == "continue";
            } else if (key == "npc_comm") {
                curStep->waitNpcUnmuted = ToLower(val) == "unmuted";
            } else if (key == "effects") {
                curStep->waitEffects = val;
            } else if (key == "target") {
                curStep->waitTarget = ToLower(val) == "none" ? 0 : 1;
            } else if (key == "speed_below") {
                curStep->speedBelow = std::atof(val.c_str());
            } else if (key == "speed_above") {
                curStep->speedAbove = std::atof(val.c_str());
            } else if (key == "moved") {
                curStep->moved = std::atof(val.c_str());
            } else if (key == "near") {
                double p[4] = {};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &p[0], &p[1], &p[2], &p[3]) == 4) {
                    std::memcpy(curStep->nearPoint, p, sizeof(p));
                    curStep->hasNear = true;
                }
            } else if (key == "control") {
                curStep->controlName = val;
                curStep->hasSelector = true;
            } else if (key == "control_class") {
                curStep->controlClass = val;
                curStep->hasSelector = true;
            } else if (key == "control_parent") {
                curStep->controlParent = val;
                curStep->hasSelector = true;
            } else if (key == "control_data") {
                curStep->controlData = std::strtoll(val.c_str(), nullptr, 0);
                curStep->hasControlData = true;
                curStep->hasSelector = true;
            } else if (key == "region") {
                double r[4] = {0.0, 0.0, 1.0, 1.0};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &r[0], &r[1], &r[2], &r[3]) == 4) {
                    for (int i = 0; i < 4; ++i) {
                        curStep->region[i] = (std::max)(0.0, (std::min)(1.0, r[i]));
                    }
                }
            } else if (key == "grid") {
                const int g = std::atoi(val.c_str());
                if (g >= 2 && g <= 64) curStep->grid = g;
            }
        }
    }
    std::fclose(f);

    std::sort(cfg.steps.begin(), cfg.steps.end(), [](const ProbeStep& a, const ProbeStep& b) {
        return a.order < b.order;
    });
    // FL_PROBE_SET = "key=value;key=value": [probe] settings that replace the scenario's.
    const std::string overrides = GetEnvString("FL_PROBE_SET");
    size_t pos = 0;
    while (pos < overrides.size()) {
        size_t end = overrides.find(';', pos);
        if (end == std::string::npos) {
            end = overrides.size();
        }
        const std::string item = overrides.substr(pos, end - pos);
        const size_t eq = item.find('=');
        if (eq != std::string::npos) {
            ApplyProbeSetting(cfg, ToLower(Trim(item.substr(0, eq))), Trim(item.substr(eq + 1)));
        }
        pos = end + 1;
    }
    if (!cfg.seedExplicit && cfg.virtualClockFps > 0.0) {
        cfg.seedFixed = true;
        cfg.seed = 1;
    }
    if (!cfg.virtualInputExplicit) {
        for (const ProbeStep& st : cfg.steps) {
            if (IsInputAction(st.action)) {
                cfg.virtualInput = true;
                break;
            }
        }
    }
    cfg.valid = !cfg.steps.empty();
    return cfg;
}

// ---------------------------------------------------------------------------
// Structured JSONL event logger
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_Lock;
FILE* g_LogFile = nullptr;
std::string g_LogPath;
std::string g_ScenarioPath;
std::string g_OutDir;
ProbeConfig g_Config;
ULONGLONG g_AttachTickMs = 0;
// Gameplay trace (trace = true): FL_PROBE_TRACE, one JSON object per line.
std::string g_TracePath;
FILE* g_TraceFile = nullptr;

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned int>(c));
                out += hex;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

double ElapsedSec() {
    const ULONGLONG now = GetTickCount64();
    return static_cast<double>(now - g_AttachTickMs) / 1000.0;
}

void WriteLogLine(const std::string& jsonBody) {
    EnterCriticalSection(&g_Lock);
    if (!g_LogFile && !g_LogPath.empty()) {
        EnsureParentDirectories(g_LogPath);
        g_LogFile = std::fopen(g_LogPath.c_str(), "ab");
    }
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), jsonBody.c_str());
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// ---------------------------------------------------------------------------
// Global hook & state machine tracking
// ---------------------------------------------------------------------------

HMODULE g_SelfModule = nullptr;
uintptr_t g_SelfBase = 0;
uintptr_t g_SelfEnd = 0;
uintptr_t g_Rp9Base = 0;
uintptr_t g_Rp9End = 0;
std::string g_ScenarioRelPath;

IComponentFactory* g_OrigDirectX9Factory = nullptr;
bool g_VtableHooked = false;
bool g_SubVtablesHooked = false;
void** g_HookedVtable = nullptr;
void* g_PipelineSelf = nullptr;
ptrdiff_t g_RpDrawOffset = 0;
ptrdiff_t g_RpVbOffset = 0;

FnGetPipelineState g_OrigGetPipelineState = nullptr;
FnCreateBuffers g_OrigCreateBuffers = nullptr;
FnDestroyGpuResources g_OrigDestroyGpuResources = nullptr;
FnClearBuffers g_OrigClearBuffers = nullptr;
FnSwapBuffers g_OrigSwapBuffers = nullptr;
FnLockBuffer g_OrigLockBuffer = nullptr;
FnUnlockBuffer g_OrigUnlockBuffer = nullptr;
FnSetViewportRect g_OrigSetViewportRect = nullptr;
FnGetViewportRect g_OrigGetViewportRect = nullptr;
FnSetDepthRange g_OrigSetDepthRange = nullptr;
FnGetDepthRange g_OrigGetDepthRange = nullptr;
FnSetWorld g_OrigSetWorld = nullptr;
FnGetWorld g_OrigGetWorld = nullptr;
FnSetView g_OrigSetView = nullptr;
FnGetView g_OrigGetView = nullptr;
FnSetModelview g_OrigSetModelview = nullptr;
FnSetProjection g_OrigSetProjection = nullptr;
FnGetProjection g_OrigGetProjection = nullptr;
FnSetLookat g_OrigSetLookat = nullptr;
FnSetOrtho g_OrigSetOrtho = nullptr;
FnSetPerspective g_OrigSetPerspective = nullptr;
FnDestroyTexture g_OrigDestroyTexture = nullptr;
FnGetTextureFormat g_OrigGetTextureFormat = nullptr;
FnGetTextureDim g_OrigGetTextureDim = nullptr;
FnSetRenderTarget g_OrigSetRenderTarget = nullptr;
FnBeginScene g_OrigBeginScene = nullptr;
FnEndScene g_OrigEndScene = nullptr;
FnResetRenderStates g_OrigResetRenderStates = nullptr;
FnSetRenderState g_OrigSetRenderState = nullptr;
FnGetRenderState g_OrigGetRenderState = nullptr;
FnSetTextureStageState g_OrigSetTextureStageState = nullptr;
FnGetTextureStageState g_OrigGetTextureStageState = nullptr;
FnSetTextureStageTexture g_OrigSetTextureStageTexture = nullptr;
FnGetTextureStageTexture g_OrigGetTextureStageTexture = nullptr;
FnDrawPrimitive g_OrigDrawPrimitive = nullptr;
FnDrawIndexedPrimitiveUp g_OrigDrawIndexedPrimitiveUp = nullptr;
FnDrawPrimitiveVB g_OrigDrawPrimitiveVB = nullptr;
FnDrawIndexedPrimitiveVB g_OrigDrawIndexedPrimitiveVB = nullptr;
FnSetWorldN g_OrigSetWorldN = nullptr;

FnRpDraw_DrawIndexedPrimitive g_OrigRpDraw_DrawIndexedPrimitive = nullptr;
FnRpVb_CreateVB g_OrigRpVb_CreateVB = nullptr;
FnRpVb_DestroyVB g_OrigRpVb_DestroyVB = nullptr;
FnRpVb_CopyVertices g_OrigRpVb_CopyVertices = nullptr;
FnRpVb_SelectVB g_OrigRpVb_SelectVB = nullptr;
FnRpVb_GetVBInfo g_OrigRpVb_GetVBInfo = nullptr;

void* g_SelectedVb = nullptr;
unsigned int g_SelectedVbFvf = 0;
bool g_EverSetWorld = false;
bool g_EverSetView = false;
bool g_EverSetProjection = false;

HWND g_Hwnd = nullptr;
int g_ClientWidth = 1600;
int g_ClientHeight = 900;
HANDLE g_WatchdogThread = nullptr;
volatile LONG g_ShutdownRequested = 0;
// Virtual input (input steps, virtual_input, or input_isolation): the game reads the probe's
// key state, cursor and DirectInput mouse.
bool g_VirtualInputActive = false;
// Set by a `window` step with do = deactivate: from then on the game sees its real activation
// (WM_ACTIVATEAPP, WM_KILLFOCUS and the foreground, focus and active window) although virtual
// input is on.
bool g_RealActivation = false;

bool g_InScene = false;
bool g_DrewPerspectiveThisFrame = false;
int g_TotalFrames = 0;
int g_SceneFrames = 0;
int g_CurrentFillMode = kD3dFillSolid;

size_t g_StepIndex = 0;
bool g_StepTimerStarted = false;
ULONGLONG g_StepStartMs = 0;
int g_StepFrames = 0;
int g_StepSceneFrames = 0;
bool g_StepPhaseInitialized = false;
int g_StepSubPhase = 0;
int g_StepStartMouseX = 0;
int g_StepStartMouseY = 0;
bool g_QuitPosted = false;
// Real time (GetTickCount64) of the quit and the frame it came in; the watchdog ends a process
// that has not exited quit_grace seconds later.
volatile LONGLONG g_QuitRequestedMs = 0;
int g_QuitFrame = 0;
// Set when the probe is unloaded: the watchdog thread ends.
volatile LONG g_ProbeDetaching = 0;

// The session has no D3D9 display adapter and RP9.dll renders on nulld3d9 (null_d3d9.h):
// the game runs, but there is no picture to capture.
bool g_NullRenderDevice = false;
constexpr const char* kNoDisplayAdapterDetail =
    "this session has no D3D9 display adapter (for example a disconnected remote session); the "
    "game runs on the probe's null render device and produces no picture";

// ---------------------------------------------------------------------------
// Generic PE IAT patching helper
// ---------------------------------------------------------------------------

bool PatchModuleIat(HMODULE mod, const char* dllName, const char* procName, void* replacement,
                    void** outOrig = nullptr) {
    if (!mod) {
        return false;
    }
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) {
        return false;
    }
    auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        const char* modName = reinterpret_cast<const char*>(base + imp->Name);
        if (dllName && _stricmp(modName, dllName) != 0) {
            continue;
        }
        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if ((origThunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32) != 0) {
                continue;
            }
            auto* ibn =
                reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), procName) != 0) {
                continue;
            }
            void* currentFn = reinterpret_cast<void*>(static_cast<uintptr_t>(iatThunk->u1.Function));
            if (currentFn == replacement) {
                return true;
            }
            if (outOrig && !*outOrig) {
                *outOrig = currentFn;
            }
            DWORD oldProt = 0;
            if (!VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProt)) {
                return false;
            }
            iatThunk->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(replacement));
            DWORD dummy = 0;
            VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), oldProt, &dummy);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Network guard
// ---------------------------------------------------------------------------
//
// Nothing a probe run does leaves this machine. The guard replaces the entry of every Winsock
// function in ws2_32.dll that names a destination or resolves a name with a jump to a check
// (inline hook), so it covers every caller: the game's modules, the system modules that do the
// sending (dpnet.dll and the DirectPlay NAT helpers dpnhupnp.dll and dpnhpast.dll, which load
// ws2_32.dll at run time) and wsock32.dll, whose exports forward to ws2_32.dll or call it.
//
// - Allowed destinations are 127.0.0.0/8, ::1, ::ffff:127.0.0.0/104 and this machine's own
//   unicast addresses (read with GetAdaptersAddresses when the guard is installed). Any other
//   destination fails with WSAEACCES: connect, WSAConnect, WSAConnectByList, WSAJoinLeaf,
//   sendto, WSASendTo, WSASendMsg, and the ConnectEx and WSASendMsg extension functions WSAIoctl
//   hands out. Broadcast addresses (255.255.255.255 and the subnets' broadcast addresses) and
//   multicast addresses are not allowed.
// - A multicast group join (setsockopt) fails with WSAEACCES.
// - Resolving any name but "localhost", this machine's own names, or a literal of an allowed
//   address fails with WSAHOST_NOT_FOUND: gethostbyname, getaddrinfo, GetAddrInfoW,
//   GetAddrInfoExA/W, WSAAsyncGetHostByName, WSAConnectByNameA/W, WSALookupServiceBeginA/W with a
//   name. A reverse lookup of an address other than loopback fails the same way: gethostbyaddr,
//   WSAAsyncGetHostByAddr, and getnameinfo and GetNameInfoW without NI_NUMERICHOST.
// - bind to the wildcard address or to an address that is neither loopback nor this machine's
//   own binds to 127.0.0.1 or ::1 instead. A bind to an own address stays: such a socket can
//   receive from the network, and every answer to another host is refused.
//
// Each refusal is logged as `net_blocked` (function, destination, calling module), each changed
// bind as `net_bind`, the own addresses and names as `net_local_addresses`, the installation as
// `net_guard` with every hooked function and its first bytes. If a function cannot be hooked the
// probe ends the process before the game reaches the network. In multiplayer roles the probe
// module is pinned so the guard lasts until the process ends; otherwise DACOM unloads the probe
// at shutdown and the guard restores the original bytes.

std::string ModuleNameOfAddress(const void* address);
std::string WideToUtf8(const wchar_t* text);

using FnConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using FnWSAConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);
using FnWSAConnectByNameA = BOOL(WSAAPI*)(SOCKET, LPCSTR, LPCSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAConnectByNameW = BOOL(WSAAPI*)(SOCKET, LPWSTR, LPWSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAConnectByList = BOOL(WSAAPI*)(SOCKET, PSOCKET_ADDRESS_LIST, LPDWORD, LPSOCKADDR, LPDWORD,
                                         LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAJoinLeaf = SOCKET(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS,
                                      DWORD);
using FnSendTo = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using FnWSASendTo = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int,
                                 LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnWSASendMsg = int(WSAAPI*)(SOCKET, LPWSAMSG, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                  LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnWSAIoctl = int(WSAAPI*)(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnSetSockOpt = int(WSAAPI*)(SOCKET, int, int, const char*, int);
using FnBind = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using FnGetHostByName = hostent*(WSAAPI*)(const char*);
using FnGetHostByAddr = hostent*(WSAAPI*)(const char*, int, int);
using FnGetAddrInfo = INT(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
using FnGetAddrInfoW = INT(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
using FnGetAddrInfoExA = INT(WSAAPI*)(PCSTR, PCSTR, DWORD, LPGUID, const ADDRINFOEXA*, PADDRINFOEXA*,
                                      timeval*, LPOVERLAPPED, LPLOOKUPSERVICE_COMPLETION_ROUTINE,
                                      LPHANDLE);
using FnGetAddrInfoExW = INT(WSAAPI*)(PCWSTR, PCWSTR, DWORD, LPGUID, const ADDRINFOEXW*,
                                      PADDRINFOEXW*, timeval*, LPOVERLAPPED,
                                      LPLOOKUPSERVICE_COMPLETION_ROUTINE, LPHANDLE);
using FnAsyncGetHostByName = HANDLE(WSAAPI*)(HWND, u_int, const char*, char*, int);
using FnAsyncGetHostByAddr = HANDLE(WSAAPI*)(HWND, u_int, const char*, int, int, char*, int);
using FnGetNameInfo = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PCHAR, DWORD, PCHAR, DWORD, INT);
using FnGetNameInfoW = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PWCHAR, DWORD, PWCHAR, DWORD, INT);
using FnLookupServiceBeginA = INT(WSAAPI*)(LPWSAQUERYSETA, DWORD, LPHANDLE);
using FnLookupServiceBeginW = INT(WSAAPI*)(LPWSAQUERYSETW, DWORD, LPHANDLE);

FnConnect g_RealConnect = nullptr;
FnWSAConnect g_RealWSAConnect = nullptr;
FnWSAConnectByNameA g_RealWSAConnectByNameA = nullptr;
FnWSAConnectByNameW g_RealWSAConnectByNameW = nullptr;
FnWSAConnectByList g_RealWSAConnectByList = nullptr;
FnWSAJoinLeaf g_RealWSAJoinLeaf = nullptr;
FnSendTo g_RealSendTo = nullptr;
FnWSASendTo g_RealWSASendTo = nullptr;
FnWSASendMsg g_RealWSASendMsg = nullptr;
FnWSAIoctl g_RealWSAIoctl = nullptr;
FnSetSockOpt g_RealSetSockOpt = nullptr;
FnBind g_RealBind = nullptr;
FnGetHostByName g_RealGetHostByName = nullptr;
FnGetHostByAddr g_RealGetHostByAddr = nullptr;
FnGetAddrInfo g_RealGetAddrInfo = nullptr;
FnGetAddrInfoW g_RealGetAddrInfoW = nullptr;
FnGetAddrInfoExA g_RealGetAddrInfoExA = nullptr;
FnGetAddrInfoExW g_RealGetAddrInfoExW = nullptr;
FnAsyncGetHostByName g_RealAsyncGetHostByName = nullptr;
FnAsyncGetHostByAddr g_RealAsyncGetHostByAddr = nullptr;
FnGetNameInfo g_RealGetNameInfo = nullptr;
FnGetNameInfoW g_RealGetNameInfoW = nullptr;
FnLookupServiceBeginA g_RealLookupServiceBeginA = nullptr;
FnLookupServiceBeginW g_RealLookupServiceBeginW = nullptr;

// Refused attempts are counted per api, destination and calling module; the first few of each
// are logged as net_blocked lines (DirectPlay repeats its LAN enumeration many times a second),
// and net_guard_summary lists every count.
constexpr LONG kNetBlockedLinesPerDestination = 5;
constexpr size_t kNetBlockedDestinationLimit = 512;
struct NetBlockedDestination {
    std::string api;
    std::string destination;
    std::string caller;
    LONG count;
};
SRWLOCK g_NetBlockedLock = SRWLOCK_INIT;
std::vector<NetBlockedDestination> g_NetBlockedDestinations;
volatile LONG g_NetBlockedCount = 0;
volatile LONG g_NetBindCount = 0;
// sockaddr_in6 without sin6_scope_id, which older callers pass.
constexpr int kMinSockaddrIn6Length = 24;

bool IsLoopbackIpv4(const in_addr& address) {
    return (ntohl(address.s_addr) >> 24) == 127;
}

bool IsLoopbackIpv6(const in6_addr& address) {
    static const uint8_t kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kLoopback, sizeof(kLoopback)) == 0) {
        return true;
    }
    return std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0 &&
           address.s6_addr[12] == 127;
}

// This machine's own unicast addresses and names, read once when the guard is installed
// (GetAdaptersAddresses, GetComputerNameEx) and logged as `net_local_addresses`. Addresses are
// compared exactly; a subnet's broadcast address is not among them.
std::vector<in_addr> g_OwnIpv4;
std::vector<in6_addr> g_OwnIpv6;
std::vector<std::string> g_OwnNames;

bool IsOwnIpv4(const in_addr& address) {
    return std::any_of(g_OwnIpv4.begin(), g_OwnIpv4.end(),
                       [&address](const in_addr& own) { return own.s_addr == address.s_addr; });
}

bool IsOwnIpv6(const in6_addr& address) {
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0) {
        in_addr v4{};
        std::memcpy(&v4, address.s6_addr + 12, sizeof(v4));
        return IsOwnIpv4(v4);
    }
    return std::any_of(g_OwnIpv6.begin(), g_OwnIpv6.end(), [&address](const in6_addr& own) {
        return std::memcmp(own.s6_addr, address.s6_addr, sizeof(own.s6_addr)) == 0;
    });
}

void ReadOwnAddresses() {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC,
                                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    std::string ipv4;
    std::string ipv6;
    char text[INET6_ADDRSTRLEN] = {};
    if (rc == NO_ERROR) {
        for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter != nullptr;
             adapter = adapter->Next) {
            for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
                const sockaddr* address = unicast->Address.lpSockaddr;
                if (address->sa_family == AF_INET) {
                    const in_addr v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
                    if (!IsLoopbackIpv4(v4) && !IsOwnIpv4(v4)) {
                        g_OwnIpv4.push_back(v4);
                        inet_ntop(AF_INET, &v4, text, sizeof(text));
                        ipv4 += std::string(ipv4.empty() ? "\"" : ",\"") + text + "\"";
                    }
                } else if (address->sa_family == AF_INET6) {
                    const in6_addr v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
                    if (!IsLoopbackIpv6(v6) && !IsOwnIpv6(v6)) {
                        g_OwnIpv6.push_back(v6);
                        inet_ntop(AF_INET6, &v6, text, sizeof(text));
                        ipv6 += std::string(ipv6.empty() ? "\"" : ",\"") + text + "\"";
                    }
                }
            }
        }
    }
    std::string names;
    for (COMPUTER_NAME_FORMAT format :
         {ComputerNameDnsHostname, ComputerNameDnsFullyQualified, ComputerNameNetBIOS}) {
        char name[256] = {};
        DWORD length = sizeof(name);
        if (!GetComputerNameExA(format, name, &length) || length == 0) {
            continue;
        }
        const std::string lower = ToLower(name);
        if (std::find(g_OwnNames.begin(), g_OwnNames.end(), lower) == g_OwnNames.end()) {
            g_OwnNames.push_back(lower);
            names += std::string(names.empty() ? "\"" : ",\"") + JsonEscape(lower) + "\"";
        }
    }
    WriteLogLine("\"event\":\"net_local_addresses\",\"ok\":" + std::string(rc == NO_ERROR ? "true" : "false") +
                 ",\"ipv4\":[" + ipv4 + "],\"ipv6\":[" + ipv6 + "],\"names\":[" + names + "]");
}

// A null address (connected socket) and AF_UNSPEC (dissolves a datagram association) name no
// destination.
bool IsLocalDestination(const sockaddr* address, int length) {
    if (address == nullptr) {
        return true;
    }
    if (length < static_cast<int>(sizeof(address->sa_family))) {
        return false;
    }
    switch (address->sa_family) {
    case AF_UNSPEC:
        return true;
    case AF_INET: {
        if (length < static_cast<int>(sizeof(sockaddr_in))) {
            return false;
        }
        const in_addr& v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    case AF_INET6: {
        if (length < kMinSockaddrIn6Length) {
            return false;
        }
        const in6_addr& v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    default:
        return false;
    }
}

std::string FormatSockaddr(const sockaddr* address, int length) {
    if (address == nullptr) {
        return "(none)";
    }
    char text[INET6_ADDRSTRLEN] = {};
    if (address->sa_family == AF_INET && length >= static_cast<int>(sizeof(sockaddr_in))) {
        const auto* in4 = reinterpret_cast<const sockaddr_in*>(address);
        inet_ntop(AF_INET, &in4->sin_addr, text, sizeof(text));
        return std::string(text) + ":" + std::to_string(ntohs(in4->sin_port));
    }
    if (address->sa_family == AF_INET6 && length >= kMinSockaddrIn6Length) {
        const auto* in6 = reinterpret_cast<const sockaddr_in6*>(address);
        inet_ntop(AF_INET6, &in6->sin6_addr, text, sizeof(text));
        return "[" + std::string(text) + "]:" + std::to_string(ntohs(in6->sin6_port));
    }
    return "family " + std::to_string(address->sa_family) + " length " + std::to_string(length);
}

std::string FormatRawAddress(const char* address, int length, int family) {
    char text[INET6_ADDRSTRLEN] = {};
    if (address != nullptr && family == AF_INET && length >= 4) {
        inet_ntop(AF_INET, address, text, sizeof(text));
        return text;
    }
    if (address != nullptr && family == AF_INET6 && length >= 16) {
        inet_ntop(AF_INET6, address, text, sizeof(text));
        return text;
    }
    return "family " + std::to_string(family) + " length " + std::to_string(length);
}

bool IsLocalRawAddress(const char* address, int length, int family) {
    if (address == nullptr) {
        return false;
    }
    if (family == AF_INET && length >= 4) {
        return IsLoopbackIpv4(*reinterpret_cast<const in_addr*>(address));
    }
    if (family == AF_INET6 && length >= 16) {
        return IsLoopbackIpv6(*reinterpret_cast<const in6_addr*>(address));
    }
    return false;
}

// "localhost", this machine's own names (Windows answers them from its own address list), and
// literals of loopback or own addresses; every other name would need a resolver.
bool IsLocalHostName(const std::string& rawName) {
    std::string name = ToLower(Trim(rawName));
    if (!name.empty() && name.back() == '.') {
        name.pop_back();
    }
    if (name == "localhost" || std::find(g_OwnNames.begin(), g_OwnNames.end(), name) != g_OwnNames.end()) {
        return true;
    }
    in_addr v4{};
    if (inet_pton(AF_INET, name.c_str(), &v4) == 1) {
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    if (name.size() > 2 && name.front() == '[' && name.back() == ']') {
        name = name.substr(1, name.size() - 2);
    }
    in6_addr v6{};
    if (inet_pton(AF_INET6, name.c_str(), &v6) == 1) {
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    return false;
}

void LogNetBlocked(const char* api, const char* kind, const std::string& destination,
                   const void* returnAddress) {
    InterlockedIncrement(&g_NetBlockedCount);
    const std::string caller = ToLower(ModuleNameOfAddress(returnAddress));
    const std::string shortDestination = destination.substr(0, 256);
    LONG seen = 0;
    AcquireSRWLockExclusive(&g_NetBlockedLock);
    auto entry = std::find_if(g_NetBlockedDestinations.begin(), g_NetBlockedDestinations.end(),
                              [&](const NetBlockedDestination& d) {
                                  return d.api == api && d.destination == shortDestination && d.caller == caller;
                              });
    if (entry != g_NetBlockedDestinations.end()) {
        seen = ++entry->count;
    } else if (g_NetBlockedDestinations.size() < kNetBlockedDestinationLimit) {
        g_NetBlockedDestinations.push_back({api, shortDestination, caller, 1});
        seen = 1;
    }
    ReleaseSRWLockExclusive(&g_NetBlockedLock);
    if (seen == 0 || seen > kNetBlockedLinesPerDestination) {
        return;
    }
    WriteLogLine("\"event\":\"net_blocked\",\"api\":\"" + std::string(api) + "\",\"kind\":\"" + kind +
                 "\",\"dest\":\"" + JsonEscape(shortDestination) + "\",\"caller\":\"" +
                 JsonEscape(caller) + "\"");
}

// The first allowed use of each pair of local socket address and destination is logged as
// `net_allowed` (`from` is the socket's own address); the summary lists every pair with its
// count and the times of its first and last use.
struct NetAllowedPair {
    std::string key;
    std::string api;
    std::string from;
    std::string destination;
    unsigned long count;
    double first;
    double last;
};

constexpr size_t kNetAllowedLogLimit = 256;
SRWLOCK g_NetAllowedLock = SRWLOCK_INIT;
std::vector<NetAllowedPair> g_NetAllowedPairs;
volatile LONG g_NetAllowedCount = 0;

void NoteAllowedDestination(SOCKET s, const char* api, const sockaddr* address, int length,
                            const void* returnAddress) {
    if (address == nullptr || length < static_cast<int>(sizeof(address->sa_family)) ||
        address->sa_family == AF_UNSPEC) {
        return;
    }
    InterlockedIncrement(&g_NetAllowedCount);
    const std::string destination = FormatSockaddr(address, length);
    sockaddr_storage local = {};
    int localLength = sizeof(local);
    const std::string from = getsockname(s, reinterpret_cast<sockaddr*>(&local), &localLength) == 0
                                 ? FormatSockaddr(reinterpret_cast<const sockaddr*>(&local), localLength)
                                 : std::string("unbound");
    const std::string key = std::string(api) + " " + from + " " + destination;
    const double now = ElapsedSec();
    bool fresh = false;
    AcquireSRWLockExclusive(&g_NetAllowedLock);
    const auto known = std::find_if(g_NetAllowedPairs.begin(), g_NetAllowedPairs.end(),
                                    [&key](const NetAllowedPair& pair) { return pair.key == key; });
    if (known != g_NetAllowedPairs.end()) {
        ++known->count;
        known->last = now;
    } else if (g_NetAllowedPairs.size() < kNetAllowedLogLimit) {
        g_NetAllowedPairs.push_back({key, api, from, destination, 1, now, now});
        fresh = true;
    }
    ReleaseSRWLockExclusive(&g_NetAllowedLock);
    if (fresh) {
        WriteLogLine("\"event\":\"net_allowed\",\"api\":\"" + std::string(api) + "\",\"from\":\"" +
                     JsonEscape(from) + "\",\"dest\":\"" + JsonEscape(destination) + "\",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(returnAddress))) + "\"");
    }
}

// The net_guard_summary event: totals and the refused attempts per destination.
void LogNetGuardSummary() {
    std::string line = "\"event\":\"net_guard_summary\",\"blocked\":" + std::to_string(g_NetBlockedCount) +
                       ",\"bind_changed\":" + std::to_string(g_NetBindCount) + ",\"allowed\":" +
                       std::to_string(g_NetAllowedCount) + ",\"destinations\":[";
    AcquireSRWLockShared(&g_NetBlockedLock);
    for (size_t i = 0; i < g_NetBlockedDestinations.size(); ++i) {
        const NetBlockedDestination& d = g_NetBlockedDestinations[i];
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + d.api + "\",\"dest\":\"" +
                JsonEscape(d.destination) + "\",\"caller\":\"" + JsonEscape(d.caller) +
                "\",\"count\":" + std::to_string(d.count) + "}";
    }
    ReleaseSRWLockShared(&g_NetBlockedLock);
    line += "],\"allowed_pairs\":[";
    AcquireSRWLockShared(&g_NetAllowedLock);
    for (size_t i = 0; i < g_NetAllowedPairs.size(); ++i) {
        const NetAllowedPair& pair = g_NetAllowedPairs[i];
        char times[64];
        std::snprintf(times, sizeof(times), ",\"first_s\":%.3f,\"last_s\":%.3f}", pair.first, pair.last);
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + pair.api + "\",\"from\":\"" +
                JsonEscape(pair.from) + "\",\"dest\":\"" + JsonEscape(pair.destination) +
                "\",\"count\":" + std::to_string(pair.count) + times;
    }
    ReleaseSRWLockShared(&g_NetAllowedLock);
    WriteLogLine(line + "]");
}

int RefuseSocketCall(const char* api, const char* kind, const std::string& destination,
                     const void* returnAddress) {
    LogNetBlocked(api, kind, destination, returnAddress);
    WSASetLastError(WSAEACCES);
    return SOCKET_ERROR;
}

void RefuseLookup(const char* api, const std::string& name, const void* returnAddress) {
    LogNetBlocked(api, "resolve", name, returnAddress);
    WSASetLastError(WSAHOST_NOT_FOUND);
}

std::string NameOrOwnHost(const char* name) {
    return name != nullptr ? std::string(name) : std::string("(this computer)");
}

std::string NameOrOwnHost(const wchar_t* name) {
    return name != nullptr ? WideToUtf8(name) : std::string("(this computer)");
}

int WSAAPI GuardConnect(SOCKET s, const sockaddr* name, int nameLength) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("connect", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "connect", name, nameLength, _ReturnAddress());
    return g_RealConnect(s, name, nameLength);
}

int WSAAPI GuardWSAConnect(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                           LPWSABUF calleeData, LPQOS sqos, LPQOS gqos) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("WSAConnect", "connect", FormatSockaddr(name, nameLength),
                                _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSAConnect", name, nameLength, _ReturnAddress());
    return g_RealWSAConnect(s, name, nameLength, callerData, calleeData, sqos, gqos);
}

BOOL WSAAPI GuardWSAConnectByNameA(SOCKET s, LPCSTR nodeName, LPCSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(nodeName)) {
        RefuseLookup("WSAConnectByNameA", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameA(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByNameW(SOCKET s, LPWSTR nodeName, LPWSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(WideToUtf8(nodeName))) {
        RefuseLookup("WSAConnectByNameW", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameW(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByList(SOCKET s, PSOCKET_ADDRESS_LIST list, LPDWORD localLength,
                                  LPSOCKADDR localAddress, LPDWORD remoteLength,
                                  LPSOCKADDR remoteAddress, const timeval* timeout,
                                  LPWSAOVERLAPPED reserved) {
    if (list != nullptr) {
        for (INT i = 0; i < list->iAddressCount; ++i) {
            const SOCKET_ADDRESS& entry = list->Address[i];
            if (!IsLocalDestination(entry.lpSockaddr, entry.iSockaddrLength)) {
                RefuseSocketCall("WSAConnectByList", "connect",
                                 FormatSockaddr(entry.lpSockaddr, entry.iSockaddrLength),
                                 _ReturnAddress());
                return FALSE;
            }
        }
    }
    return g_RealWSAConnectByList(s, list, localLength, localAddress, remoteLength, remoteAddress,
                                  timeout, reserved);
}

SOCKET WSAAPI GuardWSAJoinLeaf(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                               LPWSABUF calleeData, LPQOS sqos, LPQOS gqos, DWORD flags) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("WSAJoinLeaf", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return INVALID_SOCKET;
    }
    return g_RealWSAJoinLeaf(s, name, nameLength, callerData, calleeData, sqos, gqos, flags);
}

int WSAAPI GuardSendTo(SOCKET s, const char* buffer, int length, int flags, const sockaddr* to,
                       int toLength) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("sendto", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "sendto", to, toLength, _ReturnAddress());
    return g_RealSendTo(s, buffer, length, flags, to, toLength);
}

int WSAAPI GuardWSASendTo(SOCKET s, LPWSABUF buffers, DWORD bufferCount, LPDWORD sent, DWORD flags,
                          const sockaddr* to, int toLength, LPWSAOVERLAPPED overlapped,
                          LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("WSASendTo", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSASendTo", to, toLength, _ReturnAddress());
    return g_RealWSASendTo(s, buffers, bufferCount, sent, flags, to, toLength, overlapped, completion);
}

int WSAAPI GuardWSASendMsg(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                           LPWSAOVERLAPPED overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg", "send", FormatSockaddr(message->name, message->namelen),
                                _ReturnAddress());
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg", message->name, message->namelen, _ReturnAddress());
    }
    return g_RealWSASendMsg(s, message, flags, sent, overlapped, completion);
}

// The extension functions belong to the socket's provider; the wrappers ask for the real one
// on every call.
template <typename Fn>
Fn RealExtensionFunction(SOCKET s, GUID id) {
    Fn function = nullptr;
    DWORD bytes = 0;
    if (g_RealWSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof(id), &function,
                       sizeof(function), &bytes, nullptr, nullptr) != 0) {
        return nullptr;
    }
    return function;
}

BOOL PASCAL GuardConnectEx(SOCKET s, const sockaddr* name, int nameLength, PVOID sendBuffer,
                           DWORD sendLength, LPDWORD sent, LPOVERLAPPED overlapped) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("ConnectEx", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return FALSE;
    }
    const LPFN_CONNECTEX real = RealExtensionFunction<LPFN_CONNECTEX>(s, WSAID_CONNECTEX);
    if (real == nullptr) {
        return FALSE;
    }
    NoteAllowedDestination(s, "ConnectEx", name, nameLength, _ReturnAddress());
    return real(s, name, nameLength, sendBuffer, sendLength, sent, overlapped);
}

INT PASCAL GuardSendMsgExtension(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                                 LPWSAOVERLAPPED overlapped,
                                 LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg (extension)", "send",
                                FormatSockaddr(message->name, message->namelen), _ReturnAddress());
    }
    const LPFN_WSASENDMSG real = RealExtensionFunction<LPFN_WSASENDMSG>(s, WSAID_WSASENDMSG);
    if (real == nullptr) {
        return SOCKET_ERROR;
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg (extension)", message->name, message->namelen,
                               _ReturnAddress());
    }
    return real(s, message, flags, sent, overlapped, completion);
}

int WSAAPI GuardWSAIoctl(SOCKET s, DWORD code, LPVOID input, DWORD inputLength, LPVOID output,
                         DWORD outputLength, LPDWORD returned, LPWSAOVERLAPPED overlapped,
                         LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    const int result = g_RealWSAIoctl(s, code, input, inputLength, output, outputLength, returned,
                                      overlapped, completion);
    if (result != 0 || code != SIO_GET_EXTENSION_FUNCTION_POINTER || input == nullptr ||
        inputLength < sizeof(GUID) || output == nullptr || outputLength < sizeof(void*)) {
        return result;
    }
    const GUID& id = *static_cast<const GUID*>(input);
    const GUID connectEx = WSAID_CONNECTEX;
    const GUID sendMsg = WSAID_WSASENDMSG;
    if (IsEqualGUID(id, connectEx)) {
        *static_cast<LPFN_CONNECTEX*>(output) = &GuardConnectEx;
    } else if (IsEqualGUID(id, sendMsg)) {
        *static_cast<LPFN_WSASENDMSG*>(output) = &GuardSendMsgExtension;
    }
    return result;
}

bool IsMulticastJoin(int level, int option) {
    if (level == IPPROTO_IP) {
        return option == IP_ADD_MEMBERSHIP || option == IP_ADD_SOURCE_MEMBERSHIP ||
               option == MCAST_JOIN_GROUP || option == MCAST_JOIN_SOURCE_GROUP;
    }
    if (level == IPPROTO_IPV6) {
        return option == IPV6_ADD_MEMBERSHIP || option == MCAST_JOIN_GROUP ||
               option == MCAST_JOIN_SOURCE_GROUP;
    }
    return false;
}

int WSAAPI GuardSetSockOpt(SOCKET s, int level, int option, const char* value, int valueLength) {
    if (IsMulticastJoin(level, option)) {
        std::string group = "group";
        if (level == IPPROTO_IP && option == IP_ADD_MEMBERSHIP && value != nullptr &&
            valueLength >= static_cast<int>(sizeof(ip_mreq))) {
            group = FormatRawAddress(value, 4, AF_INET);
        } else if (level == IPPROTO_IPV6 && option == IPV6_ADD_MEMBERSHIP && value != nullptr &&
                   valueLength >= static_cast<int>(sizeof(ipv6_mreq))) {
            group = FormatRawAddress(value, 16, AF_INET6);
        }
        return RefuseSocketCall("setsockopt", "multicast_join", group, _ReturnAddress());
    }
    return g_RealSetSockOpt(s, level, option, value, valueLength);
}

int WSAAPI GuardBind(SOCKET s, const sockaddr* name, int nameLength) {
    if (name != nullptr && name->sa_family == AF_INET &&
        nameLength >= static_cast<int>(sizeof(sockaddr_in)) &&
        !IsLoopbackIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr) &&
        !IsOwnIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr)) {
        sockaddr_in local = *reinterpret_cast<const sockaddr_in*>(name);
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), sizeof(local)) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    if (name != nullptr && name->sa_family == AF_INET6 && nameLength >= kMinSockaddrIn6Length &&
        !IsLoopbackIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr) &&
        !IsOwnIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr)) {
        sockaddr_in6 local{};
        const int length = (std::min)(nameLength, static_cast<int>(sizeof(local)));
        std::memcpy(&local, name, static_cast<size_t>(length));
        std::memset(&local.sin6_addr, 0, sizeof(local.sin6_addr));
        local.sin6_addr.s6_addr[15] = 1;
        local.sin6_scope_id = 0;
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), length);
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), length) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    return g_RealBind(s, name, nameLength);
}

hostent* WSAAPI GuardGetHostByName(const char* name) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("gethostbyname", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByName(name);
}

hostent* WSAAPI GuardGetHostByAddr(const char* address, int length, int family) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("gethostbyaddr", FormatRawAddress(address, length, family), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByAddr(address, length, family);
}

// A null node name asks for this computer's wildcard or loopback addresses, which needs no
// resolver.
INT WSAAPI GuardGetAddrInfo(PCSTR node, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    if (node != nullptr && !IsLocalHostName(node)) {
        RefuseLookup("getaddrinfo", node, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfo(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoW(PCWSTR node, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    if (node != nullptr && !IsLocalHostName(WideToUtf8(node))) {
        RefuseLookup("GetAddrInfoW", WideToUtf8(node), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoW(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoExA(PCSTR name, PCSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXA* hints, PADDRINFOEXA* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(name)) {
        RefuseLookup("GetAddrInfoExA", name, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExA(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

INT WSAAPI GuardGetAddrInfoExW(PCWSTR name, PCWSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXW* hints, PADDRINFOEXW* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("GetAddrInfoExW", WideToUtf8(name), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExW(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

HANDLE WSAAPI GuardAsyncGetHostByName(HWND window, u_int message, const char* name, char* buffer,
                                      int bufferLength) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("WSAAsyncGetHostByName", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByName(window, message, name, buffer, bufferLength);
}

HANDLE WSAAPI GuardAsyncGetHostByAddr(HWND window, u_int message, const char* address, int length,
                                      int family, char* buffer, int bufferLength) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("WSAAsyncGetHostByAddr", FormatRawAddress(address, length, family),
                     _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByAddr(window, message, address, length, family, buffer, bufferLength);
}

// Only a host name wanted without NI_NUMERICHOST needs a resolver.
bool NeedsReverseLookup(const SOCKADDR* address, socklen_t length, DWORD hostLength, INT flags) {
    return hostLength != 0 && (flags & NI_NUMERICHOST) == 0 && !IsLocalDestination(address, length);
}

INT WSAAPI GuardGetNameInfo(const SOCKADDR* address, socklen_t length, PCHAR host, DWORD hostLength,
                            PCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("getnameinfo", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfo(address, length, host, hostLength, service, serviceLength, flags);
}

INT WSAAPI GuardGetNameInfoW(const SOCKADDR* address, socklen_t length, PWCHAR host,
                             DWORD hostLength, PWCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("GetNameInfoW", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfoW(address, length, host, hostLength, service, serviceLength, flags);
}

// A query without a service instance name (network list, provider enumeration) names no host.
INT WSAAPI GuardLookupServiceBeginA(LPWSAQUERYSETA query, DWORD flags, LPHANDLE lookup) {
#pragma warning(suppress : 4996)  // the ANSI query set is deprecated, still exported
    const char* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != '\0' && !IsLocalHostName(name)) {
        RefuseLookup("WSALookupServiceBeginA", name, _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginA(query, flags, lookup);
}

INT WSAAPI GuardLookupServiceBeginW(LPWSAQUERYSETW query, DWORD flags, LPHANDLE lookup) {
    const wchar_t* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != L'\0' && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("WSALookupServiceBeginW", WideToUtf8(name), _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginW(query, flags, lookup);
}

struct NetGuardHook {
    const char* name;
    void* replacement;
    void** original;
    uint8_t* target;
    uint8_t savedBytes[8];
    size_t savedLength;
    uint8_t* savedAt;
};

NetGuardHook g_NetGuardHooks[] = {
    {"connect", reinterpret_cast<void*>(&GuardConnect), reinterpret_cast<void**>(&g_RealConnect)},
    {"WSAConnect", reinterpret_cast<void*>(&GuardWSAConnect), reinterpret_cast<void**>(&g_RealWSAConnect)},
    {"WSAConnectByNameA", reinterpret_cast<void*>(&GuardWSAConnectByNameA),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameA)},
    {"WSAConnectByNameW", reinterpret_cast<void*>(&GuardWSAConnectByNameW),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameW)},
    {"WSAConnectByList", reinterpret_cast<void*>(&GuardWSAConnectByList),
     reinterpret_cast<void**>(&g_RealWSAConnectByList)},
    {"WSAJoinLeaf", reinterpret_cast<void*>(&GuardWSAJoinLeaf), reinterpret_cast<void**>(&g_RealWSAJoinLeaf)},
    {"sendto", reinterpret_cast<void*>(&GuardSendTo), reinterpret_cast<void**>(&g_RealSendTo)},
    {"WSASendTo", reinterpret_cast<void*>(&GuardWSASendTo), reinterpret_cast<void**>(&g_RealWSASendTo)},
    {"WSASendMsg", reinterpret_cast<void*>(&GuardWSASendMsg), reinterpret_cast<void**>(&g_RealWSASendMsg)},
    {"WSAIoctl", reinterpret_cast<void*>(&GuardWSAIoctl), reinterpret_cast<void**>(&g_RealWSAIoctl)},
    {"setsockopt", reinterpret_cast<void*>(&GuardSetSockOpt), reinterpret_cast<void**>(&g_RealSetSockOpt)},
    {"bind", reinterpret_cast<void*>(&GuardBind), reinterpret_cast<void**>(&g_RealBind)},
    {"gethostbyname", reinterpret_cast<void*>(&GuardGetHostByName),
     reinterpret_cast<void**>(&g_RealGetHostByName)},
    {"gethostbyaddr", reinterpret_cast<void*>(&GuardGetHostByAddr),
     reinterpret_cast<void**>(&g_RealGetHostByAddr)},
    {"getaddrinfo", reinterpret_cast<void*>(&GuardGetAddrInfo), reinterpret_cast<void**>(&g_RealGetAddrInfo)},
    {"GetAddrInfoW", reinterpret_cast<void*>(&GuardGetAddrInfoW), reinterpret_cast<void**>(&g_RealGetAddrInfoW)},
    {"GetAddrInfoExA", reinterpret_cast<void*>(&GuardGetAddrInfoExA),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExA)},
    {"GetAddrInfoExW", reinterpret_cast<void*>(&GuardGetAddrInfoExW),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExW)},
    {"WSAAsyncGetHostByName", reinterpret_cast<void*>(&GuardAsyncGetHostByName),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByName)},
    {"WSAAsyncGetHostByAddr", reinterpret_cast<void*>(&GuardAsyncGetHostByAddr),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByAddr)},
    {"getnameinfo", reinterpret_cast<void*>(&GuardGetNameInfo), reinterpret_cast<void**>(&g_RealGetNameInfo)},
    {"GetNameInfoW", reinterpret_cast<void*>(&GuardGetNameInfoW), reinterpret_cast<void**>(&g_RealGetNameInfoW)},
    {"WSALookupServiceBeginA", reinterpret_cast<void*>(&GuardLookupServiceBeginA),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginA)},
    {"WSALookupServiceBeginW", reinterpret_cast<void*>(&GuardLookupServiceBeginW),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginW)},
};

uint8_t* g_TrampolineArena = nullptr;
size_t g_TrampolineArenaUsed = 0;
constexpr size_t kTrampolineArenaSize = 4096;
constexpr size_t kTrampolineSlotSize = 32;
constexpr size_t kJumpLength = 5;

uint8_t* AllocateTrampoline() {
    if (g_TrampolineArena == nullptr) {
        g_TrampolineArena = static_cast<uint8_t*>(VirtualAlloc(
            nullptr, kTrampolineArenaSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (g_TrampolineArena == nullptr) {
            return nullptr;
        }
        std::memset(g_TrampolineArena, 0xCC, kTrampolineArenaSize);
    }
    if (g_TrampolineArenaUsed + kTrampolineSlotSize > kTrampolineArenaSize) {
        return nullptr;
    }
    uint8_t* slot = g_TrampolineArena + g_TrampolineArenaUsed;
    g_TrampolineArenaUsed += kTrampolineSlotSize;
    return slot;
}

int32_t RelativeOffset(const uint8_t* instructionEnd, const void* destination) {
    return static_cast<int32_t>(reinterpret_cast<uintptr_t>(destination) -
                                reinterpret_cast<uintptr_t>(instructionEnd));
}

// The bytes after an opcode taken by its ModRM operand (ModRM, SIB, displacement), 32-bit
// addressing.
size_t ModRmLength(const uint8_t* modRm) {
    const uint8_t mod = static_cast<uint8_t>(modRm[0] >> 6);
    const uint8_t rm = static_cast<uint8_t>(modRm[0] & 7);
    if (mod == 3) {
        return 1;
    }
    size_t length = 1;
    if (rm == 4) {
        length += 1;
        if (mod == 0 && (modRm[1] & 7) == 5) {
            length += 4;
        }
    } else if (mod == 0 && rm == 5) {
        length += 4;
    }
    if (mod == 1) {
        length += 1;
    } else if (mod == 2) {
        length += 4;
    }
    return length;
}

// Length of a function-entry instruction that still works when copied to the trampoline
// (relative is set for a call or jump whose rel32 operand needs adjusting); 0 for anything the
// guard does not move.
size_t MovableInstructionLength(const uint8_t* code, bool& relative) {
    relative = false;
    size_t prefixes = 0;
    bool operandSize16 = false;
    while (prefixes < 2 && (code[prefixes] == 0x64 || code[prefixes] == 0x65 || code[prefixes] == 0x66)) {
        operandSize16 = operandSize16 || code[prefixes] == 0x66;
        ++prefixes;
    }
    const uint8_t* op = code + prefixes;
    if (op[0] >= 0x50 && op[0] <= 0x5F) {  // push / pop register
        return prefixes + 1;
    }
    if (op[0] >= 0xB8 && op[0] <= 0xBF) {  // mov register, immediate
        return prefixes + (operandSize16 ? 3 : 5);
    }
    switch (op[0]) {
    case 0x90:  // nop
        return prefixes + 1;
    case 0x6A:  // push imm8
        return prefixes + 2;
    case 0x68:  // push imm32
        return prefixes + 5;
    case 0xA1:  // mov eax, [moffs32]
    case 0xA3:  // mov [moffs32], eax
        return prefixes + 5;
    case 0xE8:  // call rel32
    case 0xE9:  // jmp rel32
        if (prefixes != 0) {
            return 0;
        }
        relative = true;
        return 5;
    case 0x01: case 0x03: case 0x09: case 0x0B: case 0x21: case 0x23: case 0x29: case 0x2B:
    case 0x31: case 0x33: case 0x39: case 0x3B: case 0x84: case 0x85: case 0x87: case 0x88:
    case 0x89: case 0x8A: case 0x8B: case 0x8D:
        return prefixes + 1 + ModRmLength(op + 1);
    case 0x80: case 0x83: case 0xC6:  // group 1 / mov with imm8
        return prefixes + 1 + ModRmLength(op + 1) + 1;
    case 0x81: case 0xC7:  // group 1 / mov with imm32
        return prefixes + 1 + ModRmLength(op + 1) + (operandSize16 ? 2 : 4);
    case 0xFF: {  // inc, dec, call, jmp, push r/m: absolute or register operand
        const uint8_t reg = static_cast<uint8_t>((op[1] >> 3) & 7);
        if (reg == 7) {
            return 0;
        }
        return prefixes + 1 + ModRmLength(op + 1);
    }
    default:
        return 0;
    }
}

bool WriteCode(uint8_t* at, const uint8_t* bytes, size_t length) {
    DWORD oldProtect = 0;
    if (!VirtualProtect(at, length, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(at, bytes, length);
    DWORD ignored = 0;
    VirtualProtect(at, length, oldProtect, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, length);
    return true;
}

std::string HexBytes(const uint8_t* bytes, size_t length) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < length; ++i) {
        out.push_back(kDigits[bytes[i] >> 4]);
        out.push_back(kDigits[bytes[i] & 15]);
    }
    return out;
}

// A hot-patchable entry (mov edi, edi after five bytes of padding) takes a long jump in the
// padding and a two-byte short jump over the entry; the original continues after mov edi, edi.
bool InstallHotpatchHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    if (target[0] != 0x8B || target[1] != 0xFF) {
        return false;
    }
    for (int i = 1; i <= static_cast<int>(kJumpLength); ++i) {
        if (target[-i] != 0xCC && target[-i] != 0x90) {
            return false;
        }
    }
    uint8_t* pad = target - kJumpLength;
    std::memcpy(hook.savedBytes, pad, kJumpLength + 2);
    hook.savedAt = pad;
    hook.savedLength = kJumpLength + 2;
    uint8_t longJump[kJumpLength] = {0xE9};
    const int32_t rel = RelativeOffset(pad + kJumpLength, hook.replacement);
    std::memcpy(longJump + 1, &rel, sizeof(rel));
    if (!WriteCode(pad, longJump, sizeof(longJump))) {
        return false;
    }
    *hook.original = target + 2;
    const uint8_t shortJump[2] = {0xEB, static_cast<uint8_t>(-static_cast<int>(kJumpLength + 2))};
    return WriteCode(target, shortJump, sizeof(shortJump));
}

// Any other entry: whole instructions covering five bytes move to a trampoline that jumps back,
// and the entry becomes a jump to the replacement.
bool InstallTrampolineHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    uint8_t* trampoline = AllocateTrampoline();
    if (trampoline == nullptr) {
        return false;
    }
    size_t copied = 0;
    while (copied < kJumpLength) {
        bool relative = false;
        const size_t length = MovableInstructionLength(target + copied, relative);
        if (length == 0 || copied + length + kJumpLength > kTrampolineSlotSize) {
            return false;
        }
        std::memcpy(trampoline + copied, target + copied, length);
        if (relative) {
            int32_t rel = 0;
            std::memcpy(&rel, target + copied + 1, sizeof(rel));
            const uint8_t* destination = target + copied + length + rel;
            const int32_t moved = RelativeOffset(trampoline + copied + length, destination);
            std::memcpy(trampoline + copied + 1, &moved, sizeof(moved));
        }
        copied += length;
    }
    trampoline[copied] = 0xE9;
    const int32_t back = RelativeOffset(trampoline + copied + kJumpLength, target + copied);
    std::memcpy(trampoline + copied + 1, &back, sizeof(back));

    uint8_t entry[kTrampolineSlotSize];
    std::memset(entry, 0xCC, sizeof(entry));
    entry[0] = 0xE9;
    const int32_t rel = RelativeOffset(target + kJumpLength, hook.replacement);
    std::memcpy(entry + 1, &rel, sizeof(rel));
    if (copied > sizeof(hook.savedBytes)) {
        return false;
    }
    hook.savedLength = copied;
    std::memcpy(hook.savedBytes, target, copied);
    hook.savedAt = target;
    *hook.original = trampoline;
    return WriteCode(target, entry, copied);
}

bool g_NetGuardInstalled = false;
// Exit code of a process whose guard could not be completed.
constexpr UINT kNetGuardFailedExitCode = 0x4E47;
// FL_PROBE_ROLE: "server" (FLServer.exe, also taken from the executable name), "client" (the
// game in a multiplayer run) or "guard_test" (the network guard test program); empty in
// single-player runs.
std::string g_ProbeRole;

// Logs net_guard; false when a function that exists could not be hooked.
bool InstallNetworkGuard() {
    ReadOwnAddresses();
    HMODULE ws2 = GetModuleHandleA("ws2_32.dll");
    std::string functions;
    std::string failed;
    std::string absent;
    int hooked = 0;
    for (NetGuardHook& hook : g_NetGuardHooks) {
        hook.target = ws2 != nullptr ? reinterpret_cast<uint8_t*>(GetProcAddress(ws2, hook.name)) : nullptr;
        if (hook.target == nullptr) {
            absent += std::string(absent.empty() ? "" : ",") + hook.name;
            continue;
        }
        const NetGuardHook* alias = nullptr;
        for (const NetGuardHook& other : g_NetGuardHooks) {
            if (&other == &hook) {
                break;
            }
            if (other.target == hook.target) {
                alias = &other;
            }
        }
        const std::string prologue = HexBytes(hook.target, 8);
        std::string method;
        if (alias != nullptr) {
            *hook.original = *alias->original;
            method = std::string("alias of ") + alias->name;
        } else if (InstallHotpatchHook(hook)) {
            method = "hotpatch";
        } else if (InstallTrampolineHook(hook)) {
            method = "trampoline";
        } else {
            failed += std::string(failed.empty() ? "" : ",") + hook.name + " (" + prologue + ")";
            continue;
        }
        ++hooked;
        if (!functions.empty()) {
            functions += ",";
        }
        functions += "{\"name\":\"" + std::string(hook.name) + "\",\"module\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(hook.target))) + "\",\"method\":\"" + method +
                     "\",\"entry\":\"" + prologue + "\"}";
    }
    if (g_TrampolineArena != nullptr) {
        DWORD ignored = 0;
        VirtualProtect(g_TrampolineArena, kTrampolineArenaSize, PAGE_EXECUTE_READ, &ignored);
    }

    // wsock32.dll forwards its socket functions to ws2_32.dll; its own setsockopt calls
    // ws2_32.dll's after translating the Winsock 1 option numbers.
    std::string wsock32 = "not loaded";
    if (HMODULE ws1 = GetModuleHandleA("wsock32.dll")) {
        wsock32 = "forwards";
        for (const char* name : {"connect", "sendto", "bind", "gethostbyname", "gethostbyaddr"}) {
            if (GetProcAddress(ws1, name) != GetProcAddress(ws2, name)) {
                wsock32 = std::string("own ") + name;
            }
        }
    }
    const bool ok = ws2 != nullptr && failed.empty();
    g_NetGuardInstalled = hooked > 0;
    WriteLogLine("\"event\":\"net_guard\",\"ok\":" + std::string(ok ? "true" : "false") +
                 ",\"hooked\":" + std::to_string(hooked) + ",\"failed\":\"" + JsonEscape(failed) +
                 "\",\"absent\":\"" + absent + "\",\"wsock32\":\"" + wsock32 + "\",\"functions\":[" +
                 functions + "]");
    return ok;
}

// The original bytes go back before DACOM unloads the probe.
void RemoveNetworkGuard() {
    if (!g_NetGuardInstalled) {
        return;
    }
    for (NetGuardHook& hook : g_NetGuardHooks) {
        if (hook.savedAt != nullptr && hook.savedLength != 0) {
            WriteCode(hook.savedAt, hook.savedBytes, hook.savedLength);
            hook.savedAt = nullptr;
        }
    }
    g_NetGuardInstalled = false;
}

// IDirectPlay8Server::Host starts dpnsvr.exe, a separate process outside the guard that answers
// enumeration queries from the network on port 6073, unless the session flags carry
// DPNSESSION_NODPNSVR. The probe adds the flag: DALib.dll's CoCreateInstance is hooked, and the
// Host entry of the DirectPlay server's interface table is replaced when the first server
// object is created. The client finds the server at its own port, so DPNSVR is not needed.
struct DpnApplicationDesc {
    DWORD size;
    DWORD flags;
    GUID instance;
    GUID application;
    DWORD maxPlayers;
    DWORD currentPlayers;
    WCHAR* sessionName;
    WCHAR* password;
    void* reservedData;
    DWORD reservedDataSize;
    void* applicationReservedData;
    DWORD applicationReservedDataSize;
};

constexpr DWORD kDpnSessionNoDpnSvr = 0x40;
constexpr size_t kDirectPlay8ServerHostSlot = 13;
const GUID kClsidDirectPlay8Server = {
    0xda825e1b, 0x6830, 0x43d7, {0x83, 0x5d, 0x0b, 0x5a, 0xd8, 0x29, 0x56, 0xa2}};

using FnCoCreateInstance = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
using FnDirectPlay8ServerHost = HRESULT(STDMETHODCALLTYPE*)(void*, const DpnApplicationDesc*, void**,
                                                            DWORD, const void*, const void*, void*,
                                                            DWORD);
FnCoCreateInstance g_RealCoCreateInstance = nullptr;
FnDirectPlay8ServerHost g_RealDirectPlay8ServerHost = nullptr;

HRESULT STDMETHODCALLTYPE HookDirectPlay8ServerHost(void* server, const DpnApplicationDesc* desc,
                                                    void** devices, DWORD deviceCount,
                                                    const void* security, const void* credentials,
                                                    void* playerContext, DWORD flags) {
    if (desc == nullptr) {
        return g_RealDirectPlay8ServerHost(server, desc, devices, deviceCount, security, credentials,
                                           playerContext, flags);
    }
    DpnApplicationDesc local = *desc;
    local.flags |= kDpnSessionNoDpnSvr;
    const HRESULT hr = g_RealDirectPlay8ServerHost(server, &local, devices, deviceCount, security,
                                                   credentials, playerContext, flags);
    char msg[192];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dplay_host\",\"session_flags\":%lu,\"applied\":%lu,\"devices\":%lu,"
                  "\"hr\":\"0x%08lX\",\"ok\":%s",
                  static_cast<unsigned long>(desc->flags), static_cast<unsigned long>(local.flags),
                  static_cast<unsigned long>(deviceCount), static_cast<unsigned long>(hr),
                  SUCCEEDED(hr) ? "true" : "false");
    WriteLogLine(msg);
    return hr;
}

void PatchDirectPlay8ServerHost(void* server) {
    void** table = *static_cast<void***>(server);
    void** slot = &table[kDirectPlay8ServerHostSlot];
    if (*slot == reinterpret_cast<void*>(&HookDirectPlay8ServerHost)) {
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DirectPlay server Host entry not writable\"");
        return;
    }
    g_RealDirectPlay8ServerHost = reinterpret_cast<FnDirectPlay8ServerHost>(*slot);
    *slot = reinterpret_cast<void*>(&HookDirectPlay8ServerHost);
    DWORD ignored = 0;
    VirtualProtect(slot, sizeof(void*), oldProtect, &ignored);
}

// DirectPlay messages and connects (multiplayer roles): the message handler DALib passes to
// Initialize is wrapped, and the session-level messages are logged as `dplay_message` (connect
// result, a client's connect indication with its address and the answer, players created and
// destroyed, the end of the session); IDirectPlay8Client::Connect is logged as `dplay_connect`
// with the host and device addresses.
using FnDpnMessageHandler = HRESULT(WINAPI*)(void* context, DWORD type, void* message);
using FnDirectPlay8Initialize = HRESULT(STDMETHODCALLTYPE*)(void* self, void* context, FnDpnMessageHandler handler,
                                                            DWORD flags);
using FnDirectPlay8ClientConnect = HRESULT(STDMETHODCALLTYPE*)(void* self, const void* appDesc, void* host,
                                                               void* device, const void* security,
                                                               const void* credentials, const void* userData,
                                                               DWORD userDataSize, void* asyncContext,
                                                               DWORD* asyncHandle, DWORD flags);
using FnDirectPlay8AddressGetUrlA = HRESULT(STDMETHODCALLTYPE*)(void* self, char* url, DWORD* chars);
constexpr size_t kDirectPlay8InitializeSlot = 3;
constexpr size_t kDirectPlay8ClientConnectSlot = 7;
constexpr size_t kDirectPlay8AddressGetUrlASlot = 10;
// IDirectPlay8Address::AddComponent (name, data, size in bytes, DPNA_DATATYPE_*).
using FnDirectPlay8AddressAddComponent = HRESULT(STDMETHODCALLTYPE*)(void* self, const wchar_t* name,
                                                                     const void* data, DWORD size, DWORD type);
constexpr size_t kDirectPlay8AddressAddComponentSlot = 18;
constexpr DWORD kDpnMsgConnectComplete = 0xFFFF0005;
constexpr DWORD kDpnMsgCreatePlayer = 0xFFFF0007;
constexpr DWORD kDpnMsgDestroyPlayer = 0xFFFF0009;
constexpr DWORD kDpnMsgIndicateConnect = 0xFFFF000E;
constexpr DWORD kDpnMsgIndicatedConnectAborted = 0xFFFF000F;
constexpr DWORD kDpnMsgTerminateSession = 0xFFFF0016;
const GUID kClsidDirectPlay8Client = {
    0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};

FnDirectPlay8Initialize g_RealServerInitialize = nullptr;
FnDirectPlay8Initialize g_RealClientInitialize = nullptr;
FnDirectPlay8ClientConnect g_RealClientConnect = nullptr;
SRWLOCK g_DpnHandlerLock = SRWLOCK_INIT;
std::vector<std::pair<void*, FnDpnMessageHandler>> g_DpnHandlers;

void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original);

std::string DirectPlayAddressUrl(void* address) {
    if (address == nullptr) {
        return "";
    }
    char url[512] = {};
    DWORD chars = sizeof(url);
    const auto getUrl = reinterpret_cast<FnDirectPlay8AddressGetUrlA>(
        (*static_cast<void***>(address))[kDirectPlay8AddressGetUrlASlot]);
    return SUCCEEDED(getUrl(address, url, &chars)) ? std::string(url) : std::string("?");
}

void CountGameEvent(const std::string& name);

// Logs the session-level DirectPlay messages as `dplay_message` and counts each under
// `dplay.<kind>` for wait_event. The answers to the client's host enumeration reach a handler the
// probe does not wrap; HookOnAddHost counts them.
// receive_delay_ms (client): DPN_MSGID_RECEIVE messages are copied and handed to the game's
// handler by ReceiveDelayThread that much later, in the order they came. DirectPlay keeps its
// own buffer (the hook returns S_OK); the game's handler gets a copy of the data without a buffer
// handle, so DALib returns no buffer for it. The copies are kept until the process ends. Delivery
// stops once the quit is posted.
constexpr DWORD kDpnMsgReceive = 0xFFFF0011;
double WallClockMs();
struct DelayedReceive {
    double dueMs;
    void* context;
    FnDpnMessageHandler handler;
    unsigned char header[64];
};
SRWLOCK g_DelayedReceiveLock = SRWLOCK_INIT;
std::deque<DelayedReceive> g_DelayedReceives;
HANDLE g_DelayedReceiveThread = nullptr;
volatile LONG g_DelayedReceiveCount = 0;

DWORD WINAPI ReceiveDelayThread(void*) {
    for (;;) {
        DelayedReceive item = {};
        bool due = false;
        AcquireSRWLockExclusive(&g_DelayedReceiveLock);
        if (!g_DelayedReceives.empty() && g_DelayedReceives.front().dueMs <= WallClockMs()) {
            item = g_DelayedReceives.front();
            g_DelayedReceives.pop_front();
            due = true;
        }
        ReleaseSRWLockExclusive(&g_DelayedReceiveLock);
        if (g_QuitPosted) {
            return 0;
        }
        if (!due) {
            Sleep(1);
            continue;
        }
        __try {
            item.handler(item.context, kDpnMsgReceive, item.header);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

bool DelayReceive(void* context, FnDpnMessageHandler original, const void* message) {
    const auto* words = static_cast<const DWORD*>(message);
    const DWORD headerSize = (std::min)(static_cast<DWORD>(64), words[0]);
    // DPNMSG_RECEIVE: dwSize, dpnidSender, pvPlayerContext, pReceiveData, dwReceiveDataSize,
    // hBufferHandle, ...
    if (headerSize < 24) {
        return false;
    }
    DelayedReceive item = {};
    item.dueMs = WallClockMs() + g_Config.receiveDelayMs;
    item.context = context;
    item.handler = original;
    std::memcpy(item.header, message, headerSize);
    const DWORD dataSize = words[4];
    auto* copy = new unsigned char[dataSize > 0 ? dataSize : 1];
    if (dataSize > 0) {
        std::memcpy(copy, reinterpret_cast<const void*>(static_cast<uintptr_t>(words[3])), dataSize);
    }
    unsigned char* const data = copy;
    std::memcpy(item.header + 12, &data, sizeof(data));
    const DWORD noHandle = 0;
    std::memcpy(item.header + 20, &noHandle, sizeof(noHandle));
    AcquireSRWLockExclusive(&g_DelayedReceiveLock);
    g_DelayedReceives.push_back(item);
    if (g_DelayedReceiveThread == nullptr) {
        g_DelayedReceiveThread = CreateThread(nullptr, 0, &ReceiveDelayThread, nullptr, 0, nullptr);
    }
    ReleaseSRWLockExclusive(&g_DelayedReceiveLock);
    if (InterlockedIncrement(&g_DelayedReceiveCount) == 1) {
        WriteLogLine("\"event\":\"receive_delay\",\"ms\":" + std::to_string(g_Config.receiveDelayMs));
    }
    return true;
}

HRESULT WINAPI HookDpnMessageHandler(void* context, DWORD type, void* message) {
    FnDpnMessageHandler original = nullptr;
    AcquireSRWLockShared(&g_DpnHandlerLock);
    for (const auto& entry : g_DpnHandlers) {
        if (entry.first == context) {
            original = entry.second;
        }
    }
    ReleaseSRWLockShared(&g_DpnHandlerLock);
    if (type == kDpnMsgReceive && original != nullptr && g_Config.receiveDelayMs > 0 && g_ProbeRole == "client" &&
        message != nullptr && DelayReceive(context, original, message)) {
        return S_OK;
    }
    const HRESULT result = original != nullptr ? original(context, type, message) : E_FAIL;
    const auto* words = static_cast<const DWORD*>(message);
    char msg[640];
    msg[0] = '\0';
    const char* kind = nullptr;
    switch (type) {
    case kDpnMsgConnectComplete:
        kind = "connect_complete";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"connect_complete\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgTerminateSession:
        kind = "terminate_session";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"terminate_session\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgCreatePlayer:
        kind = "create_player";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"create_player\",\"player\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgDestroyPlayer:
        kind = "destroy_player";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"destroy_player\",\"player\":\"0x%08lX\",\"reason\":%lu",
                      static_cast<unsigned long>(words[1]), static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgIndicateConnect:
        kind = "indicate_connect";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"indicate_connect\",\"player_address\":\"%s\","
                      "\"answer\":\"0x%08lX\"",
                      JsonEscape(DirectPlayAddressUrl(reinterpret_cast<void*>(static_cast<uintptr_t>(words[7]))))
                          .c_str(),
                      static_cast<unsigned long>(result));
        break;
    case kDpnMsgIndicatedConnectAborted:
        kind = "indicated_connect_aborted";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"indicated_connect_aborted\"");
        break;
    default:
        break;
    }
    if (kind != nullptr) {
        WriteLogLine(msg);
        CountGameEvent(std::string("dplay.") + kind);
    }
    return result;
}

HRESULT DirectPlayInitialize(FnDirectPlay8Initialize real, void* self, void* context,
                             FnDpnMessageHandler handler, DWORD flags) {
    if (handler == nullptr) {
        return real(self, context, handler, flags);
    }
    AcquireSRWLockExclusive(&g_DpnHandlerLock);
    g_DpnHandlers.emplace_back(context, handler);
    ReleaseSRWLockExclusive(&g_DpnHandlerLock);
    return real(self, context, &HookDpnMessageHandler, flags);
}

HRESULT STDMETHODCALLTYPE HookServerInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealServerInitialize, self, context, handler, flags);
}

HRESULT STDMETHODCALLTYPE HookClientInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealClientInitialize, self, context, handler, flags);
}

// The host address of the client's last IDirectPlay8Client::Connect (client_report refuses to
// send unless it names 127.0.0.1).
std::string g_LastConnectHost;

HRESULT STDMETHODCALLTYPE HookClientConnect(void* self, const void* appDesc, void* host, void* device,
                                            const void* security, const void* credentials,
                                            const void* userData, DWORD userDataSize, void* asyncContext,
                                            DWORD* asyncHandle, DWORD flags) {
    if (g_Config.mpConnectLoopback && host != nullptr) {
        const std::string before = DirectPlayAddressUrl(host);
        static const wchar_t kLoopback[] = L"127.0.0.1";
        const auto addComponent = reinterpret_cast<FnDirectPlay8AddressAddComponent>(
            (*static_cast<void***>(host))[kDirectPlay8AddressAddComponentSlot]);
        const HRESULT set = addComponent(host, L"hostname", kLoopback, sizeof(kLoopback), 1);  // DPNA_DATATYPE_STRING
        char setResult[16];
        std::snprintf(setResult, sizeof(setResult), "0x%08lX", static_cast<unsigned long>(set));
        WriteLogLine("\"event\":\"dplay_connect_loopback\",\"from\":\"" + JsonEscape(before) + "\",\"to\":\"" +
                     JsonEscape(DirectPlayAddressUrl(host)) + "\",\"hr\":\"" + setResult + "\"");
    }
    const HRESULT hr = g_RealClientConnect(self, appDesc, host, device, security, credentials, userData,
                                           userDataSize, asyncContext, asyncHandle, flags);
    g_LastConnectHost = DirectPlayAddressUrl(host);
    char result[16];
    std::snprintf(result, sizeof(result), "0x%08lX", static_cast<unsigned long>(hr));
    WriteLogLine("\"event\":\"dplay_connect\",\"host\":\"" + JsonEscape(DirectPlayAddressUrl(host)) +
                 "\",\"device\":\"" + JsonEscape(DirectPlayAddressUrl(device)) + "\",\"hr\":\"" + result + "\"");
    return hr;
}

HRESULT WINAPI HookCoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD context, REFIID iid,
                                    LPVOID* object) {
    const HRESULT hr = g_RealCoCreateInstance(clsid, outer, context, iid, object);
    if (FAILED(hr) || object == nullptr || *object == nullptr) {
        return hr;
    }
    if (IsEqualCLSID(clsid, kClsidDirectPlay8Server)) {
        PatchDirectPlay8ServerHost(*object);
        if (!g_ProbeRole.empty()) {
            ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookServerInitialize),
                              reinterpret_cast<void**>(&g_RealServerInitialize));
        }
    } else if (IsEqualCLSID(clsid, kClsidDirectPlay8Client) && !g_ProbeRole.empty()) {
        ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookClientInitialize),
                          reinterpret_cast<void**>(&g_RealClientInitialize));
        ReplaceVtableSlot(*object, kDirectPlay8ClientConnectSlot, reinterpret_cast<void*>(&HookClientConnect),
                          reinterpret_cast<void**>(&g_RealClientConnect));
    }
    return hr;
}

void InstallDirectPlayHostHook() {
    PatchModuleIat(GetModuleHandleA("DALib.dll"), "ole32.dll", "CoCreateInstance",
                   reinterpret_cast<void*>(&HookCoCreateInstance),
                   reinterpret_cast<void**>(&g_RealCoCreateInstance));
}

// ---------------------------------------------------------------------------
// Multiplayer runs: user folders, virtual registry, server tick, packet trace
// ---------------------------------------------------------------------------
//
// User folders: with FL_PROBE_USER_DIR set, SHGetFolderPathA in the game modules answers
// CSIDL_PERSONAL, CSIDL_LOCAL_APPDATA and CSIDL_MYPICTURES with Documents, LocalAppData and
// Pictures under that folder, so the accounts (Accts\MultiPlayer), FLServer.cfg, PerfOptions.ini
// and the logs of the run stay out of the owner's folders.
//
// Virtual registry (multiplayer roles): the keys HKCU\Software\Microsoft\Microsoft Games\
// Freelancer (the client's multiplayer account) and HKCU\Software\Microsoft\FLServer (MFC's
// recent file list and settings of FLServer.exe) and everything below them live in memory.
// RegOpenKeyA, RegOpenKeyExA, RegCreateKeyExA, RegQueryValueExA, RegSetValueExA, RegDeleteKeyA,
// RegDeleteValueA and RegCloseKey of the game modules (and of mfc140.dll in the server) serve
// these trees; other keys pass through. A key opened through the real functions below HKCU keeps
// its path, so a virtual key opened relative to it (MFC opens Software, then Microsoft, then
// FLServer) is found. The Freelancer tree starts with the multiplayer account of
// FL_PROBE_MP_ACCOUNT ("<MPAccountName>,<MPAccountNameSig>"); each write is logged as
// `registry_write`.

constexpr int kCsidlPersonal = 0x0005;
constexpr int kCsidlLocalAppData = 0x001c;
constexpr int kCsidlMyPictures = 0x0027;
constexpr int kCsidlFolderMask = 0x00ff;

std::string g_UserDirRoot;
using FnSHGetFolderPathA = HRESULT(WINAPI*)(HWND, int, HANDLE, DWORD, LPSTR);
FnSHGetFolderPathA g_RealSHGetFolderPathA = nullptr;

HRESULT WINAPI HookSHGetFolderPathA(HWND owner, int folder, HANDLE token, DWORD flags, LPSTR path) {
    const int id = folder & kCsidlFolderMask;
    const char* leaf = id == kCsidlPersonal       ? "Documents"
                       : id == kCsidlLocalAppData ? "LocalAppData"
                       : id == kCsidlMyPictures   ? "Pictures"
                                                  : nullptr;
    if (leaf == nullptr || path == nullptr) {
        return g_RealSHGetFolderPathA(owner, folder, token, flags, path);
    }
    const std::string dir = JoinPath(g_UserDirRoot, leaf);
    CreateDirectoryA(g_UserDirRoot.c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    if (dir.size() >= MAX_PATH) {
        return E_FAIL;
    }
    std::memcpy(path, dir.c_str(), dir.size() + 1);
    return S_OK;
}

struct VirtualRegistryValue {
    DWORD type;
    std::vector<BYTE> data;
};

const char kFreelancerRegistryRoot[] = "hkcu\\software\\microsoft\\microsoft games\\freelancer";
const char* const kVirtualRegistryRoots[] = {kFreelancerRegistryRoot, "hkcu\\software\\microsoft\\flserver"};
bool g_VirtualRegistry = false;
SRWLOCK g_RegistryLock = SRWLOCK_INIT;
std::map<std::string, std::map<std::string, VirtualRegistryValue>> g_VirtualKeys;
std::map<HKEY, std::string> g_VirtualHandles;
// Real keys below HKCU opened through the hooks, with their paths.
std::map<HKEY, std::string> g_RealKeyPaths;
uintptr_t g_NextVirtualHandle = 0x5F100000;

using FnRegOpenKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR, PHKEY);
using FnRegOpenKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
using FnRegCreateKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM,
                                           const LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
using FnRegQueryValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
using FnRegSetValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, DWORD, const BYTE*, DWORD);
using FnRegDeleteKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR);
using FnRegDeleteValueA = LSTATUS(WINAPI*)(HKEY, LPCSTR);
using FnRegCloseKey = LSTATUS(WINAPI*)(HKEY);
FnRegOpenKeyA g_RealRegOpenKeyA = nullptr;
FnRegOpenKeyExA g_RealRegOpenKeyExA = nullptr;
FnRegCreateKeyExA g_RealRegCreateKeyExA = nullptr;
FnRegQueryValueExA g_RealRegQueryValueExA = nullptr;
FnRegSetValueExA g_RealRegSetValueExA = nullptr;
FnRegDeleteKeyA g_RealRegDeleteKeyA = nullptr;
FnRegDeleteValueA g_RealRegDeleteValueA = nullptr;
FnRegCloseKey g_RealRegCloseKey = nullptr;

std::string NormalizeKeyPath(const char* text) {
    std::string out;
    for (const char* p = text; p != nullptr && *p != '\0'; ++p) {
        const char c = *p == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
        if (c == '\\' && (out.empty() || out.back() == '\\')) {
            continue;
        }
        out.push_back(c);
    }
    while (!out.empty() && out.back() == '\\') {
        out.pop_back();
    }
    return out;
}

// The path of base + subKey ("hkcu\..."; empty when base is neither HKCU nor a key the hooks
// know), and whether it lies in a virtual tree. Called with g_RegistryLock held.
bool VirtualKeyPath(HKEY base, const char* subKey, std::string& path) {
    path.clear();
    if (base == HKEY_CURRENT_USER) {
        path = "hkcu";
    } else if (const auto handle = g_VirtualHandles.find(base); handle != g_VirtualHandles.end()) {
        path = handle->second;
    } else if (const auto real = g_RealKeyPaths.find(base); real != g_RealKeyPaths.end()) {
        path = real->second;
    } else {
        return false;
    }
    const std::string relative = NormalizeKeyPath(subKey);
    if (!relative.empty()) {
        path += "\\" + relative;
    }
    for (const char* root : kVirtualRegistryRoots) {
        const size_t rootLength = std::strlen(root);
        if (path.compare(0, rootLength, root) == 0 && (path.size() == rootLength || path[rootLength] == '\\')) {
            return true;
        }
    }
    return false;
}

// Keeps the path of a real key opened below HKCU.
void NoteRealKey(const std::string& path, LSTATUS status, PHKEY result) {
    if (status != ERROR_SUCCESS || path.empty() || result == nullptr || *result == nullptr) {
        return;
    }
    AcquireSRWLockExclusive(&g_RegistryLock);
    g_RealKeyPaths[*result] = path;
    ReleaseSRWLockExclusive(&g_RegistryLock);
}

bool VirtualKeyExists(const std::string& path) {
    for (const auto& key : g_VirtualKeys) {
        if (key.first == path || key.first.compare(0, path.size() + 1, path + "\\") == 0) {
            return true;
        }
    }
    return false;
}

HKEY NewVirtualHandle(const std::string& path) {
    const HKEY handle = reinterpret_cast<HKEY>(g_NextVirtualHandle);
    g_NextVirtualHandle += 4;
    g_VirtualHandles[handle] = path;
    return handle;
}

// Open (create = false) or create a key of a virtual tree; -1 when the key is not in one (path
// then holds its path for NoteRealKey, or is empty).
LSTATUS OpenVirtualKey(HKEY base, const char* subKey, bool create, PHKEY result, LPDWORD disposition,
                       std::string& path) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    LSTATUS status = -1;
    if (VirtualKeyPath(base, subKey, path)) {
        const bool exists = VirtualKeyExists(path);
        if (!exists && !create) {
            status = ERROR_FILE_NOT_FOUND;
        } else {
            g_VirtualKeys[path];
            if (disposition != nullptr) {
                *disposition = exists ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
            }
            *result = NewVirtualHandle(path);
            status = ERROR_SUCCESS;
        }
    }
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegOpenKeyA(HKEY base, LPCSTR subKey, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyA(base, subKey, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegOpenKeyExA(HKEY base, LPCSTR subKey, DWORD options, REGSAM access, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyExA(base, subKey, options, access, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegCreateKeyExA(HKEY base, LPCSTR subKey, DWORD reserved, LPSTR keyClass,
                                   DWORD options, REGSAM access, const LPSECURITY_ATTRIBUTES security,
                                   PHKEY result, LPDWORD disposition) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, true, result, disposition, path) : -1;
    if (status == -1) {
        status = g_RealRegCreateKeyExA(base, subKey, reserved, keyClass, options, access, security,
                                       result, disposition);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                                    LPDWORD size) {
    AcquireSRWLockShared(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockShared(&g_RegistryLock);
        return g_RealRegQueryValueExA(key, name, reserved, type, data, size);
    }
    LSTATUS status = ERROR_FILE_NOT_FOUND;
    const auto values = g_VirtualKeys.find(handle->second);
    if (values != g_VirtualKeys.end()) {
        const auto value = values->second.find(ToLower(name != nullptr ? name : ""));
        if (value != values->second.end()) {
            std::vector<BYTE> bytes = value->second.data;
            const bool text = value->second.type == REG_SZ || value->second.type == REG_EXPAND_SZ;
            if (text && (bytes.empty() || bytes.back() != 0)) {
                bytes.push_back(0);
            }
            if (type != nullptr) {
                *type = value->second.type;
            }
            status = ERROR_SUCCESS;
            if (size != nullptr) {
                if (data != nullptr && *size < bytes.size()) {
                    status = ERROR_MORE_DATA;
                } else if (data != nullptr && !bytes.empty()) {
                    std::memcpy(data, bytes.data(), bytes.size());
                }
                *size = static_cast<DWORD>(bytes.size());
            }
        }
    }
    ReleaseSRWLockShared(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegSetValueExA(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data,
                                  DWORD size) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegSetValueExA(key, name, reserved, type, data, size);
    }
    const std::string path = handle->second;
    VirtualRegistryValue& value = g_VirtualKeys[path][ToLower(name != nullptr ? name : "")];
    value.type = type;
    value.data.assign(data, data + (data != nullptr ? size : 0));
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"value\":\"" +
                 JsonEscape(name != nullptr ? name : "") + "\",\"type\":" + std::to_string(type) +
                 ",\"size\":" + std::to_string(size));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI HookRegDeleteKeyA(HKEY base, LPCSTR subKey) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    std::string path;
    if (!VirtualKeyPath(base, subKey, path)) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteKeyA(base, subKey);
    }
    const LSTATUS status = g_VirtualKeys.erase(path) != 0 ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"deleted\":true");
    return status;
}

LSTATUS WINAPI HookRegDeleteValueA(HKEY key, LPCSTR name) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteValueA(key, name);
    }
    const LSTATUS status = g_VirtualKeys[handle->second].erase(ToLower(name != nullptr ? name : "")) != 0
                               ? ERROR_SUCCESS
                               : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegCloseKey(HKEY key) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const bool isVirtual = g_VirtualHandles.erase(key) != 0;
    g_RealKeyPaths.erase(key);
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return isVirtual ? ERROR_SUCCESS : g_RealRegCloseKey(key);
}

// Seeds the Freelancer tree with the account of FL_PROBE_MP_ACCOUNT.
void StartVirtualRegistry() {
    g_VirtualRegistry = true;
    const std::string account = GetEnvString("FL_PROBE_MP_ACCOUNT");
    const size_t comma = account.find(',');
    const std::string key = std::string(kFreelancerRegistryRoot) + "\\1.0";
    auto& values = g_VirtualKeys[key];
    if (comma != std::string::npos) {
        const std::string name = account.substr(0, comma);
        const std::string signature = account.substr(comma + 1);
        values["mpaccountname"] = {REG_SZ, std::vector<BYTE>(name.begin(), name.end())};
        values["mpaccountnamesig"] = {REG_SZ, std::vector<BYTE>(signature.begin(), signature.end())};
    }
    WriteLogLine("\"event\":\"virtual_registry\",\"key\":\"" + JsonEscape(key) + "\",\"account\":\"" +
                 JsonEscape(account.substr(0, comma)) + "\"");
}

void PatchRegistryImports(HMODULE mod) {
    PatchModuleIat(mod, nullptr, "RegOpenKeyA", reinterpret_cast<void*>(&HookRegOpenKeyA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyA));
    PatchModuleIat(mod, nullptr, "RegOpenKeyExA", reinterpret_cast<void*>(&HookRegOpenKeyExA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyExA));
    PatchModuleIat(mod, nullptr, "RegCreateKeyExA", reinterpret_cast<void*>(&HookRegCreateKeyExA),
                   reinterpret_cast<void**>(&g_RealRegCreateKeyExA));
    PatchModuleIat(mod, nullptr, "RegQueryValueExA", reinterpret_cast<void*>(&HookRegQueryValueExA),
                   reinterpret_cast<void**>(&g_RealRegQueryValueExA));
    PatchModuleIat(mod, nullptr, "RegSetValueExA", reinterpret_cast<void*>(&HookRegSetValueExA),
                   reinterpret_cast<void**>(&g_RealRegSetValueExA));
    PatchModuleIat(mod, nullptr, "RegDeleteKeyA", reinterpret_cast<void*>(&HookRegDeleteKeyA),
                   reinterpret_cast<void**>(&g_RealRegDeleteKeyA));
    PatchModuleIat(mod, nullptr, "RegDeleteValueA", reinterpret_cast<void*>(&HookRegDeleteValueA),
                   reinterpret_cast<void**>(&g_RealRegDeleteValueA));
    PatchModuleIat(mod, nullptr, "RegCloseKey", reinterpret_cast<void*>(&HookRegCloseKey),
                   reinterpret_cast<void**>(&g_RealRegCloseKey));
}

// Packet trace: the remote DLLs encode each packet into a buffer that starts with its 16-bit
// id and hand it to DALib.dll: the client through CDPClient::Send (imported by
// remoteserver.dll), the server through CDPClientProxy::Send (imported by RemoteClient.dll, once
// per receiving client). Each call becomes a `packet` trace line with the side that sent it,
// the receiving client's number in order of appearance (server side), the id, the size and an
// FNV-1a hash of the bytes. DALib combines and compresses the buffers afterwards.
using FnDpClientSend = bool(__fastcall*)(void* self, void* unused, unsigned char* data, unsigned long size);
using FnDpProxySend = bool(__fastcall*)(void* self, void* unused, void* data, unsigned long size);
FnDpClientSend g_RealDpClientSend = nullptr;
FnDpProxySend g_RealDpProxySend = nullptr;
SRWLOCK g_PacketLock = SRWLOCK_INIT;
std::vector<void*> g_PacketReceivers;
volatile LONG g_PacketCount = 0;

void WriteTraceLine(const std::string& body);
void NoteSolarPacket(const unsigned char* bytes, unsigned long size);

uint32_t Fnv1a(const unsigned char* data, unsigned long size) {
    uint32_t hash = 2166136261u;
    for (unsigned long i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

// UPDATEOBJECT (packet id 0x0101): the state byte, then the object id (bytes 3 to 6) and the
// position (three floats, bytes 7 to 18).
constexpr unsigned int kPacketUpdateObject = 0x0101;

unsigned int PacketId(const unsigned char* bytes, unsigned long size) {
    return (bytes != nullptr && size >= 2) ? static_cast<unsigned int>(bytes[0] | (bytes[1] << 8)) : 0u;
}

unsigned int PacketObjectId(const unsigned char* bytes, unsigned long size) {
    unsigned int obj = 0;
    if (size >= 7) {
        std::memcpy(&obj, bytes + 3, sizeof(obj));
    }
    return obj;
}

// UTC milliseconds (GetSystemTimePreciseAsFileTime, which the virtual clock leaves alone).
double WallClockMs() {
    FILETIME ft = {};
    GetSystemTimePreciseAsFileTime(&ft);
    const unsigned long long ticks = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return static_cast<double>(ticks / 10ULL - 11644473600000000ULL) / 1000.0;
}

void TracePacket(const char* side, int receiver, const void* data, unsigned long size) {
    InterlockedIncrement(&g_PacketCount);
    const auto* bytes = static_cast<const unsigned char*>(data);
    const unsigned int id = PacketId(bytes, size);
    char body[200];
    int n = std::snprintf(body, sizeof(body),
                          "\"event\":\"packet\",\"side\":\"%s\",\"to\":%d,\"id\":%u,\"size\":%lu,\"hash\":\"%08x\"",
                          side, receiver, id, size, bytes != nullptr ? Fnv1a(bytes, size) : 0u);
    if (id == kPacketUpdateObject && size >= 7 && n > 0 && n < static_cast<int>(sizeof(body))) {
        std::snprintf(body + n, sizeof(body) - n, ",\"obj\":%u", PacketObjectId(bytes, size));
    }
    WriteTraceLine(body);
}

// The client's own position reports as sent (marker sent_updates; the id of the client's ship
// for the places and markers of a multiplayer client).
struct SentUpdate {
    ULONGLONG ms;  // ProbeClockMs at the send
    float pos[3];
};
SRWLOCK g_SentUpdatesLock = SRWLOCK_INIT;
std::vector<SentUpdate> g_SentUpdates;
volatile LONG g_SentUpdatesHeld = 0;
unsigned int g_ClientOwnShip = 0;
double g_LastUpdateSentWallMs = 0.0;
ULONGLONG ProbeClockMs();

bool __fastcall HookDpClientSend(void* self, void* unused, unsigned char* data, unsigned long size) {
    if (PacketId(data, size) == kPacketUpdateObject && size >= 19) {
        const double now = WallClockMs();
        // hold_updates: the update is dropped (the caller sees a sent message) unless the last
        // one sent is at least that old.
        if (g_Config.holdUpdatesSeconds > 0.0 && g_LastUpdateSentWallMs > 0.0 &&
            now - g_LastUpdateSentWallMs < g_Config.holdUpdatesSeconds * 1000.0) {
            InterlockedIncrement(&g_SentUpdatesHeld);
            return true;
        }
        g_LastUpdateSentWallMs = now;
        SentUpdate u = {ProbeClockMs(), {}};
        std::memcpy(u.pos, data + 7, sizeof(u.pos));
        AcquireSRWLockExclusive(&g_SentUpdatesLock);
        g_ClientOwnShip = PacketObjectId(data, size);
        if (g_SentUpdates.size() < 100000) {
            g_SentUpdates.push_back(u);
        }
        ReleaseSRWLockExclusive(&g_SentUpdatesLock);
    }
    TracePacket("client", 0, data, size);
    return g_RealDpClientSend(self, unused, data, size);
}

// server_objects = true: the server's ships in shared memory (a named file mapping of this
// session, no socket). The server writes every tick; the client reads the newest block. A
// writer makes `seq` odd while it writes and even when done.
struct SharedServerObject {
    unsigned int id;
    unsigned int typeBits;
    float pos[3];
    float vel[3];  // m/s, pub::SpaceObj::GetMotion
};
constexpr int kSharedServerObjectsMax = 2048;
struct SharedServerObjects {
    volatile LONG seq;
    LONG count;
    double wallMs;  // WallClockMs at the write
    unsigned int playerShip;
    unsigned int tick;
    SharedServerObject objects[kSharedServerObjectsMax];
};
constexpr const char* kSharedServerObjectsName = "Local\\fl_probe_server_objects";

SharedServerObjects* OpenSharedServerObjects(bool create) {
    static SharedServerObjects* s_View = nullptr;
    static bool s_Tried = false;
    if (s_View != nullptr || (s_Tried && !create)) {
        return s_View;
    }
    s_Tried = true;
    HANDLE mapping = create ? CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                                 sizeof(SharedServerObjects), kSharedServerObjectsName)
                            : OpenFileMappingA(FILE_MAP_READ, FALSE, kSharedServerObjectsName);
    if (mapping == nullptr) {
        if (!create) {
            s_Tried = false;  // the client tries again until the server has made the mapping
        }
        return nullptr;
    }
    s_View = static_cast<SharedServerObjects*>(
        MapViewOfFile(mapping, create ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, sizeof(SharedServerObjects)));
    return s_View;
}

// A consistent copy of the newest block; false without one.
bool ReadSharedServerObjects(SharedServerObjects& out) {
    SharedServerObjects* view = OpenSharedServerObjects(false);
    if (view == nullptr) {
        return false;
    }
    for (int attempt = 0; attempt < 8; ++attempt) {
        const LONG before = view->seq;
        if ((before & 1) != 0) {
            Sleep(0);
            continue;
        }
        MemoryBarrier();
        out.count = (std::min)(view->count, static_cast<LONG>(kSharedServerObjectsMax));
        out.wallMs = view->wallMs;
        out.playerShip = view->playerShip;
        out.tick = view->tick;
        std::memcpy(out.objects, view->objects, sizeof(SharedServerObject) * (std::max)(0L, out.count));
        MemoryBarrier();
        if (view->seq == before) {
            return before != 0;
        }
    }
    return false;
}

bool __fastcall HookDpProxySend(void* self, void* unused, void* data, unsigned long size) {
    AcquireSRWLockExclusive(&g_PacketLock);
    auto known = std::find(g_PacketReceivers.begin(), g_PacketReceivers.end(), self);
    if (known == g_PacketReceivers.end()) {
        g_PacketReceivers.push_back(self);
        known = g_PacketReceivers.end() - 1;
    }
    const int receiver = static_cast<int>(known - g_PacketReceivers.begin()) + 1;
    ReleaseSRWLockExclusive(&g_PacketLock);
    TracePacket("server", receiver, data, size);
    NoteSolarPacket(static_cast<const unsigned char*>(data), size);
    return g_RealDpProxySend(self, unused, data, size);
}

// Server tick (server role): FLServer.exe's server thread calls GiveClientRunPermission
// (Common.dll) once per server frame; the hook counts the frame and runs the trace there.
using FnGiveClientRunPermission = void(__cdecl*)();
FnGiveClientRunPermission g_RealGiveClientRunPermission = nullptr;
void ServerTick();
void ServerObjectsTick();

void __cdecl HookGiveClientRunPermission() {
    ServerTick();
    g_RealGiveClientRunPermission();
}

// run_permission_wait = false: the wait for the other process's frame is left out.
void __cdecl SkipRunPermissionWait() {}

void PatchRunPermissionWait(HMODULE mod, const char* procName) {
    if (g_Config.runPermissionWait) {
        return;
    }
    void* original = nullptr;
    const bool ok = PatchModuleIat(mod, "Common.dll", procName, reinterpret_cast<void*>(&SkipRunPermissionWait),
                                   &original);
    WriteLogLine(std::string("\"event\":\"run_permission_wait_skipped\",\"proc\":\"") + procName + "\",\"ok\":" +
                 (ok ? "true" : "false"));
}

// The client's own position reports (client role): the SPObjUpdate entry of RemoteServer.dll's
// IServerImpl vtable (found by its exported address) is replaced; each call keeps a copy of the
// report (SPObjUpdateInfo, src/include/Server/IServerTypes.h: object id, orientation w x y z,
// position, the client's time as a double, throttle bits, state) with the server interface and
// the session id it was sent with, for client_report.
struct MtObjUpdateInfo {
    unsigned int objectId;
    float orientation[4];
    float position[3];
    double timestamp;
    unsigned int throttleBits;
    unsigned char state;
    unsigned char pad[3];
};
static_assert(sizeof(MtObjUpdateInfo) == 48, "SPObjUpdateInfo size");

using FnRemoteObjUpdate = void(__fastcall*)(void* self, void* edx, const MtObjUpdateInfo* info, unsigned int session);

struct RemoteServerAccess {
    int slot = -1;  // the SPObjUpdate slot of IServerImpl's vtable
    uintptr_t imageBegin = 0;
    uintptr_t imageEnd = 0;
    FnRemoteObjUpdate realObjUpdate = nullptr;
    void* server = nullptr;
    unsigned int session = 0;
    MtObjUpdateInfo lastUpdate = {};
    LONG updates = 0;
};
RemoteServerAccess g_RemoteServer;

void __fastcall HookRemoteObjUpdate(void* self, void* edx, const MtObjUpdateInfo* info, unsigned int session) {
    if (info != nullptr) {
        g_RemoteServer.server = self;
        g_RemoteServer.session = session;
        g_RemoteServer.lastUpdate = *info;
        InterlockedIncrement(&g_RemoteServer.updates);
    }
    g_RemoteServer.realObjUpdate(self, edx, info, session);
}

void InstallRemoteObjUpdateHook(HMODULE remoteServer) {
    if (g_ProbeRole != "client" || g_RemoteServer.slot >= 0) {
        return;
    }
    void* const target = reinterpret_cast<void*>(
        GetProcAddress(remoteServer, "?SPObjUpdate@IServerImpl@@UAEXABUSPObjUpdateInfo@@I@Z"));
    void** const vtable = reinterpret_cast<void**>(GetProcAddress(remoteServer, "??_7IServerImpl@@6BIServer@@@"));
    for (int i = 0; target != nullptr && vtable != nullptr && i < 128; ++i) {
        if (vtable[i] == target) {
            g_RemoteServer.slot = i;
            break;
        }
    }
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), remoteServer, &info, sizeof(info));
    g_RemoteServer.imageBegin = reinterpret_cast<uintptr_t>(remoteServer);
    g_RemoteServer.imageEnd = g_RemoteServer.imageBegin + info.SizeOfImage;
    WriteLogLine("\"event\":\"obj_update_slot\",\"slot\":" + std::to_string(g_RemoteServer.slot));
}

// Whether server is an object of RemoteServer.dll (its vtable lies in the module's image).
bool IsRemoteServerObject(const void* server) {
    if (server == nullptr || g_RemoteServer.imageBegin == 0) {
        return false;
    }
    __try {
        const uintptr_t vtable = reinterpret_cast<uintptr_t>(*static_cast<void* const*>(server));
        return vtable >= g_RemoteServer.imageBegin && vtable < g_RemoteServer.imageEnd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Client role, every frame: the SPObjUpdate entry of the vtable of the client's server object
// (g_Server, a class of RemoteServer.dll derived from IServerImpl) points at HookRemoteObjUpdate.
void KeepRemoteObjUpdateHooked(void* server) {
    if (g_RemoteServer.slot < 0 || !IsRemoteServerObject(server)) {
        return;
    }
    void** const vtable = *static_cast<void***>(server);
    void** const entry = &vtable[g_RemoteServer.slot];
    if (*entry == reinterpret_cast<void*>(&HookRemoteObjUpdate)) {
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        return;
    }
    g_RemoteServer.realObjUpdate = reinterpret_cast<FnRemoteObjUpdate>(*entry);
    *entry = reinterpret_cast<void*>(&HookRemoteObjUpdate);
    DWORD ignored = 0;
    VirtualProtect(entry, sizeof(void*), oldProtect, &ignored);
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"obj_update_hook\",\"ok\":true,\"slot\":%d,\"vtable\":\"%p\"",
                  g_RemoteServer.slot, static_cast<void*>(vtable));
    WriteLogLine(msg);
}

// The imports of a game module that multiplayer runs replace.
void PatchMultiplayerImports(HMODULE mod, const std::string& nameLower) {
    if (!g_UserDirRoot.empty()) {
        PatchModuleIat(mod, nullptr, "SHGetFolderPathA", reinterpret_cast<void*>(&HookSHGetFolderPathA),
                       reinterpret_cast<void**>(&g_RealSHGetFolderPathA));
    }
    if (g_VirtualRegistry) {
        PatchRegistryImports(mod);
    }
    if (nameLower == "remoteserver.dll") {
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClient@@QAE_NPAEK@Z",
                                       reinterpret_cast<void*>(&HookDpClientSend),
                                       reinterpret_cast<void**>(&g_RealDpClientSend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteserver.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
        PatchRunPermissionWait(mod, "?WaitForClientRunPermission@@YAXXZ");
        InstallRemoteObjUpdateHook(mod);
    } else if (nameLower == "remoteclient.dll") {
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClientProxy@@QAE_NPAXK@Z",
                                       reinterpret_cast<void*>(&HookDpProxySend),
                                       reinterpret_cast<void**>(&g_RealDpProxySend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteclient.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
    } else if (nameLower == "flserver.exe" && g_ProbeRole == "server") {
        PatchModuleIat(mod, "Common.dll", "?GiveClientRunPermission@@YAXXZ",
                       reinterpret_cast<void*>(&HookGiveClientRunPermission),
                       reinterpret_cast<void**>(&g_RealGiveClientRunPermission));
        PatchRunPermissionWait(mod, "?WaitForServerRunPermission@@YAXXZ");
    }
}

// ---------------------------------------------------------------------------
// Repeatable runs: virtual clock, fixed seed, rand counter
// ---------------------------------------------------------------------------
//
// With virtual_clock = <fps>, every module of the game folder (the staged bin/, without
// fl_probe.dll) reads QueryPerformanceCounter, GetTickCount and timeGetTime from one virtual
// clock. It advances by 1 / fps seconds per SwapBuffers call and by the requested time when the
// game thread calls Sleep, and stands still otherwise, so a frame always lasts one step and a
// loading pause lasts none. Timing::Delta (Common.dll) falls back to GetTickCount when it and
// QueryPerformanceCounter disagree by more than 50 ms, so both come from the same tick count.
// The clock starts at fixed values far above a real QueryPerformanceCounter reading, so a Delta
// started before its module was patched never sees time run backwards.
//
// srand in freelancer.exe and Server.dll (both seed with timeGetTime) gets the scenario's seed;
// Content.dll's srand (random missions, which seed from their own saved value) is left alone.
// rand is counted in every game module; the count goes into each trace `state` sample.

constexpr double kVirtualQpcBaseSeconds = 8.0e6;  // about 93 days of uptime
constexpr DWORD kVirtualTickBase = 0x40000000u;

using FnQueryPerformanceCounter = BOOL(WINAPI*)(LARGE_INTEGER* counter);
using FnGetTickCount = DWORD(WINAPI*)();
using FnTimeGetTime = DWORD(WINAPI*)();
using FnSleep = void(WINAPI*)(DWORD ms);
using FnSrand = void(__cdecl*)(unsigned int seed);
using FnRand = int(__cdecl*)();
using FnLoadLibraryA = HMODULE(WINAPI*)(LPCSTR name);
using FnLoadLibraryExA = HMODULE(WINAPI*)(LPCSTR name, HANDLE file, DWORD flags);

bool g_VirtualClock = false;
LONGLONG g_QpcFrequency = 10000000;
LONGLONG g_VirtualQpcBase = 0;
LONGLONG g_VirtualStepTicks = 0;
// Ticks since the clock started; written by the game thread, read by every thread.
volatile LONGLONG g_VirtualTicks = 0;
DWORD g_GameThreadId = 0;
int g_VirtualSleepCalls = 0;
volatile LONG g_RandCalls = 0;

FnQueryPerformanceCounter g_OrigQueryPerformanceCounter = nullptr;
FnGetTickCount g_OrigGetTickCount = nullptr;
FnTimeGetTime g_OrigTimeGetTime = nullptr;
FnSleep g_OrigSleep = nullptr;
FnSrand g_OrigSrand = nullptr;
FnRand g_OrigRand = nullptr;
FnLoadLibraryA g_OrigLoadLibraryA = nullptr;
FnLoadLibraryExA g_OrigLoadLibraryExA = nullptr;

LONGLONG VirtualTicksNow() {
    return InterlockedCompareExchange64(&g_VirtualTicks, 0, 0);
}

void AdvanceVirtualClock(LONGLONG ticks) {
    InterlockedExchange64(&g_VirtualTicks, VirtualTicksNow() + ticks);
}

// Seconds since the clock started: virtual with the virtual clock, real otherwise.
double GameClockSeconds() {
    if (g_VirtualClock) {
        return static_cast<double>(VirtualTicksNow()) / static_cast<double>(g_QpcFrequency);
    }
    return static_cast<double>(GetTickCount64() - g_AttachTickMs) / 1000.0;
}

// Milliseconds for the step machine and the trace interval (virtual or real).
ULONGLONG ProbeClockMs() {
    if (g_VirtualClock) {
        return static_cast<ULONGLONG>(VirtualTicksNow() * 1000 / g_QpcFrequency);
    }
    return GetTickCount64();
}

DWORD VirtualTickCount() {
    return kVirtualTickBase + static_cast<DWORD>(VirtualTicksNow() * 1000 / g_QpcFrequency);
}

BOOL WINAPI HookQueryPerformanceCounter(LARGE_INTEGER* counter) {
    if (!counter) {
        return FALSE;
    }
    counter->QuadPart = g_VirtualQpcBase + VirtualTicksNow();
    return TRUE;
}

DWORD WINAPI HookGetTickCount() {
    return VirtualTickCount();
}

DWORD WINAPI HookTimeGetTime() {
    return VirtualTickCount();
}

void WINAPI HookSleep(DWORD ms) {
    if (GetCurrentThreadId() == g_GameThreadId && ms != 0 && ms != INFINITE) {
        AdvanceVirtualClock(static_cast<LONGLONG>(ms) * g_QpcFrequency / 1000);
        ++g_VirtualSleepCalls;
    }
    g_OrigSleep(ms);
}

std::string ModuleNameOfAddress(const void* address) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(address), &mod)) {
        return "";
    }
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    const std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? full : full.substr(slash + 1);
}

void WriteTraceLine(const std::string& body);

void __cdecl HookSrand(unsigned int seed) {
    const unsigned int applied = g_Config.seedFixed ? g_Config.seed : seed;
    const std::string module = ModuleNameOfAddress(_ReturnAddress());
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"srand\",\"frame\":%d,\"module\":\"%s\",\"requested\":%u,\"applied\":%u",
                  g_TotalFrames, JsonEscape(module).c_str(), seed, applied);
    WriteLogLine(msg);
    std::snprintf(msg, sizeof(msg), "\"event\":\"srand\",\"module\":\"%s\",\"seed\":%u",
                  JsonEscape(module).c_str(), applied);
    WriteTraceLine(msg);
    g_OrigSrand(applied);
}

int __cdecl HookRand() {
    InterlockedIncrement(&g_RandCalls);
    return g_OrigRand();
}

// Every module of the process seen so far (handle and lower-case path); the ones from the game
// folder are patched once each.
std::vector<std::pair<HMODULE, std::string>> g_SeenModules;
std::string g_GameDirLower;

std::string ModulePathLower(HMODULE mod) {
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    return ToLower(std::string(path, len));
}

// A module just loaded at the address of one freed earlier (the client frees rpclocal.dll and
// loads RemoteServer.dll in its place) is forgotten, so PatchGameModules patches it.
void ForgetReusedModule(HMODULE mod) {
    if (mod == nullptr) {
        return;
    }
    for (auto it = g_SeenModules.begin(); it != g_SeenModules.end(); ++it) {
        if (it->first == mod) {
            if (it->second != ModulePathLower(mod)) {
                g_SeenModules.erase(it);
            }
            return;
        }
    }
}

HMODULE WINAPI HookLoadLibraryA(LPCSTR name);
HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
void InstallContentHooks();
void PatchInputIatOnModule(HMODULE mod);


// The server's own freelancer.ini (FL_PROBE_FREELANCER_INI, written by the runner when a
// scenario has lines for the server only): CreateFileA of a file named freelancer.ini in a
// module of the game folder opens that file instead. The first opens are logged as
// `freelancer_ini_redirect` with the calling module.
using FnCreateFileA = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
FnCreateFileA g_RealCreateFileA = nullptr;
std::string g_FreelancerIniRedirect;
volatile LONG g_FreelancerIniRedirects = 0;

bool IsFreelancerIniName(const char* path) {
    const char* name = path;
    for (const char* at = path; *at != '\0'; ++at) {
        if (*at == '\\' || *at == '/' || *at == ':') {
            name = at + 1;
        }
    }
    return _stricmp(name, "freelancer.ini") == 0;
}

HANDLE WINAPI HookCreateFileA(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                              DWORD disposition, DWORD flags, HANDLE templateFile) {
    if (path != nullptr && !g_FreelancerIniRedirect.empty() && IsFreelancerIniName(path)) {
        const LONG count = InterlockedIncrement(&g_FreelancerIniRedirects);
        if (count <= 5) {
            WriteLogLine("\"event\":\"freelancer_ini_redirect\",\"from\":\"" + JsonEscape(path) + "\",\"to\":\"" +
                         JsonEscape(g_FreelancerIniRedirect) + "\",\"caller\":\"" +
                         JsonEscape(ModuleNameOfAddress(_ReturnAddress())) + "\",\"n\":" + std::to_string(count));
        }
        path = g_FreelancerIniRedirect.c_str();
    }
    return g_RealCreateFileA(path, access, share, security, disposition, flags, templateFile);
}

void PatchGameModule(HMODULE mod, const std::string& nameLower) {
    WriteLogLine("\"event\":\"game_module\",\"name\":\"" + JsonEscape(nameLower) + "\",\"frame\":" +
                 std::to_string(g_TotalFrames));
    if (!g_FreelancerIniRedirect.empty()) {
        PatchModuleIat(mod, nullptr, "CreateFileA", reinterpret_cast<void*>(&HookCreateFileA),
                       reinterpret_cast<void**>(&g_RealCreateFileA));
    }
    // The input hooks (virtual input, isolation) in every module of the game folder.
    if (g_VirtualInputActive) {
        PatchInputIatOnModule(mod);
    }
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryA", reinterpret_cast<void*>(&HookLoadLibraryA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryA));
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryExA",
                   reinterpret_cast<void*>(&HookLoadLibraryExA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryExA));
    if (g_VirtualClock) {
        PatchModuleIat(mod, nullptr, "QueryPerformanceCounter",
                       reinterpret_cast<void*>(&HookQueryPerformanceCounter),
                       reinterpret_cast<void**>(&g_OrigQueryPerformanceCounter));
        PatchModuleIat(mod, nullptr, "GetTickCount", reinterpret_cast<void*>(&HookGetTickCount),
                       reinterpret_cast<void**>(&g_OrigGetTickCount));
        PatchModuleIat(mod, nullptr, "timeGetTime", reinterpret_cast<void*>(&HookTimeGetTime),
                       reinterpret_cast<void**>(&g_OrigTimeGetTime));
        PatchModuleIat(mod, nullptr, "Sleep", reinterpret_cast<void*>(&HookSleep),
                       reinterpret_cast<void**>(&g_OrigSleep));
    }
    if (g_Config.seedFixed && (nameLower == "freelancer.exe" || nameLower == "server.dll")) {
        PatchModuleIat(mod, nullptr, "srand", reinterpret_cast<void*>(&HookSrand),
                       reinterpret_cast<void**>(&g_OrigSrand));
    }
    if (g_Config.trace) {
        PatchModuleIat(mod, nullptr, "rand", reinterpret_cast<void*>(&HookRand),
                       reinterpret_cast<void**>(&g_OrigRand));
    }
    PatchMultiplayerImports(mod, nameLower);
}

// Patches the modules of the game folder that are new since the last call.
void PatchGameModules() {
    if (g_GameDirLower.empty()) {
        return;
    }
    HMODULE mods[512];
    DWORD needed = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        return;
    }
    const DWORD count = (std::min)(needed / static_cast<DWORD>(sizeof(HMODULE)), 512ul);
    for (DWORD i = 0; i < count; ++i) {
        const HMODULE mod = mods[i];
        if (mod == g_SelfModule ||
            std::find_if(g_SeenModules.begin(), g_SeenModules.end(),
                         [mod](const std::pair<HMODULE, std::string>& seen) { return seen.first == mod; }) !=
                g_SeenModules.end()) {
            continue;
        }
        const std::string full = ModulePathLower(mod);
        g_SeenModules.emplace_back(mod, full);
        const size_t slash = full.find_last_of("\\/");
        if (slash == std::string::npos || full.substr(0, slash) != g_GameDirLower) {
            continue;
        }
        PatchGameModule(mod, full.substr(slash + 1));
    }
}

// Content.dll can be loaded and receive its first messages (the story mission start of a
// loaded save) within a single frame, and a module loaded later must read the virtual clock
// from its first call, so every game module's LoadLibraryA / LoadLibraryExA patches the new
// modules (and Content.dll's trace imports) before returning.
HMODULE WINAPI HookLoadLibraryA(LPCSTR name) {
    const HMODULE mod = g_OrigLoadLibraryA(name);
    ForgetReusedModule(mod);
    PatchGameModules();
    InstallContentHooks();
    return mod;
}

HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    const HMODULE mod = g_OrigLoadLibraryExA(name, file, flags);
    ForgetReusedModule(mod);
    PatchGameModules();
    InstallContentHooks();
    return mod;
}

void StartVirtualClock() {
    g_GameThreadId = GetCurrentThreadId();
    g_GameDirLower = ToLower(GetExeDir());
    LARGE_INTEGER freq = {};
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) {
        g_QpcFrequency = freq.QuadPart;
    }
    if (g_Config.virtualClockFps > 0.0) {
        g_VirtualClock = true;
        g_VirtualQpcBase = static_cast<LONGLONG>(kVirtualQpcBaseSeconds) * g_QpcFrequency;
        g_VirtualStepTicks = static_cast<LONGLONG>(
            std::llround(static_cast<double>(g_QpcFrequency) / g_Config.virtualClockFps));
        nulld3d9::g_PacePresent = g_Config.virtualClockPaced;
    }
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"virtual_clock\",\"enabled\":%s,\"fps\":%.3f,\"step_ticks\":%lld,\"qpc_frequency\":%lld,\"paced\":%s,\"seed_fixed\":%s,\"seed\":%u",
                  g_VirtualClock ? "true" : "false", g_Config.virtualClockFps, g_VirtualStepTicks,
                  g_QpcFrequency, g_Config.virtualClockPaced ? "true" : "false",
                  g_Config.seedFixed ? "true" : "false", g_Config.seed);
    WriteLogLine(msg);
    char header[320];
    std::snprintf(header, sizeof(header),
                  "\"event\":\"trace_start\",\"virtual_clock\":%.3f,\"seed\":%s,\"interval\":%.3f,\"radius\":%.1f",
                  g_VirtualClock ? g_Config.virtualClockFps : 0.0,
                  g_Config.seedFixed ? std::to_string(g_Config.seed).c_str() : "null",
                  g_Config.traceInterval, g_Config.traceRadius);
    WriteTraceLine(header);
    PatchGameModules();
}

// Real time between frames (SwapBuffers to SwapBuffers, after the pace's wait) and the game time
// they advanced, by whether the game window was the foreground window; logged as `frame_rate` at
// the quit. Stalls (frames longer than kPaceMaxSteps clock steps, as while a screen loads) are
// counted apart. Short frames: shorter than 0.95 of a clock step (pace = realtime only).
struct FrameRateStats {
    LONGLONG lastQpc = 0;
    LONGLONG ticks[2] = {};
    LONGLONG gameTicks[2] = {};
    int frames[2] = {};
    LONGLONG stallTicks = 0;
    int stalls = 0;
    int shortFrames = 0;
    int lateFrames = 0;
};
FrameRateStats g_FrameRate;
bool g_GameInForeground = false;

LONGLONG RealQpcNow() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// The pace (virtual_clock_pace = realtime): no frame is shorter than one clock step of real time
// (the wait before the present), and a frame that took longer advances the game clock by the
// real time it took, at most kPaceMaxSteps steps (a longer stall, such as a blocked game thread,
// is not made up). So the game runs at real-time speed whether its frames come at 60 per second
// or fewer (a window in the background, a slow device), and never faster.
constexpr LONGLONG kPaceMaxSteps = 6;
LONGLONG g_PaceLastQpc = 0;

// Called once per SwapBuffers on the game thread: one clock step, the pace's wait, the frame rate.
void StepVirtualClock() {
    if (!g_VirtualClock) {
        return;
    }
    g_GameThreadId = GetCurrentThreadId();
    LONGLONG step = g_VirtualStepTicks;
    LONGLONG now = RealQpcNow();
    if (g_Config.virtualClockPaced && g_PaceLastQpc != 0) {
        const LONGLONG due = g_PaceLastQpc + step;
        if (now > due) {
            step = (std::min)(now - g_PaceLastQpc, step * kPaceMaxSteps);
            ++g_FrameRate.lateFrames;
        } else {
            const LONGLONG remainingMs = (due - now) * 1000 / g_QpcFrequency;
            if (remainingMs >= 2) {
                Sleep(static_cast<DWORD>(remainingMs - 1));
            }
            while ((now = RealQpcNow()) < due) {
                Sleep(0);
            }
        }
    }
    AdvanceVirtualClock(step);
    if (g_Config.virtualClockPaced) {
        g_PaceLastQpc = now;
    }
    if (g_FrameRate.lastQpc != 0) {
        const LONGLONG interval = now - g_FrameRate.lastQpc;
        const int side = g_GameInForeground ? 1 : 0;
        if (interval > g_VirtualStepTicks * kPaceMaxSteps) {
            g_FrameRate.stallTicks += interval;
            ++g_FrameRate.stalls;
        } else {
            g_FrameRate.ticks[side] += interval;
            g_FrameRate.gameTicks[side] += step;
            ++g_FrameRate.frames[side];
        }
        if (g_Config.virtualClockPaced && interval * 20 < g_VirtualStepTicks * 19) {
            ++g_FrameRate.shortFrames;
        }
    }
    g_FrameRate.lastQpc = now;
}

// One side of `frame_rate`: frames, real seconds, frames per real second and game seconds per
// real second.
std::string FrameRateSide(int side) {
    const double seconds = (double)g_FrameRate.ticks[side] / (double)g_QpcFrequency;
    const double gameSeconds = (double)g_FrameRate.gameTicks[side] / (double)g_QpcFrequency;
    char text[160];
    std::snprintf(text, sizeof(text), "{\"frames\":%d,\"seconds\":%.2f,\"fps\":%.1f,\"speed\":%.3f}",
                  g_FrameRate.frames[side], seconds, seconds > 0.0 ? g_FrameRate.frames[side] / seconds : 0.0,
                  seconds > 0.0 ? gameSeconds / seconds : 0.0);
    return text;
}

void LogFrameRate() {
    if (!g_VirtualClock || g_FrameRate.lastQpc == 0) {
        return;
    }
    char tail[200];
    std::snprintf(tail, sizeof(tail),
                  ",\"stalls\":{\"frames\":%d,\"seconds\":%.2f},\"short_frames\":%d,\"late_frames\":%d,\"game_s\":%.2f",
                  g_FrameRate.stalls, (double)g_FrameRate.stallTicks / (double)g_QpcFrequency,
                  g_FrameRate.shortFrames, g_FrameRate.lateFrames, GameClockSeconds());
    WriteLogLine(std::string("\"event\":\"frame_rate\",\"paced\":") +
                 (g_Config.virtualClockPaced ? "true" : "false") + ",\"foreground\":" + FrameRateSide(1) +
                 ",\"background\":" + FrameRateSide(0) + tail);
}

// One trace line: {"f":<frame>,"t":<game clock seconds>,<body>}. Written only with trace = true.
void WriteTraceLine(const std::string& body) {
    if (!g_Config.trace || g_TracePath.empty()) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (!g_TraceFile) {
        EnsureParentDirectories(g_TracePath);
        g_TraceFile = std::fopen(g_TracePath.c_str(), "wb");
    }
    if (g_TraceFile) {
        std::fprintf(g_TraceFile, "{\"f\":%d,\"t\":%.4f,%s}\n", g_TotalFrames, GameClockSeconds(),
                     body.c_str());
        std::fflush(g_TraceFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// A game event goes to the probe log and to the trace.
void WriteGameEvent(const std::string& body) {
    WriteLogLine(body);
    WriteTraceLine(body);
}

// ---------------------------------------------------------------------------
// Game-event trace: IAT hooks on the Server.dll imports of Content.dll
// ---------------------------------------------------------------------------
//
// Content.dll is loaded by Server.dll when the first controller is created, after the probe
// attaches, so HookSwapBuffers calls InstallContentHooks every frame; it patches the IAT of
// each newly loaded Content.dll image. Every hooked call writes one JSONL event and counts it
// under its event name (and "<name>.<type>" for mission messages) for the wait_event step.
// The single-player server runs on the render thread, so the hooks and the step machine run
// on the same thread; the counters still go through g_Lock.

using FnControllerSendMessage = int(__cdecl*)(const unsigned int& controller, int message,
                                              const void* data);
using FnDisplayMissionMessage = int(__cdecl*)(const unsigned int& player, const void* fmtStr,
                                              int type, bool broadcast);
using FnSendComm = int(__cdecl*)(unsigned int sender, unsigned int target, unsigned int voice,
                                 const void* costume, unsigned int captionIds,
                                 unsigned int* textIds, int textCount,
                                 unsigned int permutationIds, float duration, bool interrupt);
using FnSubmitDirective = int(__cdecl*)(unsigned int ship, void* op);
using FnSetTimer = int(__cdecl*)(const unsigned int& controller, const void* timer, float timeout);

constexpr const char* kImportControllerSendMessage =
    "?_SendMessage@Controller@pub@@YAHABIW4Message@12@PBX@Z";
constexpr const char* kImportDisplayMissionMessage =
    "?DisplayMissionMessage@Player@pub@@YAHABIABUFmtStr@@W4MissionMessageType@@_N@Z";
constexpr const char* kImportSendComm = "?SendComm@SpaceObj@pub@@YAHIIIPBUCostume@@IPAIHIM_N@Z";
constexpr const char* kImportSubmitDirective =
    "?SubmitDirective@AI@pub@@YA?AW4OpRtype@12@IPAVCBaseOp@12@@Z";
constexpr const char* kImportSetTimer = "?SetTimer@pub@@YAHABIABUTimerExpired@Controller@1@M@Z";

// pub::Controller::Message ids that Content.dll sends (src/include/Server/Controller.h).
constexpr int kMsgGuideNotFollowed = 0x1006;
constexpr int kMsgLeadObject = 0x1008;
constexpr int kMsgTetherObject = 0x1011;
constexpr int kMsgPlayerMissionChanged = 0x100b;
constexpr int kMsgNpcShipCreated = 0x1010;

// CContentNpcShip objects announced by NPC_SHIP_CREATED, sampled by trace_positions (at most 16).
std::vector<uintptr_t> g_NpcShipObjects;

// Every NPC ship announced by NPC_SHIP_CREATED: its id, the probe clock at the announcement and
// its position then (taken at the announcement, or at the next frame when the ship has no
// location yet). The markers `ships` with `new_seconds` and `spawn_points` draw from it.
struct NpcCreation {
    unsigned int id = 0;
    ULONGLONG ms = 0;
    bool located = false;
    int tries = 0;
    float pos[3] = {};
};
std::vector<NpcCreation> g_NpcCreations;

FnControllerSendMessage g_OrigControllerSendMessage = nullptr;
FnDisplayMissionMessage g_OrigDisplayMissionMessage = nullptr;
FnSendComm g_OrigSendComm = nullptr;
FnSubmitDirective g_OrigSubmitDirective = nullptr;
FnSetTimer g_OrigSetTimer = nullptr;
HMODULE g_ContentModule = nullptr;
std::map<std::string, int> g_GameEventCounts;

void CountGameEvent(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    ++g_GameEventCounts[name];
    LeaveCriticalSection(&g_Lock);
}

int GetGameEventCount(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    const auto it = g_GameEventCounts.find(name);
    const int count = (it == g_GameEventCounts.end()) ? 0 : it->second;
    LeaveCriticalSection(&g_Lock);
    return count;
}

// Copies count dwords from src; false when src is null or the read faults.
bool ReadDwordsGuarded(const void* src, unsigned int* out, int count) {
    if (!src) {
        return false;
    }
    __try {
        std::memcpy(out, src, static_cast<size_t>(count) * sizeof(unsigned int));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

const char* ControllerMessageName(int message) {
    switch (message) {
    case 0x1000: return "mission_start";
    case 0x1001: return "combat_state";
    case 0x1002: return "combat_drift";
    case 0x1003: return "npc_turned_hostile";
    case 0x1004: return "flee_request";
    case 0x1005: return "damage_reputation";
    case kMsgGuideNotFollowed: return "guide_not_followed";
    case 0x1007: return "jumpgate_act";
    case kMsgLeadObject: return "lead_object";
    case 0x1009: return "formation_leader_changed";
    case 0x100a: return "npc_system_exit";
    case kMsgPlayerMissionChanged: return "player_mission_changed";
    case 0x100c: return "encounter_launched";
    case 0x100d: return "rumor_heard";
    case 0x100e: return "ship_in_sights";
    case 0x100f: return "npc_system_enter";
    case kMsgNpcShipCreated: return "npc_ship_created";
    case kMsgTetherObject: return "tether_object";
    default: return "controller_message";
    }
}

const char* MissionMessageTypeName(int type) {
    switch (type) {
    case 0: return "failure";
    case 1: return "success";
    case 2: return "random_failure";
    case 3: return "random_success";
    case 5: return "ship_lost";
    case 7: return "objective";
    case 8: return "history";
    case 9: return "objective_history";
    case 10: return "prune_history";
    default: return "other";
    }
}

int __cdecl HookControllerSendMessage(const unsigned int& controller, int message,
                                      const void* data) {
    const char* name = ControllerMessageName(message);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"%s\",\"frame\":%d,\"controller\":%u,\"msg\":\"0x%x\"", name,
                            g_TotalFrames, controller, static_cast<unsigned int>(message));
    unsigned int words[5] = {};
    int leadProgress = -1;
    if (message == kMsgGuideNotFollowed && ReadDwordsGuarded(data, words, 3)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"no_fail\":%u,\"fail_text_id\":%u,\"fail_text_id_hex\":\"0x%08x\"",
                             words[0], words[1], words[2], words[2]);
    } else if (message == kMsgLeadObject && ReadDwordsGuarded(data, words, 4)) {
        float value = 0.0f;
        std::memcpy(&value, &words[3], sizeof(value));
        leadProgress = static_cast<int>(words[2]);
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"progress\":%u,\"value\":%.3f", words[0],
                             words[1], words[2], value);
    } else if (message == kMsgTetherObject && ReadDwordsGuarded(data, words, 4)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"released\":%u", words[0], words[1],
                             words[3] & 0xFFu);
    } else if (message == kMsgNpcShipCreated && ReadDwordsGuarded(data, words, 1)) {
        // Payload: CContentNpcShip* (src/Game/Content/Universe/SystemInfo.cpp).
        unsigned int shipId = 0;
        ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(words[0]) + 4),
                          &shipId, 1);
        if (g_NpcShipObjects.size() < 16) {
            g_NpcShipObjects.push_back(static_cast<uintptr_t>(words[0]));
        }
        if (shipId != 0 && g_NpcCreations.size() < 20000) {
            NpcCreation created;
            created.id = shipId;
            created.ms = ProbeClockMs();
            g_NpcCreations.push_back(created);
        }
        len += std::snprintf(msg + len, sizeof(msg) - len, ",\"ship_id\":%u", shipId);
    } else if (message == kMsgPlayerMissionChanged && ReadDwordsGuarded(data, words, 2)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"mission_controller\":%u,\"player_id\":%u", words[0], words[1]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent(name);
    // A lead_object report is also counted under its progress (pub::AI LEAD_*, e.g.
    // lead_object.progress_2 for LEAD_GOTO_FLAT).
    if (leadProgress >= 0) {
        CountGameEvent(std::string(name) + ".progress_" + std::to_string(leadProgress));
    }
    return g_OrigControllerSendMessage(controller, message, data);
}

int __cdecl HookDisplayMissionMessage(const unsigned int& player, const void* fmtStr, int type,
                                      bool broadcast) {
    // FmtStr: +0x00 head of the value list, +0x04 mad-lib id (src/include/Common/FmtStr.h).
    unsigned int words[2] = {};
    const bool haveText = ReadDwordsGuarded(fmtStr, words, 2);
    const char* typeName = MissionMessageTypeName(type);
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"mission_message\",\"frame\":%d,\"player_id\":%u,\"type\":\"%s\",\"type_id\":%d,\"text_id\":%u,\"text_id_hex\":\"0x%08x\",\"has_values\":%s,\"broadcast\":%s",
                  g_TotalFrames, player, typeName, type, haveText ? words[1] : 0u,
                  haveText ? words[1] : 0u, (haveText && words[0] != 0) ? "true" : "false",
                  broadcast ? "true" : "false");
    WriteGameEvent(msg);
    CountGameEvent("mission_message");
    CountGameEvent(std::string("mission_message.") + typeName);
    return g_OrigDisplayMissionMessage(player, fmtStr, type, broadcast);
}

int __cdecl HookSendComm(unsigned int sender, unsigned int target, unsigned int voice,
                         const void* costume, unsigned int captionIds, unsigned int* textIds,
                         int textCount, unsigned int permutationIds, float duration,
                         bool interrupt) {
    unsigned int firstLine = 0;
    if (textCount > 0) {
        ReadDwordsGuarded(textIds, &firstLine, 1);
    }
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"send_comm\",\"frame\":%d,\"sender\":%u,\"target\":%u,\"voice\":%u,\"line_count\":%d,\"first_line\":%u,\"first_line_hex\":\"0x%08x\",\"duration\":%.2f",
                  g_TotalFrames, sender, target, voice, textCount, firstLine, firstLine, duration);
    WriteGameEvent(msg);
    CountGameEvent("send_comm");
    return g_OrigSendComm(sender, target, voice, costume, captionIds, textIds, textCount,
                          permutationIds, duration, interrupt);
}

// Ships that got a directive, sampled by the trace_positions option (at most 16).
std::vector<unsigned int> g_TracedShips;

int __cdecl HookSubmitDirective(unsigned int ship, void* op) {
    if (g_TracedShips.size() < 16 &&
        std::find(g_TracedShips.begin(), g_TracedShips.end(), ship) == g_TracedShips.end()) {
        g_TracedShips.push_back(ship);
    }
    // CBaseOp: +0x04 OpType, +0x08 priority (src/include/Common/DirectiveOps.h).
    unsigned int words[3] = {};
    const bool haveOp = ReadDwordsGuarded(op, words, 3);
    // CDirectiveGotoOp (op type 3): +0x0C kind, +0x10 destination, +0x54 max speed,
    // +0x5C tether object, +0x60 / +0x64 tether near / far range.
    unsigned int gotoWords[0x68 / 4] = {};
    const bool haveGoto = haveOp && words[1] == 3 && ReadDwordsGuarded(op, gotoWords, 0x68 / 4);
    // CDirectiveInstantTradelaneOp (op type 15): +0x0C trade lane ring, +0x10 exit ring,
    // +0x14 lane speed (float bits).
    unsigned int laneWords[6] = {};
    const bool haveLane = haveOp && words[1] == 15 && ReadDwordsGuarded(op, laneWords, 6);
    const int result = g_OrigSubmitDirective(ship, op);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"submit_directive\",\"frame\":%d,\"ship_id\":%u,\"op_type\":%d,\"priority\":%u,\"result\":%d",
                            g_TotalFrames, ship, haveOp ? static_cast<int>(words[1]) : -1,
                            haveOp ? words[2] : 0u, result);
    if (haveGoto) {
        float f[0x68 / 4];
        std::memcpy(f, gotoWords, sizeof(f));
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"goto_kind\":%d,\"dest\":[%.0f,%.0f,%.0f],\"max_speed\":%.1f,\"tether_object\":%u,\"tether_near\":%.0f,\"tether_far\":%.0f",
                             static_cast<int>(gotoWords[3]), f[4], f[5], f[6], f[0x54 / 4],
                             gotoWords[0x5C / 4], f[0x60 / 4], f[0x64 / 4]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent("submit_directive");
    if (haveLane) {
        char laneMsg[384];
        std::snprintf(laneMsg, sizeof(laneMsg),
                      "\"event\":\"instant_tradelane\",\"frame\":%d,\"ship_id\":%u,\"lane_id\":%u,\"exit_ring\":%u,\"lane_speed_bits\":%u,\"lane_speed_hex\":\"0x%08x\",\"result\":%d",
                      g_TotalFrames, ship, laneWords[3], laneWords[4], laneWords[5], laneWords[5],
                      result);
        WriteGameEvent(laneMsg);
        CountGameEvent("instant_tradelane");
    }
    return result;
}

int __cdecl HookSetTimer(const unsigned int& controller, const void* timer, float timeout) {
    // pub::Controller::TimerExpired: +0x00 timer id, +0x04 user data.
    unsigned int words[2] = {};
    ReadDwordsGuarded(timer, words, 2);
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"user_data\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], words[1], timeout);
    WriteLogLine(msg);
    // The user data is often a heap address, which differs between runs: not in the trace.
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], timeout);
    WriteTraceLine(msg);
    CountGameEvent("set_timer");
    return g_OrigSetTimer(controller, timer, timeout);
}

void ResolveNpcCommOffsetsFromPdb(HMODULE content);
void SceneOnContentLoaded(HMODULE content);

void InstallContentHooks() {
    HMODULE content = GetModuleHandleA("content.dll");
    if (!content) {
        return;
    }
    const bool newImage = (content != g_ContentModule);
    const bool sendMessage = PatchModuleIat(
        content, "Server.dll", kImportControllerSendMessage,
        reinterpret_cast<void*>(&HookControllerSendMessage),
        reinterpret_cast<void**>(&g_OrigControllerSendMessage));
    const bool displayMessage = PatchModuleIat(
        content, "Server.dll", kImportDisplayMissionMessage,
        reinterpret_cast<void*>(&HookDisplayMissionMessage),
        reinterpret_cast<void**>(&g_OrigDisplayMissionMessage));
    const bool sendComm = PatchModuleIat(content, "Server.dll", kImportSendComm,
                                         reinterpret_cast<void*>(&HookSendComm),
                                         reinterpret_cast<void**>(&g_OrigSendComm));
    const bool submitDirective = PatchModuleIat(
        content, "Server.dll", kImportSubmitDirective,
        reinterpret_cast<void*>(&HookSubmitDirective),
        reinterpret_cast<void**>(&g_OrigSubmitDirective));
    const bool setTimer = PatchModuleIat(content, "Server.dll", kImportSetTimer,
                                         reinterpret_cast<void*>(&HookSetTimer),
                                         reinterpret_cast<void**>(&g_OrigSetTimer));
    if (!newImage) {
        return;
    }
    g_ContentModule = content;
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"content_hooks\",\"frame\":%d,\"base\":\"0x%p\",\"send_message\":%s,\"display_mission_message\":%s,\"send_comm\":%s,\"submit_directive\":%s,\"set_timer\":%s",
                  g_TotalFrames, static_cast<void*>(content), sendMessage ? "true" : "false",
                  displayMessage ? "true" : "false", sendComm ? "true" : "false",
                  submitDirective ? "true" : "false", setTimer ? "true" : "false");
    WriteLogLine(msg);
    if (g_Config.npcCommOffsetsFromPdb) {
        ResolveNpcCommOffsetsFromPdb(content);
    }
    SceneOnContentLoaded(content);
}

// trace_positions: every interval a `positions` event with the player's ship (player id 1, the
// single-player client) and every ship that got a directive, read through Server.dll's
// pub::Player::GetShip and pub::SpaceObj::GetLocation.
using FnPlayerGetShip = int(__cdecl*)(const unsigned int& player, unsigned int& ship);
using FnSpaceObjGetLocation = int(__cdecl*)(unsigned int obj, float* position, float* orientation);

ULONGLONG g_LastPositionSampleMs = 0;

void MaybeTracePositions() {
    if (g_Config.tracePositionsSec <= 0.0) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    if (now - g_LastPositionSampleMs < static_cast<ULONGLONG>(g_Config.tracePositionsSec * 1000.0)) {
        return;
    }
    g_LastPositionSampleMs = now;
    HMODULE server = GetModuleHandleA("server.dll");
    if (!server) {
        return;
    }
    const auto getShip = reinterpret_cast<FnPlayerGetShip>(
        GetProcAddress(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    const auto getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        GetProcAddress(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    if (!getShip || !getLocation) {
        return;
    }
    std::vector<unsigned int> ids;
    unsigned int playerShip = 0;
    const unsigned int playerId = 1;
    if (getShip(playerId, playerShip) == 0 && playerShip != 0) {
        ids.push_back(playerShip);
    }
    for (unsigned int id : g_TracedShips) {
        if (id != playerShip) {
            ids.push_back(id);
        }
    }
    if (ids.empty()) {
        return;
    }
    std::string body = "\"event\":\"positions\",\"frame\":" + std::to_string(g_TotalFrames) +
                       ",\"player_ship\":" + std::to_string(playerShip) + ",\"objects\":[";
    bool first = true;
    for (unsigned int id : ids) {
        float position[3] = {};
        float orientation[9] = {};
        if (getLocation(id, position, orientation) != 0) {
            continue;
        }
        char item[128];
        std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"pos\":[%.0f,%.0f,%.0f]}", first ? "" : ",",
                      id, position[0], position[1], position[2]);
        body += item;
        first = false;
    }
    body += "]";
    // CContentNpcShip (src/Game/Content/NPCs/ContentNpcShip.h): +0x04 SpaceObjID; the comm
    // fields at the offsets the scenario gives for the staged build.
    if (g_Config.npcCommLinesOffset != 0) {
        body += ",\"npc_comm\":[";
        first = true;
        for (uintptr_t object : g_NpcShipObjects) {
            unsigned int id = 0;
            unsigned int mutedWord = 0;
            unsigned int linesLeft = 0;
            if (!ReadDwordsGuarded(reinterpret_cast<const void*>(object + 4), &id, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset),
                                   &mutedWord, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommLinesOffset),
                                   &linesLeft, 1)) {
                continue;
            }
            char item[128];
            std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"muted\":%u,\"lines_left\":%d}",
                          first ? "" : ",", id, mutedWord & 0xFFu, static_cast<int>(linesLeft));
            body += item;
            first = false;
        }
        body += "]";
    }
    WriteGameEvent(body);
}

// Whether any NPC ship traced by trace_npc_comm has its comm muted; false when none is traced.
bool ReadNpcCommMuted(bool& anyMuted) {
    anyMuted = false;
    if (g_Config.npcCommMutedOffset == 0 || g_NpcShipObjects.empty()) {
        return false;
    }
    bool read = false;
    for (uintptr_t object : g_NpcShipObjects) {
        unsigned int mutedWord = 0;
        if (ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset), &mutedWord, 1)) {
            read = true;
            anyMuted = anyMuted || (mutedWord & 0xFFu) != 0;
        }
    }
    return read;
}

// trace_npc_comm = pdb: m_CommMuted and m_CommLinesLeft of CContentNpcShip, read from the
// Content.pdb next to the loaded Content.dll (DbgHelp type information, base classes
// included), so that two builds with different layouts can both be traced.
constexpr DWORD kSymTagData = 7;        // cvconst.h SymTagData
constexpr DWORD kSymTagBaseClass = 18;  // cvconst.h SymTagBaseClass

long PdbMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member,
                     int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                return static_cast<long>(offset);
            }
        } else if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberOffset(symHandle, modBase, baseType, member, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

// The offset of a direct base class (by its name) within a type; -1 when it has none of that name.
long PdbBaseClassOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag != kSymTagBaseClass) {
            continue;
        }
        ULONG baseType = 0;
        DWORD baseOffset = 0;
        WCHAR* name = nullptr;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset) ||
            !SymGetTypeInfo(symHandle, modBase, baseType, TI_GET_SYMNAME, &name) || name == nullptr) {
            continue;
        }
        const bool match = std::wcscmp(name, baseName) == 0;
        LocalFree(name);
        if (match) {
            return static_cast<long>(baseOffset);
        }
    }
    return -1;
}

void ResolveNpcCommOffsetsFromPdb(HMODULE content) {
    // DbgHelp accepts any unique value as the handle when no process is read.
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F1F));
    long muted = -1;
    long lines = -1;
    const std::string exeDir = GetExeDir();
    if (SymInitialize(symHandle, exeDir.c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(content, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), content, &info, sizeof(info));
        const DWORD64 base =
            SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                            static_cast<DWORD64>(reinterpret_cast<uintptr_t>(content)),
                            info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CContentNpcShip", sym)) {
                muted = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommMuted", 0);
                lines = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommLinesLeft", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    if (muted >= 0 && lines >= 0) {
        g_Config.npcCommMutedOffset = static_cast<uint32_t>(muted);
        g_Config.npcCommLinesOffset = static_cast<uint32_t>(lines);
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"npc_comm_offsets\",\"source\":\"pdb\",\"ok\":%s,\"muted\":\"0x%lx\",\"lines_left\":\"0x%lx\"",
                  (muted >= 0 && lines >= 0) ? "true" : "false", static_cast<unsigned long>(muted),
                  static_cast<unsigned long>(lines));
    WriteLogLine(msg);
}

// The game's own cursor (s_CursorX / s_CursorY in freelancer.exe, Client/Common/Mouse.cpp) is
// the sum of the DirectInput mouse deltas times the mouse speed, so the virtual DirectInput
// mouse cannot place it at an absolute point. The probe writes the two globals instead; their
// addresses come from the staged freelancer.pdb.
int* g_GameCursorX = nullptr;
int* g_GameCursorY = nullptr;
bool g_GameCursorResolved = false;

struct PdbGlobalSearch {
    const char* name;
    DWORD64 address;
    ULONG typeIndex = 0;  // the type of the global
};

BOOL CALLBACK FindPdbGlobal(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* search = static_cast<PdbGlobalSearch*>(context);
    const size_t nameLen = std::strlen(search->name);
    const size_t symLen = std::strlen(sym->Name);
    if (symLen < nameLen || std::strcmp(sym->Name + symLen - nameLen, search->name) != 0) {
        return TRUE;
    }
    if (symLen > nameLen && sym->Name[symLen - nameLen - 1] != ':') {
        return TRUE;
    }
    search->address = sym->Address;
    search->typeIndex = sym->TypeIndex;
    return FALSE;
}

void ResolveGameCursor() {
    if (g_GameCursorResolved) {
        return;
    }
    g_GameCursorResolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F2F));
    PdbGlobalSearch cursorX = {"s_CursorX", 0};
    PdbGlobalSearch cursorY = {"s_CursorY", 0};
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            SymEnumSymbols(symHandle, base, "*s_CursorX", FindPdbGlobal, &cursorX);
            SymEnumSymbols(symHandle, base, "*s_CursorY", FindPdbGlobal, &cursorY);
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    if (cursorX.address != 0 && cursorY.address != 0) {
        g_GameCursorX = reinterpret_cast<int*>(static_cast<uintptr_t>(cursorX.address));
        g_GameCursorY = reinterpret_cast<int*>(static_cast<uintptr_t>(cursorY.address));
    }
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"game_cursor\",\"source\":\"pdb\",\"ok\":%s",
                  g_GameCursorX != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Interface controls through the game's own hover
// ---------------------------------------------------------------------------
//
// The interface (nav bar, dealer windows, dialogs) is a tree of Win3D objects in a 3D
// interface scene. On every mouse move the game builds the cursor ray and picks the object
// under the cursor into its hover (s_Hover in Win3D.cpp). The probe sweeps the virtual mouse
// over a grid, one point per frame, and reads the hover after each move, so it sees exactly
// what a click at that point would hit. The hover address and the member offsets it reads
// (CWin3D name and parent, CWinControl user data) come from freelancer.pdb; the class name
// comes from the object's RTTI. The game's own pick functions are not called: link-time code
// generation gives them a register calling convention that differs between builds.

struct Win3DAccess {
    bool resolved = false;
    bool ok = false;
    void* const* hover = nullptr;
    long nameOffset = -1;
    long parentOffset = -1;
    long userDataOffset = -1;
    // The direct lookup: s_Registry (count, head, tail), the interface camera
    // g_Win3DSceneCamera, CWin3D::Flags and CWin3D::Placement, and the CSpaceCamera members of
    // the screen mapping.
    bool registryOk = false;
    const uint8_t* registry = nullptr;
    const uint8_t* camera = nullptr;
    long flagsOffset = -1;
    long placementOffset = -1;
    long camRotationOffset = -1;
    long camCenterXOffset = -1;
    long camCenterYOffset = -1;
    long camXScaleOffset = -1;
    long camYScaleOffset = -1;
    // CWinControl::Offset and m_HitOffset: a control's hit box sits at Placement.translation +
    // Offset + m_HitOffset (CWinControl::HitTest); SetPosition gives children the parent's
    // translation, so the offset is what places a button on its bar.
    long controlOffsetOffset = -1;
    long hitOffsetOffset = -1;
    // Text windows hit a rectangle hanging from Placement.translation (its top-left corner):
    // CTextWin::m_Width / m_Height, CBaseRichTextWin::m_WorldRect (left, top, right, bottom).
    long textWidthOffset = -1;
    long textHeightOffset = -1;
    long richRectOffset = -1;
    // NeuroNet and HUD text controls (CNNTextControl::HitTest) hit a rectangle of m_Width x
    // m_Height hanging from Placement.translation + Offset (its top-left corner), without
    // m_HitOffset.
    long nnTextWidthOffset = -1;
    long nnTextHeightOffset = -1;
    // The texts of controls (FindOpenPrompts): CNNTextControl::m_FontString (a FontString*,
    // whose first member is its wchar_t* text), CRichTextWin::m_Content (a RenderDisplayList:
    // +4 the list's head sentinel, cells Next, Prev, Node), CTextNode::m_Text (std::wstring) and
    // CTextPtrNode::m_TextPtr / m_TextLen.
    long nnTextFontStringOffset = -1;
    // CHUD_ContactList::m_RowLabels: the FontString each contact row's name text shows (the row
    // text's own FontString stays empty; the list lends the label to it while it draws).
    long contactRowLabelsOffset = -1;
    bool contactRowLabelsKnown = false;
    // CNNMainButton: the button whose panel is open or closing, and its CButtonMover's state
    // (WidescreenHUDShiftPixelsFor's NeuroNet share).
    long nnMainOpenOffset = -1;
    long nnMainClosingOffset = -1;
    long nnMainMoverActiveOffset = -1;
    long nnMainMoverElapsedOffset = -1;
    long nnMainMoverDurationOffset = -1;
    long richContentOffset = -1;
    long textNodeTextOffset = -1;
    long textPtrNodePtrOffset = -1;
    long textPtrNodeLenOffset = -1;
};
Win3DAccess g_Win3D;

void ResolveWin3DAccess() {
    if (g_Win3D.resolved) {
        return;
    }
    g_Win3D.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F3F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch hover = {"s_Hover", 0};
            SymEnumSymbols(symHandle, base, "*s_Hover", FindPdbGlobal, &hover);
            g_Win3D.hover = reinterpret_cast<void* const*>(static_cast<uintptr_t>(hover.address));
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWin3D", sym)) {
                g_Win3D.nameOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Name", 0);
                g_Win3D.parentOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Parent", 0);
                g_Win3D.flagsOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Flags", 0);
                g_Win3D.placementOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Placement", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWinControl", sym)) {
                g_Win3D.userDataOffset =
                    PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_UserData", 0);
                g_Win3D.controlOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Offset", 0);
                g_Win3D.hitOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_HitOffset", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CTextWin", sym)) {
                g_Win3D.textWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.textHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CBaseRichTextWin", sym)) {
                g_Win3D.richRectOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_WorldRect", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNTextControl", sym)) {
                g_Win3D.nnTextWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.nnTextHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
                g_Win3D.nnTextFontStringOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_FontString", 0);
            }
            const struct {
                const char* type;
                const wchar_t* member;
                long* offset;
            } textMembers[] = {
                {"CRichTextWin", L"m_Content", &g_Win3D.richContentOffset},
                {"CTextNode", L"m_Text", &g_Win3D.textNodeTextOffset},
                {"CTextPtrNode", L"m_TextPtr", &g_Win3D.textPtrNodePtrOffset},
                {"CTextPtrNode", L"m_TextLen", &g_Win3D.textPtrNodeLenOffset},
            };
            for (const auto& member : textMembers) {
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                if (SymGetTypeFromName(symHandle, base, member.type, sym)) {
                    *member.offset = PdbMemberOffset(symHandle, base, sym->TypeIndex, member.member, 0);
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CHUD_ContactList", sym)) {
                // The registry holds the CWinControl part of the list, which is not its first base.
                const long labels = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_RowLabels", 0);
                const long winControl = PdbBaseClassOffset(symHandle, base, sym->TypeIndex, L"CWinControl");
                if (labels >= 0 && winControl >= 0) {
                    g_Win3D.contactRowLabelsOffset = labels - winControl;
                    g_Win3D.contactRowLabelsKnown = true;
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNMainButton", sym)) {
                const ULONG mainType = sym->TypeIndex;
                g_Win3D.nnMainOpenOffset = PdbMemberOffset(symHandle, base, mainType, L"m_OpenButton", 0);
                g_Win3D.nnMainClosingOffset = PdbMemberOffset(symHandle, base, mainType, L"m_ClosingButton", 0);
                const long moverBase = PdbBaseClassOffset(symHandle, base, mainType, L"CButtonMover");
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                if (moverBase >= 0 && SymGetTypeFromName(symHandle, base, "CButtonMover", sym)) {
                    const long active = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Active", 0);
                    const long elapsed = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Elapsed", 0);
                    const long duration = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Duration", 0);
                    if (active >= 0 && elapsed >= 0 && duration >= 0) {
                        g_Win3D.nnMainMoverActiveOffset = moverBase + active;
                        g_Win3D.nnMainMoverElapsedOffset = moverBase + elapsed;
                        g_Win3D.nnMainMoverDurationOffset = moverBase + duration;
                    }
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CSpaceCamera", sym)) {
                g_Win3D.camRotationOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"WorldXform", 0);
                g_Win3D.camCenterXOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterX", 0);
                g_Win3D.camCenterYOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterY", 0);
                g_Win3D.camXScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"XScale", 0);
                g_Win3D.camYScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"YScale", 0);
            }
            PdbGlobalSearch registry = {"s_Registry", 0};
            SymEnumSymbols(symHandle, base, "*s_Registry", FindPdbGlobal, &registry);
            g_Win3D.registry = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(registry.address));
            PdbGlobalSearch camera = {"g_Win3DSceneCamera", 0};
            SymEnumSymbols(symHandle, base, "*g_Win3DSceneCamera", FindPdbGlobal, &camera);
            g_Win3D.camera = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(camera.address));
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    g_Win3D.ok = g_Win3D.hover != nullptr && g_Win3D.nameOffset >= 0 && g_Win3D.parentOffset >= 0;
    g_Win3D.registryOk = g_Win3D.ok && g_Win3D.registry != nullptr && g_Win3D.camera != nullptr &&
                         g_Win3D.flagsOffset >= 0 && g_Win3D.placementOffset >= 0 &&
                         g_Win3D.camRotationOffset >= 0 && g_Win3D.camCenterXOffset >= 0 &&
                         g_Win3D.camCenterYOffset >= 0 && g_Win3D.camXScaleOffset >= 0 &&
                         g_Win3D.camYScaleOffset >= 0 && g_Win3D.controlOffsetOffset >= 0 &&
                         g_Win3D.hitOffsetOffset >= 0;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_access\",\"source\":\"pdb\",\"ok\":%s,\"name\":\"0x%lx\","
                  "\"parent\":\"0x%lx\",\"user_data\":\"0x%lx\",\"registry\":%s,\"camera\":%s,"
                  "\"flags\":\"0x%lx\",\"placement\":\"0x%lx\",\"direct_lookup\":%s",
                  g_Win3D.ok ? "true" : "false", static_cast<unsigned long>(g_Win3D.nameOffset),
                  static_cast<unsigned long>(g_Win3D.parentOffset),
                  static_cast<unsigned long>(g_Win3D.userDataOffset),
                  g_Win3D.registry != nullptr ? "true" : "false", g_Win3D.camera != nullptr ? "true" : "false",
                  static_cast<unsigned long>(g_Win3D.flagsOffset),
                  static_cast<unsigned long>(g_Win3D.placementOffset), g_Win3D.registryOk ? "true" : "false");
    WriteLogLine(msg);
    // CTextNode (Common.dll) has no data before m_Text but its vtable pointer; its members are
    // not in every freelancer.pdb.
    if (g_Win3D.textNodeTextOffset < 0) {
        g_Win3D.textNodeTextOffset = 4;
    }
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_text_access\",\"nn_text_font_string\":%ld,\"rich_content\":%ld,"
                  "\"text_node_text\":%ld,\"text_ptr_node\":[%ld,%ld]",
                  g_Win3D.nnTextFontStringOffset, g_Win3D.richContentOffset, g_Win3D.textNodeTextOffset,
                  g_Win3D.textPtrNodePtrOffset, g_Win3D.textPtrNodeLenOffset);
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Client state read as data (freelancer.pdb)
// ---------------------------------------------------------------------------
//
// - Script sequences (GameFlow/Thorn/ScriptSequence.cpp): g_GFScriptManager.m_Sequences, a
//   std::list<GFScriptSequence*>. A letterboxed sequence (m_Letterbox, m_Active) is an animation
//   the player watches: launch, landing, room entry. The game skips one on Escape (USER_CANCEL)
//   when it is playing and skippable (m_Playing, m_Skippable); afterwards it leaves the list.
// - The room camera (RoomControl.cpp): s_LocationCurrentRoomEntry->Runtime->m_CameraMoving, a
//   camera move between room views (the NavBar ignores clicks while it runs).
// - The main menu (TypeSelect.cpp): s_TypeSelect.m_Animating, during which it ignores commands.
// - The player's base on the client (Core/Player.cpp): s_PlayerBaseID, 0 in space.
// - Table rows (UIFastTable.h): CUIFastTable::m_Rows, a std::vector<UIFastTableRow>; row 0 is the
//   header, a row below it with Selectable set holds an entry (a server, a character).
// Offsets come from the types of the globals and members, container layouts from their sizes
// (the elements' pointers are the last members of std::list and std::vector).
struct GameStateAccess {
    bool resolved = false;
    const uint8_t* scriptManager = nullptr;
    long sequencesOffset = -1;  // the list's head pointer within CGFScriptManager
    long seqLetterbox = -1;
    long seqSkippable = -1;
    long seqPlaying = -1;
    long seqActive = -1;
    void* const* roomEntry = nullptr;
    long roomRuntimeOffset = -1;
    long cameraMovingOffset = -1;
    const uint8_t* typeSelect = nullptr;
    long typeSelectAnimatingOffset = -1;
    const unsigned int* playerBase = nullptr;
    long tableRowsOffset = -1;  // the vector's first-element pointer within CUIFastTable
    ULONG64 rowSize = 0;
    long rowSelectableOffset = -1;
    // The build moves the corner windows on a widescreen surface (WidescreenHUDShiftPixelsFor
    // in the PDB, Space/HUD/WidescreenHUDShiftScope.cpp); HudShiftPixels follows its rule.
    bool hudShift = false;
    // The inputs of HUDIsMousePickBlocked (Space/HUD/HUDTargetBase.cpp): g_NNScreenUp,
    // s_MouseCursorDrawFlag (Common/Mouse.cpp), s_ServerTickPauseDepth (Core/FrameTimer.cpp),
    // s_LocationInTransition (GameFlow/LocationController.cpp) and the player's ship,
    // s_PlayerShipWatcher (Space/PlayerSpawn.cpp), whose first member BaseWatcher::m_Watched is
    // the ship's CWatchable.
    const bool* nnScreenUp = nullptr;
    const unsigned char* cursorDrawFlag = nullptr;
    const int* serverTickPauseDepth = nullptr;
    const bool* locationInTransition = nullptr;
    // The full-screen fade (s_FadeAnimating, FadeToBlack.cpp): true while the fade level moves.
    const bool* fadeAnimating = nullptr;
    const uint8_t* const* playerShipWatched = nullptr;
    // The ship object (IObjRW) from its CWatchable: the CWatchable base's offset in IObjRW, and
    // the IObjInspect base's offset, whose first virtual function is GetPosition.
    long watchableInObjRW = -1;
    long inspectInObjRW = -1;
    // The vtable slot of IObjInspect::GetTarget (the ship's selected target).
    long getTargetSlot = -1;
    // The vtable slot of IObjInspect::GetThrottle (the ship's own throttle, CShip::m_Throttle).
    long getThrottleSlot = -1;
    // The multiplayer login (Network/LoginMgr.cpp): g_LoginMgr and its CDPClient base, whose
    // OnAddHost receives each answer to the host enumeration.
    uint8_t* loginMgr = nullptr;
    long loginClientBase = -1;
    // Who takes key events first (key_down / key_up / key_tap log them): the input focus of the
    // command registry, s_HUDCmdMode1Filter (Interface/EventHandler.cpp; while set, only it gets
    // key commands), and the Win3D key focus, s_KeyFocus (Interface/Win3D.cpp; while set, only it
    // gets raw keys).
    void* const* commandFocus = nullptr;
    void* const* keyFocus = nullptr;
};
GameStateAccess g_GameState;

// A data member of a type (base classes included): its offset, its type and the type's size.
long PdbMemberInfo(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member, ULONG* memberType,
                   ULONG64* memberSize, int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (!match || !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                continue;
            }
            ULONG type = 0;
            ULONG64 size = 0;
            SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &type);
            SymGetTypeInfo(symHandle, modBase, type, TI_GET_LENGTH, &size);
            if (memberType != nullptr) *memberType = type;
            if (memberSize != nullptr) *memberSize = size;
            return static_cast<long>(offset);
        }
        if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberInfo(symHandle, modBase, baseType, member, memberType, memberSize, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

// The type a pointer type points to (0 when the type is no pointer).
ULONG PdbPointee(HANDLE symHandle, DWORD64 modBase, ULONG pointerType) {
    DWORD tag = 0;
    ULONG pointee = 0;
    if (SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_SYMTAG, &tag) && tag == 14 /* SymTagPointerType */ &&
        SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_TYPEID, &pointee)) {
        return pointee;
    }
    return 0;
}

// The offset of base class `baseName` (direct or indirect) within a type; -1 when it is none.
long PdbBaseOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName, int depth) {
    DWORD count = 0;
    if (depth > 8 || !SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        ULONG baseType = 0;
        DWORD baseOffset = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != kSymTagBaseClass ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
            continue;
        }
        WCHAR* name = nullptr;
        bool match = false;
        if (SymGetTypeInfo(symHandle, modBase, baseType, TI_GET_SYMNAME, &name) && name != nullptr) {
            match = std::wcscmp(name, baseName) == 0;
            LocalFree(name);
        }
        if (match) {
            return static_cast<long>(baseOffset);
        }
        const long inner = PdbBaseOffset(symHandle, modBase, baseType, baseName, depth + 1);
        if (inner >= 0) {
            return static_cast<long>(baseOffset) + inner;
        }
    }
    return -1;
}

// The vtable slot of a virtual member function of a type (its first declaration); -1 when absent.
long PdbVirtualSlot(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* function) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != 5 /* SymTagFunction */) {
            continue;
        }
        WCHAR* name = nullptr;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || name == nullptr) {
            continue;
        }
        const bool match = std::wcscmp(name, function) == 0;
        LocalFree(name);
        DWORD offset = 0;
        if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_VIRTUALBASEOFFSET, &offset)) {
            return static_cast<long>(offset / sizeof(void*));
        }
    }
    return -1;
}

// A global's address from the PDB (the name with or without a namespace in front); 0 when absent.
DWORD64 PdbGlobalAddress(HANDLE symHandle, DWORD64 modBase, const char* name, ULONG* typeIndex = nullptr) {
    PdbGlobalSearch search = {name, 0};
    const std::string mask = std::string("*") + name;
    SymEnumSymbols(symHandle, modBase, mask.c_str(), FindPdbGlobal, &search);
    if (typeIndex != nullptr) {
        *typeIndex = search.typeIndex;
    }
    return search.address;
}

void InstallLoginEnumHook();

void ResolveGameState() {
    if (g_GameState.resolved) {
        return;
    }
    g_GameState.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F4F));
    if (!SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        return;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(exe, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
    const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)), info.SizeOfImage,
                                         nullptr, 0);
    GameStateAccess& gs = g_GameState;
    if (base != 0) {
        PdbGlobalSearch manager = {"g_GFScriptManager", 0};
        SymEnumSymbols(symHandle, base, "*g_GFScriptManager", FindPdbGlobal, &manager);
        ULONG listType = 0;
        ULONG64 listSize = 0;
        const long listOffset =
            manager.address != 0
                ? PdbMemberInfo(symHandle, base, manager.typeIndex, L"m_Sequences", &listType, &listSize, 0)
                : -1;
        std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (listOffset >= 0 && listSize >= 8 && SymGetTypeFromName(symHandle, base, "GFScriptSequence", sym)) {
            gs.scriptManager = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(manager.address));
            gs.sequencesOffset = listOffset + static_cast<long>(listSize) - 8;  // head, size
            gs.seqLetterbox = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Letterbox", 0);
            gs.seqSkippable = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Skippable", 0);
            gs.seqPlaying = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Playing", 0);
            gs.seqActive = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Active", 0);
        }
        PdbGlobalSearch room = {"s_LocationCurrentRoomEntry", 0};
        SymEnumSymbols(symHandle, base, "*s_LocationCurrentRoomEntry", FindPdbGlobal, &room);
        const ULONG entryType = room.address != 0 ? PdbPointee(symHandle, base, room.typeIndex) : 0;
        ULONG runtimePointer = 0;
        const long runtimeOffset =
            entryType != 0 ? PdbMemberInfo(symHandle, base, entryType, L"Runtime", &runtimePointer, nullptr, 0) : -1;
        const ULONG runtimeType = runtimeOffset >= 0 ? PdbPointee(symHandle, base, runtimePointer) : 0;
        if (runtimeType != 0) {
            gs.roomEntry = reinterpret_cast<void* const*>(static_cast<uintptr_t>(room.address));
            gs.roomRuntimeOffset = runtimeOffset;
            gs.cameraMovingOffset = PdbMemberOffset(symHandle, base, runtimeType, L"m_CameraMoving", 0);
        }
        PdbGlobalSearch typeSelect = {"s_TypeSelect", 0};
        SymEnumSymbols(symHandle, base, "*s_TypeSelect", FindPdbGlobal, &typeSelect);
        if (typeSelect.address != 0) {
            gs.typeSelect = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(typeSelect.address));
            gs.typeSelectAnimatingOffset = PdbMemberOffset(symHandle, base, typeSelect.typeIndex, L"m_Animating", 0);
        }
        PdbGlobalSearch playerBase = {"s_PlayerBaseID", 0};
        SymEnumSymbols(symHandle, base, "*s_PlayerBaseID", FindPdbGlobal, &playerBase);
        gs.playerBase = reinterpret_cast<const unsigned int*>(static_cast<uintptr_t>(playerBase.address));
        PdbGlobalSearch shift = {"WidescreenHUDShiftPixelsFor", 0};
        SymEnumSymbols(symHandle, base, "*WidescreenHUDShiftPixelsFor*", FindPdbGlobal, &shift);
        gs.hudShift = shift.address != 0;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "CUIFastTable", sym)) {
            ULONG64 vectorSize = 0;
            const long rows = PdbMemberInfo(symHandle, base, sym->TypeIndex, L"m_Rows", nullptr, &vectorSize, 0);
            if (rows >= 0 && vectorSize >= 12) {
                gs.tableRowsOffset = rows + static_cast<long>(vectorSize) - 12;  // first, last, end
            }
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "UIFastTableRow", sym)) {
            SymGetTypeInfo(symHandle, base, sym->TypeIndex, TI_GET_LENGTH, &gs.rowSize);
            gs.rowSelectableOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Selectable", 0);
        }
        gs.nnScreenUp = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_NNScreenUp")));
        gs.cursorDrawFlag = reinterpret_cast<const unsigned char*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_MouseCursorDrawFlag")));
        gs.serverTickPauseDepth = reinterpret_cast<const int*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_ServerTickPauseDepth")));
        gs.locationInTransition = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_LocationInTransition")));
        gs.playerShipWatched = reinterpret_cast<const uint8_t* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_PlayerShipWatcher")));
        gs.fadeAnimating = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_FadeAnimating")));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "IObjRW", sym)) {
            gs.watchableInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"CWatchable", 0);
            gs.inspectInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"IObjInspect", 0);
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "IObjInspect", sym)) {
            gs.getTargetSlot = PdbVirtualSlot(symHandle, base, sym->TypeIndex, L"GetTarget");
            gs.getThrottleSlot = PdbVirtualSlot(symHandle, base, sym->TypeIndex, L"GetThrottle");
        }
        gs.commandFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_HUDCmdMode1Filter")));
        gs.keyFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_KeyFocus")));
        ULONG loginType = 0;
        gs.loginMgr = reinterpret_cast<uint8_t*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_LoginMgr", &loginType)));
        if (gs.loginMgr != nullptr) {
            gs.loginClientBase = PdbBaseOffset(symHandle, base, loginType, L"CDPClient", 0);
        }
        SymUnloadModule64(symHandle, base);
    }
    SymCleanup(symHandle);
    const bool hudPick = gs.nnScreenUp != nullptr && gs.cursorDrawFlag != nullptr &&
                         gs.serverTickPauseDepth != nullptr && gs.locationInTransition != nullptr &&
                         gs.playerShipWatched != nullptr && gs.playerBase != nullptr;
    if (!hudPick) {
        gs.nnScreenUp = nullptr;
    }
    if (g_ProbeRole == "client") {
        InstallLoginEnumHook();
    }
    const bool scripts = gs.scriptManager != nullptr && gs.seqLetterbox >= 0 && gs.seqSkippable >= 0 &&
                         gs.seqPlaying >= 0 && gs.seqActive >= 0;
    if (!scripts) {
        gs.scriptManager = nullptr;
    }
    if (gs.cameraMovingOffset < 0) {
        gs.roomEntry = nullptr;
    }
    if (gs.typeSelectAnimatingOffset < 0) {
        gs.typeSelect = nullptr;
    }
    char msg[480];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"game_state_access\",\"source\":\"pdb\",\"script_sequences\":%s,\"room_camera\":%s,"
                  "\"main_menu\":%s,\"player_base\":%s,\"table_rows\":%s,\"hud_shift\":%s,\"hud_pick\":%s,"
                  "\"ship_position\":%s,\"target_slot\":%ld,\"login_mgr\":%s,\"fade\":%s",
                  scripts ? "true" : "false", gs.roomEntry != nullptr ? "true" : "false",
                  gs.typeSelect != nullptr ? "true" : "false", gs.playerBase != nullptr ? "true" : "false",
                  (gs.tableRowsOffset >= 0 && gs.rowSize > 0 && gs.rowSelectableOffset >= 0) ? "true" : "false",
                  gs.hudShift ? "true" : "false", hudPick ? "true" : "false",
                  (gs.playerShipWatched != nullptr && gs.watchableInObjRW >= 0 && gs.inspectInObjRW >= 0) ? "true"
                                                                                                         : "false",
                  gs.getTargetSlot, (gs.loginMgr != nullptr && gs.loginClientBase >= 0) ? "true" : "false",
                  gs.fadeAnimating != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// The HUD's pick state, the rule of HUDIsMousePickBlocked: blocked while a NeuroNet screen is up,
// the cursor is hidden (the cinematic camera modes), the local server tick is paused, a room
// transition runs, or the player is in space without a ship object (after the launch until the
// ship is created); free on a base. Unknown without the PDB symbols.
enum class HudPick { Unknown, Free, Blocked };

HudPick ReadHudPick(const char*& reason) {
    const GameStateAccess& gs = g_GameState;
    reason = "";
    if (gs.nnScreenUp == nullptr) {
        return HudPick::Unknown;
    }
    __try {
        if (*gs.nnScreenUp) {
            reason = "neuronet_screen";
        } else if (*gs.cursorDrawFlag == 0) {
            reason = "cursor_hidden";
        } else if (*gs.serverTickPauseDepth > 0) {
            reason = "server_tick_paused";
        } else if (*gs.locationInTransition) {
            reason = "location_transition";
        } else if ((*gs.playerBase & 0x3fffffffu) != 0) {
            return HudPick::Free;
        } else if (*gs.playerShipWatched == nullptr) {
            reason = "no_player_ship";
        } else {
            return HudPick::Free;
        }
        return HudPick::Blocked;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return HudPick::Unknown;
    }
}

// The player's ship position on a client, through the ship object's IObjInspect::GetPosition
// (the first virtual function; thiscall, returns a reference). False without a ship.
bool ReadClientShipPosition(float pos[3]) {
    const GameStateAccess& gs = g_GameState;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0) {
        return false;
    }
    using FnGetPosition = const float*(__fastcall*)(const void* self, void* unused);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getPosition = (*reinterpret_cast<FnGetPosition const* const*>(inspect))[0];
        const float* position = getPosition(inspect, nullptr);
        if (position == nullptr) {
            return false;
        }
        std::memcpy(pos, position, 3 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether the player's ship on a client has a target (IObjInspect::GetTarget); false without a
// ship or without the slot.
// The throttle of the player's ship on a client (IObjInspect::GetThrottle); false without a ship
// or without the slot. s_PlayerThrottle is only the last value the throttle keys or the wheel set.
bool ReadClientShipThrottle(float& throttle) {
    const GameStateAccess& gs = g_GameState;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0 ||
        gs.getThrottleSlot < 0) {
        return false;
    }
    using FnGetThrottle = int(__fastcall*)(const void* self, void* unused, float* out);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getThrottle = (*reinterpret_cast<FnGetThrottle const* const*>(inspect))[gs.getThrottleSlot];
        float value = 0.0f;
        getThrottle(inspect, nullptr, &value);
        throttle = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadClientShipTarget(bool& hasTarget) {
    const GameStateAccess& gs = g_GameState;
    hasTarget = false;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0 || gs.getTargetSlot < 0) {
        return false;
    }
    using FnGetTarget = int(__fastcall*)(const void* self, void* unused, void** outTarget);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getTarget = (*reinterpret_cast<FnGetTarget const* const*>(inspect))[gs.getTargetSlot];
        void* target = nullptr;
        getTarget(inspect, nullptr, &target);
        hasTarget = target != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The answers to the client's host enumeration. g_LoginMgr is a static object of freelancer.exe:
// its CDPClient base creates and initializes its IDirectPlay8Client before the probe is loaded, so
// its message handler is not the probe's (HookDpnMessageHandler sees only the connection of
// RemoteServer.dll). The probe replaces OnAddHost (slot 3 of IDPMsgHandler) in the vtable of
// g_LoginMgr's CDPClient base instead; DALib's CDPClient::DispatchMsgs calls it on the game
// thread for each answer it has queued (IPv4 senders with a session name). Each call is logged
// as `dplay_message` (kind enum_hosts_response, the sender's address) and counted under
// `dplay.enum_hosts_response`.
constexpr size_t kOnAddHostSlot = 3;
using FnOnAddHost = void(__fastcall*)(void* self, void* unused, void* response);
FnOnAddHost g_RealOnAddHost = nullptr;

void __fastcall HookOnAddHost(void* self, void* unused, void* response) {
    // DPNMSG_ENUM_HOSTS_RESPONSE: dwSize, pAddressSender, ...
    void* sender = nullptr;
    if (response != nullptr) {
        ReadDwordsGuarded(static_cast<const uint8_t*>(response) + 4, reinterpret_cast<unsigned int*>(&sender), 1);
    }
    WriteLogLine("\"event\":\"dplay_message\",\"kind\":\"enum_hosts_response\",\"sender\":\"" +
                 JsonEscape(DirectPlayAddressUrl(sender)) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("dplay.enum_hosts_response");
    g_RealOnAddHost(self, unused, response);
}

void InstallLoginEnumHook() {
    const GameStateAccess& gs = g_GameState;
    if (gs.loginMgr == nullptr || gs.loginClientBase < 0 || g_RealOnAddHost != nullptr) {
        return;
    }
    ReplaceVtableSlot(gs.loginMgr + gs.loginClientBase, kOnAddHostSlot, reinterpret_cast<void*>(&HookOnAddHost),
                      reinterpret_cast<void**>(&g_RealOnAddHost));
    WriteLogLine(std::string("\"event\":\"login_enum_hook\",\"ok\":") +
                 (g_RealOnAddHost != nullptr ? "true" : "false"));
}

// What plays on the client: letterboxed script sequences (and the first of them that Escape
// skips now), a room camera move, the main menu's animation, the full-screen fade.
struct AnimationState {
    bool known = false;
    int letterboxed = 0;
    const void* skippable = nullptr;
    bool cameraMoving = false;
    bool menuAnimating = false;
    bool fading = false;
};

bool ReadAnimationState(AnimationState& out) {
    const GameStateAccess& gs = g_GameState;
    out = AnimationState();
    __try {
        if (gs.scriptManager != nullptr) {
            const uint8_t* head = *reinterpret_cast<const uint8_t* const*>(gs.scriptManager + gs.sequencesOffset);
            const size_t size = *reinterpret_cast<const size_t*>(gs.scriptManager + gs.sequencesOffset + 4);
            const uint8_t* node = head != nullptr ? *reinterpret_cast<const uint8_t* const*>(head) : nullptr;
            for (size_t i = 0; i < size && i < 64 && node != nullptr && node != head; ++i) {
                const uint8_t* sequence = *reinterpret_cast<const uint8_t* const*>(node + 8);
                if (sequence != nullptr && sequence[gs.seqLetterbox] != 0 && sequence[gs.seqActive] != 0) {
                    ++out.letterboxed;
                    if (out.skippable == nullptr && sequence[gs.seqPlaying] != 0 && sequence[gs.seqSkippable] != 0) {
                        out.skippable = sequence;
                    }
                }
                node = *reinterpret_cast<const uint8_t* const*>(node);
            }
        }
        if (gs.roomEntry != nullptr && *gs.roomEntry != nullptr) {
            const uint8_t* runtime =
                *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(*gs.roomEntry) + gs.roomRuntimeOffset);
            out.cameraMoving = runtime != nullptr && runtime[gs.cameraMovingOffset] != 0;
        }
        out.menuAnimating = gs.typeSelect != nullptr && gs.typeSelect[gs.typeSelectAnimatingOffset] != 0;
        out.fading = gs.fadeAnimating != nullptr && *gs.fadeAnimating;
        out.known = gs.scriptManager != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The entry rows of a CUIFastTable (rows below the header with Selectable set); -1 when unreadable.
int ReadTableEntryRows(const void* table) {
    const GameStateAccess& gs = g_GameState;
    if (table == nullptr || gs.tableRowsOffset < 0 || gs.rowSize == 0 || gs.rowSelectableOffset < 0) {
        return -1;
    }
    __try {
        const auto* rows = static_cast<const uint8_t*>(table) + gs.tableRowsOffset;
        const uint8_t* first = *reinterpret_cast<const uint8_t* const*>(rows);
        const uint8_t* last = *reinterpret_cast<const uint8_t* const*>(rows + 4);
        if (first == nullptr || last < first) {
            return 0;
        }
        const size_t count = (std::min)(static_cast<size_t>((last - first) / gs.rowSize), static_cast<size_t>(4096));
        int entries = 0;
        for (size_t i = 1; i < count; ++i) {
            entries += first[i * gs.rowSize + gs.rowSelectableOffset] != 0 ? 1 : 0;
        }
        return entries;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool ReadClientBase(unsigned int& baseId) {
    if (g_GameState.playerBase == nullptr) {
        return false;
    }
    __try {
        baseId = *g_GameState.playerBase;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool RttiHasBase(const void* object, const char* decoratedName);
std::string Win3DNameOf(const void* object);
void* Win3DParentOf(const void* object);

// The widescreen shift of a registry object in pixels, the rule of WidescreenHUDShiftPixelsFor
// (Space/HUD/WidescreenHUDShiftScope.cpp): on a surface wider than 4:3 the corner windows are
// drawn and picked half the spare width to the side: HUD_Status and the NeuroNet buttons
// (CNNMainButton) to the right, HUD_Target, HUD_ContactList and the comm window
// (CHUD_Receiver) to the left, the main menu column (CTypeSelect) to the left with its "Version"
// caption to the right; the centred children (SpecialModeText, SpecialModeTextCancel,
// ScaledBackground) keep their place. A NeuroNet button flying to an open panel loses its shift
// on the way, and its panel, once open, has none.
// The share of a NeuroNet object (root is the CNNMainButton): an object in the open button's
// chain loses the shift as the button flies to its panel (none once the move ends), one in the
// closing button's chain gains it back; the rest has the full shift. Without the PDB offsets the
// full shift.
double NeuroNetShare(const void* root, const void* object) {
    if (g_Win3D.nnMainOpenOffset < 0 || g_Win3D.nnMainClosingOffset < 0) {
        return 1.0;
    }
    const auto* main = static_cast<const uint8_t*>(root);
    unsigned int buttons[2] = {};
    if (!ReadDwordsGuarded(main + g_Win3D.nnMainOpenOffset, &buttons[0], 1) ||
        !ReadDwordsGuarded(main + g_Win3D.nnMainClosingOffset, &buttons[1], 1)) {
        return 1.0;
    }
    bool active = false;
    double progress = 1.0;
    if (g_Win3D.nnMainMoverActiveOffset >= 0) {
        active = main[g_Win3D.nnMainMoverActiveOffset] != 0;
        const float elapsed = *reinterpret_cast<const float*>(main + g_Win3D.nnMainMoverElapsedOffset);
        const float duration = *reinterpret_cast<const float*>(main + g_Win3D.nnMainMoverDurationOffset);
        progress = active && duration > 0.0f ? elapsed / duration : 1.0;
    }
    auto chainContains = [&](unsigned int wanted) {
        if (wanted == 0) {
            return false;
        }
        for (const void* walk = object; walk != nullptr && walk != root; walk = Win3DParentOf(walk)) {
            if (reinterpret_cast<uintptr_t>(walk) == wanted) {
                return true;
            }
        }
        return false;
    };
    if (chainContains(buttons[0])) {
        return active ? 1.0 - progress : 0.0;
    }
    if (chainContains(buttons[1])) {
        return active ? progress : 0.0;
    }
    return 1.0;
}

int HudShiftPixels(const void* object) {
    if (!g_GameState.hudShift || object == nullptr || g_ClientHeight <= 0 ||
        g_ClientWidth * 3 <= g_ClientHeight * 4) {
        return 0;
    }
    const void* root = object;
    bool version = false;
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        const std::string name = Win3DNameOf(walk);
        if (name == "SpecialModeText" || name == "SpecialModeTextCancel" || name == "ScaledBackground") {
            return 0;
        }
        version = version || name == "Version";
        root = walk;
    }
    const std::string rootName = Win3DNameOf(root);
    double share = 0.0;
    if (rootName == "HUD_Status") {
        share = 1.0;
    } else if (RttiHasBase(root, ".?AVCNNMainButton@@")) {
        share = NeuroNetShare(root, object);
    } else if (rootName == "HUD_Target" || rootName == "HUD_ContactList" ||
               RttiHasBase(root, ".?AVCHUD_Receiver@@")) {
        share = -1;
    } else if (RttiHasBase(root, ".?AVCTypeSelect@@")) {
        share = version ? 1 : -1;
    }
    const double equivalent = g_ClientHeight * 4.0 / 3.0;
    const double spare = std::floor((g_ClientWidth - equivalent) * 0.5);
    return spare >= 1.0 ? static_cast<int>(std::floor(share * spare + 0.5)) : 0;
}

// The animation state of the current frame (TickClientState).
AnimationState g_Animation;
// The last frame on which something of g_Animation played. One animation can follow another
// within a few frames (the main menu's slide starts after the boot fade-in has ended), so
// `animation = none` asks for kAnimationQuietFrames frames without one.
int g_AnimationBusyFrame = 0;
constexpr int kAnimationQuietFrames = 15;

bool AnimationBusy(const AnimationState& a) {
    return a.letterboxed > 0 || a.cameraMoving || a.menuAnimating || a.fading;
}
void InjectSingleKey(int vk, bool down);

// Escape for a skippable sequence (skip_animations): one press, released two frames later; a
// sequence still playing kSkipRepeatFrames later gets another, at most kSkipMaxPresses.
constexpr int kSkipRepeatFrames = 30;
constexpr int kSkipMaxPresses = 3;
const void* g_SkipTarget = nullptr;
int g_SkipPresses = 0;
int g_RoomSkipPresses = 0;
int g_SkipPressFrame = 0;
bool g_SkipKeyDown = false;
bool g_ClientBaseKnown = false;
unsigned int g_ClientBase = 0;
bool g_ClientLaunched = false;
// The player had a ship in space since the last base change (a single-player run that starts in
// space docks without a launch before).
bool g_ClientShipSeen = false;
// The HUD's pick state of the current frame (ReadHudPick); a change is logged as `hud_pick`.
HudPick g_HudPick = HudPick::Unknown;
// The game drops a HUD command on the frame the HUD takes input again (CHUD_Maneuvers::OnEvent
// while the pick is blocked, as after the launch cinematic): a key step waits until the pick has
// been free for this many frames.
constexpr int kHudSettleFrames = 30;
const char* g_HudPickReason = "";
int g_HudPickSinceFrame = 0;

// Once per frame on the client: the HUD's pick state, animation events (animation_started / animation_ended when the
// first letterboxed sequence starts and the last one ends), the skip, and in a multiplayer
// client, and in single player without trace, the player's moves from s_PlayerBaseID
// (entered_base, launched, docked).
void TickClientState() {
    if (g_ProbeRole == "server") {
        return;
    }
    ResolveGameState();
    const char* reason = "";
    const HudPick pick = ReadHudPick(reason);
    if (pick != g_HudPick || std::strcmp(reason, g_HudPickReason) != 0) {
        WriteLogLine(std::string("\"event\":\"hud_pick\",\"state\":\"") +
                     (pick == HudPick::Free ? "free" : pick == HudPick::Blocked ? "blocked" : "unknown") +
                     "\",\"reason\":\"" + reason + "\",\"frames_before\":" +
                     std::to_string(g_TotalFrames - g_HudPickSinceFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudPick = pick;
        g_HudPickReason = reason;
        g_HudPickSinceFrame = g_TotalFrames;
    }
    const AnimationState before = g_Animation;
    AnimationState now;
    if (ReadAnimationState(now)) {
        g_Animation = now;
    }
    if (AnimationBusy(g_Animation)) {
        g_AnimationBusyFrame = g_TotalFrames;
    }
    if (AnimationBusy(g_Animation) != AnimationBusy(before)) {
        WriteLogLine(std::string("\"event\":\"animation_busy\",\"busy\":") +
                     (AnimationBusy(g_Animation) ? "true" : "false") + ",\"letterboxed\":" +
                     std::to_string(g_Animation.letterboxed) + ",\"camera_moving\":" +
                     (g_Animation.cameraMoving ? "true" : "false") + ",\"menu\":" +
                     (g_Animation.menuAnimating ? "true" : "false") + ",\"fading\":" +
                     (g_Animation.fading ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (g_Animation.known && (before.letterboxed > 0) != (g_Animation.letterboxed > 0)) {
        const char* name = g_Animation.letterboxed > 0 ? "animation_started" : "animation_ended";
        WriteGameEvent(std::string("\"event\":\"") + name + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(name);
    }
    if (g_SkipKeyDown && g_TotalFrames - g_SkipPressFrame >= 2) {
        InjectSingleKey(VK_ESCAPE, false);
        g_SkipKeyDown = false;
    }
    if (g_Config.skipAnimations && g_Animation.skippable != nullptr && !g_SkipKeyDown) {
        if (g_Animation.skippable != g_SkipTarget) {
            g_SkipTarget = g_Animation.skippable;
            g_SkipPresses = 0;
        }
        if (g_SkipPresses < kSkipMaxPresses &&
            (g_SkipPresses == 0 || g_TotalFrames - g_SkipPressFrame >= kSkipRepeatFrames)) {
            ++g_SkipPresses;
            g_SkipPressFrame = g_TotalFrames;
            g_SkipKeyDown = true;
            InjectSingleKey(VK_ESCAPE, true);
            WriteGameEvent("\"event\":\"animation_skip\",\"kind\":\"letterbox\",\"press\":" +
                           std::to_string(g_SkipPresses) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("animation_skip");
        }
    }
    // The room camera of a base (a move between rooms): Escape (USER_CANCEL) ends the move at once
    // (RoomControl.cpp). One press when a move starts, again after kSkipRepeatFrames while it runs.
    if (g_Config.skipAnimations && g_Animation.cameraMoving && g_Animation.skippable == nullptr &&
        !g_SkipKeyDown) {
        if (!before.cameraMoving) {
            g_RoomSkipPresses = 0;
        }
        if (g_RoomSkipPresses < kSkipMaxPresses &&
            (g_RoomSkipPresses == 0 || g_TotalFrames - g_SkipPressFrame >= kSkipRepeatFrames)) {
            ++g_RoomSkipPresses;
            g_SkipPressFrame = g_TotalFrames;
            g_SkipKeyDown = true;
            InjectSingleKey(VK_ESCAPE, true);
            WriteGameEvent("\"event\":\"animation_skip\",\"kind\":\"room_camera\",\"press\":" +
                           std::to_string(g_RoomSkipPresses) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("animation_skip");
        }
    }
    // Single player with trace = true has these events from the trace (NotePlayerChange).
    if (g_ProbeRole != "client" && g_Config.trace) {
        return;
    }
    unsigned int base = 0;
    if (!ReadClientBase(base)) {
        return;
    }
    if (base == 0 && !g_ClientShipSeen) {
        float pos[3];
        g_ClientShipSeen = ReadClientShipPosition(pos);
    }
    if (g_ClientBaseKnown && base == g_ClientBase) {
        return;
    }
    const char* change = nullptr;
    if (base != 0 && (!g_ClientBaseKnown || g_ClientBase == 0)) {
        change = g_ClientLaunched || g_ClientShipSeen ? "docked" : "entered_base";
        g_ClientShipSeen = false;
    } else if (base == 0 && g_ClientBaseKnown && g_ClientBase != 0) {
        change = "launched";
        g_ClientLaunched = true;
    }
    g_ClientBaseKnown = true;
    g_ClientBase = base;
    WriteTraceLine("\"event\":\"client_base\",\"base\":" + std::to_string(base));
    if (change != nullptr) {
        WriteLogLine(std::string("\"event\":\"") + change + "\",\"base\":" + std::to_string(base) +
                     ",\"side\":\"client\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(change);
    }
}

// The MSVC x86 RTTI of a polymorphic object: vftable[-1] is the complete object locator
// (+0x0c type descriptor, +0x10 class hierarchy descriptor); a type descriptor's decorated name
// is at +8 (".?AVCNNButtonControl@@"). Copies the undecorated class name and tells whether
// requiredBase is among the bases; false on unreadable memory.
bool ReadRttiClassName(const void* object, char* out, size_t outSize, const char* requiredBase,
                       bool* hasBase) {
    out[0] = '\0';
    *hasBase = false;
    __try {
        const auto* vtable = *reinterpret_cast<const uintptr_t* const*>(object);
        const auto* locator = reinterpret_cast<const uint32_t*>(vtable[-1]);
        const char* name = reinterpret_cast<const char*>(static_cast<uintptr_t>(locator[3]) + 8);
        if (std::strncmp(name, ".?AV", 4) == 0 || std::strncmp(name, ".?AU", 4) == 0) {
            name += 4;
        }
        size_t n = 0;
        while (name[n] != '\0' && !(name[n] == '@' && name[n + 1] == '@') && n + 1 < outSize) {
            out[n] = name[n];
            ++n;
        }
        out[n] = '\0';
        const auto* hierarchy = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(locator[4]));
        const uint32_t count = hierarchy[2];
        const auto* bases = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hierarchy[3]));
        for (uint32_t i = 0; i < count && i < 64; ++i) {
            const auto* descriptor = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(bases[i]));
            const char* baseName = reinterpret_cast<const char*>(static_cast<uintptr_t>(descriptor[0]) + 8);
            if (std::strcmp(baseName, requiredBase) == 0) {
                *hasBase = true;
                break;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

// True when the object's class is `base` (an RTTI type name such as ".?AVCTextWin@@") or derives
// from it.
bool RttiHasBase(const void* object, const char* base) {
    char className[128];
    bool hasBase = false;
    return ReadRttiClassName(object, className, sizeof(className), base, &hasBase) && hasBase;
}

struct ControlInfo {
    void* object = nullptr;
    std::string name;
    std::string className;
    std::string parentName;
    std::vector<std::string> ancestors;
    bool isWinControl = false;
    long long userData = 0;
    int minX = 0, minY = 0, maxX = 0, maxY = 0;
    int hits = 0;
    bool described = false;
};

std::string Win3DNameOf(const void* object) {
    if (object == nullptr) {
        return std::string();
    }
    const char* name = static_cast<const char*>(object) + g_Win3D.nameOffset;
    size_t n = 0;
    while (n < 32 && name[n] != '\0') {
        ++n;
    }
    return std::string(name, n);
}

void* Win3DParentOf(const void* object) {
    return *reinterpret_cast<void* const*>(static_cast<const char*>(object) + g_Win3D.parentOffset);
}

void UpdateClientDimensionsFromWindow();
void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent);

// One sweep of the virtual mouse: the points and what the hover was at each. With `stopObject`
// set the sweep ends at the first point whose hover is that object, with `stopAt` at the first
// point whose hover matches that step's selector; `found` is that point (the mouse stays there).
struct HoverSweep {
    std::vector<std::pair<int, int>> points;
    size_t next = 0;
    bool readPending = false;
    std::vector<ControlInfo> controls;
    std::unordered_map<void*, size_t> index;
    const ProbeStep* stopAt = nullptr;
    void* stopObject = nullptr;
    bool found = false;
    int foundX = 0;
    int foundY = 0;
    size_t foundControl = 0;
};
HoverSweep g_Sweep;

// The step's region in client pixels.
struct PixelRect {
    int x0, y0, x1, y1;
};

PixelRect StepRegionPixels(const ProbeStep& step) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    return {static_cast<int>(step.region[0] * w), static_cast<int>(step.region[1] * h),
            static_cast<int>(step.region[2] * w), static_cast<int>(step.region[3] * h)};
}

// Starts a sweep over the points of a grid with the given spacing whose first point lies half a
// spacing inside the step's region, limited to `area`. False when the hover cannot be read in
// this build.
bool StartHoverSweepGrid(const ProbeStep& step, int spacing, const PixelRect& area) {
    ResolveGameCursor();
    ResolveWin3DAccess();
    g_Sweep = HoverSweep();
    if (!g_Win3D.ok) {
        return false;
    }
    const PixelRect region = StepRegionPixels(step);
    const int x0 = (std::max)(area.x0, region.x0);
    const int y0 = (std::max)(area.y0, region.y0);
    const int x1 = (std::min)(area.x1, region.x1);
    const int y1 = (std::min)(area.y1, region.y1);
    for (int y = region.y0 + spacing / 2; y < y1; y += spacing) {
        if (y < y0) {
            continue;
        }
        for (int x = region.x0 + spacing / 2; x < x1; x += spacing) {
            if (x >= x0) {
                g_Sweep.points.emplace_back(x, y);
            }
        }
    }
    return true;
}

// Starts a sweep over the step's region (normalized; default the whole client area) at the
// step's grid spacing.
bool StartHoverSweep(const ProbeStep& step) {
    return StartHoverSweepGrid(step, step.grid, StepRegionPixels(step));
}

// Fills in name, class, user data, parent and ancestors of a hovered object (once).
void DescribeControl(ControlInfo& info) {
    if (info.described) {
        return;
    }
    info.described = true;
    info.name = Win3DNameOf(info.object);
    char className[128];
    bool isWinControl = false;
    ReadRttiClassName(info.object, className, sizeof(className), ".?AVCWinControl@@", &isWinControl);
    info.className = className;
    info.isWinControl = isWinControl;
    if (isWinControl && g_Win3D.userDataOffset >= 0) {
        info.userData =
            *reinterpret_cast<const int*>(static_cast<const char*>(info.object) + g_Win3D.userDataOffset);
    }
    void* parent = Win3DParentOf(info.object);
    info.parentName = Win3DNameOf(parent);
    for (int depth = 0; parent != nullptr && depth < 16; ++depth) {
        info.ancestors.push_back(Win3DNameOf(parent));
        parent = Win3DParentOf(parent);
    }
}

bool ControlMatches(const ControlInfo& info, const ProbeStep& step);

// One frame of the sweep: records the hover of the last point and moves to the next one.
// True when every point has been read, or when the sweep has found its object.
bool AdvanceHoverSweep() {
    if (g_Sweep.readPending) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next - 1];
        void* hovered = *g_Win3D.hover;
        if (hovered != nullptr) {
            auto it = g_Sweep.index.find(hovered);
            if (it == g_Sweep.index.end()) {
                it = g_Sweep.index.emplace(hovered, g_Sweep.controls.size()).first;
                ControlInfo info;
                info.object = hovered;
                info.minX = info.maxX = p.first;
                info.minY = info.maxY = p.second;
                g_Sweep.controls.push_back(info);
            }
            ControlInfo& info = g_Sweep.controls[it->second];
            info.minX = (std::min)(info.minX, p.first);
            info.maxX = (std::max)(info.maxX, p.first);
            info.minY = (std::min)(info.minY, p.second);
            info.maxY = (std::max)(info.maxY, p.second);
            ++info.hits;
            bool found = g_Sweep.stopObject != nullptr && hovered == g_Sweep.stopObject;
            if (!found && g_Sweep.stopAt != nullptr) {
                DescribeControl(info);
                found = ControlMatches(info, *g_Sweep.stopAt);
            }
            if (found) {
                g_Sweep.found = true;
                g_Sweep.foundX = p.first;
                g_Sweep.foundY = p.second;
                g_Sweep.foundControl = it->second;
                g_Sweep.next = g_Sweep.points.size();
            }
        }
        g_Sweep.readPending = false;
    }
    if (g_Sweep.next < g_Sweep.points.size()) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next++];
        SetVirtualMousePosition(p.first, p.second, true);
        g_Sweep.readPending = true;
        return false;
    }
    // The names, classes and ancestors, read while the objects still exist.
    for (ControlInfo& info : g_Sweep.controls) {
        DescribeControl(info);
    }
    return true;
}

bool ControlMatches(const ControlInfo& info, const ProbeStep& step) {
    if (!step.controlName.empty() && _stricmp(info.name.c_str(), step.controlName.c_str()) != 0) {
        return false;
    }
    if (!step.controlClass.empty() && _stricmp(info.className.c_str(), step.controlClass.c_str()) != 0) {
        return false;
    }
    if (!step.controlParent.empty()) {
        bool found = false;
        for (const std::string& ancestor : info.ancestors) {
            if (_stricmp(ancestor.c_str(), step.controlParent.c_str()) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    if (step.hasControlData && (!info.isWinControl || info.userData != step.controlData)) {
        return false;
    }
    return true;
}

std::string ControlJson(const ControlInfo& info, int x, int y) {
    char buf[640];
    std::snprintf(buf, sizeof(buf),
                  "\"name\":\"%s\",\"class\":\"%s\",\"parent\":\"%s\",\"user_data\":%lld,"
                  "\"x\":%d,\"y\":%d,\"norm\":[%.4f,%.4f],\"rect\":[%d,%d,%d,%d],\"hits\":%d",
                  JsonEscape(info.name).c_str(), JsonEscape(info.className).c_str(),
                  JsonEscape(info.parentName).c_str(), info.isWinControl ? info.userData : -1LL, x, y,
                  static_cast<double>(x) / (std::max)(g_ClientWidth, 1),
                  static_cast<double>(y) / (std::max)(g_ClientHeight, 1), info.minX, info.minY,
                  info.maxX, info.maxY, info.hits);
    return buf;
}

// The objects a dump_controls sweep hit, each with the middle of its hit extent.
void DumpSweptControls(int stepOrder) {
    const std::vector<ControlInfo>& controls = g_Sweep.controls;
    char head[200];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"sweep\",\"ok\":%s,\"count\":%u,\"frame\":%d",
                  stepOrder, g_Win3D.ok ? "true" : "false", static_cast<unsigned>(controls.size()),
                  g_TotalFrames);
    WriteLogLine(head);
    for (const ControlInfo& info : controls) {
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(stepOrder) + "," +
                     ControlJson(info, (info.minX + info.maxX) / 2, (info.minY + info.maxY) / 2));
    }
}

// ---------------------------------------------------------------------------
// Direct lookup through the Win3D registry
// ---------------------------------------------------------------------------
//
// Win3D keeps every interface object in a registry list (s_Registry in Win3D.cpp: a count and a
// chain of nodes {prev +0, next +4, payload +8}, the payload being the CWin3D), which Win3DPick
// walks. The probe reads that list (data only; the addresses and member offsets come from
// freelancer.pdb), takes the objects that are active and visible with every ancestor visible
// (and pickable for a click), and projects each one's position (Placement.translation) to the
// screen with the interface camera g_Win3DSceneCamera. The cursor ray is the camera rotation
// times CSpaceCamera::ScreenToNearPlane's point, so a position p in camera axes lies under the
// screen point (ScreenCenterX + XScale * p.x / -p.z, ScreenCenterY + YScale * p.y / -p.z).

constexpr unsigned char kWin3DActive = 0x01;
constexpr unsigned char kWin3DVisible = 0x02;
constexpr unsigned char kWin3DPickable = 0x08;
constexpr long kTransformTranslation = 0x24;  // Transform: rotation (3 x 3 floats), translation
constexpr int kRegistryMaxObjects = 4096;

// The registry's objects in list order; false when the list cannot be read.
bool ReadRegistryObjects(void** out, int& count) {
    count = 0;
    __try {
        const auto* node = *reinterpret_cast<const uint8_t* const*>(g_Win3D.registry + 4);
        while (node != nullptr && count < kRegistryMaxObjects) {
            out[count++] = *reinterpret_cast<void* const*>(node + 8);
            node = *reinterpret_cast<const uint8_t* const*>(node + 4);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Win3DCameraView {
    float rotation[9];
    float centerX;
    float centerY;
    float xScale;
    float yScale;
};

bool ReadWin3DCamera(Win3DCameraView& view) {
    __try {
        std::memcpy(view.rotation, g_Win3D.camera + g_Win3D.camRotationOffset, sizeof(view.rotation));
        view.centerX = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterXOffset);
        view.centerY = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterYOffset);
        view.xScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camXScaleOffset);
        view.yScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camYScaleOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The screen point of an interface position; false behind the camera.
bool ProjectWin3DPoint(const Win3DCameraView& view, const float position[3], int& x, int& y) {
    double axes[3];
    for (int i = 0; i < 3; ++i) {
        axes[i] = static_cast<double>(view.rotation[i]) * position[0] +
                  static_cast<double>(view.rotation[3 + i]) * position[1] +
                  static_cast<double>(view.rotation[6 + i]) * position[2];
    }
    if (!(axes[2] < -1e-6)) {
        return false;
    }
    x = static_cast<int>(std::lround(view.centerX + view.xScale * axes[0] / -axes[2]));
    y = static_cast<int>(std::lround(view.centerY + view.yScale * axes[1] / -axes[2]));
    return true;
}

// A registry object: flags, shown (active, visible, every ancestor visible), screen point.
struct RegistryControl {
    ControlInfo info;
    unsigned char flags = 0;
    bool shown = false;
    bool onScreen = false;
    int x = 0;
    int y = 0;
};

// The registry's objects; false without registry access.
bool CollectRegistryControls(std::vector<RegistryControl>& out) {
    out.clear();
    if (!g_Win3D.registryOk) {
        return false;
    }
    static void* objects[kRegistryMaxObjects];
    int count = 0;
    if (!ReadRegistryObjects(objects, count)) {
        return false;
    }
    Win3DCameraView view = {};
    const bool haveView = ReadWin3DCamera(view);
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        if (objects[i] == nullptr) {
            continue;
        }
        RegistryControl rc;
        rc.info.object = objects[i];
        const auto* base = static_cast<const uint8_t*>(objects[i]);
        rc.flags = base[g_Win3D.flagsOffset];
        bool chainVisible = true;
        const void* walk = objects[i];
        for (int depth = 0; walk != nullptr && depth < 32; ++depth) {
            if ((static_cast<const uint8_t*>(walk)[g_Win3D.flagsOffset] & kWin3DVisible) == 0) {
                chainVisible = false;
                break;
            }
            walk = Win3DParentOf(walk);
        }
        rc.shown = (rc.flags & kWin3DActive) != 0 && chainVisible;
        if (rc.shown && haveView) {
            float position[3];
            std::memcpy(position, base + g_Win3D.placementOffset + kTransformTranslation, sizeof(position));
            DescribeControl(rc.info);
            if (g_Win3D.richRectOffset >= 0 && RttiHasBase(objects[i], ".?AVCBaseRichTextWin@@")) {
                float rect[4];
                std::memcpy(rect, base + g_Win3D.richRectOffset, sizeof(rect));
                position[0] += (rect[2] - rect[0]) / 2.0f;
                position[1] -= (rect[1] - rect[3]) / 2.0f;
            } else if (g_Win3D.nnTextWidthOffset >= 0 && g_Win3D.nnTextHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCNNTextControl@@")) {
                float offset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                position[0] += offset[0] + *reinterpret_cast<const float*>(base + g_Win3D.nnTextWidthOffset) / 2.0f;
                position[1] += offset[1] - *reinterpret_cast<const float*>(base + g_Win3D.nnTextHeightOffset) / 2.0f;
                position[2] += offset[2];
            } else if (g_Win3D.textWidthOffset >= 0 && g_Win3D.textHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCTextWin@@")) {
                position[0] += *reinterpret_cast<const float*>(base + g_Win3D.textWidthOffset) / 2.0f;
                position[1] -= *reinterpret_cast<const float*>(base + g_Win3D.textHeightOffset) / 2.0f;
            } else if (rc.info.isWinControl) {
                float offset[3];
                float hitOffset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                std::memcpy(hitOffset, base + g_Win3D.hitOffsetOffset, sizeof(hitOffset));
                for (int axis = 0; axis < 3; ++axis) {
                    position[axis] += offset[axis] + hitOffset[axis];
                }
            }
            rc.onScreen = ProjectWin3DPoint(view, position, rc.x, rc.y);
            rc.x += HudShiftPixels(objects[i]);
        }
        out.push_back(rc);
    }
    return true;
}

enum class RegistryFind { Found, Absent, Unavailable };

// The step's control in the registry: shown (and pickable for a click) and matching the selector.
// Of several, the first in registry order whose screen point lies within the step's region, else
// the first at most kRegionMargin pixels outside it, else the one nearest to the region's centre
// (a text button's point lies off its text while its width is not yet measured).
constexpr int kRegionMargin = 64;

RegistryFind FindRegistryControl(const ProbeStep& step, bool pickable, RegistryControl& found) {
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return RegistryFind::Unavailable;
    }
    const PixelRect region = StepRegionPixels(step);
    auto within = [&region](const RegistryControl& rc, int margin) {
        return rc.onScreen && rc.x >= region.x0 - margin && rc.x < region.x1 + margin && rc.y >= region.y0 - margin &&
               rc.y < region.y1 + margin;
    };
    auto distance = [&region](const RegistryControl& rc) {
        const double dx = rc.x - (region.x0 + region.x1) / 2.0;
        const double dy = rc.y - (region.y0 + region.y1) / 2.0;
        return dx * dx + dy * dy;
    };
    const RegistryControl* best = nullptr;
    int bestRank = 3;
    for (const RegistryControl& rc : controls) {
        if (!rc.shown || (pickable && (rc.flags & kWin3DPickable) == 0) || !ControlMatches(rc.info, step)) {
            continue;
        }
        // A table counts once it holds min_rows entries (a server list filled by the enumeration).
        if (step.minRows > 0 && ReadTableEntryRows(rc.info.object) < step.minRows) {
            continue;
        }
        const int rank = within(rc, 0) ? 0 : within(rc, kRegionMargin) ? 1 : 2;
        if (rank < bestRank || (rank == 2 && bestRank == 2 && distance(rc) < distance(*best))) {
            best = &rc;
            bestRank = rank;
            if (rank == 0) {
                break;
            }
        }
    }
    if (best == nullptr) {
        return RegistryFind::Absent;
    }
    found = *best;
    return RegistryFind::Found;
}

// The point the mouse goes to for a registry object: its screen point, or, when that lies outside
// the step's region (the middle of a whole table, of which the region picks one row), the
// region's centre.
void DirectClickPoint(const ProbeStep& step, const RegistryControl& rc, int& x, int& y) {
    const PixelRect region = StepRegionPixels(step);
    x = rc.x;
    y = rc.y;
    if (rc.onScreen && x >= region.x0 && x < region.x1 && y >= region.y0 && y < region.y1) {
        return;
    }
    x = (region.x0 + region.x1) / 2;
    y = (region.y0 + region.y1) / 2;
}

std::string ControlText(const void* object);

// dump_controls from the registry: every object with its flags, screen point and text. With a
// selector (control, control_class, control_parent, control_data) only the matching objects;
// the head has their number (`matched`) and the shown ones among them (`matched_shown`).
void DumpRegistryControls(const ProbeStep& step, const std::vector<RegistryControl>& controls) {
    Win3DCameraView view = {};
    ReadWin3DCamera(view);
    const bool selective = !step.controlName.empty() || !step.controlClass.empty() ||
                           !step.controlParent.empty() || step.hasControlData;
    int shown = 0;
    int matched = 0;
    int matchedShown = 0;
    std::vector<ControlInfo> infos;
    std::vector<const RegistryControl*> listed;
    for (const RegistryControl& rc : controls) {
        shown += rc.shown ? 1 : 0;
        ControlInfo info = rc.info;
        DescribeControl(info);
        if (selective && !ControlMatches(info, step)) {
            continue;
        }
        ++matched;
        matchedShown += rc.shown ? 1 : 0;
        infos.push_back(info);
        listed.push_back(&rc);
    }
    char head[480];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"registry\",\"ok\":true,\"count\":%d,"
                  "\"matched\":%d,\"matched_shown\":%d,"
                  "\"registry_objects\":%u,\"camera\":{\"center\":[%.1f,%.1f],\"scale\":[%.2f,%.2f],"
                  "\"rotation_diagonal\":[%.3f,%.3f,%.3f]},\"frame\":%d",
                  step.order, shown, matched, matchedShown, static_cast<unsigned>(controls.size()), view.centerX,
                  view.centerY, view.xScale, view.yScale, view.rotation[0], view.rotation[4], view.rotation[8],
                  g_TotalFrames);
    WriteLogLine(head);
    for (size_t i = 0; i < listed.size(); ++i) {
        const RegistryControl& rc = *listed[i];
        ControlInfo& info = infos[i];
        info.minX = info.maxX = rc.x;
        info.minY = info.maxY = rc.y;
        info.hits = 0;
        const std::string text = rc.info.object != nullptr ? ControlText(rc.info.object) : std::string();
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(step.order) + "," +
                     ControlJson(info, rc.x, rc.y) + ",\"flags\":" + std::to_string(rc.flags) +
                     ",\"shown\":" + (rc.shown ? "true" : "false") + ",\"on_screen\":" +
                     (rc.onScreen ? "true" : "false") + ",\"text\":\"" + JsonEscape(text) + "\"");
    }
}

// ---------------------------------------------------------------------------
// Open prompts
// ---------------------------------------------------------------------------
//
// The NeuroNet dialogs that wait for an answer (NN_Prompt, NN_Error, NN_Confirm,
// NN_NetworkOperation) and their texts: the texts of the shown controls below the dialog, a
// CNNTextControl's FontString text and the text nodes of a CRichTextWin's content list.
const char* const kPromptNames[] = {"NN_Prompt", "NN_Error", "NN_Confirm", "NN_NetworkOperation"};
constexpr size_t kPromptTextMaxChars = 400;

struct OpenPrompt {
    const void* object = nullptr;
    std::string name;
    std::string text;
};

// Whether size bytes at address lie in committed, readable memory (a check before a read of a
// pointer that may be stale, so that the fault log is not woken).
bool IsCommittedReadable(uintptr_t address, size_t size) {
    if (address < 0x10000) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return false;
    }
    const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return address + size <= end;
}

// Copies at most limit characters of a wide text into buffer (terminated); false when unreadable.
bool CopyWideTextGuarded(const wchar_t* text, wchar_t* buffer, size_t limit) {
    buffer[0] = L'\0';
    __try {
        size_t i = 0;
        for (; i < limit && text != nullptr && text[i] != L'\0'; ++i) {
            buffer[i] = text[i];
        }
        buffer[i] = L'\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buffer[0] = L'\0';
        return false;
    }
}

// At most maxChars characters of a wide text, as UTF-8; "" when unreadable.
std::string ReadWideTextGuarded(const wchar_t* text, size_t maxChars) {
    wchar_t buffer[kPromptTextMaxChars + 1] = {};
    if (!CopyWideTextGuarded(text, buffer, (std::min)(maxChars, kPromptTextMaxChars))) {
        return std::string();
    }
    return WideToUtf8(buffer);
}

// The characters of a game std::wstring. The probe is built with the game's
// _ITERATOR_DEBUG_LEVEL, so its own std::wstring has the same layout: a container proxy pointer
// when the level is above 0, then 8 inline characters or a pointer, the size and the capacity.
constexpr int kWstringProxyWords = static_cast<int>((sizeof(std::wstring) - 24) / sizeof(void*));

std::string ReadStdWstring(const uint8_t* str) {
    unsigned int words[7] = {};
    if (str == nullptr || !ReadDwordsGuarded(str, words, 6 + kWstringProxyWords)) {
        return std::string();
    }
    const unsigned int* body = words + kWstringProxyWords;
    const size_t size = body[4];
    const size_t capacity = body[5];
    const wchar_t* chars = capacity >= 8 ? reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(body[0]))
                                         : reinterpret_cast<const wchar_t*>(str + kWstringProxyWords * 4);
    return ReadWideTextGuarded(chars, (std::min)(size, kPromptTextMaxChars));
}

// The text of a control: a CNNTextControl's, or the text nodes of a CRichTextWin's content.
std::string ControlText(const void* object) {
    const auto* base = static_cast<const uint8_t*>(object);
    if (g_Win3D.nnTextFontStringOffset >= 0 && RttiHasBase(object, ".?AVCNNTextControl@@")) {
        unsigned int fontString = 0;
        unsigned int text = 0;
        // A contact row's name text shows the list's row label (CHUD_ContactList::m_RowLabels).
        const std::string name = Win3DNameOf(object);
        const void* list = Win3DParentOf(object);
        if (g_Win3D.contactRowLabelsKnown && name.rfind("ContactListNameText", 0) == 0 && list != nullptr &&
            RttiHasBase(list, ".?AVCHUD_ContactList@@")) {
            const int row = std::atoi(name.c_str() + 19);
            unsigned int label = 0;
            if (row >= 0 && row < 8 &&
                ReadDwordsGuarded(static_cast<const uint8_t*>(list) + g_Win3D.contactRowLabelsOffset + row * 4, &label, 1) &&
                IsCommittedReadable(label, 4) &&
                ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(label)), &text, 1) &&
                IsCommittedReadable(text, 2)) {
                return ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(text)),
                                           kPromptTextMaxChars);
            }
        }
        if (ReadDwordsGuarded(base + g_Win3D.nnTextFontStringOffset, &fontString, 1) && fontString != 0 &&
            ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(fontString)), &text, 1)) {
            return ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(text)),
                                       kPromptTextMaxChars);
        }
        return std::string();
    }
    if (g_Win3D.richContentOffset < 0 || !RttiHasBase(object, ".?AVCRichTextWin@@")) {
        return std::string();
    }
    std::string out;
    unsigned int head = 0;
    if (!ReadDwordsGuarded(base + g_Win3D.richContentOffset + 4, &head, 1) || head == 0) {
        return out;
    }
    // The cells from the sentinel's Next round to the sentinel.
    unsigned int at = 0;
    ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(head)), &at, 1);
    for (int i = 0; i < 256 && at != 0 && at != head; ++i) {
        unsigned int cell[3] = {};  // Next, Prev, Node
        if (!ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), cell, 3)) {
            break;
        }
        at = cell[0];
        if (cell[2] == 0) {
            continue;
        }
        const auto* node = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(cell[2]));
        if (RttiHasBase(node, ".?AVCParagraphNode@@")) {
            out += out.empty() || out.back() == ' ' ? "" : " ";
        } else if (g_Win3D.textNodeTextOffset >= 0 && RttiHasBase(node, ".?AVCTextNode@@")) {
            out += ReadStdWstring(node + g_Win3D.textNodeTextOffset);
        } else if (g_Win3D.textPtrNodePtrOffset >= 0 && g_Win3D.textPtrNodeLenOffset >= 0 &&
                   RttiHasBase(node, ".?AVCTextPtrNode@@")) {
            unsigned int words[2] = {};
            ReadDwordsGuarded(node + g_Win3D.textPtrNodePtrOffset, &words[0], 1);
            ReadDwordsGuarded(node + g_Win3D.textPtrNodeLenOffset, &words[1], 1);
            const int len = static_cast<int>(words[1]);
            out += ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(words[0])),
                                       len < 0 ? kPromptTextMaxChars : static_cast<size_t>(len));
        }
        if (out.size() >= kPromptTextMaxChars) {
            break;
        }
    }
    return out;
}

// The shown prompts with the texts of their visible controls (" | " between controls).
std::vector<OpenPrompt> FindOpenPrompts() {
    std::vector<OpenPrompt> prompts;
    ResolveWin3DAccess();
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return prompts;
    }
    for (const RegistryControl& rc : controls) {
        if (!rc.shown) {
            continue;
        }
        const std::string name = Win3DNameOf(rc.info.object);
        for (const char* promptName : kPromptNames) {
            if (name == promptName) {
                OpenPrompt prompt;
                prompt.object = rc.info.object;
                prompt.name = name;
                prompts.push_back(prompt);
            }
        }
    }
    for (OpenPrompt& prompt : prompts) {
        // Children that show text need not be active (a text window takes no input): visible.
        for (const RegistryControl& rc : controls) {
            if ((rc.flags & kWin3DVisible) == 0 || rc.info.object == prompt.object) {
                continue;
            }
            bool inside = false;
            int depth = 0;
            for (const void* walk = Win3DParentOf(rc.info.object); walk != nullptr && depth < 32;
                 walk = Win3DParentOf(walk), ++depth) {
                inside = inside || walk == prompt.object;
            }
            const std::string text = inside ? ControlText(rc.info.object) : std::string();
            if (!text.empty()) {
                prompt.text += (prompt.text.empty() ? "" : " | ") + text;
            }
        }
    }
    return prompts;
}

// Logs `prompt_open` (dialog name and text) for each open prompt; the number of them.
size_t LogOpenPrompts(const char* when, int stepOrder) {
    ResolveWin3DAccess();
    if (!g_Win3D.registryOk) {
        return 0;
    }
    const std::vector<OpenPrompt> prompts = FindOpenPrompts();
    for (const OpenPrompt& prompt : prompts) {
        WriteLogLine("\"event\":\"prompt_open\",\"when\":\"" + std::string(when) + "\",\"step\":" +
                     std::to_string(stepOrder) + ",\"name\":\"" + JsonEscape(prompt.name) + "\",\"text\":\"" +
                     JsonEscape(prompt.text) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    }
    return prompts.size();
}

// ---------------------------------------------------------------------------
// Control lookup of mouse_click and wait_control
// ---------------------------------------------------------------------------
//
// With registry access (control_lookup = fast, the default) the probe takes the step's control
// from the registry and moves the mouse to its screen point; two frames later the game's hover
// must be that object (method "direct"). Otherwise a spiral of points around it (rings
// kSpiralSpacing apart, kSpiralRings rings) ends at the first point whose hover is the object
// ("spiral"); without it the lookup starts again from the registry (the control not taking
// clicks yet). A control that is not in the registry (not there yet, or not active) is looked
// up again every kLookupRetryFrames frames until the step's time limit; after kScanAfterSeconds
// every kScanEvery-th of these lookups also scans the region, in case registry and hover
// disagree. Without registry access a point remembered from an earlier click with the same
// selector is checked first ("remembered"), then the region is scanned. A scan moves the mouse
// over a grid of the region, first four times the step's grid spacing ("scan"), then the step's
// spacing ("scan_full"), one point per frame, and ends at the first point whose hover is a
// control matching the selector: the click goes there. control_lookup = full runs only the scan
// at the step's spacing.
enum class LookupStage { Direct, Spiral, Remembered, Coarse, Full };
constexpr int kCoarseGridFactor = 4;
constexpr int kLookupRetryFrames = 2;
constexpr int kFullSweepEvery = 4;
constexpr int kScanEvery = 16;
constexpr double kScanAfterSeconds = 5.0;
constexpr int kSpiralSpacing = 8;
constexpr int kSpiralRings = 6;
constexpr double kDefaultControlTimeout = 30.0;

struct ControlLookup {
    LookupStage stage = LookupStage::Full;
    int attempt = 0;  // 1 for the first lookup of the step
    int startFrame = 0;
    ULONGLONG startRealMs = 0;
    int x = 0;
    int y = 0;
    void* target = nullptr;      // the registry object (direct, spiral)
    bool pointChecked = false;   // a sweep has read the hover at the point
    int directRechecks = 0;      // direct points without any object under them, over the step
    ControlInfo info;            // the control found
};
ControlLookup g_Lookup;
std::map<std::string, std::pair<int, int>> g_RememberedControlPoints;

const char* LookupStageName(LookupStage stage) {
    switch (stage) {
    case LookupStage::Direct: return "direct";
    case LookupStage::Spiral: return "spiral";
    case LookupStage::Remembered: return "remembered";
    case LookupStage::Coarse: return "scan";
    case LookupStage::Full: return "scan_full";
    }
    return "?";
}

std::string ControlSelectorKey(const ProbeStep& step) {
    return ToLower(step.controlName) + "|" + ToLower(step.controlClass) + "|" + ToLower(step.controlParent) + "|" +
           (step.hasControlData ? std::to_string(step.controlData) : std::string("-"));
}

// A scan of the step's region: coarse (four times the step's spacing) or full (its spacing).
void StartScan(const ProbeStep& step, bool full) {
    g_Lookup.stage = full ? LookupStage::Full : LookupStage::Coarse;
    StartHoverSweepGrid(step, full ? step.grid : step.grid * kCoarseGridFactor, StepRegionPixels(step));
    g_Sweep.stopAt = &step;
}

// The spiral around the direct point: square rings kSpiralSpacing pixels apart.
void StartSpiralSweep() {
    g_Lookup.stage = LookupStage::Spiral;
    g_Sweep = HoverSweep();
    UpdateClientDimensionsFromWindow();
    const int cx = g_Lookup.x;
    const int cy = g_Lookup.y;
    auto add = [](int x, int y) {
        if (x >= 0 && y >= 0 && x < g_ClientWidth && y < g_ClientHeight) {
            g_Sweep.points.emplace_back(x, y);
        }
    };
    for (int ring = 1; ring <= kSpiralRings; ++ring) {
        const int r = ring * kSpiralSpacing;
        for (int i = -ring; i < ring; ++i) add(cx + i * kSpiralSpacing, cy - r);
        for (int i = -ring; i < ring; ++i) add(cx + r, cy + i * kSpiralSpacing);
        for (int i = ring; i > -ring; --i) add(cx + i * kSpiralSpacing, cy + r);
        for (int i = ring; i > -ring; --i) add(cx - r, cy + i * kSpiralSpacing);
    }
    g_Sweep.stopObject = g_Lookup.target;
}

void LogControlTarget(const ProbeStep& step) {
    ControlInfo& info = g_Lookup.info;
    DescribeControl(info);
    if (g_Lookup.stage != LookupStage::Coarse && g_Lookup.stage != LookupStage::Full) {
        info.minX = info.maxX = g_Lookup.x;
        info.minY = info.maxY = g_Lookup.y;
        info.hits = 1;
    }
    WriteLogLine("\"event\":\"control_target\",\"step\":" + std::to_string(step.order) + "," +
                 ControlJson(info, g_Lookup.x, g_Lookup.y) + ",\"method\":\"" + LookupStageName(g_Lookup.stage) +
                 "\",\"lookups\":" + std::to_string(g_Lookup.attempt) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// A raw key of a step (the last one given), or fallback.
std::string StepValue(const ProbeStep& step, const char* key, const std::string& fallback = std::string());

// Logs `control_not_found` for a step whose control did not appear within its time limit.
void LogControlNotFound(const ProbeStep& step, double waitedSec, int attempts) {
    char msg[700];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"control_not_found\",\"step\":%d,\"control\":\"%s\",\"control_class\":\"%s\","
                  "\"control_parent\":\"%s\",\"control_data\":%lld,\"waited_s\":%.1f,\"attempts\":%d,"
                  "\"win3d_ok\":%s,\"direct_lookup\":%s,\"frame\":%d",
                  step.order, JsonEscape(step.controlName).c_str(), JsonEscape(step.controlClass).c_str(),
                  JsonEscape(step.controlParent).c_str(), step.hasControlData ? step.controlData : -1LL,
                  waitedSec, attempts, g_Win3D.ok ? "true" : "false", g_Win3D.registryOk ? "true" : "false",
                  g_TotalFrames);
    WriteLogLine(msg);
}

enum class LookupStart { CheckPoint, Sweeping, Absent, Unsettled };

// settle = true: a control is clicked once it has come to rest: the same object at the same
// screen point, within the window, as at the lookup before (kLookupRetryFrames frames earlier; a
// sliding page or bar moves it), and no letterboxed sequence, room camera move or main menu
// animation running (the game ignores clicks then).
struct SettleState {
    const void* object = nullptr;
    int x = 0;
    int y = 0;
    int frame = -1;
};
SettleState g_Settle;
int g_UnsettledLookups = 0;

bool ControlSettled(const RegistryControl& rc) {
    const bool busy = g_Animation.letterboxed > 0 || g_Animation.cameraMoving || g_Animation.menuAnimating;
    const bool same = g_Settle.object == rc.info.object && g_Settle.x == rc.x && g_Settle.y == rc.y &&
                      g_Settle.frame >= 0 && g_TotalFrames - g_Settle.frame <= kLookupRetryFrames + 4;
    g_Settle.object = rc.info.object;
    g_Settle.x = rc.x;
    g_Settle.y = rc.y;
    g_Settle.frame = g_TotalFrames;
    if (same && !busy && rc.onScreen) {
        return true;
    }
    ++g_UnsettledLookups;
    return false;
}

// Starts a lookup of the step's control: the first of the step (`first`) or a repeated one.
// CheckPoint: the caller moves the mouse to (g_Lookup.x, g_Lookup.y) and checks the hover there
// two frames later; Sweeping: a sweep has started; Absent: the control is not in the registry.
// A control of the space HUD (an ancestor named HUD_...): the HUD ignores picks and clicks
// while HUDIsMousePickBlocked holds (ReadHudPick).
bool IsHudControl(const void* object) {
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        if (Win3DNameOf(walk).rfind("HUD_", 0) == 0) {
            return true;
        }
    }
    return false;
}

// The step that waits for the HUD's pick (hud_pick_wait, logged once), and since when.
int g_HudWaitStep = -1;
ULONGLONG g_HudWaitStartMs = 0;
int g_HudWaitStartFrame = 0;

LookupStart BeginControlLookup(const ProbeStep& step, bool first) {
    const ControlLookup previous = g_Lookup;
    g_Lookup = ControlLookup();
    g_Lookup.attempt = first ? 1 : previous.attempt + 1;
    g_Lookup.startFrame = first ? g_TotalFrames : previous.startFrame;
    g_Lookup.startRealMs = first ? GetTickCount64() : previous.startRealMs;
    g_Lookup.directRechecks = first ? 0 : previous.directRechecks;
    ResolveGameCursor();
    ResolveWin3DAccess();
    if (!g_Config.controlLookupFast) {
        StartScan(step, true);
        return LookupStart::Sweeping;
    }
    RegistryControl rc;
    const RegistryFind registry = FindRegistryControl(step, true, rc);
    if (registry == RegistryFind::Found && step.settle && !ControlSettled(rc)) {
        return LookupStart::Unsettled;
    }
    // A HUD control while the HUD's pick is blocked: looked up again until the pick is free or
    // the step's time limit is reached.
    if (registry == RegistryFind::Found && g_HudPick == HudPick::Blocked && IsHudControl(rc.info.object)) {
        if (g_HudWaitStep != step.order) {
            g_HudWaitStep = step.order;
            g_HudWaitStartMs = GetTickCount64();
            g_HudWaitStartFrame = g_TotalFrames;
            WriteLogLine("\"event\":\"hud_pick_wait\",\"step\":" + std::to_string(step.order) + ",\"reason\":\"" +
                         g_HudPickReason + "\",\"frame\":" + std::to_string(g_TotalFrames));
        }
        return LookupStart::Unsettled;
    }
    if (registry == RegistryFind::Found && g_HudWaitStep == step.order) {
        WriteLogLine("\"event\":\"hud_pick_wait_done\",\"step\":" + std::to_string(step.order) + ",\"waited_ms\":" +
                     std::to_string(GetTickCount64() - g_HudWaitStartMs) + ",\"frames\":" +
                     std::to_string(g_TotalFrames - g_HudWaitStartFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudWaitStep = -1;
    }
    if (registry == RegistryFind::Found) {
        g_Lookup.stage = LookupStage::Direct;
        g_Lookup.target = rc.info.object;
        g_Lookup.info = rc.info;
        DirectClickPoint(step, rc, g_Lookup.x, g_Lookup.y);
        return LookupStart::CheckPoint;
    }
    if (registry == RegistryFind::Absent) {
        const double waitedSec = static_cast<double>(ProbeClockMs() - g_StepStartMs) / 1000.0;
        if (waitedSec < kScanAfterSeconds || g_Lookup.attempt % kScanEvery != 0) {
            return LookupStart::Absent;
        }
        StartScan(step, false);
        return LookupStart::Sweeping;
    }
    const auto known = g_RememberedControlPoints.find(ControlSelectorKey(step));
    const PixelRect region = StepRegionPixels(step);
    if (known != g_RememberedControlPoints.end() && known->second.first >= region.x0 &&
        known->second.first < region.x1 && known->second.second >= region.y0 &&
        known->second.second < region.y1) {
        g_Lookup.stage = LookupStage::Remembered;
        g_Lookup.x = known->second.first;
        g_Lookup.y = known->second.second;
        return LookupStart::CheckPoint;
    }
    StartScan(step, false);
    return LookupStart::Sweeping;
}

enum class LookupResult { Point, Sweeping, NotFound };

// After a finished sweep: the click point (the mouse is there and the hover is the control), the
// next sweep, or the end of the lookup.
LookupResult ContinueControlLookup(const ProbeStep& step) {
    if (g_Sweep.found) {
        g_Lookup.x = g_Sweep.foundX;
        g_Lookup.y = g_Sweep.foundY;
        g_Lookup.info = g_Sweep.controls[g_Sweep.foundControl];
        g_Lookup.pointChecked = true;
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return LookupResult::Point;
    }
    if (g_Lookup.stage == LookupStage::Spiral) {
        if (g_Win3D.registryOk) {
            return LookupResult::NotFound;
        }
        StartScan(step, false);
        return LookupResult::Sweeping;
    }
    if (g_Lookup.stage == LookupStage::Coarse) {
        // Without registry access a repeated lookup runs the full scan only every
        // kFullSweepEvery-th time; the coarse grid can miss small controls.
        if (!g_Win3D.registryOk && g_Lookup.attempt > 1 && g_Lookup.attempt % kFullSweepEvery != 0) {
            return LookupResult::NotFound;
        }
        StartScan(step, true);
        return LookupResult::Sweeping;
    }
    return LookupResult::NotFound;
}

// The hover check before the press: Press (the hover is the object, or a sweep has just read it
// at this point), Sweeping (the spiral or the scan has started) or Retry (no object under the
// direct point yet, as while a screen fades in, or another one, as while controls slide in: the
// lookup is repeated from the registry, at most kDirectRechecks times, before the spiral).
enum class CheckResult { Press, Sweeping, Retry };
constexpr int kDirectRechecks = 15;

CheckResult ConfirmControlLookup(const ProbeStep& step) {
    if (g_Lookup.pointChecked) {
        return CheckResult::Press;
    }
    void* const hovered = g_Win3D.ok ? *g_Win3D.hover : nullptr;
    bool matches = false;
    if (g_Lookup.stage == LookupStage::Direct) {
        matches = hovered != nullptr && hovered == g_Lookup.target;
    } else if (hovered != nullptr) {
        g_Lookup.info = ControlInfo();
        g_Lookup.info.object = hovered;
        DescribeControl(g_Lookup.info);
        matches = ControlMatches(g_Lookup.info, step);
    }
    if (matches) {
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return CheckResult::Press;
    }
    const bool recheck =
        g_Lookup.stage == LookupStage::Direct && g_Lookup.directRechecks < kDirectRechecks;
    if (!recheck || g_Lookup.directRechecks == 0) {
        WriteLogLine("\"event\":\"control_check_failed\",\"step\":" + std::to_string(step.order) + ",\"method\":\"" +
                     LookupStageName(g_Lookup.stage) + "\",\"x\":" + std::to_string(g_Lookup.x) + ",\"y\":" +
                     std::to_string(g_Lookup.y) + ",\"hover\":\"" + JsonEscape(Win3DNameOf(hovered)) +
                     "\",\"rechecks\":" + std::to_string(g_Lookup.directRechecks) + ",\"lookups\":" +
                     std::to_string(g_Lookup.attempt) + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (recheck) {
        ++g_Lookup.directRechecks;
        return CheckResult::Retry;
    }
    if (g_Lookup.stage == LookupStage::Direct) {
        StartSpiralSweep();
    } else {
        StartScan(step, false);
    }
    return CheckResult::Sweeping;
}

// ---------------------------------------------------------------------------
// Gameplay trace (trace = true)
// ---------------------------------------------------------------------------
//
// Every frame, through Server.dll exports only (no member offsets): the player's ship, system
// and base (`player` on change), money (`money`), cargo (`cargo`), the ships of the player's
// system (`spawn` / `despawn`) and their targets (`target`). Every trace_interval game seconds
// a `state` sample with position, orientation (Euler angles in degrees, the order of a save's
// `rotate`), velocity, hull and shield of the player's ship and of every ship within
// trace_radius of it, plus the number of rand calls so far. Content.dll's traced Server.dll
// calls and the scenario steps go into the same file.

using FnPlayerGetId = int(__cdecl*)(const unsigned int& player, unsigned int& out);
using FnPlayerInspectCash = int(__cdecl*)(const unsigned int& player, int& cash);
using FnScanObjects = int(__cdecl*)(const unsigned int& system, unsigned int* buffer,
                                    unsigned int maxResults, const float* position, float radius,
                                    unsigned int typeMask, unsigned int& count);
using FnObjGetMotion = int(__cdecl*)(unsigned int obj, float* linear, float* angular);
using FnObjGetHealth = int(__cdecl*)(const unsigned int& obj, float& current, float& maximum);
using FnObjGetShieldHealth = int(__cdecl*)(const unsigned int& obj, float& current,
                                           float& maximum, bool& up);
using FnObjGetId = int(__cdecl*)(const unsigned int& obj, unsigned int& out);
using FnObjGetType = int(__cdecl*)(unsigned int obj, unsigned int& type);

// pub::CargoEnumerator (src/include/Server/Pub.h): one virtual, called per cargo entry.
struct CargoEnumeratorAbi {
    virtual void NotifyCargo(const unsigned int& goodId, int count, unsigned short id) = 0;
};
using FnPlayerEnumerateCargo = int(__cdecl*)(const unsigned int& player,
                                             CargoEnumeratorAbi& enumerator);

struct CargoCollector final : CargoEnumeratorAbi {
    std::vector<std::pair<unsigned int, int>> items;
    void NotifyCargo(const unsigned int& goodId, int count, unsigned short /*id*/) override {
        items.emplace_back(goodId, count);
    }
};

struct TraceExports {
    bool resolved = false;
    FnPlayerGetId getShip = nullptr;
    FnPlayerGetId getSystem = nullptr;
    FnPlayerGetId getBase = nullptr;
    FnPlayerInspectCash inspectCash = nullptr;
    FnPlayerEnumerateCargo enumerateCargo = nullptr;
    FnScanObjects scanObjects = nullptr;
    FnSpaceObjGetLocation getLocation = nullptr;
    FnObjGetMotion getMotion = nullptr;
    FnObjGetHealth getHealth = nullptr;
    FnObjGetShieldHealth getShieldHealth = nullptr;
    FnObjGetId getTarget = nullptr;
    FnObjGetType getType = nullptr;
};

struct TraceShipState {
    unsigned int target = 0;
    float hull = 0.0f;
};

TraceExports g_TraceFns;
bool g_TracePlayerKnown = false;
unsigned int g_TracePlayer[3] = {};  // ship, system, base
bool g_TraceMoneyKnown = false;
int g_TraceMoney = 0;
bool g_TraceCargoKnown = false;
std::vector<std::pair<unsigned int, int>> g_TraceCargo;
std::map<unsigned int, TraceShipState> g_TraceShips;
bool g_TraceStateSampled = false;
ULONGLONG g_TraceLastStateMs = 0;

bool ResolveTraceExports() {
    if (g_TraceFns.resolved) {
        return true;
    }
    HMODULE server = GetModuleHandleA("server.dll");
    if (!server) {
        return false;
    }
    TraceExports fns;
    fns.getShip = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    fns.getSystem = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetSystem@Player@pub@@YAHABIAAI@Z"));
    fns.getBase = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetBase@Player@pub@@YAHABIAAI@Z"));
    fns.inspectCash = reinterpret_cast<FnPlayerInspectCash>(
        GetProcAddress(server, "?InspectCash@Player@pub@@YAHABIAAH@Z"));
    // The decomp's export names the enumerator CCargoEnumerator, the original's CargoEnumerator.
    fns.enumerateCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        GetProcAddress(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    if (fns.enumerateCargo == nullptr) {
        fns.enumerateCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
            GetProcAddress(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCargoEnumerator@2@@Z"));
    }
    fns.scanObjects = reinterpret_cast<FnScanObjects>(
        GetProcAddress(server, "?ScanObjects@System@pub@@YAHABIQAIIABVVector@@MIAAI@Z"));
    fns.getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        GetProcAddress(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    fns.getMotion = reinterpret_cast<FnObjGetMotion>(
        GetProcAddress(server, "?GetMotion@SpaceObj@pub@@YAHIAAVVector@@0@Z"));
    fns.getHealth = reinterpret_cast<FnObjGetHealth>(
        GetProcAddress(server, "?GetHealth@SpaceObj@pub@@YAHABIAAM1@Z"));
    fns.getShieldHealth = reinterpret_cast<FnObjGetShieldHealth>(
        GetProcAddress(server, "?GetShieldHealth@SpaceObj@pub@@YAHABIAAM1AA_N@Z"));
    fns.getTarget = reinterpret_cast<FnObjGetId>(
        GetProcAddress(server, "?GetTarget@SpaceObj@pub@@YAHABIAAI@Z"));
    fns.getType = reinterpret_cast<FnObjGetType>(
        GetProcAddress(server, "?GetType@SpaceObj@pub@@YAHIAAI@Z"));
    const bool complete = fns.getShip && fns.getSystem && fns.getBase && fns.inspectCash &&
                          fns.enumerateCargo && fns.scanObjects && fns.getLocation &&
                          fns.getMotion && fns.getHealth && fns.getShieldHealth &&
                          fns.getTarget && fns.getType;
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"trace_exports\",\"ok\":%s",
                  complete ? "true" : "false");
    WriteLogLine(msg);
    fns.resolved = true;
    if (!complete) {
        g_Config.trace = false;
        return false;
    }
    g_TraceFns = fns;
    return true;
}

// Euler angles in degrees of an orientation built by EulerMatrix (Rz(roll) * Ry(yaw) *
// Rx(pitch), src/Game/Common/Physics/Csys.cpp).
void MatrixToEulerDegrees(const float* m, double* out) {
    constexpr double kRadToDeg = 57.29577951308232;
    const double sinYaw = (std::max)(-1.0, (std::min)(1.0, -static_cast<double>(m[6])));
    out[0] = std::atan2(static_cast<double>(m[7]), static_cast<double>(m[8])) * kRadToDeg;
    out[1] = std::asin(sinYaw) * kRadToDeg;
    out[2] = std::atan2(static_cast<double>(m[3]), static_cast<double>(m[0])) * kRadToDeg;
}

std::string FormatTraceObject(unsigned int id) {
    const TraceExports& fns = g_TraceFns;
    float pos[3] = {};
    float rot[9] = {};
    float vel[3] = {};
    float angular[3] = {};
    float hull = 0.0f;
    float hullMax = 0.0f;
    float shield = 0.0f;
    float shieldMax = 0.0f;
    bool shieldUp = false;
    if (fns.getLocation(id, pos, rot) != 0) {
        return "";
    }
    fns.getMotion(id, vel, angular);
    fns.getHealth(id, hull, hullMax);
    const bool haveShield = fns.getShieldHealth(id, shield, shieldMax, shieldUp) == 0;
    double euler[3] = {};
    MatrixToEulerDegrees(rot, euler);
    char item[400];
    std::snprintf(item, sizeof(item),
                  "{\"id\":%u,\"pos\":[%.2f,%.2f,%.2f],\"rot\":[%.2f,%.2f,%.2f],\"vel\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"shield\":%.2f,\"shield_up\":%s}",
                  id, pos[0], pos[1], pos[2], euler[0], euler[1], euler[2], vel[0], vel[1], vel[2],
                  hull, haveShield ? shield : -1.0f, (haveShield && shieldUp) ? "true" : "false");
    return item;
}

// The player the server-side traces follow: the first client id (1 to 64) whose character is in
// a base or in space, kept once found; 1 until then. Connections that never log in
// (idle_connections) take the low client ids, so the game client's id can be higher.
unsigned int g_GamePlayerId = 0;

bool PlayerHasPlaceGuarded(unsigned int id) {
    __try {
        unsigned int system = 0;
        unsigned int base = 0;
        return (g_TraceFns.getSystem(id, system) == 0 && system != 0) ||
               (g_TraceFns.getBase(id, base) == 0 && base != 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

unsigned int GamePlayerId() {
    if (g_GamePlayerId != 0) {
        return g_GamePlayerId;
    }
    if (g_TraceFns.getSystem == nullptr || g_TraceFns.getBase == nullptr) {
        return 1;
    }
    for (unsigned int id = 1; id <= 64; ++id) {
        if (PlayerHasPlaceGuarded(id)) {
            g_GamePlayerId = id;
            if (id != 1) {
                WriteLogLine("\"event\":\"game_player\",\"id\":" + std::to_string(id) + ",\"frame\":" +
                             std::to_string(g_TotalFrames));
            }
            return id;
        }
    }
    return 1;
}

// Where the player was last seen: in space (a ship, no base) or in a base.
bool g_PlayerWasInSpace = false;
bool g_PlayerWasInBase = false;

// group_feeling: pub::Reputation::GetReputationGroup for both nicknames and the group/group
// pub::Reputation::GetReputation, logged as `group_feeling` (kind = label, the ids, the result
// and the value).
using FnGroupFeeling = int(__cdecl*)(const unsigned int& groupA, const unsigned int& groupB, float& value);
using FnGroupByName = int(__cdecl*)(unsigned int& out, const char* name);

void LogGroupFeelings() {
    if (g_Config.groupFeelings.empty()) {
        return;
    }
    HMODULE server = GetModuleHandleA("server.dll");
    const auto byName = reinterpret_cast<FnGroupByName>(
        GetProcAddress(server, "?GetReputationGroup@Reputation@pub@@YAHAAIPBD@Z"));
    const auto feeling = reinterpret_cast<FnGroupFeeling>(
        GetProcAddress(server, "?GetReputation@Reputation@pub@@YAHABI0AAM@Z"));
    if (byName == nullptr || feeling == nullptr) {
        WriteLogLine("\"event\":\"group_feeling\",\"ok\":false");
        return;
    }
    for (const auto& g : g_Config.groupFeelings) {
        unsigned int a = 0;
        unsigned int b = 0;
        byName(a, g.from.c_str());
        byName(b, g.to.c_str());
        float value = 0.0f;
        const int result = feeling(a, b, value);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"group_feeling\",\"kind\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"from_id\":%u,"
                      "\"to_id\":%u,\"result\":%d,\"value\":%.3f,\"frame\":%d",
                      JsonEscape(g.label).c_str(), JsonEscape(g.from).c_str(), JsonEscape(g.to).c_str(), a, b, result,
                      static_cast<double>(value), g_TotalFrames);
        WriteLogLine(msg);
    }
}

// Logs and counts the player's moves between space and a base, from two samples of {ship,
// system, base}: `docked` (into a base after being in space), `launched` (into space after being
// in a base), `entered_base` and `entered_space` (the first place of the run, as after a save or
// character load). On a dock the ship id becomes 0 a few frames before the base id is set.
void NotePlayerChange(const unsigned int before[3], const unsigned int after[3]) {
    const bool inBase = after[2] != 0;
    const bool inSpace = after[0] != 0 && after[2] == 0;
    const char* change = nullptr;
    if (inBase && before[2] == 0) {
        change = g_PlayerWasInSpace ? "docked" : "entered_base";
        g_PlayerWasInBase = true;
        g_PlayerWasInSpace = false;
    } else if (inSpace && !(before[0] != 0 && before[2] == 0)) {
        change = g_PlayerWasInBase ? "launched" : "entered_space";
        g_PlayerWasInSpace = true;
        g_PlayerWasInBase = false;
    }
    if (change == nullptr) {
        return;
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"%s\",\"ship\":%u,\"system\":%u,\"base\":%u,\"frame\":%d", change,
                  after[0], after[1], after[2], g_TotalFrames);
    WriteLogLine(msg);
    CountGameEvent(change);
    if (std::strcmp(change, "entered_base") == 0 || std::strcmp(change, "entered_space") == 0) {
        LogGroupFeelings();
    }
}

void TraceTickBody() {
    const TraceExports& fns = g_TraceFns;
    const unsigned int playerId = GamePlayerId();
    unsigned int player[3] = {};
    if (fns.getShip(playerId, player[0]) != 0) {
        player[0] = 0;
    }
    if (fns.getSystem(playerId, player[1]) != 0) {
        player[1] = 0;
    }
    if (fns.getBase(playerId, player[2]) != 0) {
        player[2] = 0;
    }
    if (!g_TracePlayerKnown || std::memcmp(player, g_TracePlayer, sizeof(player)) != 0) {
        const unsigned int nowhere[3] = {};
        NotePlayerChange(g_TracePlayerKnown ? g_TracePlayer : nowhere, player);
        g_TracePlayerKnown = true;
        std::memcpy(g_TracePlayer, player, sizeof(player));
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"player\",\"ship\":%u,\"system\":%u,\"base\":%u",
                      player[0], player[1], player[2]);
        WriteTraceLine(msg);
    }

    int cash = 0;
    if (fns.inspectCash(playerId, cash) == 0 && (!g_TraceMoneyKnown || cash != g_TraceMoney)) {
        if (g_TraceMoneyKnown) {
            WriteLogLine("\"event\":\"money_changed\",\"value\":" + std::to_string(cash) + ",\"delta\":" +
                         std::to_string(cash - g_TraceMoney) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("money_changed");
        }
        g_TraceMoneyKnown = true;
        g_TraceMoney = cash;
        WriteTraceLine("\"event\":\"money\",\"value\":" + std::to_string(cash));
    }

    CargoCollector cargo;
    if (fns.enumerateCargo(playerId, cargo) == 0) {
        std::sort(cargo.items.begin(), cargo.items.end());
        if (!g_TraceCargoKnown || cargo.items != g_TraceCargo) {
            if (g_TraceCargoKnown) {
                WriteLogLine("\"event\":\"cargo_changed\",\"items\":" + std::to_string(cargo.items.size()) +
                             ",\"frame\":" + std::to_string(g_TotalFrames));
                CountGameEvent("cargo_changed");
            }
            g_TraceCargoKnown = true;
            g_TraceCargo = cargo.items;
            std::string body = "\"event\":\"cargo\",\"items\":[";
            for (size_t i = 0; i < cargo.items.size(); ++i) {
                body += (i ? ",[" : "[") + std::to_string(cargo.items[i].first) + "," +
                        std::to_string(cargo.items[i].second) + "]";
            }
            WriteTraceLine(body + "]");
        }
    }

    // Every ship of the player's system: OBJ_SHIP_MASK 0x7f0000; a negative radius skips the
    // distance test (CObjectList::CollectInSphere).
    std::vector<unsigned int> ids;
    if (player[1] != 0) {
        static unsigned int buffer[2048];
        unsigned int count = 0;
        const float origin[3] = {};
        if (fns.scanObjects(player[1], buffer, 2048, origin, -1.0f, 0x7f0000u, count) == 0) {
            ids.assign(buffer, buffer + (std::min)(count, 2048u));
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        }
    }
    for (auto it = g_TraceShips.begin(); it != g_TraceShips.end();) {
        if (std::binary_search(ids.begin(), ids.end(), it->first)) {
            ++it;
            continue;
        }
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"despawn\",\"id\":%u,\"last_hull\":%.2f",
                      it->first, it->second.hull);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("despawn");
        it = g_TraceShips.erase(it);
    }
    for (unsigned int id : ids) {
        TraceShipState now;
        if (fns.getTarget(id, now.target) != 0) {
            now.target = 0;
        }
        float hullMax = 0.0f;
        fns.getHealth(id, now.hull, hullMax);
        const auto found = g_TraceShips.find(id);
        if (found == g_TraceShips.end()) {
            unsigned int type = 0;
            fns.getType(id, type);
            float pos[3] = {};
            float rot[9] = {};
            fns.getLocation(id, pos, rot);
            char msg[200];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"spawn\",\"id\":%u,\"type\":\"0x%x\",\"pos\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"target\":%u",
                          id, type, pos[0], pos[1], pos[2], now.hull, now.target);
            WriteTraceLine(msg);
        } else if (found->second.target != now.target) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "\"event\":\"target\",\"id\":%u,\"target\":%u", id,
                          now.target);
            WriteTraceLine(msg);
        }
        g_TraceShips[id] = now;
    }

    const ULONGLONG nowMs = ProbeClockMs();
    if (g_TraceStateSampled &&
        nowMs - g_TraceLastStateMs < static_cast<ULONGLONG>(g_Config.traceInterval * 1000.0)) {
        return;
    }
    g_TraceStateSampled = true;
    g_TraceLastStateMs = nowMs;
    std::vector<unsigned int> sampled;
    float playerPos[3] = {};
    float playerRot[9] = {};
    const bool havePlayerPos =
        player[0] != 0 && fns.getLocation(player[0], playerPos, playerRot) == 0;
    for (unsigned int id : ids) {
        if (g_Config.traceRadius < 0.0 || id == player[0]) {
            sampled.push_back(id);
            continue;
        }
        float pos[3] = {};
        float rot[9] = {};
        if (!havePlayerPos || fns.getLocation(id, pos, rot) != 0) {
            continue;
        }
        const double dx = static_cast<double>(pos[0]) - playerPos[0];
        const double dy = static_cast<double>(pos[1]) - playerPos[1];
        const double dz = static_cast<double>(pos[2]) - playerPos[2];
        if (dx * dx + dy * dy + dz * dz <= g_Config.traceRadius * g_Config.traceRadius) {
            sampled.push_back(id);
        }
    }
    std::string body = "\"event\":\"state\",\"rand\":" +
                       std::to_string(InterlockedCompareExchange(&g_RandCalls, 0, 0)) +
                       ",\"objs\":[";
    bool first = true;
    for (unsigned int id : sampled) {
        const std::string item = FormatTraceObject(id);
        if (item.empty()) {
            continue;
        }
        body += (first ? "" : ",") + item;
        first = false;
    }
    WriteTraceLine(body + "]");
}

// Server.dll calls on objects that are being torn down can fault; a fault stops the trace.
bool TraceTickGuarded() {
    __try {
        TraceTickBody();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The player's ship in single player (wait_state): position and speed; false without a ship.
bool ReadPlayerMotionGuarded(float pos[3], double& speed) {
    __try {
        const unsigned int playerId = GamePlayerId();
        unsigned int ship = 0;
        if (g_TraceFns.getShip(playerId, ship) != 0 || ship == 0) {
            return false;
        }
        float rot[9] = {};
        if (g_TraceFns.getLocation(ship, pos, rot) != 0) {
            return false;
        }
        float velocity[3] = {};
        float angular[3] = {};
        g_TraceFns.getMotion(ship, velocity, angular);
        speed = std::sqrt(static_cast<double>(velocity[0]) * velocity[0] +
                          static_cast<double>(velocity[1]) * velocity[1] +
                          static_cast<double>(velocity[2]) * velocity[2]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The player's ship: its position (a multiplayer client from its ship object, single player
// through Server.dll) and its speed from the distance to the position of an earlier frame at
// least kSpeedWindowMs of game time before. A ship in a trade lane moves without physics
// velocity, so the speed comes from the positions.
constexpr ULONGLONG kSpeedWindowMs = 100;
float g_SpeedPos[3] = {};
ULONGLONG g_SpeedMs = 0;
bool g_SpeedKnown = false;
double g_Speed = 0.0;

bool ReadPlayerMotion(float pos[3], double& speed) {
    bool haveShip = false;
    if (g_ProbeRole == "client") {
        haveShip = ReadClientShipPosition(pos);
    } else if (ResolveTraceExports()) {
        double physicsSpeed = 0.0;
        haveShip = ReadPlayerMotionGuarded(pos, physicsSpeed);
    }
    if (!haveShip) {
        g_SpeedMs = 0;
        g_SpeedKnown = false;
        return false;
    }
    const ULONGLONG nowMs = ProbeClockMs();
    // A reading older than a second (an earlier step) starts a new window.
    if (g_SpeedMs == 0 || nowMs - g_SpeedMs > 1000) {
        std::memcpy(g_SpeedPos, pos, sizeof(g_SpeedPos));
        g_SpeedMs = nowMs;
        g_SpeedKnown = false;
    } else if (nowMs - g_SpeedMs >= kSpeedWindowMs) {
        const double dx = pos[0] - g_SpeedPos[0];
        const double dy = pos[1] - g_SpeedPos[1];
        const double dz = pos[2] - g_SpeedPos[2];
        g_Speed = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0 / static_cast<double>(nowMs - g_SpeedMs);
        g_SpeedKnown = true;
        std::memcpy(g_SpeedPos, pos, sizeof(g_SpeedPos));
        g_SpeedMs = nowMs;
    }
    speed = g_Speed;
    return true;
}

// A multiplayer client has no server of its own to read; its trace holds the packets it sends.
void TraceTick() {
    if (!g_Config.trace || g_ProbeRole == "client" || !ResolveTraceExports()) {
        return;
    }
    if (!TraceTickGuarded()) {
        WriteTraceLine("\"event\":\"trace_fault\"");
        WriteLogLine("\"event\":\"trace_fault\",\"frame\":" + std::to_string(g_TotalFrames));
        g_Config.trace = false;
    }
}

// ---------------------------------------------------------------------------
// Missile guidance trace and missile test (server role)
// ---------------------------------------------------------------------------
//
// missile_trace = true or missile_test = <launches> hook three of Server.dll's Common.dll imports.
// In Server.dll only CSrvGuided::Seek calls PhySys::AddToVelocity and
// PhySys::AddToAngularVelocityOS, so each call is one steering call of the missile whose object it
// passes (CSimple::GetID gives the id). A PhySys::Update call after which the system's IVP time
// (PhySys::GetCurrentTime) has moved ran a physics step. Trace lines:
// - `missile_step`, per physics step and tracked missile: the steering calls since the missile's
//   previous step (`ang_calls`, `vel_calls`), the IVP time the step advanced (`step_dt`), the turn
//   rate in rad/s after the step (`turn`), the rate the last turn call asked for (`turn_cmd`) and
//   the length of their difference (`turn_err`), the speed after the step (`speed`), the speed at
//   the last velocity call (`speed_call`) and the speed it asked for (`speed_cmd`), the IVP time
//   since the missile's first steering call (`age`), the angle between nose and velocity (`nose_vel_deg`) and the distance to the test's crate
//   (`dist`, -1 for a missile the test did not fire).
// - `missile_frame`, per server frame while a missile is tracked: real milliseconds since the
//   previous frame (`frame_ms`), the PhySys::Update calls and the sum of their dt, the physics
//   steps and the steering calls of the frame.
// - `missile_end`, when the missile is gone: its age, steps, the nearest distance to the crate
//   and whether the crate is gone too (the explosion of a hit destroys it).
// The missile test (MissileTestTick) gives the first player's ship a missile launcher while it is
// docked (pub::Player::SetShipAndLoadout: missile_test_loadout with missile_test_launcher on
// missile_test_hardpoint and missile_test_ammo_count rounds of missile_test_ammo in the hold).
// From missile_test_delay seconds after the launch into space, every missile_test_interval
// seconds: the previous crate goes, pub::SpaceObj::CreateLoot places a crate missile_test_range
// metres from the ship, missile_test_angle degrees from its nose towards its x axis, moving at
// missile_test_target_speed along the ship's y axis; IServerImpl::SetTarget locks every gun of
// the ship on it and IServerImpl::FireWeapon fires all of them at a point straight ahead, as a
// client's fire request does (only a seeking munition leaves a launcher on a client's shot).

// Totals over every traced missile, reported by missile_test_done: the missiles that ended, the
// hits among them, the largest turn rate after a physics step and the steps whose turn rate is
// above missile_test_max_turn by more than 0.001 rad/s.
struct MissileTotals {
    int ended = 0;
    int hits = 0;
    double maxTurn = 0.0;
    int turnOverSteps = 0;
};

MissileTotals g_MissileTotals;

struct MtVec3 {
    float x;
    float y;
    float z;
};

struct MtIvpTime {
    float base;
    float offset;
};

// pub::SpaceObj::LootInfo (src/include/Server/SpaceObjInfo.h).
struct MtLootInfo {
    unsigned int systemId;
    unsigned int equipArchId;
    unsigned int nameId;
    unsigned int ownerObjId;
    float velocity[3];
    float position[3];
    float orientation[9];
    float angularVelocity[3];
    unsigned int units;
    float hitPtsScale;
    unsigned char canAiTractor;
    unsigned char mission;
    unsigned int markForPlayer;
};

// EquipDesc and EquipDescVector (src/include/Common/EquipDesc.h).
struct MtEquipDesc {
    unsigned char cached;
    unsigned short id;
    unsigned int archId;
    const char* hardpoint;  // CacheString
    unsigned char equipped;
    float health;
    int count;
    bool mission;
    unsigned int owner;
};
static_assert(sizeof(MtEquipDesc) == 0x20, "EquipDesc is 0x20 bytes");

struct MtEquipDescVector {
    unsigned int allocPad;
    MtEquipDesc* begin;
    MtEquipDesc* end;
    MtEquipDesc* cap;
};

// FireWeaponInfo and SetTargetInfo (src/include/Server/IServerTypes.h); the game's
// std::vector<unsigned short> has the original's layout (an allocator word, then first, last
// and end), of which IServerImpl::FireWeapon reads first and last.
struct MtFireWeaponInfo {
    unsigned int objectId;
    float targetPos[3];
    unsigned int allocPad;
    unsigned short* first;
    unsigned short* last;
    unsigned short* end;
};

struct MtSetTargetInfo {
    unsigned int objectId;
    unsigned short subObjId;
    unsigned short pad06;
    unsigned int targetObjectId;
    unsigned short targetSubObjId;
    unsigned short pad0e;
};

using FnPhySysUpdate = void(__cdecl*)(unsigned int systemId, float dt);
using FnPhySysAdd = void(__cdecl*)(void* object, const MtVec3& delta);
using FnPhySysGetVector = MtVec3(__cdecl*)(const void* object);
using FnPhySysGetTime = MtIvpTime(__cdecl*)(unsigned int systemId);
// Exported member functions, called through __fastcall with a dummy edx (thiscall: this in ecx,
// the callee pops the stack arguments).
using FnSimpleGetId = const unsigned int*(__fastcall*)(const void* self, void* edx);
using FnVectorMember = void(__fastcall*)(void* self, void* edx);
using FnServerRequest = void(__fastcall*)(void* self, void* edx, unsigned int player, const void* info);
using FnIdByName = int(__cdecl*)(unsigned int& out, const char* name);
using FnGetLoadout = int(__cdecl*)(MtEquipDescVector& out, const unsigned int& loadoutId);
using FnSetShipAndLoadout = int(__cdecl*)(const unsigned int& player, unsigned int shipArch,
                                          const MtEquipDescVector& loadout);
using FnCreateLoot = int(__cdecl*)(unsigned int& outId, const MtLootInfo& info);
using FnDestroyObject = int(__cdecl*)(unsigned int id, int destroyType);

struct MissileExports {
    FnPhySysUpdate realUpdate = nullptr;
    FnPhySysAdd realAddToVelocity = nullptr;
    FnPhySysAdd realAddToAngularVelocityOS = nullptr;
    FnPhySysGetVector getVelocity = nullptr;
    FnPhySysGetVector getAngularVelocityOS = nullptr;
    FnPhySysGetTime getCurrentTime = nullptr;
    FnSimpleGetId getId = nullptr;
};

struct TrackedMissile {
    ULONGLONG startMs = 0;
    unsigned int target = 0;  // the test's crate; 0 for a missile the test did not fire
    int angCalls = 0;         // steering calls since the missile's previous physics step
    int velCalls = 0;
    double turnCmd[3] = {};   // world-space turn rate the last turn call asked for
    double speedCall = 0.0;   // speed at the last velocity call
    double speedCmd = 0.0;    // speed the last velocity call asked for
    double age = 0.0;         // IVP time of the steps since the first steering call
    int steps = 0;
    double minDist = -1.0;
};

struct MissileFrame {
    LONGLONG lastQpc = 0;
    int updates = 0;
    double updateDt = 0.0;
    int steps = 0;
    int angCalls = 0;
    int velCalls = 0;
};

MissileExports g_Missile;
std::map<unsigned int, TrackedMissile> g_TrackedMissiles;
MissileFrame g_MissileFrame;
unsigned int g_MissileTestTarget = 0;  // the crate of the latest launch
ULONGLONG g_MissileTestLaunchMs = 0;    // when the latest launch was

double Length3(const double v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// World = rotation * object space; the rotation is pub::SpaceObj::GetLocation's row-major matrix.
void RotateToWorld(const float rot[9], const double local[3], double out[3]) {
    for (int row = 0; row < 3; ++row) {
        out[row] = rot[row * 3 + 0] * local[0] + rot[row * 3 + 1] * local[1] + rot[row * 3 + 2] * local[2];
    }
}

TrackedMissile* TrackedMissileOf(const void* object) {
    const unsigned int id = *g_Missile.getId(object, nullptr);
    auto found = g_TrackedMissiles.find(id);
    if (found == g_TrackedMissiles.end()) {
        TrackedMissile missile;
        missile.startMs = GetTickCount64();
        // A missile that steers within 2 s of the test's launch is the test's.
        missile.target = missile.startMs - g_MissileTestLaunchMs < 2000 ? g_MissileTestTarget : 0;
        found = g_TrackedMissiles.emplace(id, missile).first;
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"missile_tracked\",\"id\":%u,\"target\":%u", id,
                      missile.target);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_tracked");
    }
    return &found->second;
}

void __cdecl HookAddToAngularVelocityOS(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getAngularVelocityOS(object);
    const double wanted[3] = {static_cast<double>(current.x) + delta.x,
                              static_cast<double>(current.y) + delta.y,
                              static_cast<double>(current.z) + delta.z};
    float pos[3] = {};
    float rot[9] = {};
    const unsigned int id = *g_Missile.getId(object, nullptr);
    if (g_TraceFns.getLocation(id, pos, rot) == 0) {
        RotateToWorld(rot, wanted, missile->turnCmd);
    }
    ++missile->angCalls;
    ++g_MissileFrame.angCalls;
    g_Missile.realAddToAngularVelocityOS(object, delta);
}

void __cdecl HookAddToVelocity(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getVelocity(object);
    const double now[3] = {current.x, current.y, current.z};
    const double wanted[3] = {now[0] + delta.x, now[1] + delta.y, now[2] + delta.z};
    missile->speedCall = Length3(now);
    missile->speedCmd = Length3(wanted);
    ++missile->velCalls;
    ++g_MissileFrame.velCalls;
    g_Missile.realAddToVelocity(object, delta);
}

// One physics step done: a `missile_step` line per tracked missile that still exists.
void TraceMissileSteps(double stepDt) {
    for (auto& entry : g_TrackedMissiles) {
        const unsigned int id = entry.first;
        TrackedMissile& missile = entry.second;
        float pos[3] = {};
        float rot[9] = {};
        float vel[3] = {};
        float ang[3] = {};
        if (g_TraceFns.getLocation(id, pos, rot) != 0 || g_TraceFns.getMotion(id, vel, ang) != 0) {
            continue;
        }
        ++missile.steps;
        missile.age += stepDt;
        const double turn[3] = {ang[0], ang[1], ang[2]};
        const double velocity[3] = {vel[0], vel[1], vel[2]};
        const double speed = Length3(velocity);
        const double turnRate = Length3(turn);
        g_MissileTotals.maxTurn = (std::max)(g_MissileTotals.maxTurn, turnRate);
        if (turnRate > g_Config.missileTestMaxTurn + 1e-3) {
            ++g_MissileTotals.turnOverSteps;
        }
        const double turnErr[3] = {turn[0] - missile.turnCmd[0], turn[1] - missile.turnCmd[1],
                                   turn[2] - missile.turnCmd[2]};
        const double nose[3] = {-rot[2], -rot[5], -rot[8]};
        double noseVelDeg = 0.0;
        if (speed > 0.0) {
            const double cosine = (nose[0] * velocity[0] + nose[1] * velocity[1] + nose[2] * velocity[2]) /
                                  (Length3(nose) * speed);
            noseVelDeg = std::acos((std::max)(-1.0, (std::min)(1.0, cosine))) * 57.29577951308232;
        }
        double dist = -1.0;
        float targetPos[3] = {};
        float targetRot[9] = {};
        if (missile.target != 0 && g_TraceFns.getLocation(missile.target, targetPos, targetRot) == 0) {
            const double offset[3] = {static_cast<double>(targetPos[0]) - pos[0],
                                      static_cast<double>(targetPos[1]) - pos[1],
                                      static_cast<double>(targetPos[2]) - pos[2]};
            dist = Length3(offset);
            if (missile.minDist < 0.0 || dist < missile.minDist) {
                missile.minDist = dist;
            }
        }
        char msg[640];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_step\",\"id\":%u,\"ang_calls\":%d,\"vel_calls\":%d,\"step_dt\":%.5f,"
                      "\"turn\":%.5f,\"turn_cmd\":%.5f,\"turn_err\":%.5f,\"speed\":%.4f,\"speed_call\":%.4f,"
                      "\"speed_cmd\":%.4f,\"age\":%.4f,\"nose_vel_deg\":%.4f,\"dist\":%.2f",
                      id, missile.angCalls, missile.velCalls, stepDt, turnRate,
                      missile.angCalls > 0 ? Length3(missile.turnCmd) : -1.0,
                      missile.angCalls > 0 ? Length3(turnErr) : -1.0, speed,
                      missile.velCalls > 0 ? missile.speedCall : -1.0,
                      missile.velCalls > 0 ? missile.speedCmd : -1.0, missile.age, noseVelDeg,
                      dist);
        WriteTraceLine(msg);
        missile.angCalls = 0;
        missile.velCalls = 0;
    }
}

void __cdecl HookPhySysUpdate(unsigned int systemId, float dt) {
    const MtIvpTime before = g_Missile.getCurrentTime(systemId);
    g_Missile.realUpdate(systemId, dt);
    const MtIvpTime after = g_Missile.getCurrentTime(systemId);
    ++g_MissileFrame.updates;
    g_MissileFrame.updateDt += dt;
    const double stepDt = (static_cast<double>(after.base) - before.base) +
                          (static_cast<double>(after.offset) - before.offset);
    if (after.base == before.base && after.offset == before.offset) {
        return;
    }
    ++g_MissileFrame.steps;
    TraceMissileSteps(stepDt);
}

// Server.dll's imports, once its module is patched (PatchMultiplayerImports).
void InstallMissileHooks(HMODULE serverDll) {
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    g_Missile.getVelocity = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetVelocity@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getAngularVelocityOS = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetAngularVelocityOS@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getCurrentTime = reinterpret_cast<FnPhySysGetTime>(
        GetProcAddress(common, "?GetCurrentTime@PhySys@@YA?AVIVP_Time@@I@Z"));
    g_Missile.getId = reinterpret_cast<FnSimpleGetId>(GetProcAddress(common, "?GetID@CSimple@@QBEABIXZ"));
    const bool resolved = ResolveTraceExports() && g_Missile.getVelocity && g_Missile.getAngularVelocityOS &&
                          g_Missile.getCurrentTime && g_Missile.getId;
    bool update = false;
    bool velocity = false;
    bool angular = false;
    if (resolved) {
        update = PatchModuleIat(serverDll, "Common.dll", "?Update@PhySys@@YAXIM@Z",
                                reinterpret_cast<void*>(&HookPhySysUpdate),
                                reinterpret_cast<void**>(&g_Missile.realUpdate));
        velocity = PatchModuleIat(serverDll, "Common.dll", "?AddToVelocity@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                  reinterpret_cast<void*>(&HookAddToVelocity),
                                  reinterpret_cast<void**>(&g_Missile.realAddToVelocity));
        angular = PatchModuleIat(serverDll, "Common.dll",
                                 "?AddToAngularVelocityOS@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                 reinterpret_cast<void*>(&HookAddToAngularVelocityOS),
                                 reinterpret_cast<void**>(&g_Missile.realAddToAngularVelocityOS));
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_hooks\",\"exports\":%s,\"update\":%s,\"add_velocity\":%s,\"add_angular\":%s",
                  resolved ? "true" : "false", update ? "true" : "false", velocity ? "true" : "false",
                  angular ? "true" : "false");
    WriteLogLine(msg);
}

// The frame's `missile_frame` line and the `missile_end` of every missile that is gone.
void TraceMissileFrame() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    const double frameMs = g_MissileFrame.lastQpc != 0
                               ? static_cast<double>(now.QuadPart - g_MissileFrame.lastQpc) * 1000.0 / g_QpcFrequency
                               : 0.0;
    g_MissileFrame.lastQpc = now.QuadPart;
    if (!g_TrackedMissiles.empty()) {
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_frame\",\"frame_ms\":%.3f,\"updates\":%d,\"update_dt\":%.5f,\"steps\":%d,"
                      "\"ang_calls\":%d,\"vel_calls\":%d,\"missiles\":%u",
                      frameMs, g_MissileFrame.updates, g_MissileFrame.updateDt, g_MissileFrame.steps,
                      g_MissileFrame.angCalls, g_MissileFrame.velCalls,
                      static_cast<unsigned int>(g_TrackedMissiles.size()));
        WriteTraceLine(msg);
    }
    g_MissileFrame.updates = 0;
    g_MissileFrame.updateDt = 0.0;
    g_MissileFrame.steps = 0;
    g_MissileFrame.angCalls = 0;
    g_MissileFrame.velCalls = 0;

    for (auto it = g_TrackedMissiles.begin(); it != g_TrackedMissiles.end();) {
        float pos[3] = {};
        float rot[9] = {};
        if (g_TraceFns.getLocation(it->first, pos, rot) == 0) {
            ++it;
            continue;
        }
        const TrackedMissile& missile = it->second;
        const bool targetGone = missile.target != 0 && g_TraceFns.getLocation(missile.target, pos, rot) != 0;
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_end\",\"id\":%u,\"age_s\":%.3f,\"steps\":%d,\"min_dist\":%.2f,\"target\":%u,"
                      "\"target_gone\":%s",
                      it->first, static_cast<double>(GetTickCount64() - missile.startMs) / 1000.0, missile.steps,
                      missile.minDist, missile.target, targetGone ? "true" : "false");
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_end");
        ++g_MissileTotals.ended;
        if (targetGone) {
            ++g_MissileTotals.hits;
            CountGameEvent("missile_hit");
        }
        it = g_TrackedMissiles.erase(it);
    }
}

enum class MissileTestState { WaitDocked, WaitSpace, Firing, Done };

struct MissileTest {
    MissileTestState state = MissileTestState::WaitDocked;
    ULONGLONG nextMs = 0;
    int launches = 0;
    unsigned int launcherArch = 0;
    unsigned int ammoArch = 0;
};

MissileTest g_MissileTest;

// Gives the docked player's ship the test loadout; false when something is missing.
bool EquipMissileTestShip(unsigned int playerId) {
    HMODULE server = GetModuleHandleA("server.dll");
    HMODULE common = GetModuleHandleA("common.dll");
    const auto getLoadoutId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetLoadoutID@pub@@YAHAAIPBD@Z"));
    const auto getEquipmentId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetEquipmentID@pub@@YAHAAIPBD@Z"));
    const auto getLoadout = reinterpret_cast<FnGetLoadout>(
        GetProcAddress(server, "?GetLoadout@pub@@YAHAAUEquipDescVector@@ABI@Z"));
    const auto getShipArch = reinterpret_cast<FnPlayerGetId>(GetProcAddress(server, "?GetShipID@Player@pub@@YAHABIAAI@Z"));
    const auto setShipAndLoadout = reinterpret_cast<FnSetShipAndLoadout>(
        GetProcAddress(server, "?SetShipAndLoadout@Player@pub@@YAHABIIABUEquipDescVector@@@Z"));
    const auto destroyVector = reinterpret_cast<FnVectorMember>(GetProcAddress(common, "??1EquipDescVector@@QAE@XZ"));
    const auto cargoBay = reinterpret_cast<const char* const*>(
        GetProcAddress(common, "?CARGO_BAY_HP_NAME@EquipDesc@@2UCacheString@@B"));
    if (!getLoadoutId || !getEquipmentId || !getLoadout || !getShipArch || !setShipAndLoadout ||
        !destroyVector || !cargoBay) {
        WriteLogLine("\"event\":\"missile_test_setup\",\"ok\":false,\"detail\":\"exports\"");
        return false;
    }
    unsigned int loadoutId = 0;
    unsigned int shipArch = 0;
    const int loadoutResult = getLoadoutId(loadoutId, g_Config.missileTestLoadout.c_str());
    const int launcherResult = getEquipmentId(g_MissileTest.launcherArch, g_Config.missileTestLauncher.c_str());
    const int ammoResult = getEquipmentId(g_MissileTest.ammoArch, g_Config.missileTestAmmo.c_str());
    const int shipResult = getShipArch(playerId, shipArch);
    MtEquipDescVector loadout = {};
    const int getResult = loadoutResult == 0 ? getLoadout(loadout, loadoutId) : -1;
    std::vector<MtEquipDesc> items;
    if (loadout.begin != nullptr) {
        items.assign(loadout.begin, loadout.end);
    }
    destroyVector(&loadout, nullptr);
    bool mounted = false;
    for (MtEquipDesc& item : items) {
        if (item.hardpoint != nullptr && _stricmp(item.hardpoint, g_Config.missileTestHardpoint.c_str()) == 0) {
            item.archId = g_MissileTest.launcherArch;
            mounted = true;
        }
    }
    MtEquipDesc ammo = {};
    ammo.archId = g_MissileTest.ammoArch;
    ammo.hardpoint = *cargoBay;
    ammo.health = 1.0f;
    ammo.count = g_Config.missileTestAmmoCount;
    items.push_back(ammo);
    MtEquipDescVector changed = {};
    changed.begin = items.data();
    changed.end = items.data() + items.size();
    changed.cap = changed.end;
    const bool ready = loadoutResult == 0 && launcherResult == 0 && ammoResult == 0 && shipResult == 0 &&
                       getResult == 0 && mounted;
    const int setResult = ready ? setShipAndLoadout(playerId, shipArch, changed) : -1;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_test_setup\",\"ok\":%s,\"loadout\":%d,\"launcher\":%d,\"ammo\":%d,\"ship\":%d,"
                  "\"get_loadout\":%d,\"mounted\":%s,\"items\":%u,\"set\":%d",
                  (ready && setResult == 0) ? "true" : "false", loadoutResult, launcherResult, ammoResult,
                  shipResult, getResult, mounted ? "true" : "false", static_cast<unsigned int>(items.size()),
                  setResult);
    WriteLogLine(msg);
    WriteTraceLine(msg);
    return ready && setResult == 0;
}

// One launch from the player's ship (see the section comment).
void LaunchTestMissile(unsigned int playerId, unsigned int ship, unsigned int system) {
    HMODULE server = GetModuleHandleA("server.dll");
    const auto createLoot = reinterpret_cast<FnCreateLoot>(
        GetProcAddress(server, "?CreateLoot@SpaceObj@pub@@YAHAAIABULootInfo@12@@Z"));
    const auto destroyObject = reinterpret_cast<FnDestroyObject>(
        GetProcAddress(server, "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z"));
    const auto setTarget = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?SetTarget@IServerImpl@@UAEXIABUSetTargetInfo@@@Z"));
    const auto fireWeapon = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?FireWeapon@IServerImpl@@UAEXIABUFireWeaponInfo@@@Z"));
    void* const serverImpl = reinterpret_cast<void*>(GetProcAddress(server, "g_Server"));
    if (!createLoot || !destroyObject || !setTarget || !fireWeapon || !serverImpl) {
        WriteLogLine("\"event\":\"missile_launch\",\"ok\":false,\"detail\":\"exports\"");
        return;
    }
    if (g_MissileTestTarget != 0) {
        destroyObject(g_MissileTestTarget, 0);  // DESTROY_VANISH
        g_MissileTestTarget = 0;
    }
    float shipPos[3] = {};
    float rot[9] = {};
    if (g_TraceFns.getLocation(ship, shipPos, rot) != 0) {
        return;
    }
    const double nose[3] = {-rot[2], -rot[5], -rot[8]};
    const double side[3] = {rot[0], rot[3], rot[6]};
    const double up[3] = {rot[1], rot[4], rot[7]};
    const double angle = g_Config.missileTestAngle * 0.017453292519943295;
    MtLootInfo crate = {};
    crate.systemId = system;
    crate.equipArchId = g_MissileTest.ammoArch;
    crate.units = 1;
    crate.hitPtsScale = 1.0f;
    crate.orientation[0] = crate.orientation[4] = crate.orientation[8] = 1.0f;
    for (int axis = 0; axis < 3; ++axis) {
        const double direction = std::cos(angle) * nose[axis] + std::sin(angle) * side[axis];
        crate.position[axis] = static_cast<float>(shipPos[axis] + g_Config.missileTestRange * direction);
        crate.velocity[axis] = static_cast<float>(g_Config.missileTestTargetSpeed * up[axis]);
    }
    unsigned int crateId = 0;
    const int lootResult = createLoot(crateId, crate);
    g_MissileTestTarget = lootResult == 0 ? crateId : 0;

    // Every equipment id up to 255 locks on the crate and fires; of the fired ones only a missile
    // launcher launches anything (a gun fires nothing on a client's shot).
    std::vector<unsigned short> ids;
    for (unsigned short id = 2; id < 256; ++id) {
        ids.push_back(id);
    }
    for (unsigned short id : ids) {
        MtSetTargetInfo lock = {};
        lock.objectId = ship;
        lock.subObjId = id;
        lock.targetObjectId = crateId;
        lock.targetSubObjId = 1;  // SUBOBJ_ID_ROOT
        setTarget(serverImpl, nullptr, playerId, &lock);
    }
    MtFireWeaponInfo fire = {};
    fire.objectId = ship;
    for (int axis = 0; axis < 3; ++axis) {
        fire.targetPos[axis] = static_cast<float>(shipPos[axis] + 10000.0 * nose[axis]);
    }
    fire.first = ids.data();
    fire.last = ids.data() + ids.size();
    fire.end = fire.last;
    // The ship's own rounds before and after the shot.
    auto enumerateShipCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        GetProcAddress(server, "?EnumerateCargo@SpaceObj@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    if (enumerateShipCargo == nullptr) {
        enumerateShipCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
            GetProcAddress(server, "?EnumerateCargo@SpaceObj@pub@@YAHABIAAUCargoEnumerator@2@@Z"));
    }
    auto shipRounds = [&]() {
        CargoCollector shipCargo;
        if (enumerateShipCargo == nullptr || enumerateShipCargo(ship, shipCargo) != 0) {
            return -2;
        }
        for (const auto& item : shipCargo.items) {
            if (item.first == g_MissileTest.ammoArch) {
                return item.second;
            }
        }
        return -1;
    };
    const int shipRoundsBefore = shipRounds();
    g_MissileTestLaunchMs = GetTickCount64();
    fireWeapon(serverImpl, nullptr, playerId, &fire);
    const int shipRoundsAfter = shipRounds();
    ++g_MissileTest.launches;
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_launch\",\"n\":%d,\"ship\":%u,\"ship_pos\":[%.2f,%.2f,%.2f],\"target\":%u,"
                  "\"target_pos\":[%.2f,%.2f,%.2f],\"loot\":%d,\"range\":%.1f,\"angle\":%.1f,\"target_speed\":%.1f,"
                  "\"rounds_before\":%d,\"rounds_after\":%d",
                  g_MissileTest.launches, ship, shipPos[0], shipPos[1], shipPos[2], crateId, crate.position[0],
                  crate.position[1], crate.position[2], lootResult, g_Config.missileTestRange,
                  g_Config.missileTestAngle, g_Config.missileTestTargetSpeed, shipRoundsBefore, shipRoundsAfter);
    WriteTraceLine(msg);
    WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("missile_launch");
}

void MissileTestTick() {
    if (g_Config.missileTestLaunches <= 0 || g_MissileTest.state == MissileTestState::Done ||
        !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    unsigned int system = 0;
    unsigned int base = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (g_TraceFns.getSystem(playerId, system) != 0) {
        system = 0;
    }
    if (g_TraceFns.getBase(playerId, base) != 0) {
        base = 0;
    }
    const ULONGLONG nowMs = GetTickCount64();
    switch (g_MissileTest.state) {
    case MissileTestState::WaitDocked:
        if (base != 0) {
            g_MissileTest.state = EquipMissileTestShip(playerId) ? MissileTestState::WaitSpace : MissileTestState::Done;
        }
        break;
    case MissileTestState::WaitSpace:
        if (ship != 0 && base == 0) {
            g_MissileTest.state = MissileTestState::Firing;
            g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestDelay * 1000.0);
        }
        break;
    case MissileTestState::Firing:
        if (ship == 0 || base != 0 || nowMs < g_MissileTest.nextMs) {
            break;
        }
        if (g_MissileTest.launches >= g_Config.missileTestLaunches) {
            g_MissileTest.state = MissileTestState::Done;
            char done[320];
            std::snprintf(done, sizeof(done),
                          "\"event\":\"missile_test_done\",\"launches\":%d,\"ended\":%d,\"hits\":%d,\"max_turn\":%.5f,"
                          "\"turn_limit\":%.5f,\"turn_over_steps\":%d,\"frame\":%d",
                          g_MissileTest.launches, g_MissileTotals.ended, g_MissileTotals.hits, g_MissileTotals.maxTurn,
                          g_Config.missileTestMaxTurn, g_MissileTotals.turnOverSteps, g_TotalFrames);
            WriteLogLine(done);
            CountGameEvent("missile_test_done");
            break;
        }
        LaunchTestMissile(playerId, ship, system);
        g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestInterval * 1000.0);
        break;
    case MissileTestState::Done:
        break;
    }
}

void MissileTick() {
    if (g_Missile.realUpdate == nullptr) {
        return;
    }
    TraceMissileFrame();
    MissileTestTick();
}

// ---------------------------------------------------------------------------
// Server-side settings and global reads
// ---------------------------------------------------------------------------
//
// Run once per frame by the process that runs the server (ServerTick in FLServer, SwapBuffers in
// single player):
// - random_population = false keeps Content.dll's population switch at 0: the byte
//   s_SpacePopPopulationEnabled (SpacePop.cpp) that a mission's Act_RandomPop = false writes
//   through SpacePopSetPopulationEnabled. Its address comes from Content.pdb. Logged as
//   `random_population` when the probe writes it.
// - player_invulnerable = true calls pub::SpaceObj::SetInvincible(ship, true, false, 0) for every
//   new ship of player 1, the call of a mission's Act_Invulnerable = Player, true. Logged as
//   `player_invulnerable` with the ship and the result.
// Every process: read_value = <label>, <module>, <symbol>, <type> reads the global <symbol> of
// <module> (address from the module's PDB; a static of an anonymous namespace matches by the
// last part of its name) once the module is loaded, every frame; `read_value` (kind <label>)
// logs the first value and every change. Types: float, double, int, byte, bool.

// The address of a global from the module's PDB, 0 when not found.
uintptr_t ResolvePdbGlobalAddress(HMODULE mod, const std::string& name) {
    static uintptr_t s_SymHandleSeed = 0x0F1F2000;
    HANDLE symHandle = reinterpret_cast<HANDLE>(++s_SymHandleSeed);
    std::string lastPart = name;
    const size_t colons = name.rfind("::");
    if (colons != std::string::npos) {
        lastPart = name.substr(colons + 2);
    }
    const std::string mask = "*" + lastPart;
    PdbGlobalSearch search = {name.c_str(), 0};
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(mod, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), mod, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(mod)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            SymEnumSymbols(symHandle, base, mask.c_str(), FindPdbGlobal, &search);
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    return static_cast<uintptr_t>(search.address);
}

using FnSetInvincible = int(__cdecl*)(unsigned int objId, bool invincible, bool playerCanDamage, float maxHpLoss);

struct ServerSideState {
    HMODULE contentModule = nullptr;
    unsigned char* populationEnabled = nullptr;
    int populationWrites = 0;
    unsigned int invulnerableShip = 0;
};
ServerSideState g_ServerSide;

void KeepRandomPopulationOff() {
    if (!g_Config.randomPopulationOff) {
        return;
    }
    HMODULE content = GetModuleHandleA("content.dll");
    if (content == nullptr) {
        return;
    }
    if (content != g_ServerSide.contentModule) {
        g_ServerSide.contentModule = content;
        g_ServerSide.populationEnabled =
            reinterpret_cast<unsigned char*>(ResolvePdbGlobalAddress(content, "s_SpacePopPopulationEnabled"));
        WriteLogLine(std::string("\"event\":\"random_population_access\",\"ok\":") +
                     (g_ServerSide.populationEnabled != nullptr ? "true" : "false") + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
    if (g_ServerSide.populationEnabled == nullptr || *g_ServerSide.populationEnabled == 0) {
        return;
    }
    const unsigned int before = *g_ServerSide.populationEnabled;
    *g_ServerSide.populationEnabled = 0;
    ++g_ServerSide.populationWrites;
    if (g_ServerSide.populationWrites <= 5) {
        WriteLogLine("\"event\":\"random_population\",\"enabled\":false,\"was\":" + std::to_string(before) +
                     ",\"writes\":" + std::to_string(g_ServerSide.populationWrites) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
}

void KeepPlayerInvulnerable() {
    if (!g_Config.playerInvulnerable || !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (ship == 0 || ship == g_ServerSide.invulnerableShip) {
        return;
    }
    g_ServerSide.invulnerableShip = ship;
    const auto setInvincible = reinterpret_cast<FnSetInvincible>(
        GetProcAddress(GetModuleHandleA("server.dll"), "?SetInvincible@SpaceObj@pub@@YAHI_N0M@Z"));
    const int result = setInvincible != nullptr ? setInvincible(ship, true, false, 0.0f) : -1;
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"player_invulnerable\",\"ok\":%s,\"ship\":%u,\"result\":%d,\"frame\":%d",
                  (setInvincible != nullptr && result == 0) ? "true" : "false", ship, result, g_TotalFrames);
    WriteGameEvent(msg);
    CountGameEvent("player_invulnerable");
}

// ---------------------------------------------------------------------------
// Spawned solar test (solar_spawn) and projectile counts per owner (projectile_count)
// ---------------------------------------------------------------------------
//
// solar_spawn = true (the server role and single player): once the first player's ship is in
// space and slower than solar_spawn_speed m/s, at the latest solar_spawn_wait real seconds after
// the launch, the server spawns a solar with the calls of a random mission's solar
// (CRmRuntimeMachine::SpawnSolar): pub::Reputation::Alloc, SetAffiliation with
// solar_spawn_faction and SetAttitude solar_spawn_attitude (-1) towards the player's reputation (pub::Player::GetRep);
// pub::SpaceObj::CreateSolar with solar_spawn_arch, solar_spawn_loadout, solar_spawn_hitpts and
// the nickname solar_spawn_nickname, solar_spawn_distance metres ahead of the ship along its
// flight (along its nose when it is at rest) and solar_spawn_side metres along its x axis;
// pub::AI::SubmitState with a
// CSetPersonalityParams (state graph NOTHING as LEADER, SetPersonality with the default
// Personality of Common.dll's constructor). Logged as `solar_spawn` with every result and the
// object id. solar_spawn_seconds later `solar_test_done` has the server's beams of the solar,
// the FIREWEAPON packets for it, the size of its CREATESOLAR packets and the player's hull and
// shield at the spawn and at the end.
// Packets (server role, from the packet hook): a CREATESOLAR (wire id 0x0242) or FIREWEAPON
// (0x0102) whose object id, the dword after the id, is the solar's: `solar_create_packet` with
// the size, and the count `solar_fireweapon` (first five logged).
// projectile_count = true (and solar_spawn, every role): the Init entry of Common.dll's CBeam
// vtable (CProjectile::Init, which CBeam does not override) is replaced; each beam is counted
// under its owner id (CProjectile::CreateParms::OwnerID). The owner CreateID(solar_spawn_nickname)
// counts as `solar_projectile` (first five logged). `projectile_summary` at the quit lists the
// owners with their counts.

using FnRepAlloc = int(__cdecl*)(int& rep, const void* name, const void* shortName);
using FnRepSetAffiliation = int(__cdecl*)(const int& rep, const unsigned int& group);
using FnRepSetAttitude = int(__cdecl*)(const int& rep, const int& other, float attitude);
using FnPlayerGetRep = int(__cdecl*)(const unsigned int& player, int& rep);
using FnCreateSolar = int(__cdecl*)(unsigned int& outId, const void* info);
using FnSubmitState = int(__cdecl*)(unsigned int obj, void* op);
using FnGetStateGraph = int(__cdecl*)(const char* name, int graphType);
using FnThiscallNoArgs = void(__fastcall*)(void* self, void* edx);
using FnCreateIdProbe = unsigned int(__cdecl*)(const char* name);
using FnProjectileInit = void(__fastcall*)(void* self, void* edx, const void* parms);

// pub::SpaceObj::SolarInfo (src/include/Server/SpaceObjInfo.h).
struct MtSolarInfo {
    unsigned int controllerId;
    unsigned int solarArchId;
    unsigned int systemId;
    float position[3];
    float orientation[9];
    unsigned int loadoutId;
    unsigned int costume[4];
    unsigned int costumeAccessory[8];
    int costumeAccessoryCount;
    int vibeGroupId;
    unsigned int voiceId;
    unsigned int dockingBaseId;
    unsigned char visitValue;
    int hitPts;
    char nickname[0x44];
    unsigned int markPlayerId;
};
static_assert(sizeof(MtSolarInfo) == 208, "SolarInfo size");

// CSetPersonalityParams (src/include/Common/DirectiveOps.h): CBaseOp (vtable, type, priority),
// then these members; the embedded Personality follows. The buffer is larger than the struct.
constexpr size_t kPersonalityParamsStateGraph = 0x0C;
constexpr size_t kPersonalityParamsContentCallback = 0x10;
constexpr size_t kPersonalityParamsDirectiveCallback = 0x14;
constexpr size_t kPersonalityParamsSetPersonality = 0x18;
// CProjectile::CreateParms::OwnerID: after the 0x5C bytes of CSimple::CreateParms.
constexpr size_t kProjectileParmsOwner = 0x5C;

enum class SolarSpawnState { WaitSpace, WaitSlow, Spawned, Done };

struct SolarSpawnTest {
    SolarSpawnState state = SolarSpawnState::WaitSpace;
    ULONGLONG launchMs = 0;
    ULONGLONG spawnMs = 0;
    unsigned int objectId = 0;
    float hullAtSpawn = -1.0f;
    float shieldAtSpawn = -1.0f;
};
SolarSpawnTest g_SolarSpawn;

struct ProjectileCounts {
    bool hookTried = false;
    FnProjectileInit realInit = nullptr;
    unsigned int solarId = 0;  // CreateID(solar_spawn_nickname)
    std::map<unsigned int, int> perOwner;
    volatile LONG solarFireWeapon = 0;
    volatile LONG solarCreatePackets = 0;
    unsigned long solarCreateSize = 0;
};
ProjectileCounts g_Projectiles;

unsigned int SolarSpawnObjectId() {
    if (g_Projectiles.solarId != 0) {
        return g_Projectiles.solarId;
    }
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    if (createId != nullptr) {
        g_Projectiles.solarId = createId(g_Config.solarSpawnNickname.c_str());
    }
    return g_Projectiles.solarId;
}

void __fastcall HookProjectileInit(void* self, void* edx, const void* parms) {
    const unsigned int owner = *reinterpret_cast<const unsigned int*>(
        static_cast<const unsigned char*>(parms) + kProjectileParmsOwner);
    EnterCriticalSection(&g_Lock);
    const int count = ++g_Projectiles.perOwner[owner];
    LeaveCriticalSection(&g_Lock);
    if (count == 1) {
        WriteLogLine("\"event\":\"projectile_owner\",\"owner\":" + std::to_string(owner) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
    if (owner != 0 && owner == SolarSpawnObjectId()) {
        CountGameEvent("solar_projectile");
        if (count <= 5) {
            WriteLogLine("\"event\":\"solar_projectile\",\"owner\":" + std::to_string(owner) + ",\"n\":" +
                         std::to_string(count) + ",\"frame\":" + std::to_string(g_TotalFrames));
        }
    }
    g_Projectiles.realInit(self, edx, parms);
}

void InstallProjectileCount() {
    if (g_Projectiles.hookTried || !(g_Config.projectileCount || g_Config.solarSpawn)) {
        return;
    }
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    g_Projectiles.hookTried = true;
    void* const init = reinterpret_cast<void*>(GetProcAddress(common, "?Init@CProjectile@@UAEXABUCreateParms@1@@Z"));
    void** const vtable = reinterpret_cast<void**>(GetProcAddress(common, "??_7CBeam@@6B@"));
    int slot = -1;
    for (int i = 0; init != nullptr && vtable != nullptr && i < 64; ++i) {
        if (vtable[i] == init) {
            slot = i;
            break;
        }
    }
    bool ok = false;
    DWORD oldProtect = 0;
    if (slot >= 0 && VirtualProtect(&vtable[slot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        g_Projectiles.realInit = reinterpret_cast<FnProjectileInit>(vtable[slot]);
        vtable[slot] = reinterpret_cast<void*>(&HookProjectileInit);
        DWORD ignored = 0;
        VirtualProtect(&vtable[slot], sizeof(void*), oldProtect, &ignored);
        ok = true;
    }
    WriteLogLine(std::string("\"event\":\"projectile_hook\",\"ok\":") + (ok ? "true" : "false") + ",\"slot\":" +
                 std::to_string(slot) + ",\"solar_id\":" + std::to_string(SolarSpawnObjectId()));
}

void LogProjectileSummary() {
    if (!g_Projectiles.hookTried) {
        return;
    }
    std::string owners;
    EnterCriticalSection(&g_Lock);
    for (const auto& entry : g_Projectiles.perOwner) {
        owners += (owners.empty() ? "" : ",") + std::string("[") + std::to_string(entry.first) + "," +
                  std::to_string(entry.second) + "]";
    }
    const auto solar = g_Projectiles.perOwner.find(g_Projectiles.solarId);
    const int solarCount = solar == g_Projectiles.perOwner.end() ? 0 : solar->second;
    LeaveCriticalSection(&g_Lock);
    WriteLogLine("\"event\":\"projectile_summary\",\"solar_id\":" + std::to_string(g_Projectiles.solarId) +
                 ",\"solar\":" + std::to_string(solarCount) + ",\"owners\":[" + owners + "],\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// Server role: a packet to a client that names the spawned solar.
void NoteSolarPacket(const unsigned char* bytes, unsigned long size) {
    if (!g_Config.solarSpawn || bytes == nullptr || size < 6) {
        return;
    }
    const unsigned int id = static_cast<unsigned int>(bytes[0] | (bytes[1] << 8));
    if (id != 0x0242 && id != 0x0102) {
        return;
    }
    unsigned int objectId = 0;
    std::memcpy(&objectId, bytes + 2, 4);
    if (objectId == 0 || objectId != SolarSpawnObjectId()) {
        return;
    }
    if (id == 0x0242) {
        InterlockedIncrement(&g_Projectiles.solarCreatePackets);
        g_Projectiles.solarCreateSize = size;
        WriteGameEvent("\"event\":\"solar_create_packet\",\"object\":" + std::to_string(objectId) + ",\"size\":" +
                       std::to_string(size) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("solar_create_packet");
        return;
    }
    const LONG count = InterlockedIncrement(&g_Projectiles.solarFireWeapon);
    CountGameEvent("solar_fireweapon");
    if (count <= 5) {
        WriteLogLine("\"event\":\"solar_fireweapon\",\"object\":" + std::to_string(objectId) + ",\"n\":" +
                     std::to_string(count) + ",\"size\":" + std::to_string(size) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
}

void ReadShipHealth(unsigned int ship, float& hull, float& shield) {
    hull = -1.0f;
    shield = -1.0f;
    float maximum = 0.0f;
    bool up = false;
    if (ship == 0 || g_TraceFns.getHealth == nullptr || g_TraceFns.getHealth(ship, hull, maximum) != 0) {
        hull = -1.0f;
    }
    if (ship == 0 || g_TraceFns.getShieldHealth == nullptr ||
        g_TraceFns.getShieldHealth(ship, shield, maximum, up) != 0) {
        shield = -1.0f;
    }
}

// The spawn of the section comment; false when an export is missing or a call fails.
bool SpawnTestSolar(unsigned int playerId, unsigned int ship, unsigned int system) {
    HMODULE server = GetModuleHandleA("server.dll");
    HMODULE common = GetModuleHandleA("common.dll");
    const auto repAlloc = reinterpret_cast<FnRepAlloc>(GetProcAddress(server, "?Alloc@Reputation@pub@@YAHAAHABUFmtStr@@1@Z"));
    const auto repSetAffiliation = reinterpret_cast<FnRepSetAffiliation>(
        GetProcAddress(server, "?SetAffiliation@Reputation@pub@@YAHABHABI@Z"));
    const auto repSetAttitude = reinterpret_cast<FnRepSetAttitude>(
        GetProcAddress(server, "?SetAttitude@Reputation@pub@@YAHABH0M@Z"));
    const auto playerGetRep = reinterpret_cast<FnPlayerGetRep>(GetProcAddress(server, "?GetRep@Player@pub@@YAHABIAAH@Z"));
    const auto repGetGroup = reinterpret_cast<FnIdByName>(
        GetProcAddress(server, "?GetReputationGroup@Reputation@pub@@YAHAAIPBD@Z"));
    const auto createSolar = reinterpret_cast<FnCreateSolar>(
        GetProcAddress(server, "?CreateSolar@SpaceObj@pub@@YAHAAIABUSolarInfo@12@@Z"));
    const auto submitState = reinterpret_cast<FnSubmitState>(
        GetProcAddress(server, "?SubmitState@AI@pub@@YA?AW4OpRtype@12@IPAVCBaseOp@12@@Z"));
    const auto getStateGraph = reinterpret_cast<FnGetStateGraph>(
        GetProcAddress(common, "?GetStateGraph@StateGraph@pub@@YAHPBDW4Type@12@@Z"));
    const auto paramsCtor = reinterpret_cast<FnThiscallNoArgs>(
        GetProcAddress(common, "??0CSetPersonalityParams@AI@pub@@QAE@XZ"));
    const auto createId = reinterpret_cast<FnCreateIdProbe>(GetProcAddress(common, "?CreateID@@YAIPBD@Z"));
    if (!repAlloc || !repSetAffiliation || !repSetAttitude || !playerGetRep || !repGetGroup || !createSolar || !submitState ||
        !getStateGraph || !paramsCtor || !createId) {
        WriteGameEvent("\"event\":\"solar_spawn\",\"ok\":false,\"detail\":\"exports\"");
        return false;
    }
    float shipPos[3] = {};
    float rot[9] = {};
    if (g_TraceFns.getLocation(ship, shipPos, rot) != 0) {
        return false;
    }

    // FmtStr: list head, mad-lib id, 14 counters; all zero is the empty string.
    unsigned char emptyName[24] = {};
    int rep = 0;
    const int allocResult = repAlloc(rep, emptyName, emptyName);
    unsigned int group = 0;
    const int groupResult = repGetGroup(group, g_Config.solarSpawnFaction.c_str());
    const int affiliationResult = groupResult == 0 ? repSetAffiliation(rep, group) : -1;
    int playerRep = 0;
    const int getRepResult = playerGetRep(playerId, playerRep);
    const int attitudeResult = getRepResult == 0 ? repSetAttitude(rep, playerRep, (float)g_Config.solarSpawnAttitude) : -1;

    // Ahead along the ship's flight (its nose when it is at rest), then sideways along its x axis.
    double forward[3] = {-rot[2], -rot[5], -rot[8]};
    const double side[3] = {rot[0], rot[3], rot[6]};
    float linear[3] = {};
    float angular[3] = {};
    if (g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(ship, linear, angular) == 0) {
        const double speed = std::sqrt(linear[0] * linear[0] + linear[1] * linear[1] + linear[2] * linear[2]);
        if (speed > 1.0) {
            for (int axis = 0; axis < 3; ++axis) {
                forward[axis] = linear[axis] / speed;
            }
        }
    }
    MtSolarInfo info = {};
    info.solarArchId = createId(g_Config.solarSpawnArch.c_str());
    info.loadoutId = createId(g_Config.solarSpawnLoadout.c_str());
    info.systemId = system;
    for (int axis = 0; axis < 3; ++axis) {
        info.position[axis] = static_cast<float>(shipPos[axis] + g_Config.solarSpawnDistance * forward[axis] +
                                                 g_Config.solarSpawnSide * side[axis]);
    }
    info.orientation[0] = info.orientation[4] = info.orientation[8] = 1.0f;
    info.vibeGroupId = rep;
    info.hitPts = g_Config.solarSpawnHitPts;
    strncpy_s(info.nickname, g_Config.solarSpawnNickname.c_str(), _TRUNCATE);
    unsigned int objectId = 0;
    const int createResult = createSolar(objectId, &info);

    int stateResult = -1;
    int stateGraph = -1;
    if (createResult == 0) {
        alignas(16) static unsigned char params[0x4000];
        std::memset(params, 0, sizeof(params));
        paramsCtor(params, nullptr);
        stateGraph = getStateGraph("NOTHING", 0);  // pub::StateGraph::LEADER
        std::memcpy(params + kPersonalityParamsStateGraph, &stateGraph, 4);
        std::memset(params + kPersonalityParamsContentCallback, 0, 4);
        std::memset(params + kPersonalityParamsDirectiveCallback, 0, 4);
        params[kPersonalityParamsSetPersonality] = 1;
        stateResult = submitState(objectId, params);
    }
    g_SolarSpawn.objectId = createResult == 0 ? objectId : 0;
    ReadShipHealth(ship, g_SolarSpawn.hullAtSpawn, g_SolarSpawn.shieldAtSpawn);
    const bool ok = allocResult == 0 && affiliationResult == 0 && attitudeResult == 0 && createResult == 0 &&
                    stateResult == 0;
    char msg[640];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"solar_spawn\",\"ok\":%s,\"object\":%u,\"expected_id\":%u,\"arch\":\"%s\",\"loadout\":\"%s\","
                  "\"pos\":[%.1f,%.1f,%.1f],\"ship_pos\":[%.1f,%.1f,%.1f],\"rep\":%d,\"player_rep\":%d,\"alloc\":%d,"
                  "\"group\":%d,\"affiliation\":%d,\"get_rep\":%d,\"attitude\":%d,\"create\":%d,\"state_graph\":%d,\"submit_state\":%d,"
                  "\"hull\":%.1f,\"shield\":%.1f,\"frame\":%d",
                  ok ? "true" : "false", objectId, SolarSpawnObjectId(), g_Config.solarSpawnArch.c_str(),
                  g_Config.solarSpawnLoadout.c_str(), info.position[0], info.position[1], info.position[2], shipPos[0],
                  shipPos[1], shipPos[2], rep, playerRep, allocResult, groupResult, affiliationResult, getRepResult, attitudeResult,
                  createResult, stateGraph, stateResult, g_SolarSpawn.hullAtSpawn, g_SolarSpawn.shieldAtSpawn,
                  g_TotalFrames);
    WriteGameEvent(msg);
    CountGameEvent("solar_spawn");
    return ok;
}

void SolarSpawnTick() {
    if (!g_Config.solarSpawn || g_SolarSpawn.state == SolarSpawnState::Done || !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    unsigned int system = 0;
    unsigned int base = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (g_TraceFns.getSystem(playerId, system) != 0) {
        system = 0;
    }
    if (g_TraceFns.getBase(playerId, base) != 0) {
        base = 0;
    }
    const ULONGLONG nowMs = GetTickCount64();
    switch (g_SolarSpawn.state) {
    case SolarSpawnState::WaitSpace:
        if (ship != 0 && base == 0) {
            g_SolarSpawn.state = SolarSpawnState::WaitSlow;
            g_SolarSpawn.launchMs = nowMs;
        }
        break;
    case SolarSpawnState::WaitSlow: {
        if (ship == 0 || base != 0) {
            g_SolarSpawn.state = SolarSpawnState::WaitSpace;
            break;
        }
        float linear[3] = {};
        float angular[3] = {};
        double speed = 1.0e9;
        if (g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(ship, linear, angular) == 0) {
            speed = std::sqrt(linear[0] * linear[0] + linear[1] * linear[1] + linear[2] * linear[2]);
        }
        // At least 2 s after the launch: the launch sequence still moves the ship at first.
        const bool settled = nowMs - g_SolarSpawn.launchMs > 2000 && speed < g_Config.solarSpawnSpeed;
        const bool late = nowMs - g_SolarSpawn.launchMs > static_cast<ULONGLONG>(g_Config.solarSpawnWait * 1000.0);
        if (!settled && !late) {
            break;
        }
        g_SolarSpawn.spawnMs = nowMs;
        SpawnTestSolar(playerId, ship, system);
        g_SolarSpawn.state = g_SolarSpawn.objectId != 0 ? SolarSpawnState::Spawned : SolarSpawnState::Done;
        break;
    }
    case SolarSpawnState::Spawned: {
        if (nowMs - g_SolarSpawn.spawnMs < static_cast<ULONGLONG>(g_Config.solarSpawnSeconds * 1000.0)) {
            break;
        }
        g_SolarSpawn.state = SolarSpawnState::Done;
        float hull = -1.0f;
        float shield = -1.0f;
        ReadShipHealth(ship, hull, shield);
        float solarHull = -1.0f;
        float solarShield = -1.0f;
        ReadShipHealth(g_SolarSpawn.objectId, solarHull, solarShield);
        EnterCriticalSection(&g_Lock);
        const auto solar = g_Projectiles.perOwner.find(g_SolarSpawn.objectId);
        const int serverBeams = solar == g_Projectiles.perOwner.end() ? 0 : solar->second;
        LeaveCriticalSection(&g_Lock);
        char msg[480];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"solar_test_done\",\"object\":%u,\"server_beams\":%d,\"fireweapon\":%ld,"
                      "\"create_packets\":%ld,\"create_size\":%lu,\"hull_at_spawn\":%.1f,\"shield_at_spawn\":%.1f,"
                      "\"hull\":%.1f,\"shield\":%.1f,\"solar_hull\":%.1f,\"frame\":%d",
                      g_SolarSpawn.objectId, serverBeams, g_Projectiles.solarFireWeapon,
                      g_Projectiles.solarCreatePackets, g_Projectiles.solarCreateSize, g_SolarSpawn.hullAtSpawn,
                      g_SolarSpawn.shieldAtSpawn, hull, shield, solarHull, g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("solar_test_done");
        break;
    }
    case SolarSpawnState::Done:
        break;
    }
}

// ---------------------------------------------------------------------------
// Server log lines and watched objects (server role and single player)
// ---------------------------------------------------------------------------
//
// The server role's FDUMP lines: dacom.dll's g_Fdump (the function pointer every module's FDUMP
// calls) is replaced by HookFdump, which formats the line, passes it on to the function it
// replaced as one "%s" argument and logs the lines of the server's report checks:
// "LOG: anticheat <check> by ... client <n>: <finding>, hit <h>: <detail>" as `anticheat` (kind
// <check>, `finding`, `hit`, `text`; counted as `anticheat` and `anticheat.<check>`) and the
// original detector's "Possible cheating detected" as `cheat_detected`. A module that sets
// g_Fdump again is wrapped again on the next frame.
// watch_object = <label>, <object>: the object's hull (pub::SpaceObj::GetHealth), shield and
// position, logged as `watch` (kind <label>) at the first read, when the hull or the shield
// changes by more than 0.01, when the object has moved more than 100 m since the last line, and
// once when it is gone.

using FnFdump = void(__cdecl*)(int flags, const char* format, ...);
FnFdump* g_FdumpSlot = nullptr;
FnFdump g_RealFdump = nullptr;

void NoteServerLogLine(const char* text) {
    static const char kAnticheat[] = "LOG: anticheat ";
    const char* line = std::strstr(text, kAnticheat);
    if (line != nullptr) {
        const char* check = line + sizeof(kAnticheat) - 1;
        const char* checkEnd = std::strchr(check, ' ');
        const std::string checkName = checkEnd != nullptr ? std::string(check, checkEnd) : std::string(check);
        std::string finding;
        int hit = 0;
        const char* colon = std::strstr(check, ": ");
        if (colon != nullptr) {
            const char* body = colon + 2;
            const char* comma = std::strchr(body, ',');
            finding = comma != nullptr ? std::string(body, comma) : std::string(body);
            const char* hitText = std::strstr(body, "hit ");
            if (hitText != nullptr) {
                hit = std::atoi(hitText + 4);
            }
        }
        std::string trimmed = Trim(text);
        WriteGameEvent("\"event\":\"anticheat\",\"kind\":\"" + JsonEscape(checkName) + "\",\"finding\":\"" +
                       JsonEscape(finding) + "\",\"hit\":" + std::to_string(hit) + ",\"text\":\"" +
                       JsonEscape(trimmed) + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("anticheat");
        CountGameEvent("anticheat." + checkName);
        return;
    }
    if (std::strstr(text, "Possible cheating detected") != nullptr) {
        WriteGameEvent("\"event\":\"cheat_detected\",\"text\":\"" + JsonEscape(Trim(text)) + "\",\"frame\":" +
                       std::to_string(g_TotalFrames));
        CountGameEvent("cheat_detected");
    }
}

void __cdecl HookFdump(int flags, const char* format, ...) {
    char text[8192];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format != nullptr ? format : "", args);
    va_end(args);
    NoteServerLogLine(text);
    if (g_RealFdump != nullptr) {
        g_RealFdump(flags, "%s", text);
    }
}

void KeepFdumpHooked() {
    if (g_FdumpSlot == nullptr) {
        HMODULE dacom = GetModuleHandleA("dacom.dll");
        if (dacom == nullptr) {
            return;
        }
        g_FdumpSlot = reinterpret_cast<FnFdump*>(GetProcAddress(dacom, "g_Fdump"));
        WriteLogLine(std::string("\"event\":\"fdump_hook\",\"ok\":") + (g_FdumpSlot != nullptr ? "true" : "false"));
        if (g_FdumpSlot == nullptr) {
            g_FdumpSlot = reinterpret_cast<FnFdump*>(1);
        }
    }
    if (g_FdumpSlot == reinterpret_cast<FnFdump*>(1) || *g_FdumpSlot == &HookFdump) {
        return;
    }
    g_RealFdump = *g_FdumpSlot;
    *g_FdumpSlot = &HookFdump;
}

struct WatchState {
    bool logged = false;
    bool gone = false;
    unsigned int id = 0;
    float hull = 0.0f;
    float shield = 0.0f;
    float pos[3] = {};
};
std::vector<WatchState> g_WatchStates;

void WatchObjectsTick() {
    if (g_Config.watchObjects.empty() || !ResolveTraceExports()) {
        return;
    }
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    g_WatchStates.resize(g_Config.watchObjects.size());
    for (size_t i = 0; i < g_Config.watchObjects.size(); ++i) {
        const ProbeConfig::WatchObject& spec = g_Config.watchObjects[i];
        WatchState& state = g_WatchStates[i];
        unsigned int id = 0;
        if (spec.object == "player") {
            if (g_TraceFns.getShip(GamePlayerId(), id) != 0) {
                id = 0;
            }
        } else if (spec.object.rfind("id:", 0) == 0) {
            id = createId != nullptr ? createId(spec.object.substr(3).c_str()) : 0;
        } else {
            id = static_cast<unsigned int>(std::strtoul(spec.object.c_str(), nullptr, 0));
        }
        float hull = 0.0f;
        float maximum = 0.0f;
        float pos[3] = {};
        float rot[9] = {};
        const bool alive = id != 0 && g_TraceFns.getHealth(id, hull, maximum) == 0 &&
                           g_TraceFns.getLocation(id, pos, rot) == 0;
        float shield = -1.0f;
        float shieldMax = 0.0f;
        bool shieldUp = false;
        if (alive && g_TraceFns.getShieldHealth(id, shield, shieldMax, shieldUp) != 0) {
            shield = -1.0f;
        }
        if (!alive) {
            if (state.logged && !state.gone) {
                state.gone = true;
                WriteGameEvent("\"event\":\"watch\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"id\":" +
                               std::to_string(state.id) + ",\"gone\":true,\"frame\":" + std::to_string(g_TotalFrames));
            }
            continue;
        }
        const double dx = pos[0] - state.pos[0];
        const double dy = pos[1] - state.pos[1];
        const double dz = pos[2] - state.pos[2];
        const bool changed = !state.logged || state.gone || id != state.id || std::fabs(hull - state.hull) > 0.01f ||
                             std::fabs(shield - state.shield) > 0.01f || dx * dx + dy * dy + dz * dz > 10000.0;
        if (!changed) {
            continue;
        }
        state = {true, false, id, hull, shield, {pos[0], pos[1], pos[2]}};
        char msg[360];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"watch\",\"kind\":\"%s\",\"id\":%u,\"hull\":%.2f,\"max\":%.2f,\"shield\":%.2f,"
                      "\"pos\":[%.1f,%.1f,%.1f],\"frame\":%d",
                      JsonEscape(spec.label).c_str(), id, hull, maximum, shield, pos[0], pos[1], pos[2], g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("watch." + spec.label);
    }
}

struct ReadValueState {
    HMODULE module = nullptr;
    const void* address = nullptr;
    bool logged = false;
    std::string last;
    int changes = 0;
};
std::vector<ReadValueState> g_ReadValueStates;

std::string FormatReadValue(const std::string& type, const void* address) {
    char buf[64];
    if (type == "double") {
        std::snprintf(buf, sizeof(buf), "%.17g", *static_cast<const double*>(address));
    } else if (type == "int") {
        std::snprintf(buf, sizeof(buf), "%d", *static_cast<const int*>(address));
    } else if (type == "byte") {
        std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned int>(*static_cast<const unsigned char*>(address)));
    } else if (type == "bool") {
        return *static_cast<const unsigned char*>(address) != 0 ? "true" : "false";
    } else {
        std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(*static_cast<const float*>(address)));
    }
    return buf;
}

void ReadValuesTick() {
    if (g_Config.readValues.empty()) {
        return;
    }
    g_ReadValueStates.resize(g_Config.readValues.size());
    for (size_t i = 0; i < g_Config.readValues.size(); ++i) {
        const ProbeConfig::ReadValue& spec = g_Config.readValues[i];
        ReadValueState& state = g_ReadValueStates[i];
        HMODULE mod = GetModuleHandleA(spec.module.c_str());
        if (mod == nullptr) {
            continue;
        }
        if (mod != state.module) {
            state.module = mod;
            state.address = reinterpret_cast<const void*>(ResolvePdbGlobalAddress(mod, spec.symbol));
            state.logged = false;
            WriteLogLine("\"event\":\"read_value_access\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"module\":\"" +
                         JsonEscape(spec.module) + "\",\"symbol\":\"" + JsonEscape(spec.symbol) + "\",\"ok\":" +
                         (state.address != nullptr ? "true" : "false") + ",\"frame\":" +
                         std::to_string(g_TotalFrames));
        }
        if (state.address == nullptr) {
            continue;
        }
        const std::string value = FormatReadValue(spec.type, state.address);
        if (state.logged && value == state.last) {
            continue;
        }
        if (state.logged) {
            ++state.changes;
        }
        state.logged = true;
        state.last = value;
        WriteLogLine("\"event\":\"read_value\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"module\":\"" +
                     JsonEscape(spec.module) + "\",\"symbol\":\"" + JsonEscape(spec.symbol) + "\",\"type\":\"" +
                     JsonEscape(spec.type) + "\",\"value\":" + value + ",\"change\":" +
                     std::to_string(state.changes) + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
}

// The server-side settings and the global reads of one frame. A multiplayer client runs no
// server: random population and invulnerability apply in the server's process or in single
// player only.
void ClientReportTick();

extern int g_VirtMouseX;
extern int g_VirtMouseY;

// log_hover = true: the interface object under the cursor (s_Hover), logged as `hover` with its
// name, class and parent at every change (the client and single player).
HWND ResolveMainWindow();

// log_throttle = true: the client ship's throttle (IObjInspect::GetThrottle), logged as
// `ship_throttle` when it changes by more than 0.01.
void ThrottleLogTick() {
    static float s_Last = -100.0f;
    if (!g_Config.logThrottle || g_ProbeRole == "server") {
        return;
    }
    float throttle = 0.0f;
    if (!ReadClientShipThrottle(throttle) || std::fabs(throttle - s_Last) <= 0.01f) {
        return;
    }
    s_Last = throttle;
    char msg[120];
    std::snprintf(msg, sizeof(msg), "\"event\":\"ship_throttle\",\"value\":%.3f,\"frame\":%d", throttle,
                  g_TotalFrames);
    WriteLogLine(msg);
}

// log_window = true: the game window at every change (`window_state`: style, extended style, the
// window and client rectangles in screen pixels, the rectangle and work area of its monitor, the
// cursor clip, whether it is the foreground window and whether it is minimised) and the frames of
// each real second (`fps`).
void WindowLogTick() {
    static std::string s_Last;
    static ULONGLONG s_SecondStart = 0;
    static int s_SecondFrames = 0;
    if (!g_Config.logWindow || g_ProbeRole == "server") {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (s_SecondStart == 0) {
        s_SecondStart = now;
    }
    ++s_SecondFrames;
    if (now - s_SecondStart >= 1000) {
        WriteLogLine("\"event\":\"fps\",\"frames\":" + std::to_string(s_SecondFrames) + ",\"ms\":" +
                     std::to_string(now - s_SecondStart) + ",\"frame\":" + std::to_string(g_TotalFrames));
        s_SecondStart = now;
        s_SecondFrames = 0;
    }
    HWND hwnd = ResolveMainWindow();
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }
    RECT window = {};
    RECT client = {};
    GetWindowRect(hwnd, &window);
    GetClientRect(hwnd, &client);
    POINT origin = {0, 0};
    ClientToScreen(hwnd, &origin);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT clip = {};
    GetClipCursor(&clip);
    const LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    const LONG exStyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
    char body[640];
    std::snprintf(body, sizeof(body),
                  "\"style\":\"0x%08lX\",\"ex_style\":\"0x%08lX\",\"window\":[%ld,%ld,%ld,%ld],\"client\":[%ld,%ld,%ld,%ld],"
                  "\"monitor\":[%ld,%ld,%ld,%ld],\"work\":[%ld,%ld,%ld,%ld],\"clip\":[%ld,%ld,%ld,%ld],"
                  "\"foreground\":%s,\"iconic\":%s,\"topmost\":%s,\"caption\":%s,\"popup\":%s",
                  static_cast<unsigned long>(style), static_cast<unsigned long>(exStyle), window.left, window.top,
                  window.right, window.bottom, origin.x, origin.y, origin.x + client.right, origin.y + client.bottom,
                  monitor.rcMonitor.left, monitor.rcMonitor.top, monitor.rcMonitor.right, monitor.rcMonitor.bottom,
                  monitor.rcWork.left, monitor.rcWork.top, monitor.rcWork.right, monitor.rcWork.bottom, clip.left,
                  clip.top, clip.right, clip.bottom, GetForegroundWindow() == hwnd ? "true" : "false",
                  IsIconic(hwnd) ? "true" : "false", (exStyle & WS_EX_TOPMOST) != 0 ? "true" : "false",
                  (style & WS_CAPTION) == WS_CAPTION ? "true" : "false", (style & WS_POPUP) != 0 ? "true" : "false");
    if (s_Last == body) {
        return;
    }
    s_Last = body;
    WriteLogLine(std::string("\"event\":\"window_state\",") + body + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("window_state");
}

// Brings the game's window to the front: SetForegroundWindow with the input of the foreground
// window's thread joined to the calling thread for the call (Windows refuses the call to a
// process that is not in front otherwise).
BOOL ActivateGameWindow(HWND hwnd) {
    const DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const DWORD ownThread = GetCurrentThreadId();
    const bool joined = foregroundThread != 0 && foregroundThread != ownThread &&
                        AttachThreadInput(foregroundThread, ownThread, TRUE) != FALSE;
    const BOOL ok = SetForegroundWindow(hwnd);
    if (joined) {
        AttachThreadInput(foregroundThread, ownThread, FALSE);
    }
    return ok;
}

// `window` with do = deactivate and reactivate_after = <s>: a thread of the probe, on the real
// clock and independent of the game's frames, captures the game window every capture_every
// seconds (default 1) while it is inactive (PrintWindow with PW_RENDERFULLCONTENT, which takes
// the composed picture of a Direct3D window), logs `inactive_capture` (index, real ms since the
// deactivation, the probe's frame count, whether the game is the foreground window, ok, an
// FNV-1a hash and the mean brightness of the pixels) and saves the picture as
// <capture_path>_<index>.png when capture_path is given; after reactivate_after seconds it
// brings the game's window back (`window_action` with do = reactivate). The frame count shows
// whether the game presented frames meanwhile, the hashes whether the picture changed.
HRESULT SaveBgraPngWic(const std::string& outPath, uint32_t width, uint32_t height, uint8_t* bgraData);
std::string ResolveOutputPath(const std::string& rawPath);

// Captures a window into a 32-bit DIB: with clientOnly its client area as the screen shows it
// (BitBlt from the screen; a window on top would be captured instead), otherwise the whole
// window with PrintWindow (PW_RENDERFULLCONTENT). Computes an FNV-1a
// hash of the colour bytes and their mean, and saves the picture as <name>.png in the output
// folder when name is not empty. Runs on any thread; COM must be initialised for the PNG.
bool CaptureWindowPicture(HWND hwnd, bool clientOnly, const std::string& name, unsigned int& hash, double& mean) {
    hash = 2166136261u;
    mean = 0.0;
    RECT rect = {};
    if (clientOnly) {
        GetClientRect(hwnd, &rect);
    } else {
        GetWindowRect(hwnd, &rect);
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
        return false;
    }
    bool ok = false;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap != nullptr && bits != nullptr) {
        HGDIOBJ old = SelectObject(memory, bitmap);
        // PW_CLIENTONLY (1) | PW_RENDERFULLCONTENT (2).
        if (clientOnly) {
            // The client area as the screen shows it (PrintWindow gives black for the game's
            // Direct3D 9 window).
            POINT origin = {0, 0};
            ClientToScreen(hwnd, &origin);
            ok = BitBlt(memory, 0, 0, width, height, screen, origin.x, origin.y, SRCCOPY) != FALSE;
        } else {
            // PW_RENDERFULLCONTENT (2).
            ok = PrintWindow(hwnd, memory, 0x2u) != FALSE;
        }
        GdiFlush();
        uint8_t* pixels = static_cast<uint8_t*>(bits);
        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        unsigned long long sum = 0;
        for (size_t i = 0; i < count; ++i) {
            pixels[i * 4 + 3] = 0xFF;
            for (int c = 0; c < 3; ++c) {
                hash = (hash ^ pixels[i * 4 + c]) * 16777619u;
            }
            sum += pixels[i * 4] + pixels[i * 4 + 1] + pixels[i * 4 + 2];
        }
        mean = static_cast<double>(sum) / (3.0 * static_cast<double>(count));
        if (ok && !name.empty()) {
            SaveBgraPngWic(ResolveOutputPath(name + ".png"), static_cast<uint32_t>(width),
                           static_cast<uint32_t>(height), pixels);
        }
        SelectObject(memory, old);
    }
    if (bitmap != nullptr) {
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

struct InactiveWatch {
    HWND hwnd = nullptr;
    double seconds = 0.0;
    double every = 1.0;
    std::string capturePath;
    int stepOrder = 0;
};

DWORD WINAPI InactiveWatchThread(LPVOID param) {
    const InactiveWatch copy = *static_cast<InactiveWatch*>(param);
    delete static_cast<InactiveWatch*>(param);
    const InactiveWatch* const watch = &copy;
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const ULONGLONG start = GetTickCount64();
    const ULONGLONG total = static_cast<ULONGLONG>(watch->seconds * 1000.0);
    const ULONGLONG every = static_cast<ULONGLONG>(watch->every * 1000.0) > 50 ? static_cast<ULONGLONG>(watch->every * 1000.0) : 50;
    for (int index = 0;; ++index) {
        const ULONGLONG elapsed = GetTickCount64() - start;
        if (elapsed >= total) {
            break;
        }
        unsigned int hash = 0;
        double mean = 0.0;
        const bool ok = CaptureWindowPicture(watch->hwnd, true,
                                             watch->capturePath.empty() ? std::string()
                                                                        : watch->capturePath + "_" + std::to_string(index),
                                             hash, mean);
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"inactive_capture\",\"index\":%d,\"ms\":%llu,\"frames\":%d,"
                      "\"foreground_is_game\":%s,\"ok\":%s,\"hash\":\"%08x\",\"mean\":%.2f,\"step\":%d",
                      index, static_cast<unsigned long long>(elapsed), g_TotalFrames,
                      GetForegroundWindow() == watch->hwnd ? "true" : "false", ok ? "true" : "false", hash, mean,
                      watch->stepOrder);
        WriteLogLine(msg);
        CountGameEvent("inactive_capture");
        const ULONGLONG next = static_cast<ULONGLONG>(index + 1) * every;
        const ULONGLONG now = GetTickCount64() - start;
        if (next > now) {
            Sleep(static_cast<DWORD>((next < total ? next : total) - now));
        }
    }
    const BOOL ok = ActivateGameWindow(watch->hwnd);
    WriteLogLine("\"event\":\"window_action\",\"do\":\"reactivate\",\"ok\":" + std::string(ok ? "true" : "false") +
                 ",\"foreground_is_game\":" + (GetForegroundWindow() == watch->hwnd ? "true" : "false") +
                 ",\"frames\":" + std::to_string(g_TotalFrames) + ",\"step\":" + std::to_string(watch->stepOrder));
    CountGameEvent("window_reactivated");
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

// server_window_capture = <s> (FLServer): a thread of the probe finds FLServer's main window
// (the top-level window of this process with a status bar, msctls_statusbar32) and every that
// many real seconds logs `server_status_bar` with the status bar's panes (SB_GETPARTS, then
// SB_GETTEXTW of each, through SendMessageTimeout so that a busy window thread cannot hold the
// probe) and saves the window as server_window_<n>.png in the output folder (PrintWindow); the
// window is restored without activation first when it is minimised. Up to 40 captures.
// The status bar messages of commctrl.h, which the probe does not include.
constexpr UINT STATUS_GETPARTS = WM_USER + 6;
constexpr UINT STATUS_GETTEXTLENGTHW = WM_USER + 12;
constexpr UINT STATUS_GETTEXTW = WM_USER + 13;

struct ServerWindowFind {
    DWORD pid = 0;
    HWND frame = nullptr;
    HWND statusBar = nullptr;
};

BOOL CALLBACK FindServerStatusChild(HWND child, LPARAM param) {
    char cls[64] = {};
    GetClassNameA(child, cls, sizeof(cls));
    if (_stricmp(cls, "msctls_statusbar32") == 0) {
        *reinterpret_cast<HWND*>(param) = child;
        return FALSE;
    }
    return TRUE;
}

BOOL CALLBACK FindServerFrame(HWND hwnd, LPARAM param) {
    ServerWindowFind* find = reinterpret_cast<ServerWindowFind*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != find->pid) {
        return TRUE;
    }
    HWND status = nullptr;
    EnumChildWindows(hwnd, &FindServerStatusChild, reinterpret_cast<LPARAM>(&status));
    if (status == nullptr) {
        return TRUE;
    }
    find->frame = hwnd;
    find->statusBar = status;
    return FALSE;
}

DWORD WINAPI ServerWindowWatchThread(LPVOID) {
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const DWORD every = static_cast<DWORD>(g_Config.serverWindowCaptureSeconds * 1000.0);
    for (int index = 0; index < 40; ++index) {
        Sleep(every);
        ServerWindowFind find;
        find.pid = GetCurrentProcessId();
        EnumWindows(&FindServerFrame, reinterpret_cast<LPARAM>(&find));
        if (find.frame == nullptr) {
            WriteLogLine("\"event\":\"server_status_bar\",\"index\":" + std::to_string(index) + ",\"found\":false");
            continue;
        }
        if (IsIconic(find.frame)) {
            ShowWindow(find.frame, SW_SHOWNOACTIVATE);
            Sleep(300);
        }
        DWORD_PTR parts = 0;
        int rights[32] = {};
        SendMessageTimeoutW(find.statusBar, STATUS_GETPARTS, 32, reinterpret_cast<LPARAM>(rights), SMTO_ABORTIFHUNG,
                            1000, &parts);
        std::string panes;
        for (int part = 0; part < static_cast<int>(parts) && part < 32; ++part) {
            wchar_t textBuf[256] = {};
            DWORD_PTR lengthResult = 0;
            SendMessageTimeoutW(find.statusBar, STATUS_GETTEXTLENGTHW, static_cast<WPARAM>(part), 0, SMTO_ABORTIFHUNG,
                                1000, &lengthResult);
            if (LOWORD(lengthResult) < 255) {
                DWORD_PTR ignored = 0;
                SendMessageTimeoutW(find.statusBar, STATUS_GETTEXTW, static_cast<WPARAM>(part),
                                    reinterpret_cast<LPARAM>(textBuf), SMTO_ABORTIFHUNG, 1000, &ignored);
            }
            char utf8[512] = {};
            WideCharToMultiByte(CP_UTF8, 0, textBuf, -1, utf8, sizeof(utf8), nullptr, nullptr);
            panes += std::string(part == 0 ? "" : ",") + "{\"right\":" + std::to_string(rights[part]) +
                     ",\"text\":\"" + JsonEscape(utf8) + "\"}";
        }
        unsigned int hash = 0;
        double mean = 0.0;
        // The server has no output folder of its own: the pictures go beside its probe log.
        std::string name = "server_window_" + std::to_string(index);
        const size_t slash = g_LogPath.find_last_of("\\/");
        if (g_OutDir.empty() && slash != std::string::npos) {
            name = g_LogPath.substr(0, slash + 1) + name;
        }
        const bool ok = CaptureWindowPicture(find.frame, false, name, hash, mean);
        RECT rect = {};
        GetWindowRect(find.frame, &rect);
        WriteLogLine("\"event\":\"server_status_bar\",\"index\":" + std::to_string(index) +
                     ",\"found\":true,\"parts\":" + std::to_string(static_cast<int>(parts)) + ",\"panes\":[" + panes +
                     "],\"window\":[" + std::to_string(rect.left) + "," + std::to_string(rect.top) + "," +
                     std::to_string(rect.right) + "," + std::to_string(rect.bottom) + "],\"capture\":" +
                     (ok ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("server_status_bar");
    }
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

// The step `server_window` of a multiplayer client: a request in shared memory of this session
// (a named file mapping and event, no socket) that the server's probe answers on a thread of its
// own: it shows the window without activation when it is minimised, switches FLServer's view
// when another one is asked for (WM_COMMAND 32780 CMD_VIEW_STATUS_SUMMARY or 32781
// CMD_VIEW_CONSOLE; both toggle, so the command goes only when the other view is active: the
// summary form has no WS_THICKFRAME), waits 700 ms for the repaint, gives the window the
// request's size when it has one (SetWindowPos without activation, 500 ms more), scrolls the
// console to its end when asked, saves the window at the request's path (PrintWindow; with
// `tries` the brightest of that many captures) and logs `server_window`.
enum ServerWindowView { SERVER_VIEW_CURRENT = 0, SERVER_VIEW_SUMMARY = 1, SERVER_VIEW_CONSOLE = 2 };
constexpr int SERVER_WINDOW_REQUESTS = 8;
struct ServerWindowRequest {
    LONG view;
    LONG width;   // the window's size before the capture; 0: as it is
    LONG height;
    LONG scrollEnd;  // the console scrolled to its last line
    LONG tries;      // captures taken; the brightest is kept
    LONG command;    // a WM_COMMAND id posted to the frame before the capture; 0: none
    LONG commandWaitMs;
    char path[520];  // absolute, without the extension .png
};

// The visible top-level windows of this process.
std::vector<HWND> ProcessTopWindows() {
    std::vector<HWND> windows;
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
                reinterpret_cast<std::vector<HWND>*>(param)->push_back(hwnd);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows;
}

// `command` of a server_window request: the menu item's state after the frame has run its
// update handlers for the item's popup (WM_INITMENUPOPUP, as when the menu opens), then the
// command posted to the frame (MFC routes it to the active view first), then every top-level
// window of the process that is new after `commandWaitMs`: logged with class and title, the
// first saved as `<path>_command.png` (PrintWindow) and closed (WM_CLOSE), so that a dialog does
// not stay open. Logs `server_window_command`.
void RunServerWindowCommand(HWND frame, LONG command, LONG waitMs, const std::string& path) {
    std::string menuState = "\"not_found\"";
    HMENU menu = GetMenu(frame);
    const int popups = menu != nullptr ? GetMenuItemCount(menu) : 0;
    for (int index = 0; index < popups; ++index) {
        HMENU popup = GetSubMenu(menu, index);
        if (popup == nullptr || GetMenuState(popup, static_cast<UINT>(command), MF_BYCOMMAND) == static_cast<UINT>(-1)) {
            continue;
        }
        DWORD_PTR ignored = 0;
        SendMessageTimeoutA(frame, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(popup), MAKELPARAM(index, FALSE),
                            SMTO_ABORTIFHUNG, 1000, &ignored);
        const UINT state = GetMenuState(popup, static_cast<UINT>(command), MF_BYCOMMAND);
        char popupName[64] = {};
        GetMenuStringA(menu, static_cast<UINT>(index), popupName, sizeof(popupName), MF_BYPOSITION);
        menuState = std::string("{\"popup\":\"") + JsonEscape(popupName) + "\",\"grayed\":" +
                    ((state & (MF_GRAYED | MF_DISABLED)) != 0 ? "true" : "false") + "}";
        break;
    }
    const std::vector<HWND> before = ProcessTopWindows();
    PostMessageA(frame, WM_COMMAND, static_cast<WPARAM>(command), 0);
    Sleep(static_cast<DWORD>((std::max)(100L, waitMs)));
    std::string opened;
    HWND first = nullptr;
    for (HWND hwnd : ProcessTopWindows()) {
        if (std::find(before.begin(), before.end(), hwnd) != before.end()) {
            continue;
        }
        char cls[64] = {};
        char title[256] = {};
        GetClassNameA(hwnd, cls, sizeof(cls));
        GetWindowTextA(hwnd, title, sizeof(title));
        RECT rect = {};
        GetWindowRect(hwnd, &rect);
        opened += std::string(opened.empty() ? "" : ",") + "{\"class\":\"" + JsonEscape(cls) + "\",\"title\":\"" +
                  JsonEscape(title) + "\",\"width\":" + std::to_string(rect.right - rect.left) +
                  ",\"height\":" + std::to_string(rect.bottom - rect.top) + "}";
        if (first == nullptr) {
            first = hwnd;
        }
    }
    bool captured = false;
    if (first != nullptr) {
        unsigned int hash = 0;
        double mean = 0.0;
        captured = CaptureWindowPicture(first, false, path + "_command", hash, mean);
        PostMessageA(first, WM_CLOSE, 0, 0);
    }
    WriteLogLine("\"event\":\"server_window_command\",\"command\":" + std::to_string(command) + ",\"menu\":" + menuState +
                 ",\"wait_ms\":" + std::to_string(waitMs) + ",\"opened\":[" + opened + "],\"captured\":" +
                 (captured ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("server_window_command");
}
struct SharedServerWindowRequests {
    volatile LONG seq;  // the number of requests written; request n is in slot n % 8
    ServerWindowRequest requests[SERVER_WINDOW_REQUESTS];
};
constexpr const char* kSharedServerWindowName = "Local\\fl_probe_server_window";
constexpr const char* kServerWindowEventName = "Local\\fl_probe_server_window_request";

const char* ServerViewName(LONG view) {
    return view == SERVER_VIEW_SUMMARY ? "summary" : view == SERVER_VIEW_CONSOLE ? "console" : "current";
}

DWORD WINAPI ServerWindowRequestThread(LPVOID) {
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                        sizeof(SharedServerWindowRequests), kSharedServerWindowName);
    HANDLE request = CreateEventA(nullptr, FALSE, FALSE, kServerWindowEventName);
    SharedServerWindowRequests* shared =
        mapping != nullptr ? static_cast<SharedServerWindowRequests*>(
                                 MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(SharedServerWindowRequests)))
                           : nullptr;
    if (shared == nullptr || request == nullptr) {
        WriteLogLine("\"event\":\"server_window_listen\",\"ok\":false");
        return 0;
    }
    WriteLogLine("\"event\":\"server_window_listen\",\"ok\":true");
    LONG done = 0;
    for (;;) {
        WaitForSingleObject(request, INFINITE);
        while (done < shared->seq) {
            const ServerWindowRequest wanted = shared->requests[done % SERVER_WINDOW_REQUESTS];
            ++done;
            ServerWindowFind find;
            find.pid = GetCurrentProcessId();
            EnumWindows(&FindServerFrame, reinterpret_cast<LPARAM>(&find));
            if (find.frame == nullptr) {
                WriteLogLine("\"event\":\"server_window\",\"seq\":" + std::to_string(done) + ",\"found\":false");
                CountGameEvent("server_window");
                continue;
            }
            if (IsIconic(find.frame)) {
                ShowWindow(find.frame, SW_SHOWNOACTIVATE);
                Sleep(300);
            }
            const LONG before =
                (GetWindowLongA(find.frame, GWL_STYLE) & WS_THICKFRAME) != 0 ? SERVER_VIEW_CONSOLE : SERVER_VIEW_SUMMARY;
            const bool switchView = wanted.view != SERVER_VIEW_CURRENT && wanted.view != before;
            if (switchView) {
                PostMessageA(find.frame, WM_COMMAND, wanted.view == SERVER_VIEW_SUMMARY ? 32780 : 32781, 0);
            }
            Sleep(700);
            if (wanted.width > 0 && wanted.height > 0) {
                SetWindowPos(find.frame, nullptr, 0, 0, wanted.width, wanted.height,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                Sleep(500);
            }
            if (wanted.scrollEnd) {
                // The console's rich edit control shows its last line.
                HWND edit = nullptr;
                EnumChildWindows(
                    find.frame,
                    [](HWND child, LPARAM param) -> BOOL {
                        char cls[64] = {};
                        GetClassNameA(child, cls, sizeof(cls));
                        if (_strnicmp(cls, "RichEdit", 8) != 0 || !IsWindowVisible(child)) {
                            return TRUE;
                        }
                        *reinterpret_cast<HWND*>(param) = child;
                        return FALSE;
                    },
                    reinterpret_cast<LPARAM>(&edit));
                DWORD_PTR ignored = 0;
                if (edit != nullptr) {
                    SendMessageTimeoutW(edit, WM_VSCROLL, SB_BOTTOM, 0, SMTO_ABORTIFHUNG, 1000, &ignored);
                }
            }
            if (wanted.command != 0) {
                RunServerWindowCommand(find.frame, wanted.command, wanted.commandWaitMs,
                                       std::string(wanted.path, strnlen(wanted.path, sizeof(wanted.path))));
            }
            const LONG after =
                (GetWindowLongA(find.frame, GWL_STYLE) & WS_THICKFRAME) != 0 ? SERVER_VIEW_CONSOLE : SERVER_VIEW_SUMMARY;
            // In the captures the summary form's controls and labels are not always all painted
            // (a part of them is covered by the form's background). Each try paints the whole
            // window again and captures it; the brightest try, the one with the most controls on
            // the dark background, is kept.
            const std::string path(wanted.path, strnlen(wanted.path, sizeof(wanted.path)));
            const int tries = (std::max)(1L, (std::min)(wanted.tries, 8L));
            unsigned int hash = 0;
            double mean = -1.0;
            int best = -1;
            bool ok = false;
            for (int attempt = 0; attempt < tries; ++attempt) {
                RedrawWindow(find.frame, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
                Sleep(400);
                unsigned int tryHash = 0;
                double tryMean = 0.0;
                const std::string tryName = tries == 1 ? path : path + "_try" + std::to_string(attempt);
                const bool tryOk = CaptureWindowPicture(find.frame, false, tryName, tryHash, tryMean);
                if (tryOk && tryMean > mean) {
                    mean = tryMean;
                    hash = tryHash;
                    best = attempt;
                    ok = true;
                }
            }
            if (tries > 1) {
                for (int attempt = 0; attempt < tries; ++attempt) {
                    const std::string tryFile = ResolveOutputPath(path + "_try" + std::to_string(attempt) + ".png");
                    if (attempt == best) {
                        ok = MoveFileExA(tryFile.c_str(), ResolveOutputPath(path + ".png").c_str(),
                                         MOVEFILE_REPLACE_EXISTING) != FALSE;
                    } else {
                        DeleteFileA(tryFile.c_str());
                    }
                }
            }
            RECT rect = {};
            GetWindowRect(find.frame, &rect);
            char hashText[16] = {};
            std::snprintf(hashText, sizeof(hashText), "%08x", hash);
            WriteLogLine("\"event\":\"server_window\",\"seq\":" + std::to_string(done) + ",\"found\":true,\"view_before\":\"" +
                         ServerViewName(before) + "\",\"view\":\"" + ServerViewName(after) + "\",\"switched\":" +
                         (switchView ? "true" : "false") + ",\"path\":\"" + JsonEscape(path + ".png") +
                         "\",\"ok\":" + (ok ? "true" : "false") + ",\"width\":" + std::to_string(rect.right - rect.left) +
                         ",\"height\":" + std::to_string(rect.bottom - rect.top) + ",\"hash\":\"" + hashText +
                         "\",\"best_try\":" + std::to_string(best) + ",\"mean\":" + std::to_string(mean) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("server_window");
        }
    }
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

// The client's half: writes the request and signals the server's probe.
void RunServerWindowStep(const ProbeStep& step) {
    const std::string viewName = ToLower(StepValue(step, "view", "current"));
    const LONG view = viewName == "summary" ? SERVER_VIEW_SUMMARY : viewName == "console" ? SERVER_VIEW_CONSOLE
                                                                                           : SERVER_VIEW_CURRENT;
    std::string path = ResolveOutputPath(StepValue(step, "path", "server_window.png"));
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of("\\/");
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        path.erase(dot);
    }
    bool ok = false;
    LONG seq = 0;
    HANDLE mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, kSharedServerWindowName);
    HANDLE request = OpenEventA(EVENT_MODIFY_STATE, FALSE, kServerWindowEventName);
    if (mapping != nullptr && request != nullptr && path.size() < sizeof(ServerWindowRequest::path)) {
        SharedServerWindowRequests* shared = static_cast<SharedServerWindowRequests*>(
            MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(SharedServerWindowRequests)));
        if (shared != nullptr) {
            ServerWindowRequest& slot = shared->requests[shared->seq % SERVER_WINDOW_REQUESTS];
            slot.view = view;
            slot.width = 0;
            slot.height = 0;
            std::sscanf(StepValue(step, "size").c_str(), "%ld , %ld", &slot.width, &slot.height);
            slot.scrollEnd = ToLower(StepValue(step, "scroll")) == "end" ? 1 : 0;
            slot.tries = std::atol(StepValue(step, "tries", "1").c_str());
            slot.command = std::strtol(StepValue(step, "command", "0").c_str(), nullptr, 0);
            slot.commandWaitMs = std::atol(StepValue(step, "command_wait", "1500").c_str());
            std::memset(slot.path, 0, sizeof(slot.path));
            std::memcpy(slot.path, path.data(), path.size());
            MemoryBarrier();
            seq = InterlockedIncrement(&shared->seq);
            ok = SetEvent(request) != FALSE;
            UnmapViewOfFile(shared);
        }
    }
    if (mapping != nullptr) {
        CloseHandle(mapping);
    }
    if (request != nullptr) {
        CloseHandle(request);
    }
    WriteLogLine("\"event\":\"server_window_request\",\"step\":" + std::to_string(step.order) + ",\"view\":\"" +
                 ServerViewName(view) + "\",\"path\":\"" + JsonEscape(path + ".png") + "\",\"seq\":" + std::to_string(seq) +
                 ",\"ok\":" + (ok ? "true" : "false"));
}

void ServerWindowWatchTick() {
    static bool s_Listening = false;
    if (!s_Listening && g_ProbeRole == "server") {
        s_Listening = true;
        HANDLE listener = CreateThread(nullptr, 0, &ServerWindowRequestThread, nullptr, 0, nullptr);
        if (listener != nullptr) {
            CloseHandle(listener);
        }
    }
    static bool s_Started = false;
    if (s_Started || g_ProbeRole != "server" || g_Config.serverWindowCaptureSeconds <= 0.0) {
        return;
    }
    s_Started = true;
    HANDLE thread = CreateThread(nullptr, 0, &ServerWindowWatchThread, nullptr, 0, nullptr);
    if (thread != nullptr) {
        CloseHandle(thread);
    }
}

// The step `window`: do = minimize (ShowWindow SW_MINIMIZE), restore (SW_RESTORE), activate_plain
// (SetForegroundWindow alone), clear_clip (ClipCursor(NULL)), deactivate
// (the taskbar window becomes the foreground window) or activate (the game's window again, with
// the input of the foreground window's thread joined for the call).
// Logged as `window_action` with the result and the foreground window afterwards.
void RunWindowStep(const ProbeStep& step) {
    const std::string what = ToLower(Trim(StepValue(step, "do")));
    HWND hwnd = ResolveMainWindow();
    BOOL ok = FALSE;
    if (hwnd != nullptr) {
        if (what == "minimize") {
            ok = ShowWindow(hwnd, SW_MINIMIZE);
        } else if (what == "restore") {
            ok = ShowWindow(hwnd, SW_RESTORE);
        } else if (what == "deactivate") {
            g_RealActivation = true;
            // The taskbar; when Windows refuses it, again with the input of the taskbar's
            // thread joined to this one.
            HWND tray = FindWindowA("Shell_TrayWnd", nullptr);
            ok = tray != nullptr && SetForegroundWindow(tray);
            if (tray != nullptr && GetForegroundWindow() == hwnd) {
                const DWORD trayThread = GetWindowThreadProcessId(tray, nullptr);
                const DWORD ownThread = GetCurrentThreadId();
                const bool joined = trayThread != 0 && AttachThreadInput(ownThread, trayThread, TRUE) != FALSE;
                ok = SetForegroundWindow(tray);
                if (joined) {
                    AttachThreadInput(ownThread, trayThread, FALSE);
                }
            }
            ok = ok && GetForegroundWindow() != hwnd;
        } else if (what == "activate_plain") {
            // SetForegroundWindow alone, which Windows refuses to a process that is not in
            // front (the window may still be activated without coming to the front).
            ok = SetForegroundWindow(hwnd);
        } else if (what == "clear_clip") {
            ok = ClipCursor(nullptr);
        } else if (what == "activate") {
            ok = ActivateGameWindow(hwnd);
        }
    }
    const double reactivateAfter = std::atof(StepValue(step, "reactivate_after").c_str());
    if (hwnd != nullptr && what == "deactivate" && reactivateAfter > 0.0) {
        InactiveWatch* watch = new InactiveWatch;
        watch->hwnd = hwnd;
        watch->seconds = reactivateAfter;
        const double every = std::atof(StepValue(step, "capture_every").c_str());
        watch->every = every > 0.0 ? every : 1.0;
        watch->capturePath = Trim(StepValue(step, "capture_path"));
        watch->stepOrder = step.order;
        HANDLE thread = CreateThread(nullptr, 0, &InactiveWatchThread, watch, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        } else {
            delete watch;
        }
    }
    WriteLogLine("\"event\":\"window_action\",\"do\":\"" + JsonEscape(what) + "\",\"ok\":" + (ok ? "true" : "false") +
                 ",\"foreground_is_game\":" + (GetForegroundWindow() == hwnd ? "true" : "false") + ",\"step\":" +
                 std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("window_action");
}

void HoverLogTick() {
    static const void* s_LastHover = reinterpret_cast<const void*>(1);
    if (!g_Config.logHover || g_ProbeRole == "server") {
        return;
    }
    ResolveWin3DAccess();
    if (!g_Win3D.ok) {
        return;
    }
    void* const hovered = *g_Win3D.hover;
    if (hovered == s_LastHover) {
        return;
    }
    s_LastHover = hovered;
    ControlInfo info;
    info.object = hovered;
    if (hovered != nullptr) {
        DescribeControl(info);
    }
    WriteLogLine("\"event\":\"hover\",\"name\":\"" + JsonEscape(info.name) + "\",\"class\":\"" +
                 JsonEscape(info.className) + "\",\"parent\":\"" + JsonEscape(info.parentName) + "\",\"x\":" +
                 std::to_string(g_VirtMouseX) + ",\"y\":" + std::to_string(g_VirtMouseY) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
    CountGameEvent(hovered != nullptr ? "hover" : "hover.none");
}

// ship_position_log = <ms>: every that many real milliseconds a `ship_pos` trace line with the
// player ship's position (`pos`, metres) and the wall clock (`wall_ms`, UTC milliseconds, from
// GetSystemTimePreciseAsFileTime, which the virtual clock does not touch), so that the client's
// and the server's samples can be put on one time line. The client reads its own ship
// (IObjInspect::GetPosition), the server and single player the first player's ship
// (pub::Player::GetShip, pub::SpaceObj::GetLocation). Nothing is written without a ship.
void ShipPositionLogTick() {
    static ULONGLONG s_Last = 0;
    if (g_Config.shipPositionLogMs <= 0) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (s_Last != 0 && now - s_Last < static_cast<ULONGLONG>(g_Config.shipPositionLogMs)) {
        return;
    }
    float pos[3] = {};
    unsigned int id = 0;
    if (g_ProbeRole == "client") {
        if (!ReadClientShipPosition(pos)) {
            return;
        }
    } else {
        float rot[9] = {};
        if (!ResolveTraceExports() || g_TraceFns.getShip(GamePlayerId(), id) != 0 || id == 0 ||
            g_TraceFns.getLocation(id, pos, rot) != 0) {
            return;
        }
    }
    s_Last = now;
    FILETIME ft = {};
    GetSystemTimePreciseAsFileTime(&ft);
    const unsigned long long ticks = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    const double wallMs = static_cast<double>(ticks / 10ULL - 11644473600000000ULL) / 1000.0;
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"ship_pos\",\"side\":\"%s\",\"id\":%u,\"wall_ms\":%.3f,"
                  "\"pos\":[%.2f,%.2f,%.2f]",
                  g_ProbeRole == "client" ? "client" : "server", id, wallMs, pos[0], pos[1], pos[2]);
    WriteTraceLine(msg);
}

void ServerSideTick() {
    InstallProjectileCount();
    ClientReportTick();
    HoverLogTick();
    ThrottleLogTick();
    WindowLogTick();
    ShipPositionLogTick();
    ServerWindowWatchTick();
    if (g_ProbeRole != "client") {
        KeepRandomPopulationOff();
        KeepPlayerInvulnerable();
        SolarSpawnTick();
        if (g_ProbeRole == "server") {
            KeepFdumpHooked();
        }
        WatchObjectsTick();
    }
    ReadValuesTick();
}

// ---------------------------------------------------------------------------
// In-process virtual mouse, keyboard, focus, and DirectInput8 hooks
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_InputLock;
bool g_InputLockInitialized = false;
bool g_InputHooksInstalled = false;


WNDPROC g_OrigWndProc = nullptr;
bool g_WndProcHooked = false;
bool g_InitialFocusPumped = false;

int g_VirtMouseX = 800;
int g_VirtMouseY = 450;
bool g_VirtMouseButtons[8] = {};
bool g_VirtKeys[256] = {};
int g_VirtShowCursorCount = 0;
LONG g_VirtNudgeX = 0;
LONG g_VirtNudgeY = 0;
DWORD g_DiSeqCounter = 1;
std::deque<DIDEVICEOBJECTDATA> g_DiBuffer;

using FnGetForegroundWindow = HWND(WINAPI*)();
using FnGetFocus = HWND(WINAPI*)();
using FnGetActiveWindow = HWND(WINAPI*)();
using FnGetCursorPos = BOOL(WINAPI*)(LPPOINT);
using FnSetCursorPos = BOOL(WINAPI*)(int, int);
using FnShowCursor = int(WINAPI*)(BOOL);
using FnGetKeyState = SHORT(WINAPI*)(int);
using FnGetAsyncKeyState = SHORT(WINAPI*)(int);
using FnDirectInput8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

FnGetForegroundWindow g_RealGetForegroundWindow = nullptr;
FnGetFocus g_RealGetFocus = nullptr;
FnGetActiveWindow g_RealGetActiveWindow = nullptr;
FnGetCursorPos g_RealGetCursorPos = nullptr;
FnSetCursorPos g_RealSetCursorPos = nullptr;
FnShowCursor g_RealShowCursor = nullptr;
FnGetKeyState g_RealGetKeyState = nullptr;
FnGetAsyncKeyState g_RealGetAsyncKeyState = nullptr;
FnDirectInput8Create g_RealDirectInput8Create = nullptr;

class ProbeDirectInputDevice8 final : public IDirectInputDevice8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInputDevice8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInputDevice8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall GetCapabilities(LPDIDEVCAPS lpDIDevCaps) override {
        if (lpDIDevCaps && lpDIDevCaps->dwSize >= sizeof(DIDEVCAPS)) {
            std::memset(lpDIDevCaps, 0, sizeof(DIDEVCAPS));
            lpDIDevCaps->dwSize = sizeof(DIDEVCAPS);
            lpDIDevCaps->dwFlags = DIDC_ATTACHED;
            lpDIDevCaps->dwDevType = DI8DEVTYPE_MOUSE | (DI8DEVTYPEMOUSE_TRADITIONAL << 8);
            lpDIDevCaps->dwAxes = 3;
            lpDIDevCaps->dwButtons = 8;
        }
        return DI_OK;
    }

    HRESULT __stdcall EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA cb, LPVOID ref, DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall GetProperty(REFGUID rguidProp, LPDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall SetProperty(REFGUID rguidProp, LPCDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall Acquire() override {
        m_acquired = true;
        return DI_OK;
    }

    HRESULT __stdcall Unacquire() override {
        m_acquired = false;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceState(DWORD cbData, LPVOID lpvData) override {
        if (!lpvData || cbData < sizeof(DIMOUSESTATE)) {
            return DIERR_INVALIDPARAM;
        }
        std::memset(lpvData, 0, cbData);
        auto* state = static_cast<DIMOUSESTATE2*>(lpvData);
        EnterCriticalSection(&g_InputLock);
        state->lX = g_VirtNudgeX;
        state->lY = g_VirtNudgeY;
        state->lZ = 0;
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
        const size_t btnCap = (cbData >= sizeof(DIMOUSESTATE2)) ? 8 : 4;
        for (size_t i = 0; i < btnCap; ++i) {
            state->rgbButtons[i] = g_VirtMouseButtons[i] ? 0x80 : 0x00;
        }
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceData(DWORD cbObjectData, LPDIDEVICEOBJECTDATA rgdod,
                                    LPDWORD pdwInOut, DWORD dwFlags) override {
        if (!pdwInOut || cbObjectData != sizeof(DIDEVICEOBJECTDATA)) {
            return DIERR_INVALIDPARAM;
        }
        const DWORD maxCount = *pdwInOut;
        EnterCriticalSection(&g_InputLock);
        DWORD copied = 0;
        if (maxCount == 0 && rgdod == nullptr) {
            copied = static_cast<DWORD>(g_DiBuffer.size());
        } else {
            const DWORD avail = static_cast<DWORD>(g_DiBuffer.size());
            copied = (std::min)(maxCount, avail);
            if (rgdod) {
                for (DWORD i = 0; i < copied; ++i) {
                    rgdod[i] = g_DiBuffer[i];
                }
            }
            if ((dwFlags & DIGDD_PEEK) == 0) {
                for (DWORD i = 0; i < copied; ++i) {
                    g_DiBuffer.pop_front();
                }
            }
        }
        *pdwInOut = copied;
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall SetDataFormat(LPCDIDATAFORMAT lpdf) override {
        (void)lpdf;
        return DI_OK;
    }

    HRESULT __stdcall SetEventNotification(HANDLE hEvent) override {
        (void)hEvent;
        return DI_OK;
    }

    HRESULT __stdcall SetCooperativeLevel(HWND hwnd, DWORD dwFlags) override {
        (void)hwnd;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA pdidoi, DWORD dwObj,
                                    DWORD dwHow) override {
        (void)pdidoi;
        (void)dwObj;
        (void)dwHow;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceInfo(LPDIDEVICEINSTANCEA pdidi) override {
        (void)pdidi;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion, REFGUID rguid) override {
        (void)hinst;
        (void)dwVersion;
        (void)rguid;
        return DI_OK;
    }

    HRESULT __stdcall CreateEffect(REFGUID rguid, LPCDIEFFECT lpeff, LPDIRECTINPUTEFFECT* ppdeff,
                                   LPUNKNOWN punkOuter) override {
        (void)rguid;
        (void)lpeff;
        (void)ppdeff;
        (void)punkOuter;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall EnumEffects(LPDIENUMEFFECTSCALLBACKA cb, LPVOID ref, DWORD effType) override {
        (void)cb;
        (void)ref;
        (void)effType;
        return DI_OK;
    }

    HRESULT __stdcall GetEffectInfo(LPDIEFFECTINFOA pdei, REFGUID rguid) override {
        (void)pdei;
        (void)rguid;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall GetForceFeedbackState(LPDWORD pdwOut) override {
        if (pdwOut) *pdwOut = 0;
        return DI_OK;
    }

    HRESULT __stdcall SendForceFeedbackCommand(DWORD dwFlags) override {
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, LPVOID ref,
                                               DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall Escape(LPDIEFFESCAPE pesc) override {
        (void)pesc;
        return DI_OK;
    }

    HRESULT __stdcall Poll() override {
        return DI_OK;
    }

    HRESULT __stdcall SendDeviceData(DWORD cbObjectData, LPCDIDEVICEOBJECTDATA rgdod,
                                     LPDWORD pdwInOut, DWORD fl) override {
        (void)cbObjectData;
        (void)rgdod;
        (void)pdwInOut;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall EnumEffectsInFile(LPCSTR lpszFileName, LPDIENUMEFFECTSINFILECALLBACK pec,
                                        LPVOID pvRef, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)pec;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall WriteEffectToFile(LPCSTR lpszFileName, DWORD dwEntries,
                                        LPDIFILEEFFECT rgDiFileEft, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)dwEntries;
        (void)rgDiFileEft;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall BuildActionMap(LPDIACTIONFORMATA lpdiaf, LPCSTR lpszUserName,
                                     DWORD dwFlags) override {
        (void)lpdiaf;
        (void)lpszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall SetActionMap(LPDIACTIONFORMATA lpdiActionFormat, LPCSTR lptszUserName,
                                   DWORD dwFlags) override {
        (void)lpdiActionFormat;
        (void)lptszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetImageInfo(LPDIDEVICEIMAGEINFOHEADERA lpdiDevImageInfoHeader) override {
        (void)lpdiDevImageInfoHeader;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
    bool m_acquired = false;
};

ProbeDirectInputDevice8 g_VirtMouseDevice;

class ProbeDirectInput8 final : public IDirectInput8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInput8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInput8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall CreateDevice(REFGUID rguid, LPDIRECTINPUTDEVICE8A* lplpDirectInputDevice,
                                   LPUNKNOWN pUnkOuter) override {
        (void)pUnkOuter;
        if (!lplpDirectInputDevice) {
            return E_POINTER;
        }
        if (IsEqualGUID(rguid, GUID_SysMouse)) {
            g_VirtMouseDevice.AddRef();
            *lplpDirectInputDevice = &g_VirtMouseDevice;
            WriteLogLine("\"event\":\"virtual_dinput_mouse_created\"");
            return DI_OK;
        }
        *lplpDirectInputDevice = nullptr;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevices(DWORD dwDevType, LPDIENUMDEVICESCALLBACKA lpCallback, LPVOID pvRef,
                                  DWORD dwFlags) override {
        (void)dwDevType;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceStatus(REFGUID rguidInstance) override {
        (void)rguidInstance;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion) override {
        (void)hinst;
        (void)dwVersion;
        return DI_OK;
    }

    HRESULT __stdcall FindDevice(REFGUID rguidClass, LPCSTR ptszName, LPGUID pguidInstance) override {
        (void)rguidClass;
        (void)ptszName;
        (void)pguidInstance;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevicesBySemantics(LPCSTR ptszUserName, LPDIACTIONFORMATA lpdiActionFormat,
                                             LPDIENUMDEVICESBYSEMANTICSCBA lpCallback, LPVOID pvRef,
                                             DWORD dwFlags) override {
        (void)ptszUserName;
        (void)lpdiActionFormat;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK lpdiCallback,
                                       LPDICONFIGUREDEVICESPARAMSA lpdiCDParams, DWORD dwFlags,
                                       LPVOID pvRefData) override {
        (void)lpdiCallback;
        (void)lpdiCDParams;
        (void)dwFlags;
        (void)pvRefData;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
};

ProbeDirectInput8 g_VirtDirectInput8;

HWND WINAPI HookGetForegroundWindow() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetForegroundWindow ? g_RealGetForegroundWindow() : GetForegroundWindow();
}

HWND WINAPI HookGetFocus() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetFocus ? g_RealGetFocus() : GetFocus();
}

HWND WINAPI HookGetActiveWindow() {
    if (g_VirtualInputActive && !g_RealActivation && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetActiveWindow ? g_RealGetActiveWindow() : GetActiveWindow();
}

BOOL WINAPI HookGetCursorPos(LPPOINT lpPoint) {
    if (g_VirtualInputActive && lpPoint && g_Hwnd && IsWindow(g_Hwnd)) {
        EnterCriticalSection(&g_InputLock);
        POINT pt{g_VirtMouseX, g_VirtMouseY};
        LeaveCriticalSection(&g_InputLock);
        if (ClientToScreen(g_Hwnd, &pt)) {
            *lpPoint = pt;
            return TRUE;
        }
    }
    return g_RealGetCursorPos ? g_RealGetCursorPos(lpPoint) : GetCursorPos(lpPoint);
}

BOOL WINAPI HookSetCursorPos(int x, int y) {
    if (g_VirtualInputActive) {
        return TRUE;
    }
    return g_RealSetCursorPos ? g_RealSetCursorPos(x, y) : SetCursorPos(x, y);
}

int WINAPI HookShowCursor(BOOL bShow) {
    if (g_VirtualInputActive) {
        return bShow ? (++g_VirtShowCursorCount) : (--g_VirtShowCursorCount);
    }
    return g_RealShowCursor ? g_RealShowCursor(bShow) : ShowCursor(bShow);
}

SHORT QueryVirtualKeyState(int nVirtKey) {
    if (nVirtKey < 0 || nVirtKey >= 256) {
        return 0;
    }
    EnterCriticalSection(&g_InputLock);
    bool down = g_VirtKeys[nVirtKey];
    if (!down) {
        if (nVirtKey == VK_SHIFT) {
            down = g_VirtKeys[VK_LSHIFT] || g_VirtKeys[VK_RSHIFT];
        } else if (nVirtKey == VK_CONTROL) {
            down = g_VirtKeys[VK_LCONTROL] || g_VirtKeys[VK_RCONTROL];
        } else if (nVirtKey == VK_MENU) {
            down = g_VirtKeys[VK_LMENU] || g_VirtKeys[VK_RMENU];
        }
    }
    LeaveCriticalSection(&g_InputLock);
    return down ? static_cast<SHORT>(0x8001) : 0;
}

SHORT WINAPI HookGetKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetKeyState ? g_RealGetKeyState(nVirtKey) : GetKeyState(nVirtKey);
}

SHORT WINAPI HookGetAsyncKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetAsyncKeyState ? g_RealGetAsyncKeyState(nVirtKey) : GetAsyncKeyState(nVirtKey);
}

HRESULT WINAPI HookDirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf,
                                        LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    if (g_VirtualInputActive && ppvOut && IsEqualIID(riidltf, IID_IDirectInput8A)) {
        (void)hinst;
        (void)dwVersion;
        (void)punkOuter;
        g_VirtDirectInput8.AddRef();
        *ppvOut = static_cast<IDirectInput8A*>(&g_VirtDirectInput8);
        return DI_OK;
    }
    return g_RealDirectInput8Create
               ? g_RealDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter)
               : E_FAIL;
}

// ---------------------------------------------------------------------------
// Input isolation (input_isolation = true)
// ---------------------------------------------------------------------------
//
// The game reads the keyboard from window messages (its pump, MessagePump.cpp, peeks with
// PM_NOREMOVE, takes the message with GetMessage and hands key messages to
// KeyMapRouteInputMessage before TranslateMessage / DispatchMessage), held keys with GetKeyState,
// the mouse through DirectInput (Mouse.cpp) and the cursor with GetCursorPos. Key state, cursor
// and DirectInput are virtual (above). Every message an input message of the probe would be
// (keys, characters, mouse, raw input, IME, pointer) is posted under kProbeInputMessage with the
// real message kept in a ring; the GetMessageA / PeekMessageA hooks of the game modules turn it
// back into that message and drop every other input message (real input, or input posted by
// another program). Input messages a game module posts itself (imeui.dll) take the probe's
// channel too. A character a probe key press makes through TranslateMessage is let through in
// the same frame. Input messages sent to the window from another thread are dropped in the
// window procedure.
//
// The window is shown and placed without activation (ShowWindow, SetWindowPos with
// SWP_NOACTIVATE, at the bottom of the z-order; SetForegroundWindow, SetActiveWindow, SetFocus
// and BringWindowToTop do nothing) and refuses activation by a click (WM_MOUSEACTIVATE). The game
// still counts itself active: it starts active (Window.cpp), WM_ACTIVATEAPP(FALSE) and
// WM_KILLFOCUS are swallowed, and GetForegroundWindow / GetFocus / GetActiveWindow return its
// window.
bool g_InputIsolation = false;
constexpr UINT kProbeInputMessage = WM_APP + 0x3F21;
constexpr LPARAM kProbeInputMarker = 0x46504C42;
struct QueuedInput {
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
};
QueuedInput g_ProbeInputRing[256] = {};
unsigned int g_ProbeInputNext = 0;
volatile LONG g_TranslatedChars = 0;
volatile LONG g_ProbeInputsPosted = 0;
volatile LONG g_RealInputsDropped = 0;
std::map<UINT, int> g_DroppedByMessage;
int g_DroppedLogged = 0;

// The hooks below call the real functions through the probe's own imports, which are not
// patched.

bool IsInputMessage(UINT message) {
    return (message >= WM_KEYFIRST && message <= WM_KEYLAST) ||
           (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
           (message >= WM_NCMOUSEMOVE && message <= WM_NCXBUTTONDBLCLK) || message == WM_INPUT ||
           (message >= WM_IME_STARTCOMPOSITION && message <= WM_IME_KEYLAST) ||
           message == WM_IME_CHAR || message == WM_IME_KEYDOWN || message == WM_IME_KEYUP ||
           (message >= 0x0240 && message <= 0x0251) ||  // WM_TOUCH, WM_POINTER*
           (message >= WM_NCMOUSEHOVER && message <= WM_MOUSELEAVE) || message == WM_APPCOMMAND;
}

bool IsCharacterMessage(UINT message) {
    return message == WM_CHAR || message == WM_DEADCHAR || message == WM_SYSCHAR ||
           message == WM_SYSDEADCHAR || message == WM_UNICHAR;
}

// Posts an input message of the probe (or of a game module) to the game window: under isolation
// through the probe's channel, which the message hooks turn back into the message.
void PostGameInput(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (!g_InputIsolation) {
        PostMessageA(hwnd, message, wParam, lParam);
        return;
    }
    EnterCriticalSection(&g_InputLock);
    const unsigned int slot = g_ProbeInputNext++ & 255u;
    g_ProbeInputRing[slot] = {message, wParam, lParam};
    LeaveCriticalSection(&g_InputLock);
    InterlockedIncrement(&g_ProbeInputsPosted);
    PostMessageA(hwnd, kProbeInputMessage, slot, kProbeInputMarker);
}

void NoteDroppedInput(UINT message) {
    InterlockedIncrement(&g_RealInputsDropped);
    EnterCriticalSection(&g_InputLock);
    ++g_DroppedByMessage[message];
    const bool log = g_DroppedLogged < 5;
    g_DroppedLogged += log ? 1 : 0;
    LeaveCriticalSection(&g_InputLock);
    if (log) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"input_dropped\",\"message\":\"0x%04X\",\"frame\":%d", message,
                      g_TotalFrames);
        WriteLogLine(msg);
    }
}

// A message just taken from the queue: true when it goes on to the game (a probe message turned
// back into its input message), false when it is a real input message to drop.
bool AcceptQueuedMessage(MSG* msg, bool removing) {
    if (msg->message == kProbeInputMessage && msg->lParam == kProbeInputMarker) {
        EnterCriticalSection(&g_InputLock);
        const QueuedInput queued = g_ProbeInputRing[msg->wParam & 255u];
        LeaveCriticalSection(&g_InputLock);
        msg->message = queued.message;
        msg->wParam = queued.wParam;
        msg->lParam = queued.lParam;
        return true;
    }
    if (!g_InputIsolation || !IsInputMessage(msg->message)) {
        return true;
    }
    if (IsCharacterMessage(msg->message) && InterlockedCompareExchange(&g_TranslatedChars, 0, 0) > 0) {
        if (removing) {
            InterlockedDecrement(&g_TranslatedChars);
        }
        return true;
    }
    if (removing) {
        NoteDroppedInput(msg->message);
    }
    return false;
}

BOOL WINAPI HookGetMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last) {
    for (;;) {
        const BOOL result = GetMessageA(msg, hwnd, first, last);
        if (result == 0 || result == -1 || AcceptQueuedMessage(msg, true)) {
            return result;
        }
    }
}

BOOL WINAPI HookPeekMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last, UINT flags) {
    for (;;) {
        const BOOL result = PeekMessageA(msg, hwnd, first, last, flags);
        const bool removing = (flags & PM_REMOVE) != 0;
        if (!result || AcceptQueuedMessage(msg, removing)) {
            return result;
        }
        if (!removing) {
            // Takes the dropped message itself out of the queue: the first of its kind for its
            // window.
            MSG dropped = {};
            if (PeekMessageA(&dropped, msg->hwnd, msg->message, msg->message, PM_REMOVE | PM_NOYIELD)) {
                NoteDroppedInput(dropped.message);
            }
        }
    }
}

// TranslateMessage posts the character of a key press at once; under isolation only probe key
// messages reach it, so a character that follows in the same frame is let through.
BOOL WINAPI HookTranslateMessage(const MSG* msg) {
    const BOOL result = TranslateMessage(msg);
    if (result && g_InputIsolation && msg != nullptr &&
        (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN)) {
        InterlockedIncrement(&g_TranslatedChars);
    }
    return result;
}

BOOL WINAPI HookPostMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_InputIsolation && IsInputMessage(message)) {
        PostGameInput(hwnd, message, wParam, lParam);
        return TRUE;
    }
    return PostMessageA(hwnd, message, wParam, lParam);
}

int NonActivatingShowCommand(int command) {
    switch (command) {
    case SW_SHOWNORMAL:
    case SW_SHOWDEFAULT:
    case SW_RESTORE:
        return SW_SHOWNOACTIVATE;
    case SW_SHOW:
        return SW_SHOWNA;
    case SW_SHOWMINIMIZED:
    case SW_MINIMIZE:
        return SW_SHOWMINNOACTIVE;
    default:
        return command;
    }
}

BOOL WINAPI HookShowWindow(HWND hwnd, int command) {
    if (!g_InputIsolation) {
        return ShowWindow(hwnd, command);
    }
    const BOOL result = ShowWindow(hwnd, NonActivatingShowCommand(command));
    if (command != SW_HIDE && GetParent(hwnd) == nullptr) {
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return result;
}

BOOL WINAPI HookSetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (g_InputIsolation) {
        flags |= SWP_NOACTIVATE;
        if (GetParent(hwnd) == nullptr && (flags & SWP_NOZORDER) == 0) {
            after = HWND_BOTTOM;
        }
    }
    return SetWindowPos(hwnd, after, x, y, cx, cy, flags);
}

HWND WINAPI HookSetFocus(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetFocus(hwnd);
}

HWND WINAPI HookSetActiveWindow(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetActiveWindow(hwnd);
}

BOOL WINAPI HookSetForegroundWindow(HWND hwnd) {
    return g_InputIsolation ? TRUE : SetForegroundWindow(hwnd);
}

BOOL WINAPI HookBringWindowToTop(HWND hwnd) {
    return g_InputIsolation ? TRUE : BringWindowToTop(hwnd);
}

// input_isolation summary: the probe's input messages and the real ones dropped, by message.
void LogInputIsolationSummary() {
    if (!g_InputIsolation) {
        return;
    }
    std::string body = "\"event\":\"input_isolation\",\"probe_posted\":" +
                       std::to_string(InterlockedCompareExchange(&g_ProbeInputsPosted, 0, 0)) +
                       ",\"dropped\":" + std::to_string(InterlockedCompareExchange(&g_RealInputsDropped, 0, 0)) +
                       ",\"by_message\":{";
    EnterCriticalSection(&g_InputLock);
    bool first = true;
    for (const auto& entry : g_DroppedByMessage) {
        char item[48];
        std::snprintf(item, sizeof(item), "%s\"0x%04X\":%d", first ? "" : ",", entry.first, entry.second);
        body += item;
        first = false;
    }
    LeaveCriticalSection(&g_InputLock);
    WriteLogLine(body + "}");
}

LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (g_VirtualInputActive && !g_RealActivation) {
        if (msg == WM_ACTIVATEAPP && wparam == FALSE) {
            return 0;
        }
        if (msg == WM_KILLFOCUS) {
            return 0;
        }
    }
    if (g_InputIsolation) {
        if (msg == WM_MOUSEACTIVATE) {
            return MA_NOACTIVATE;
        }
        if (IsInputMessage(msg) && InSendMessage()) {
            NoteDroppedInput(msg);
            return 0;
        }
    }
    return g_OrigWndProc ? CallWindowProcA(g_OrigWndProc, hwnd, msg, wparam, lparam)
                         : DefWindowProcA(hwnd, msg, wparam, lparam);
}

void PatchIsolationIatOnModule(HMODULE mod) {
    if (!mod || !g_InputIsolation) {
        return;
    }
    PatchModuleIat(mod, "USER32.dll", "GetMessageA", reinterpret_cast<void*>(&HookGetMessageA));
    PatchModuleIat(mod, "USER32.dll", "PeekMessageA", reinterpret_cast<void*>(&HookPeekMessageA));
    PatchModuleIat(mod, "USER32.dll", "TranslateMessage", reinterpret_cast<void*>(&HookTranslateMessage));
    PatchModuleIat(mod, "USER32.dll", "PostMessageA", reinterpret_cast<void*>(&HookPostMessageA));
    PatchModuleIat(mod, "USER32.dll", "ShowWindow", reinterpret_cast<void*>(&HookShowWindow));
    PatchModuleIat(mod, "USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&HookSetWindowPos));
    PatchModuleIat(mod, "USER32.dll", "SetFocus", reinterpret_cast<void*>(&HookSetFocus));
    PatchModuleIat(mod, "USER32.dll", "SetActiveWindow", reinterpret_cast<void*>(&HookSetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "SetForegroundWindow", reinterpret_cast<void*>(&HookSetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "BringWindowToTop", reinterpret_cast<void*>(&HookBringWindowToTop));
}

void PatchInputIatOnModule(HMODULE mod) {
    if (!mod) {
        return;
    }
    PatchIsolationIatOnModule(mod);
    PatchModuleIat(mod, "USER32.dll", "GetForegroundWindow",
                   reinterpret_cast<void*>(&HookGetForegroundWindow),
                   reinterpret_cast<void**>(&g_RealGetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "GetFocus", reinterpret_cast<void*>(&HookGetFocus),
                   reinterpret_cast<void**>(&g_RealGetFocus));
    PatchModuleIat(mod, "USER32.dll", "GetActiveWindow",
                   reinterpret_cast<void*>(&HookGetActiveWindow),
                   reinterpret_cast<void**>(&g_RealGetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "GetCursorPos",
                   reinterpret_cast<void*>(&HookGetCursorPos),
                   reinterpret_cast<void**>(&g_RealGetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "SetCursorPos",
                   reinterpret_cast<void*>(&HookSetCursorPos),
                   reinterpret_cast<void**>(&g_RealSetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "ShowCursor", reinterpret_cast<void*>(&HookShowCursor),
                   reinterpret_cast<void**>(&g_RealShowCursor));
    PatchModuleIat(mod, "USER32.dll", "GetKeyState", reinterpret_cast<void*>(&HookGetKeyState),
                   reinterpret_cast<void**>(&g_RealGetKeyState));
    PatchModuleIat(mod, "USER32.dll", "GetAsyncKeyState",
                   reinterpret_cast<void*>(&HookGetAsyncKeyState),
                   reinterpret_cast<void**>(&g_RealGetAsyncKeyState));
    PatchModuleIat(mod, "DINPUT8.dll", "DirectInput8Create",
                   reinterpret_cast<void*>(&HookDirectInput8Create),
                   reinterpret_cast<void**>(&g_RealDirectInput8Create));
}

void InstallVirtualInputHooks() {
    if (!g_VirtualInputActive) {
        return;
    }
    PatchInputIatOnModule(GetModuleHandleA(nullptr));
    PatchInputIatOnModule(GetModuleHandleA("imeui.dll"));
    PatchInputIatOnModule(GetModuleHandleA("Common.dll"));
    if (!g_InputHooksInstalled) {
        g_InputHooksInstalled = true;
        WriteLogLine("\"event\":\"virtual_input_hooks_installed\"");
    }
}

// ---------------------------------------------------------------------------
// Modal dialog answers
// ---------------------------------------------------------------------------
//
// A message box or the low-machine warning dialog blocks the game thread until someone clicks
// it. In a disconnected session DirectSound has no device, and DALib's sound start-up calls the
// client's critical warning ("continue without sound?", MB_YESNO). The probe answers every game
// message box itself and logs a `message_box` event with caption, text and answer.

using FnMessageBoxA = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
using FnMessageBoxW = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT);
using FnDialogBoxParamA = INT_PTR(WINAPI*)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);

FnMessageBoxA g_RealMessageBoxA = nullptr;
FnMessageBoxW g_RealMessageBoxW = nullptr;
FnDialogBoxParamA g_RealDialogBoxParamA = nullptr;

// Template id of the client's low-machine warning (EngineInit.cpp); 1 continues the start-up.
constexpr uintptr_t kLowMachineWarningDialog = 0x82;

std::string WideToUtf8(const wchar_t* text) {
    if (!text) {
        return std::string();
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return std::string();
    }
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], len, nullptr, nullptr);
    return out;
}

// The button that keeps the game running: Yes, Ignore, OK; Cancel for Retry/Cancel.
int AutoAnswerMessageBox(UINT type) {
    switch (type & MB_TYPEMASK) {
    case MB_YESNO:
    case MB_YESNOCANCEL:
        return IDYES;
    case MB_ABORTRETRYIGNORE:
        return IDIGNORE;
    case MB_RETRYCANCEL:
    case MB_CANCELTRYCONTINUE:
        return IDCANCEL;
    default:
        return IDOK;
    }
}

const char* MessageBoxAnswerName(int answer) {
    switch (answer) {
    case IDYES:
        return "yes";
    case IDIGNORE:
        return "ignore";
    case IDCANCEL:
        return "cancel";
    default:
        return "ok";
    }
}

int LogAndAnswerMessageBox(const std::string& caption, const std::string& text, UINT type) {
    const int answer = AutoAnswerMessageBox(type);
    std::string msg = "\"event\":\"message_box\",\"caption\":\"" + JsonEscape(caption) +
                      "\",\"text\":\"" + JsonEscape(text) + "\",\"type\":" +
                      std::to_string(type) + ",\"answer\":\"" + MessageBoxAnswerName(answer) + "\"";
    WriteLogLine(msg);
    return answer;
}

int WINAPI HookMessageBoxA(HWND owner, LPCSTR text, LPCSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(caption ? caption : "", text ? text : "", type);
}

int WINAPI HookMessageBoxW(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(WideToUtf8(caption), WideToUtf8(text), type);
}

INT_PTR WINAPI HookDialogBoxParamA(HINSTANCE instance, LPCSTR templateName, HWND owner,
                                   DLGPROC dialogProc, LPARAM initParam) {
    const uintptr_t templateId = reinterpret_cast<uintptr_t>(templateName);
    if (IS_INTRESOURCE(templateName) && templateId == kLowMachineWarningDialog) {
        std::string msg = "\"event\":\"message_box\",\"caption\":\"low machine warning\",\"text\":\"";
        if (initParam) {
            msg += JsonEscape(WideToUtf8(*reinterpret_cast<const wchar_t* const*>(initParam)));
        }
        msg += "\",\"type\":0,\"answer\":\"yes\"";
        WriteLogLine(msg);
        return 1;
    }
    return g_RealDialogBoxParamA
               ? g_RealDialogBoxParamA(instance, templateName, owner, dialogProc, initParam)
               : -1;
}

void InstallModalDialogHooks() {
    const char* const modules[] = {nullptr, "Common.dll", "dacom.dll"};
    for (const char* name : modules) {
        HMODULE mod = GetModuleHandleA(name);
        PatchModuleIat(mod, "USER32.dll", "MessageBoxA", reinterpret_cast<void*>(&HookMessageBoxA),
                       reinterpret_cast<void**>(&g_RealMessageBoxA));
        PatchModuleIat(mod, "USER32.dll", "MessageBoxW", reinterpret_cast<void*>(&HookMessageBoxW),
                       reinterpret_cast<void**>(&g_RealMessageBoxW));
    }
    PatchModuleIat(GetModuleHandleA(nullptr), "USER32.dll", "DialogBoxParamA",
                   reinterpret_cast<void*>(&HookDialogBoxParamA),
                   reinterpret_cast<void**>(&g_RealDialogBoxParamA));
}

// ---------------------------------------------------------------------------
// Startup movies
// ---------------------------------------------------------------------------
//
// freelancer.exe plays the [Startup] movie_file entries through movie.dll's MediaPlayer before
// the menu (the runner comments them out unless intro_movies = true). Each PlayMovie logs and
// counts `movie_play` (file name, result, time since the probe loaded); each StopMovie logs and
// counts `movie_stop` with the seconds since its PlayMovie.

using PlayMovieFn = long(__cdecl*)(HWND, bool, const char*);
using StopMovieFn = void(__cdecl*)();
PlayMovieFn g_RealPlayMovie = nullptr;
StopMovieFn g_RealStopMovie = nullptr;
ULONGLONG g_MovieStartMs = 0;

long __cdecl HookPlayMovie(HWND hwnd, bool fullscreen, const char* path) {
    const long result = g_RealPlayMovie(hwnd, fullscreen, path);
    const char* name = path != nullptr ? path : "";
    for (const char* c = name; *c != '\0'; ++c) {
        if (*c == '\\' || *c == '/') {
            name = c + 1;
        }
    }
    g_MovieStartMs = GetTickCount64();
    WriteLogLine("\"event\":\"movie_play\",\"file\":\"" + JsonEscape(name) + "\",\"result\":" +
                 std::to_string(result) + ",\"fullscreen\":" + (fullscreen ? "true" : "false"));
    CountGameEvent("movie_play");
    return result;
}

void __cdecl HookStopMovie() {
    g_RealStopMovie();
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"movie_stop\",\"played_s\":%.2f",
                  static_cast<double>(GetTickCount64() - g_MovieStartMs) / 1000.0);
    WriteLogLine(msg);
    CountGameEvent("movie_stop");
}

void InstallMovieHooks() {
    HMODULE exe = GetModuleHandleA(nullptr);
    const bool play = PatchModuleIat(exe, "movie.dll", "?PlayMovie@MediaPlayer@@YAJPAUHWND__@@_NPBD@Z",
                                     reinterpret_cast<void*>(&HookPlayMovie),
                                     reinterpret_cast<void**>(&g_RealPlayMovie));
    const bool stop = PatchModuleIat(exe, "movie.dll", "?StopMovie@MediaPlayer@@YAXXZ",
                                     reinterpret_cast<void*>(&HookStopMovie),
                                     reinterpret_cast<void**>(&g_RealStopMovie));
    WriteLogLine(std::string("\"event\":\"movie_hooks\",\"ok\":") + (play && stop ? "true" : "false"));
}

// Logs `foreground` when a window of this process becomes or stops being the real foreground
// window (the probe's own import, not the virtual one the game sees). While it is in front, real
// keyboard and mouse input reach the game unless virtual input replaces them.
void NoteForegroundChange() {
    static int lastState = -1;
    const HWND foreground = GetForegroundWindow();
    DWORD processId = 0;
    if (foreground != nullptr) {
        GetWindowThreadProcessId(foreground, &processId);
    }
    const int state = processId == GetCurrentProcessId() ? 1 : 0;
    g_GameInForeground = state != 0;
    if (state == lastState) {
        return;
    }
    lastState = state;
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"foreground\",\"frame\":%d,\"value\":%s",
                  g_TotalFrames, state != 0 ? "true" : "false");
    WriteLogLine(msg);
}

void EnsureWindowSubclassAndFocus(bool pumpFocus) {
    if (!g_VirtualInputActive || !g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    if (!g_WndProcHooked) {
        g_OrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongA(g_Hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(&HookWndProc)));
        g_WndProcHooked = (g_OrigWndProc != nullptr);
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
    if (pumpFocus && !g_InitialFocusPumped) {
        g_InitialFocusPumped = true;
        if (g_OrigWndProc) {
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_SETFOCUS, 0, 0);
        } else {
            PostMessageA(g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            PostMessageA(g_Hwnd, WM_SETFOCUS, 0, 0);
        }
    }
}

void UpdateClientDimensionsFromWindow() {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
}

bool IsExtendedKey(int vk) {
    switch (vk) {
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_RCONTROL:
    case VK_RMENU:
        return true;
    default:
        return false;
    }
}

LPARAM BuildKeyLParam(int vk, bool isUp) {
    const UINT scan = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC) & 0xFF;
    DWORD lp = 1u | (scan << 16);
    if (IsExtendedKey(vk)) {
        lp |= (1u << 24);
    }
    if (isUp) {
        lp |= 0xC0000000u;
    }
    return static_cast<LPARAM>(lp);
}

void InjectSingleKey(int vk, bool down) {
    if (vk <= 0 || vk >= 256) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtKeys[vk] = down;
    LeaveCriticalSection(&g_InputLock);
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, down ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM>(vk),
                     BuildKeyLParam(vk, !down));
    }
}

// Posts the WM_CHAR message TranslateMessage would make for a typed character: repeat count 1
// and the scan code of the character's key in lParam.
void PostTypedCharacter(unsigned char ch) {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    const SHORT vkAndShift = VkKeyScanA(static_cast<CHAR>(ch));
    const UINT vk = (vkAndShift == -1) ? 0u : static_cast<UINT>(vkAndShift & 0xFF);
    const UINT scan = vk != 0 ? (MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) & 0xFF) : 0u;
    PostGameInput(g_Hwnd, WM_CHAR, static_cast<WPARAM>(ch), static_cast<LPARAM>(1u | (scan << 16)));
}

void ApplyKeyComboList(const std::vector<KeyCombo>& combos, bool down) {
    if (down) {
        for (const KeyCombo& c : combos) {
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, true);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, true);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, true);
            InjectSingleKey(c.vk, true);
        }
    } else {
        for (const KeyCombo& c : combos) {
            InjectSingleKey(c.vk, false);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, false);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, false);
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, false);
        }
    }
}

WPARAM CurrentMouseMkFlags() {
    WPARAM mk = 0;
    EnterCriticalSection(&g_InputLock);
    if (g_VirtMouseButtons[0]) mk |= MK_LBUTTON;
    if (g_VirtMouseButtons[1]) mk |= MK_RBUTTON;
    if (g_VirtMouseButtons[2]) mk |= MK_MBUTTON;
    if (g_VirtKeys[VK_SHIFT]) mk |= MK_SHIFT;
    if (g_VirtKeys[VK_CONTROL]) mk |= MK_CONTROL;
    LeaveCriticalSection(&g_InputLock);
    return mk;
}

void ResolveStepPoint(double rawX, double rawY, CoordMode mode, int& outX, int& outY) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    bool useNorm = false;
    if (mode == CoordMode::Normalized) {
        useNorm = true;
    } else if (mode == CoordMode::Auto) {
        useNorm = (rawX >= 0.0 && rawX <= 1.0 && rawY >= 0.0 && rawY <= 1.0);
    }
    int px = useNorm ? static_cast<int>(std::lround(rawX * static_cast<double>(w - 1)))
                     : static_cast<int>(std::lround(rawX));
    int py = useNorm ? static_cast<int>(std::lround(rawY * static_cast<double>(h - 1)))
                     : static_cast<int>(std::lround(rawY));
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));
    outX = px;
    outY = py;
}

void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));

    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = px;
    g_VirtMouseY = py;
    if (triggerMoveEvent) {
        g_VirtNudgeX = (px < w - 24) ? 1 : -1;
        g_VirtNudgeY = 0;
    } else {
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
    }
    LeaveCriticalSection(&g_InputLock);

    // Called from the step machine on the game thread: the game's cursor is placed directly.
    ResolveGameCursor();
    if (g_GameCursorX != nullptr) {
        *g_GameCursorX = px;
        *g_GameCursorY = py;
    }

    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, WM_MOUSEMOVE, CurrentMouseMkFlags(), MAKELPARAM(px, py));
    }
}

void SetVirtualMouseButton(int buttonIndex, bool down) {
    if (buttonIndex < 0 || buttonIndex >= 8) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseButtons[buttonIndex] = down;
    DIDEVICEOBJECTDATA ev = {};
    ev.dwOfs = DIMOFS_BUTTON0 + static_cast<DWORD>(buttonIndex * 1);
    ev.dwData = down ? 0x80u : 0x00u;
    ev.dwTimeStamp = g_VirtualClock ? VirtualTickCount() : GetTickCount();
    ev.dwSequence = g_DiSeqCounter++;
    g_DiBuffer.push_back(ev);
    LeaveCriticalSection(&g_InputLock);
}

void ClearAllVirtualInputs() {
    if (!g_InputLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    for (bool& b : g_VirtMouseButtons) {
        b = false;
    }
    for (bool& k : g_VirtKeys) {
        k = false;
    }
    g_VirtNudgeX = 0;
    g_VirtNudgeY = 0;
    g_DiBuffer.clear();
    LeaveCriticalSection(&g_InputLock);
}

// ---------------------------------------------------------------------------
// Window discovery & clean shutdown helpers
// ---------------------------------------------------------------------------

struct FindWindowCtx {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lparam) {
    auto* ctx = reinterpret_cast<FindWindowCtx*>(lparam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) {
        return TRUE;
    }
    char cls[64] = {};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (std::strcmp(cls, "Freelancer") == 0 || IsWindowVisible(hwnd)) {
        ctx->hwnd = hwnd;
        if (std::strcmp(cls, "Freelancer") == 0) {
            return FALSE;
        }
    }
    return TRUE;
}

HWND ResolveMainWindow() {
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    FindWindowCtx ctx{GetCurrentProcessId(), nullptr};
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.hwnd) {
        g_Hwnd = ctx.hwnd;
    }
    return g_Hwnd;
}

// Forward declaration so watchdog / shutdown can finalize active MP4 cleanly.
void StopVideoCaptureIfActive(const char* reason, int stepOrder);
// The clip as PNG frames (video_start format = frames, or no H.264 encoder): <stem>_frames\.
bool g_VideoFrames = false;
std::string g_VideoFramesDir;
// video_start contact_sheet = true: a copy of every frame at most 400 pixels wide, for
// <stem>_sheet.png at the stop.
bool g_VideoSheet = false;
std::vector<std::vector<uint8_t>> g_VideoSheetFrames;
std::vector<double> g_VideoSheetTimes;
bool ComposeContactSheet(const std::string& path, const std::vector<std::vector<uint8_t>>& frames,
                         const std::vector<double>& times, uint32_t width, uint32_t height);

bool ValidateProcessHeaps(const char* where);
void EnsureWatchdogStarted();

void RequestCleanQuit(const char* reason) {
    if (g_QuitPosted) {
        return;
    }
    g_QuitPosted = true;
    if (g_Config.heapCheckFrames > 0) {
        const bool heapOk = ValidateProcessHeaps("quit");
        char heapMsg[128];
        std::snprintf(heapMsg, sizeof(heapMsg),
                      "\"event\":\"heap_check_quit\",\"ok\":%s,\"frame\":%d", heapOk ? "true" : "false",
                      g_TotalFrames);
        WriteLogLine(heapMsg);
    }
    InterlockedExchange(&g_ShutdownRequested, 1);

    ClearAllVirtualInputs();
    StopVideoCaptureIfActive(reason, -1);
    // A prompt still open at the end (the run fails with its text); not from the watchdog
    // thread, which must not walk the interface while the game thread changes it.
    if (g_ProbeRole != "server" && std::strcmp(reason, "watchdog_timeout") != 0) {
        LogOpenPrompts("quit", g_StepIndex < g_Config.steps.size() ? g_Config.steps[g_StepIndex].order : -1);
    }

    HWND target = ResolveMainWindow();
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_requested\",\"reason\":\"%s\",\"hwnd\":\"0x%p\",\"frames\":%d,\"scene_frames\":%d",
                  reason, static_cast<void*>(target), g_TotalFrames, g_SceneFrames);
    WriteLogLine(msg);

    LogInputIsolationSummary();
    LogFrameRate();
    LogProjectileSummary();
    g_QuitFrame = g_TotalFrames;
    InterlockedExchange64(&g_QuitRequestedMs, static_cast<LONGLONG>(GetTickCount64()));
    EnsureWatchdogStarted();
    if (target && IsWindow(target)) {
        PostMessageA(target, WM_CLOSE, 0, 0);
    } else {
        PostQuitMessage(0);
    }
}

void LogNetGuardSummary();

// The end of a run whose game has not exited quit_grace seconds after the quit: a modal loop
// (NN_Prompt, NN_Error, the connect handshake) takes the WM_QUIT of the closed window and the
// game goes on without a window. The logs are complete (every line is flushed); the summary
// lines are written and the process ends with the given exit code.
void EndProcessAfterQuit(UINT exitCode, const char* reason) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_forced\",\"reason\":\"%s\",\"after_ms\":%llu,\"quit_frame\":%d,\"frames\":%d,"
                  "\"exit_code\":%u",
                  reason, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs), g_QuitFrame,
                  g_TotalFrames, exitCode);
    WriteLogLine(msg);
    LogNetGuardSummary();
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"forced\":true,\"quit_to_exit_ms\":%llu",
                  g_TotalFrames, g_SceneFrames, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs));
    WriteLogLine(msg);
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    TerminateProcess(GetCurrentProcess(), exitCode);
}

// Watches the run in real time: at max_seconds the quit (watchdog_timeout); after the quit a
// WM_QUIT for the game thread every kQuitRepostMs from kQuitRepostAfterMs on (a modal loop that
// took the first one returns and the main loop gets the next), and at quit_grace the end of the
// process.
constexpr ULONGLONG kQuitRepostAfterMs = 500;
constexpr ULONGLONG kQuitRepostMs = 250;

DWORD WINAPI WatchdogThreadProc(LPVOID) {
    const ULONGLONG deadlineMs = g_AttachTickMs + static_cast<ULONGLONG>(g_Config.maxSeconds * 1000.0);
    const ULONGLONG graceMs = static_cast<ULONGLONG>(g_Config.quitGraceSec * 1000.0);
    bool timedOut = false;
    ULONGLONG lastRepost = 0;
    for (;;) {
        if (InterlockedCompareExchange(&g_ProbeDetaching, 0, 0) != 0) {
            return 0;
        }
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG quitAt = static_cast<ULONGLONG>(
            InterlockedCompareExchange64(&g_QuitRequestedMs, 0, 0));
        if (quitAt != 0) {
            if (now - quitAt >= graceMs) {
                EndProcessAfterQuit(timedOut ? 2u : 0u, timedOut ? "watchdog_timeout" : "quit_grace");
                return 0;
            }
            if (now - quitAt >= kQuitRepostAfterMs && now - lastRepost >= kQuitRepostMs && g_GameThreadId != 0) {
                lastRepost = now;
                PostThreadMessageA(g_GameThreadId, WM_QUIT, 0, 0);
            }
        } else if (now >= deadlineMs) {
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"watchdog_timeout\",\"max_seconds\":%.2f,\"frames\":%d,\"scene_frames\":%d,\"step\":%u",
                          g_Config.maxSeconds, g_TotalFrames, g_SceneFrames,
                          static_cast<unsigned int>(g_StepIndex));
            WriteLogLine(msg);
            timedOut = true;
            RequestCleanQuit("watchdog_timeout");
        }
        Sleep(100);
    }
}

void EnsureWatchdogStarted() {
    if (!g_WatchdogThread && g_Config.valid && g_Config.maxSeconds > 0.0) {
        g_WatchdogThread = CreateThread(nullptr, 0, WatchdogThreadProc, nullptr, 0, nullptr);
    }
}

void InstallContentHooks();
void InstallMissileHooks(HMODULE serverDll);
void MissileTick();
bool g_MissileHooksTried = false;

// One server frame (server role): the frame count, Content.dll's trace hooks once Server.dll
// has loaded it, the trace sample, the missile trace and test, and the watchdog from the first
// frame on.
void ServerTick() {
    ++g_TotalFrames;
    if (g_TotalFrames == 1) {
        EnsureWatchdogStarted();
        WriteLogLine("\"event\":\"server_first_frame\"");
    }
    InstallContentHooks();
    NoteForegroundChange();
    TraceTick();
    if (!g_MissileHooksTried && (g_Config.missileTrace || g_Config.missileTestLaunches > 0)) {
        HMODULE serverDll = GetModuleHandleA("server.dll");
        if (serverDll != nullptr) {
            g_MissileHooksTried = true;
            InstallMissileHooks(serverDll);
        }
    }
    MissileTick();
    ServerSideTick();
    ServerObjectsTick();
    if (g_Config.serverBusyMs > 0.0 && (g_TotalFrames % 2) == 0) {
        LARGE_INTEGER start = {};
        LARGE_INTEGER now = {};
        QueryPerformanceCounter(&start);
        const LONGLONG busyTicks = static_cast<LONGLONG>(g_Config.serverBusyMs * g_QpcFrequency / 1000.0);
        do {
            QueryPerformanceCounter(&now);
        } while (now.QuadPart - start.QuadPart < busyTicks);
    }
}

// ---------------------------------------------------------------------------
// Back-buffer BGRA conversion, WIC PNG capture, & Media Foundation MP4 capture
// ---------------------------------------------------------------------------

template <typename T>
struct ComPtr {
    T* ptr = nullptr;
    ~ComPtr() {
        if (ptr) {
            ptr->Release();
        }
    }
    T** operator&() { return &ptr; }
    T* operator->() { return ptr; }
    operator bool() const { return ptr != nullptr; }
};

struct CaptureStats {
    bool ok = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pfId = 0;
    uint64_t totalPixels = 0;
    uint64_t nonBlackPixels = 0;
    double meanLuma = 0.0;
    long lockResult = 0;
    long wicHr = 0;
};

void ComposeOverlayInto(uint8_t* bgra, uint32_t width, uint32_t height);
void OverlayReadServerLog();
void ComposeAnnotationsInto(uint8_t* bgra, uint32_t width, uint32_t height, bool markersOnly = false);
bool SceneAnnotationMargin();
void ComposeMarginPicture(const std::vector<uint8_t>& frame, uint32_t width, uint32_t height, std::vector<uint8_t>& out,
                          uint32_t& outWidth, uint32_t& outHeight);
bool EvaluateEffectConditions(const std::string& spec, std::string& status, std::string& countsJson);
void PatchActiveCamera();
void RunSceneStep(const ProbeStep& step);
extern bool g_VideoAnnotate;
extern int g_LightsMaxSinceCapture;

bool CopyLockDataToBgra(const RpLockData& lock, std::vector<uint8_t>& bgra, bool computeStats,
                        CaptureStats* outStats) {
    if (!lock.bits || lock.width == 0 || lock.height == 0) {
        return false;
    }
    const uint32_t w = lock.width;
    const uint32_t h = lock.height;
    bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    uint64_t nonBlack = 0;
    uint64_t lumaSum = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = lock.bits + static_cast<size_t>(y) * lock.pitch;
        uint8_t* dstRow = bgra.data() + static_cast<size_t>(y) * w * 4;

        if (lock.pfId == 7 || lock.pfId == 8) {
            if (!computeStats) {
                std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * 4);
                for (uint32_t x = 0; x < w; ++x) {
                    dstRow[x * 4 + 3] = 0xFF;
                }
            } else {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t b = srcRow[x * 4 + 0];
                    const uint8_t g = srcRow[x * 4 + 1];
                    const uint8_t r = srcRow[x * 4 + 2];
                    dstRow[x * 4 + 0] = b;
                    dstRow[x * 4 + 1] = g;
                    dstRow[x * 4 + 2] = r;
                    dstRow[x * 4 + 3] = 0xFF;
                    if (r > 4 || g > 4 || b > 4) {
                        ++nonBlack;
                    }
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 2) {
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t b = srcRow[x * 3 + 0];
                const uint8_t g = srcRow[x * 3 + 1];
                const uint8_t r = srcRow[x * 3 + 2];
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 3) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x3F) * 255 / 63);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 4 || lock.pfId == 6) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 10) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x1F) * 255 / 31);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else {
            return false;
        }
    }

    if (outStats) {
        outStats->width = w;
        outStats->height = h;
        outStats->pfId = lock.pfId;
        outStats->totalPixels = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
        if (computeStats) {
            outStats->nonBlackPixels = nonBlack;
            outStats->meanLuma = outStats->totalPixels > 0
                                     ? static_cast<double>(lumaSum) /
                                           static_cast<double>(outStats->totalPixels)
                                     : 0.0;
        }
    }
    return true;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) {
        return std::wstring();
    }
    const int wlen = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) {
        return std::wstring();
    }
    std::wstring out(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &out[0], wlen);
    if (!out.empty() && out.back() == L'\0') {
        out.pop_back();
    }
    return out;
}

HRESULT SaveBgraPngWic(const std::string& outPath, uint32_t width, uint32_t height, uint8_t* bgraData) {
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) {
        return E_FAIL;
    }

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;

    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;

    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr)) return hr;

    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;

    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    const UINT bufSize = stride * height;
    hr = frame->WritePixels(height, stride, bufSize, bgraData);
    if (FAILED(hr)) return hr;

    hr = frame->Commit();
    if (FAILED(hr)) return hr;

    return encoder->Commit();
}

// annotate: 0 the frame, 1 the frame with the scene annotations, 2 both (the annotated one as
// <name>_annotated.png).
CaptureStats CaptureScreenshot(void* pipeline, const std::string& resolvedPath, int annotate = 0) {
    CaptureStats stats;
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        stats.lockResult = -1;
        return stats;
    }

    RpLockData lock = {};
    const Genresult lr = g_OrigLockBuffer(pipeline, &lock);
    stats.lockResult = lr;
    if (lr != kGrOk) {
        return stats;
    }

    std::vector<uint8_t> bgra;
    const bool converted = CopyLockDataToBgra(lock, bgra, true, &stats);
    g_OrigUnlockBuffer(pipeline);

    if (!converted) {
        stats.wicHr = E_INVALIDARG;
        return stats;
    }
    if (annotate == 2) {
        std::vector<uint8_t> plain = bgra;
        ComposeOverlayInto(plain.data(), stats.width, stats.height);
        SaveBgraPngWic(resolvedPath, stats.width, stats.height, plain.data());
    }
    uint32_t outWidth = stats.width;
    uint32_t outHeight = stats.height;
    if (annotate != 0 && SceneAnnotationMargin()) {
        // Title above, legend and caption below the game's picture.
        ComposeOverlayInto(bgra.data(), stats.width, stats.height);
        std::vector<uint8_t> framed;
        ComposeMarginPicture(bgra, stats.width, stats.height, framed, outWidth, outHeight);
        bgra.swap(framed);
    } else {
        if (annotate != 0) {
            ComposeAnnotationsInto(bgra.data(), stats.width, stats.height);
        }
        ComposeOverlayInto(bgra.data(), stats.width, stats.height);
    }

    std::string path = resolvedPath;
    if (annotate == 2) {
        path = PathWithoutExtension(path) + "_annotated.png";
    }
    stats.wicHr = SaveBgraPngWic(path, outWidth, outHeight, bgra.data());
    stats.ok = SUCCEEDED(stats.wicHr);
    return stats;
}

std::string ResolveOutputPath(const std::string& rawPath) {
    if (IsAbsolutePath(rawPath)) {
        return rawPath;
    }
    if (!g_OutDir.empty()) {
        return JoinPath(g_OutDir, rawPath);
    }
    return JoinPath(GetExeDir(), rawPath);
}

// Media Foundation H.264 MP4 recording state
CRITICAL_SECTION g_VideoLock;
bool g_VideoLockInitialized = false;
bool g_MfStarted = false;
bool g_ComInitializedByProbe = false;
bool g_VideoRecording = false;
IMFSinkWriter* g_VideoWriter = nullptr;
DWORD g_VideoStreamIndex = 0;
std::string g_VideoPath;
uint32_t g_VideoWidth = 960;
uint32_t g_VideoHeight = 540;
uint32_t g_VideoFps = 30;
uint32_t g_VideoBitrate = 2500000;
int g_VideoFramesWritten = 0;
LARGE_INTEGER g_QpcFreq = {};
LARGE_INTEGER g_VideoStartQpc = {};
LONGLONG g_VideoNextTarget100ns = 0;
LONGLONG g_VideoLastSampleTime100ns = -1;
std::vector<uint8_t> g_VideoSrcBgra;
std::vector<uint8_t> g_VideoDstBgra;

void DownscaleBgraBilinear(const uint8_t* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw,
                            uint32_t dh) {
    if (sw == dw && sh == dh) {
        std::memcpy(dst, src, static_cast<size_t>(dw) * dh * 4);
        return;
    }

    std::vector<uint32_t> x0Arr(dw);
    std::vector<uint32_t> x1Arr(dw);
    std::vector<uint32_t> wxArr(dw);
    for (uint32_t x = 0; x < dw; ++x) {
        const double sx = ((static_cast<double>(x) + 0.5) * static_cast<double>(sw) /
                           static_cast<double>(dw)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sw - 1), sx));
        const uint32_t x0 = static_cast<uint32_t>(clamped);
        const uint32_t x1 = (std::min)(x0 + 1, sw - 1);
        x0Arr[x] = x0;
        x1Arr[x] = x1;
        wxArr[x] = static_cast<uint32_t>((clamped - static_cast<double>(x0)) * 256.0 + 0.5);
    }

    for (uint32_t y = 0; y < dh; ++y) {
        const double sy = ((static_cast<double>(y) + 0.5) * static_cast<double>(sh) /
                           static_cast<double>(dh)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sh - 1), sy));
        const uint32_t y0 = static_cast<uint32_t>(clamped);
        const uint32_t y1 = (std::min)(y0 + 1, sh - 1);
        const uint32_t wy = static_cast<uint32_t>((clamped - static_cast<double>(y0)) * 256.0 + 0.5);
        const uint32_t iwy = 256u - wy;

        const uint8_t* row0 = src + static_cast<size_t>(y0) * sw * 4;
        const uint8_t* row1 = src + static_cast<size_t>(y1) * sw * 4;
        uint8_t* outRow = dst + static_cast<size_t>(y) * dw * 4;

        for (uint32_t x = 0; x < dw; ++x) {
            const uint32_t x0 = x0Arr[x] * 4;
            const uint32_t x1 = x1Arr[x] * 4;
            const uint32_t wx = wxArr[x];
            const uint32_t iwx = 256u - wx;

            const uint32_t w00 = iwx * iwy;
            const uint32_t w10 = wx * iwy;
            const uint32_t w01 = iwx * wy;
            const uint32_t w11 = wx * wy;

            const uint32_t b = (row0[x0 + 0] * w00 + row0[x1 + 0] * w10 + row1[x0 + 0] * w01 +
                                row1[x1 + 0] * w11 + 32768u) >>
                               16;
            const uint32_t g = (row0[x0 + 1] * w00 + row0[x1 + 1] * w10 + row1[x0 + 1] * w01 +
                                row1[x1 + 1] * w11 + 32768u) >>
                               16;
            const uint32_t r = (row0[x0 + 2] * w00 + row0[x1 + 2] * w10 + row1[x0 + 2] * w01 +
                                row1[x1 + 2] * w11 + 32768u) >>
                               16;

            outRow[x * 4 + 0] = static_cast<uint8_t>(b);
            outRow[x * 4 + 1] = static_cast<uint8_t>(g);
            outRow[x * 4 + 2] = static_cast<uint8_t>(r);
            outRow[x * 4 + 3] = 0xFF;
        }
    }
}

// Recording as PNG frames in <stem>_frames\: the state of a started capture without a writer.
bool StartFrameSequence(const std::string& resolvedPath, uint32_t width, uint32_t height, uint32_t fps,
                        int stepOrder, long encoderHr) {
    g_VideoFramesDir = PathWithoutExtension(resolvedPath) + "_frames";
    EnsureParentDirectories(g_VideoFramesDir + "\\frame_0000.png");
    // The frames of an earlier run go first.
    WIN32_FIND_DATAA fd = {};
    HANDLE find = FindFirstFileA((g_VideoFramesDir + "\\frame_*.png").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            DeleteFileA((g_VideoFramesDir + "\\" + fd.cFileName).c_str());
        } while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    QueryPerformanceFrequency(&g_QpcFreq);
    QueryPerformanceCounter(&g_VideoStartQpc);
    g_VideoFrames = true;
    g_VideoPath = resolvedPath;
    g_VideoWidth = width;
    g_VideoHeight = height;
    g_VideoFps = fps;
    g_VideoFramesWritten = 0;
    g_VideoNextTarget100ns = 0;
    g_VideoLastSampleTime100ns = -1;
    g_VideoDstBgra.resize(static_cast<size_t>(width) * height * 4);
    g_VideoRecording = true;
    char msg[1024];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"video_start\",\"step\":%d,\"path\":\"%s\",\"ok\":true,\"format\":\"frames\","
                  "\"encoder_hr\":%ld,\"width\":%u,\"height\":%u,\"fps\":%u",
                  stepOrder, JsonEscape(g_VideoFramesDir).c_str(), encoderHr, width, height, fps);
    WriteLogLine(msg);
    return true;
}

bool StartVideoCapture(const std::string& resolvedPath, uint32_t width, uint32_t height,
                       uint32_t fps, uint32_t bitrate, int stepOrder, bool framesOnly = false) {
    StopVideoCaptureIfActive("restarted", stepOrder);
    g_VideoFrames = false;
    g_VideoSheetFrames.clear();
    g_VideoSheetTimes.clear();

    EnterCriticalSection(&g_VideoLock);
    EnsureParentDirectories(resolvedPath);
    const std::wstring wpath = ToWide(resolvedPath);
    if (wpath.empty()) {
        LeaveCriticalSection(&g_VideoLock);
        return false;
    }

    // H.264 requires even dimensions.
    width = (std::max)(64u, width & ~1u);
    height = (std::max)(64u, height & ~1u);
    fps = (std::max)(1u, (std::min)(120u, fps));
    bitrate = (std::max)(100000u, bitrate);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }
    if (framesOnly) {
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, 0);
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    HRESULT hr = S_OK;
    if (!g_MfStarted) {
        hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) {
            char err[192];
            std::snprintf(err, sizeof(err), "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"hr\":%ld",
                          stepOrder, static_cast<long>(hr));
            WriteLogLine(err);
            const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
            LeaveCriticalSection(&g_VideoLock);
            return started;
        }
        g_MfStarted = true;
    }

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) {
        attr->Release();
    }
    if (FAILED(hr) || !writer) {
        char err[256];
        std::snprintf(err, sizeof(err), "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"stage\":\"sink\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr)) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &g_VideoStreamIndex);
        outType->Release();
    }

    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr)) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, width, height);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            // Explicit positive stride encodes top-down BGRA orientation.
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);
            hr = writer->SetInputMediaType(g_VideoStreamIndex, inType, nullptr);
            inType->Release();
        }
    }

    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }

    if (FAILED(hr)) {
        writer->Release();
        char err[256];
        std::snprintf(err, sizeof(err),
                      "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"stage\":\"config\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        DeleteFileA(resolvedPath.c_str());
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    QueryPerformanceFrequency(&g_QpcFreq);
    QueryPerformanceCounter(&g_VideoStartQpc);
    g_VideoWriter = writer;
    g_VideoPath = resolvedPath;
    g_VideoWidth = width;
    g_VideoHeight = height;
    g_VideoFps = fps;
    g_VideoBitrate = bitrate;
    g_VideoFramesWritten = 0;
    g_VideoNextTarget100ns = 0;
    g_VideoLastSampleTime100ns = -1;
    g_VideoDstBgra.resize(static_cast<size_t>(width) * height * 4);
    g_VideoRecording = true;

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_start\",\"step\":%d,\"path\":\"%s\",\"ok\":true,\"width\":%u,\"height\":%u,\"fps\":%u,\"bitrate\":%u",
        stepOrder, JsonEscape(resolvedPath).c_str(), width, height, fps, bitrate);
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
    return true;
}

void StopVideoCaptureIfActive(const char* reason, int stepOrder) {
    if (!g_VideoLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || (!g_VideoWriter && !g_VideoFrames)) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const double durationS =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) /
                  static_cast<double>(g_QpcFreq.QuadPart)
            : 0.0;

    HRESULT hr = S_OK;
    if (g_VideoWriter != nullptr) {
        hr = g_VideoWriter->Finalize();
        g_VideoWriter->Release();
        g_VideoWriter = nullptr;
    }
    g_VideoRecording = false;
    std::string sheetPath;
    if (g_VideoSheet && !g_VideoSheetFrames.empty()) {
        sheetPath = PathWithoutExtension(g_VideoPath) + "_sheet.png";
        const uint32_t tw = (std::min)(g_VideoWidth, 400u);
        if (!ComposeContactSheet(sheetPath, g_VideoSheetFrames, g_VideoSheetTimes, tw, tw * g_VideoHeight / g_VideoWidth)) {
            sheetPath.clear();
        }
    }
    g_VideoSheetFrames.clear();
    g_VideoSheetTimes.clear();

    uint64_t fileBytes = 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExA(g_VideoPath.c_str(), GetFileExInfoStandard, &fad)) {
        fileBytes = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_stop\",\"step\":%d,\"reason\":\"%s\",\"path\":\"%s\",\"ok\":%s,\"format\":\"%s\",\"frames_written\":%d,\"duration_s\":%.3f,\"bytes\":%llu,\"hr\":%ld,\"sheet\":\"%s\"",
        stepOrder, reason ? reason : "step", JsonEscape(g_VideoFrames ? g_VideoFramesDir : g_VideoPath).c_str(),
        SUCCEEDED(hr) ? "true" : "false", g_VideoFrames ? "frames" : "mp4", g_VideoFramesWritten, durationS,
        static_cast<unsigned long long>(fileBytes), static_cast<long>(hr), JsonEscape(sheetPath).c_str());
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
}

void MaybeCaptureVideoFrame(void* pipeline) {
    if (!g_VideoRecording || (!g_VideoWriter && !g_VideoFrames) || !g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        return;
    }

    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || (!g_VideoWriter && !g_VideoFrames)) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const LONGLONG elapsed100ns =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<LONGLONG>(
                  (static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) * 10000000.0) /
                  static_cast<double>(g_QpcFreq.QuadPart))
            : 0;

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(g_VideoFps);
    if (g_VideoFramesWritten > 0 && elapsed100ns < g_VideoNextTarget100ns) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    RpLockData lock = {};
    if (g_OrigLockBuffer(pipeline, &lock) != kGrOk) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    CaptureStats dummy{};
    const bool converted = CopyLockDataToBgra(lock, g_VideoSrcBgra, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!converted || lock.width == 0 || lock.height == 0) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    if (g_VideoAnnotate) {
        ComposeAnnotationsInto(g_VideoSrcBgra.data(), lock.width, lock.height);
    }
    ComposeOverlayInto(g_VideoSrcBgra.data(), lock.width, lock.height);
    g_VideoDstBgra.resize(static_cast<size_t>(g_VideoWidth) * g_VideoHeight * 4);
    DownscaleBgraBilinear(g_VideoSrcBgra.data(), lock.width, lock.height, g_VideoDstBgra.data(),
                          g_VideoWidth, g_VideoHeight);
    if (g_VideoSheet && g_VideoSheetFrames.size() < 1800) {
        const uint32_t tw = (std::min)(g_VideoWidth, 400u);
        const uint32_t th = tw * g_VideoHeight / g_VideoWidth;
        std::vector<uint8_t> thumb(static_cast<size_t>(tw) * th * 4);
        DownscaleBgraBilinear(g_VideoDstBgra.data(), g_VideoWidth, g_VideoHeight, thumb.data(), tw, th);
        g_VideoSheetFrames.push_back(std::move(thumb));
        g_VideoSheetTimes.push_back(static_cast<double>(elapsed100ns) / 10000000.0);
    }
    if (g_VideoFrames) {
        char name[32];
        std::snprintf(name, sizeof(name), "\\frame_%04d.png", g_VideoFramesWritten);
        if (SUCCEEDED(SaveBgraPngWic(g_VideoFramesDir + name, g_VideoWidth, g_VideoHeight, g_VideoDstBgra.data()))) {
            ++g_VideoFramesWritten;
            while (g_VideoNextTarget100ns <= elapsed100ns) {
                g_VideoNextTarget100ns += frameDur100ns;
            }
        }
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    const DWORD dstStride = g_VideoWidth * 4;
    const DWORD dstBytes = dstStride * g_VideoHeight;
    IMFMediaBuffer* buf = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(dstBytes, &buf);
    if (SUCCEEDED(hr) && buf) {
        BYTE* dstPtr = nullptr;
        hr = buf->Lock(&dstPtr, nullptr, nullptr);
        if (SUCCEEDED(hr) && dstPtr) {
            MFCopyImage(dstPtr, static_cast<LONG>(dstStride), g_VideoDstBgra.data(),
                        static_cast<LONG>(dstStride), dstStride, g_VideoHeight);
            buf->Unlock();
            buf->SetCurrentLength(dstBytes);
        }
        IMFSample* sample = nullptr;
        if (SUCCEEDED(hr)) {
            hr = MFCreateSample(&sample);
        }
        if (SUCCEEDED(hr) && sample) {
            const LONGLONG sampleTime =
                (g_VideoFramesWritten == 0)
                    ? 0LL
                    : (std::max)(g_VideoLastSampleTime100ns + 10000LL, elapsed100ns);
            sample->AddBuffer(buf);
            sample->SetSampleTime(sampleTime);
            sample->SetSampleDuration(frameDur100ns);
            hr = g_VideoWriter->WriteSample(g_VideoStreamIndex, sample);
            if (SUCCEEDED(hr)) {
                g_VideoLastSampleTime100ns = sampleTime;
                ++g_VideoFramesWritten;
                while (g_VideoNextTarget100ns <= elapsed100ns) {
                    g_VideoNextTarget100ns += frameDur100ns;
                }
            }
            sample->Release();
        }
        buf->Release();
    }
    LeaveCriticalSection(&g_VideoLock);
}

// ---------------------------------------------------------------------------
// Single-frame draw-call dissection (frame_dissect)
// ---------------------------------------------------------------------------

struct DissectResolvedSymbol {
    std::string module;
    std::string function;
    std::string file;
    int line = 0;
    bool hasFunction = false;
    bool hasLine = false;
};

struct DissectTextureEntry {
    int stage = 0;
    void* handle = nullptr;
    unsigned int width = 0;
    unsigned int height = 0;
    std::string format;
};

struct DissectTransformIdx {
    int world = -1;
    int view = -1;
    int projection = -1;
};

struct DissectViewport {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    float minZ = 0.0f;
    float maxZ = 1.0f;

    bool operator==(const DissectViewport& o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && minZ == o.minZ && maxZ == o.maxZ;
    }
    bool operator!=(const DissectViewport& o) const { return !(*this == o); }
};

struct DissectDrawRecord {
    int n = 0;
    std::string stageId;
    std::string api;
    std::string primName;
    unsigned long prim = 0;
    unsigned int primCount = 0;
    bool hasVertexCount = false;
    unsigned int vertexCount = 0;
    bool hasIndexCount = false;
    unsigned int indexCount = 0;
    bool hasFvf = false;
    unsigned int fvf = 0;

    // 10 key render states at draw time
    int rsZEnable = 1;
    int rsZWriteEnable = 1;
    int rsAlphaBlendEnable = 0;
    int rsSrcBlend = 2;
    int rsDestBlend = 1;
    int rsCullMode = 1;
    int rsFillMode = 3;
    int rsLighting = 0;
    int rsFogEnable = 0;
    int rsAlphaTestEnable = 0;

    // State changes relative to previous draw (or BeginScene for draw 1)
    std::vector<std::pair<std::string, std::string>> stateDeltaJson;

    std::vector<DissectTextureEntry> textures;
    DissectTransformIdx transforms;
    DissectViewport viewport;
    void* renderTarget = nullptr;

    std::vector<uintptr_t> stackAddrs;
    std::string thumbRel;
    std::string maskRel;
    uint64_t changedPixels = 0;
    bool hasBbox = false;
    double bbox[4] = {0.0, 0.0, 0.0, 0.0};
};

struct DissectEventRecord {
    int afterDraw = 0;
    std::string type;  // "clear", "viewport", "render_target"
    std::string flagsStr;
    std::string colorHex;
    float z = 1.0f;
    DissectViewport viewport;
    std::string renderTargetStr;
    std::vector<uintptr_t> stackAddrs;
};

struct DissectStageRecord {
    std::string id;
    int index = 0;
    std::string label;
    std::string kind;
    std::string reason;
    int firstDraw = 0;
    int lastDraw = 0;
    std::string imageRel;
    std::vector<std::string> dominantCallers;
};

struct DissectTexMeta {
    unsigned int width = 0;
    unsigned int height = 0;
    std::string format;
    bool valid = false;
};

struct DissectStateShadow {
    std::map<unsigned int, int> renderStates;
    bool tssValid[8][32] = {};
    int tssValues[8][32] = {};
    void* boundTextures[8] = {};
};

bool g_DissectArmed = false;
bool g_DissectActive = false;
bool g_DissectCompletedThisStep = false;
int g_DissectStepOrder = -1;
std::string g_DissectBundleDir;
std::string g_DissectTmpDir;
uint32_t g_DissectThumbW = 384;
uint32_t g_DissectThumbH = 216;
int g_DissectThumbQuality = 60;
constexpr int kDissectStageJpegQuality = 88;
bool g_DissectAssemblyVideo = true;
// frame_dissect annotate = true: final_annotated.png, the markers and annotations drawn into the
// dissected frame. stage_overlays = true: overlays/sNN.jpg, the final picture with the pixels each
// stage changed kept bright and outlined and the rest darkened, the stage named in a band.
bool g_DissectAnnotate = false;
bool g_DissectStageOverlays = false;
uint32_t g_DissectVideoW = 960;
uint32_t g_DissectVideoH = 540;
uint32_t g_DissectVideoFps = 30;
uint32_t g_DissectVideoBitrate = 1000000;
int g_DissectFrameIndex = 0;

uint32_t g_DissectWidth = 0;
uint32_t g_DissectHeight = 0;
uint32_t g_DissectPfId = 0;
std::vector<uint8_t> g_DissectPrevBgra;
std::vector<uint8_t> g_DissectCurrBgra;
std::vector<uint8_t> g_DissectThumbBgra;
std::vector<uint8_t> g_DissectBgrScratch;
std::vector<uint8_t> g_DissectMaskGray;
std::vector<uint8_t> g_DissectDiffBits;
std::vector<bool> g_DissectTmpSaved;
int g_DissectLastEventCountAtDraw = 0;

DissectStateShadow g_DissectBeginState;
DissectStateShadow g_DissectCurState;
DissectStateShadow g_DissectPrevDrawState;
bool g_DissectHasPrevDrawState = false;
DissectViewport g_DissectCurViewport;
void* g_DissectCurRenderTarget = nullptr;
std::array<float, 16> g_DissectWorldMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
std::array<float, 16> g_DissectViewMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
std::array<float, 16> g_DissectProjMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::vector<std::array<float, 16>> g_DissectMatrices;
std::vector<DissectDrawRecord> g_DissectDraws;
std::vector<DissectEventRecord> g_DissectEvents;
std::unordered_map<void*, DissectTexMeta> g_DissectTexCache;
std::unordered_map<uintptr_t, DissectResolvedSymbol> g_DissectSymCache;
IWICImagingFactory* g_DissectWicFactory = nullptr;

// Standard D3D8/9 render-state IDs seeded at BeginScene (matches RP9 RENDER_STATE_PROPERTIES).
constexpr unsigned int kTrackedRenderStateIds[] = {
    7,   8,   9,   10,  14,  15,  16,  19,  20,  22,  23,  24,  25,  26,  27,  28,
    29,  30,  34,  35,  36,  37,  38,  40,  47,  48,  52,  53,  54,  55,  56,  57,
    58,  59,  60,  128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 139, 140, 141,
    142, 143, 145, 146, 147, 148, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160,
    161, 162, 163, 164, 165, 166, 167, 168, 170, 171, 172, 173};

constexpr int kTrackedTssIds[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 13, 14,
                                  15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28};

std::string NormalizeSlashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

std::string ExtractModuleRange(HMODULE mod, uintptr_t& outBase, uintptr_t& outEnd) {
    outBase = 0;
    outEnd = 0;
    if (!mod) return "";
    auto* base = reinterpret_cast<const uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return "";
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return "";
    outBase = reinterpret_cast<uintptr_t>(mod);
    outEnd = outBase + static_cast<uintptr_t>(nt->OptionalHeader.SizeOfImage);
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? full : full.substr(slash + 1);
}

void RefreshIgnoredModuleRanges() {
    if (g_SelfBase == 0 && g_SelfModule) {
        ExtractModuleRange(g_SelfModule, g_SelfBase, g_SelfEnd);
    }
    if (g_Rp9Base == 0) {
        HMODULE rp9 = GetModuleHandleA("RP9.dll");
        if (rp9) {
            ExtractModuleRange(rp9, g_Rp9Base, g_Rp9End);
        }
    }
}

bool IsIgnoredStackAddr(uintptr_t addr) {
    RefreshIgnoredModuleRanges();
    if (g_SelfBase != 0 && addr >= g_SelfBase && addr < g_SelfEnd) return true;
    if (g_Rp9Base != 0 && addr >= g_Rp9Base && addr < g_Rp9End) return true;
    return false;
}

void CaptureFilteredStack(std::vector<uintptr_t>& outFrames) {
    outFrames.clear();
    void* raw[32] = {};
    const USHORT count = CaptureStackBackTrace(0, 32, raw, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        const uintptr_t addr = reinterpret_cast<uintptr_t>(raw[i]);
        if (addr == 0) break;
        if (IsIgnoredStackAddr(addr)) continue;
        outFrames.push_back(addr);
        if (outFrames.size() >= 12) break;
    }
}

std::string NormalizeScenarioRelPath(const std::string& raw) {
    const std::string norm = NormalizeSlashes(raw);
    const std::string low = ToLower(norm);
    size_t pos = low.find("/tools/");
    if (pos != std::string::npos) {
        return norm.substr(pos + 1);
    }
    if (low.rfind("tools/", 0) == 0) {
        return norm;
    }
    const size_t slash = norm.find_last_of('/');
    return (slash == std::string::npos) ? norm : norm.substr(slash + 1);
}

std::string NormalizeRepoSourcePath(const char* rawFile) {
    if (!rawFile || rawFile[0] == '\0') return "";
    const std::string norm = NormalizeSlashes(rawFile);
    const std::string low = ToLower(norm);
    static const char* const kKnownRoots[] = {
        "engine/", "freelancer/", "game/", "include/", "flserver/", "listserver/", "network/",
        "thirdparty/"};
    size_t searchPos = 0;
    while (searchPos < low.size()) {
        size_t pos = std::string::npos;
        if (searchPos == 0 && low.rfind("src/", 0) == 0) {
            pos = 0;
        } else {
            const size_t found = low.find("/src/", searchPos);
            if (found != std::string::npos) {
                pos = found + 1;
            }
        }
        if (pos == std::string::npos) break;
        const size_t afterSrc = pos + 4;
        for (const char* root : kKnownRoots) {
            const size_t rootLen = std::strlen(root);
            if (low.compare(afterSrc, rootLen, root) == 0) {
                return std::string("src/") + norm.substr(afterSrc);
            }
        }
        searchPos = afterSrc;
    }
    return "";
}

const char* PrimTypeName(unsigned long prim) {
    switch (prim) {
    case 1: return "POINTLIST";
    case 2: return "LINELIST";
    case 3: return "LINESTRIP";
    case 4: return "TRIANGLELIST";
    case 5: return "TRIANGLESTRIP";
    case 6: return "TRIANGLEFAN";
    default: return nullptr;
    }
}

const char* PixelFormatName(int pfId) {
    switch (pfId) {
    case 1: return "P8";
    case 2: return "R8G8B8";
    case 3: return "R5G6B5";
    case 4: return "X1R5G5B5";
    case 5: return "A4R4G4B4";
    case 6: return "A1R5G5B5";
    case 7: return "A8R8G8B8";
    case 8: return "X8R8G8B8";
    case 10: return "DXT1";
    case 11: return "DXT2";
    case 12: return "DXT3";
    case 13: return "DXT4";
    case 14: return "DXT5";
    default: return nullptr;
    }
}

const char* RenderStateName(unsigned int rs) {
    switch (rs) {
    case 7: return "ZENABLE";
    case 8: return "FILLMODE";
    case 9: return "SHADEMODE";
    case 10: return "LINEPATTERN";
    case 14: return "ZWRITEENABLE";
    case 15: return "ALPHATESTENABLE";
    case 16: return "LASTPIXEL";
    case 19: return "SRCBLEND";
    case 20: return "DESTBLEND";
    case 22: return "CULLMODE";
    case 23: return "ZFUNC";
    case 24: return "ALPHAREF";
    case 25: return "ALPHAFUNC";
    case 26: return "DITHERENABLE";
    case 27: return "ALPHABLENDENABLE";
    case 28: return "FOGENABLE";
    case 29: return "SPECULARENABLE";
    case 30: return "ZVISIBLE";
    case 34: return "FOGCOLOR";
    case 35: return "FOGTABLEMODE";
    case 36: return "FOGSTART";
    case 37: return "FOGEND";
    case 38: return "FOGDENSITY";
    case 40: return "EDGEANTIALIAS";
    case 47: return "ZBIAS";
    case 48: return "RANGEFOGENABLE";
    case 52: return "STENCILENABLE";
    case 53: return "STENCILFAIL";
    case 54: return "STENCILZFAIL";
    case 55: return "STENCILPASS";
    case 56: return "STENCILFUNC";
    case 57: return "STENCILREF";
    case 58: return "STENCILMASK";
    case 59: return "STENCILWRITEMASK";
    case 60: return "TEXTUREFACTOR";
    case 128: return "WRAP0";
    case 129: return "WRAP1";
    case 130: return "WRAP2";
    case 131: return "WRAP3";
    case 132: return "WRAP4";
    case 133: return "WRAP5";
    case 134: return "WRAP6";
    case 135: return "WRAP7";
    case 136: return "CLIPPING";
    case 137: return "LIGHTING";
    case 139: return "AMBIENT";
    case 140: return "FOGVERTEXMODE";
    case 141: return "COLORVERTEX";
    case 142: return "LOCALVIEWER";
    case 143: return "NORMALIZENORMALS";
    case 145: return "DIFFUSEMATERIALSOURCE";
    case 146: return "SPECULARMATERIALSOURCE";
    case 147: return "AMBIENTMATERIALSOURCE";
    case 148: return "EMISSIVEMATERIALSOURCE";
    case 151: return "VERTEXBLEND";
    case 152: return "CLIPPLANEENABLE";
    case 153: return "SOFTWAREVERTEXPROCESSING";
    case 154: return "POINTSIZE";
    case 155: return "POINTSIZE_MIN";
    case 156: return "POINTSPRITEENABLE";
    case 157: return "POINTSCALEENABLE";
    case 158: return "POINTSCALE_A";
    case 159: return "POINTSCALE_B";
    case 160: return "POINTSCALE_C";
    case 161: return "MULTISAMPLEANTIALIAS";
    case 162: return "MULTISAMPLEMASK";
    case 163: return "PATCHEDGESTYLE";
    case 164: return "PATCHSEGMENTS";
    case 165: return "DEBUGMONITORTOKEN";
    case 166: return "POINTSIZE_MAX";
    case 167: return "INDEXEDVERTEXBLENDENABLE";
    case 168: return "COLORWRITEENABLE";
    case 170: return "TWEENFACTOR";
    case 171: return "BLENDOP";
    case 172: return "POSITIONORDER";
    case 173: return "NORMALORDER";
    default: return nullptr;
    }
}

std::string TextureStageKeyName(int stage, int type) {
    char buf[64];
    switch (type) {
    case 1: std::snprintf(buf, sizeof(buf), "TSS%d.COLOROP", stage); return buf;
    case 2: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG1", stage); return buf;
    case 3: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG2", stage); return buf;
    case 4: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAOP", stage); return buf;
    case 5: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG1", stage); return buf;
    case 6: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG2", stage); return buf;
    case 7: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT00", stage); return buf;
    case 8: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT01", stage); return buf;
    case 9: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT10", stage); return buf;
    case 10: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT11", stage); return buf;
    case 11: std::snprintf(buf, sizeof(buf), "TSS%d.TEXCOORDINDEX", stage); return buf;
    case 13: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSU", stage); return buf;
    case 14: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSV", stage); return buf;
    case 15: std::snprintf(buf, sizeof(buf), "SAMP%d.BORDERCOLOR", stage); return buf;
    case 16: std::snprintf(buf, sizeof(buf), "SAMP%d.MAGFILTER", stage); return buf;
    case 17: std::snprintf(buf, sizeof(buf), "SAMP%d.MINFILTER", stage); return buf;
    case 18: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPFILTER", stage); return buf;
    case 19: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPMAPLODBIAS", stage); return buf;
    case 20: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXMIPLEVEL", stage); return buf;
    case 21: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXANISOTROPY", stage); return buf;
    case 22: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLSCALE", stage); return buf;
    case 23: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLOFFSET", stage); return buf;
    case 24: std::snprintf(buf, sizeof(buf), "TSS%d.TEXTURETRANSFORMFLAGS", stage); return buf;
    case 25: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSW", stage); return buf;
    case 26: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG0", stage); return buf;
    case 27: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG0", stage); return buf;
    case 28: std::snprintf(buf, sizeof(buf), "TSS%d.RESULTARG", stage); return buf;
    default: std::snprintf(buf, sizeof(buf), "TSS%d.%d", stage, type); return buf;
    }
}

const char* BlendName(int v) {
    switch (v) {
    case 1: return "ZERO";
    case 2: return "ONE";
    case 3: return "SRCCOLOR";
    case 4: return "INVSRCCOLOR";
    case 5: return "SRCALPHA";
    case 6: return "INVSRCALPHA";
    case 7: return "DESTALPHA";
    case 8: return "INVDESTALPHA";
    case 9: return "DESTCOLOR";
    case 10: return "INVDESTCOLOR";
    case 11: return "SRCALPHASAT";
    case 12: return "BOTHSRCALPHA";
    case 13: return "BOTHINVSRCALPHA";
    default: return nullptr;
    }
}

const char* CullName(int v) {
    switch (v) {
    case 1: return "NONE";
    case 2: return "CW";
    case 3: return "CCW";
    default: return nullptr;
    }
}

const char* FillName(int v) {
    switch (v) {
    case 1: return "POINT";
    case 2: return "WIREFRAME";
    case 3: return "SOLID";
    default: return nullptr;
    }
}

const char* CmpName(int v) {
    switch (v) {
    case 1: return "NEVER";
    case 2: return "LESS";
    case 3: return "EQUAL";
    case 4: return "LESSEQUAL";
    case 5: return "GREATER";
    case 6: return "NOTEQUAL";
    case 7: return "GREATEREQUAL";
    case 8: return "ALWAYS";
    default: return nullptr;
    }
}

const char* TextureOpName(int v) {
    switch (v) {
    case 1: return "DISABLE";
    case 2: return "SELECTARG1";
    case 3: return "SELECTARG2";
    case 4: return "MODULATE";
    case 5: return "MODULATE2X";
    case 6: return "MODULATE4X";
    case 7: return "ADD";
    case 8: return "ADDSIGNED";
    case 9: return "ADDSIGNED2X";
    case 10: return "SUBTRACT";
    case 11: return "ADDSMOOTH";
    case 12: return "BLENDDIFFUSEALPHA";
    case 13: return "BLENDTEXTUREALPHA";
    case 14: return "BLENDFACTORALPHA";
    case 15: return "BLENDTEXTUREALPHAPM";
    case 16: return "BLENDCURRENTALPHA";
    case 17: return "PREMODULATE";
    case 18: return "MODULATEALPHA_ADDCOLOR";
    case 19: return "MODULATECOLOR_ADDALPHA";
    case 20: return "MODULATEINVALPHA_ADDCOLOR";
    case 21: return "MODULATEINVCOLOR_ADDALPHA";
    case 22: return "BUMPENVMAP";
    case 23: return "BUMPENVMAPLUMINANCE";
    case 24: return "DOTPRODUCT3";
    case 25: return "MULTIPLYADD";
    case 26: return "LERP";
    default: return nullptr;
    }
}

const char* TextureFilterName(int v) {
    switch (v) {
    case 0: return "NONE";
    case 1: return "POINT";
    case 2: return "LINEAR";
    case 3: return "ANISOTROPIC";
    case 4: return "FLATCUBIC";
    case 5: return "GAUSSIANCUBIC";
    default: return nullptr;
    }
}

const char* TextureAddressName(int v) {
    switch (v) {
    case 1: return "WRAP";
    case 2: return "MIRROR";
    case 3: return "CLAMP";
    case 4: return "BORDER";
    case 5: return "MIRRORONCE";
    default: return nullptr;
    }
}

std::string FormatRenderStateJsonValue(unsigned int rs, int v) {
    const char* s = nullptr;
    if (rs == 19 || rs == 20) s = BlendName(v);
    else if (rs == 22) s = CullName(v);
    else if (rs == 8) s = FillName(v);
    else if (rs == 23 || rs == 25 || rs == 56) s = CmpName(v);
    else if (rs == 171) {
        switch (v) {
        case 1: s = "ADD"; break;
        case 2: s = "SUBTRACT"; break;
        case 3: s = "REVSUBTRACT"; break;
        case 4: s = "MIN"; break;
        case 5: s = "MAX"; break;
        default: break;
        }
    } else if (rs == 9) {
        switch (v) {
        case 1: s = "FLAT"; break;
        case 2: s = "GOURAUD"; break;
        case 3: s = "PHONG"; break;
        default: break;
        }
    }
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

std::string FormatTssJsonValue(int type, int v) {
    const char* s = nullptr;
    if (type == 1 || type == 4) s = TextureOpName(v);
    else if (type == 16 || type == 17 || type == 18) s = TextureFilterName(v);
    else if (type == 13 || type == 14 || type == 25) s = TextureAddressName(v);
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count) {
    switch (prim) {
    case 1: return count;
    case 2: return static_cast<unsigned int>(static_cast<int>(count) / 2);
    case 3: return (count > 0) ? (count - 1) : 0;
    case 4: return static_cast<unsigned int>(static_cast<int>(count) / 3);
    case 5:
    case 6: return (count >= 2) ? (count - 2) : 0;
    default: return 0;
    }
}

std::array<float, 16> TransformToMat16(const RpTransform12& t) {
    auto clean = [](float v) -> float {
        if (!std::isfinite(v)) return 0.0f;
        return (v == 0.0f) ? 0.0f : v;
    };
    return {
        clean(t.e[0][0]), clean(t.e[0][1]), clean(t.e[0][2]), clean(t.tx),
        clean(t.e[1][0]), clean(t.e[1][1]), clean(t.e[1][2]), clean(t.ty),
        clean(t.e[2][0]), clean(t.e[2][1]), clean(t.e[2][2]), clean(t.tz),
        0.0f,             0.0f,             0.0f,             1.0f};
}

int InternDissectMatrix(const std::array<float, 16>& rawMat) {
    std::array<float, 16> m = rawMat;
    for (float& v : m) {
        if (!std::isfinite(v)) v = 0.0f;
        else if (v == 0.0f) v = 0.0f;
    }
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        if (std::memcmp(g_DissectMatrices[i].data(), m.data(), sizeof(float) * 16) == 0) {
            return static_cast<int>(i);
        }
    }
    g_DissectMatrices.push_back(m);
    return static_cast<int>(g_DissectMatrices.size() - 1);
}

void RefreshDissectTransforms(void* pipeline) {
    if (g_OrigGetWorld) {
        RpTransform12 w{};
        if (g_OrigGetWorld(pipeline, &w) >= 0) {
            g_DissectWorldMat = TransformToMat16(w);
        }
    }
    if (g_OrigGetView) {
        RpTransform12 v{};
        if (g_OrigGetView(pipeline, &v) >= 0) {
            g_DissectViewMat = TransformToMat16(v);
        }
    }
    if (g_OrigGetProjection) {
        float p[16] = {};
        if (g_OrigGetProjection(pipeline, p) >= 0) {
            for (int i = 0; i < 16; ++i) {
                g_DissectProjMat[i] = (!std::isfinite(p[i]) || p[i] == 0.0f) ? 0.0f : p[i];
            }
        }
    }
}

void ReadShadowFromPipeline(void* pipeline, DissectStateShadow& out) {
    out.renderStates.clear();
    if (g_OrigGetRenderState) {
        for (unsigned int rs : kTrackedRenderStateIds) {
            int val = 0;
            if (g_OrigGetRenderState(pipeline, rs, &val) >= 0) {
                out.renderStates[rs] = val;
            }
        }
    }
    std::memset(out.tssValid, 0, sizeof(out.tssValid));
    std::memset(out.tssValues, 0, sizeof(out.tssValues));
    if (g_OrigGetTextureStageState) {
        for (int s = 0; s < 8; ++s) {
            for (int t : kTrackedTssIds) {
                int val = 0;
                if (g_OrigGetTextureStageState(pipeline, s, t, &val) >= 0) {
                    out.tssValid[s][t] = true;
                    out.tssValues[s][t] = val;
                }
            }
        }
    }
    std::memset(out.boundTextures, 0, sizeof(out.boundTextures));
    if (g_OrigGetTextureStageTexture) {
        for (int s = 0; s < 8; ++s) {
            void* h = nullptr;
            if (g_OrigGetTextureStageTexture(pipeline, s, &h) >= 0) {
                out.boundTextures[s] = h;
            }
        }
    }
}

DissectViewport ReadViewportFromPipeline(void* pipeline) {
    DissectViewport vp;
    if (g_OrigGetViewportRect) {
        g_OrigGetViewportRect(pipeline, &vp.x, &vp.y, &vp.w, &vp.h);
    }
    if (g_OrigGetDepthRange) {
        g_OrigGetDepthRange(pipeline, &vp.minZ, &vp.maxZ);
    }
    return vp;
}

IWICImagingFactory* EnsureDissectWicFactory() {
    if (!g_DissectWicFactory) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_DissectWicFactory));
    }
    return g_DissectWicFactory;
}

HRESULT SaveBgraPngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                           uint32_t height, uint8_t* bgraData, bool adaptiveFilter) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (adaptiveFilter && propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"FilterOption");
        VARIANT var = {};
        var.vt = VT_UI1;
        var.bVal = WICPngFilterAdaptive;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    hr = frame->WritePixels(height, stride, stride * height, bgraData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

HRESULT SaveGray8PngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, uint8_t* grayData) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat8bppGray;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    hr = frame->WritePixels(height, width, width * height, grayData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

HRESULT SaveBgraJpegWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, const uint8_t* bgraData, std::vector<uint8_t>& bgrScratch,
                            int qualityPct) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    const size_t pxCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    bgrScratch.resize(pxCount * 3);
    for (size_t i = 0; i < pxCount; ++i) {
        bgrScratch[i * 3 + 0] = bgraData[i * 4 + 0];
        bgrScratch[i * 3 + 1] = bgraData[i * 4 + 1];
        bgrScratch[i * 3 + 2] = bgraData[i * 4 + 2];
    }

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT var = {};
        var.vt = VT_R4;
        var.fltVal = static_cast<float>((std::max)(10, (std::min)(100, qualityPct))) / 100.0f;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat24bppBGR;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 3;
    hr = frame->WritePixels(height, stride, stride * height, bgrScratch.data());
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

bool LoadImageToBgraWic(IWICImagingFactory* factory, const std::string& path, uint32_t& outW,
                        uint32_t& outH, std::vector<uint8_t>& outBgra) {
    if (!factory) return false;
    const std::wstring wpath = ToWide(path);
    if (wpath.empty()) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr) || !decoder) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) return false;

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr) || !conv) return false;

    hr = conv->Initialize(frame.ptr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                          0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return false;

    UINT w = 0, h = 0;
    hr = conv->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0) return false;

    outW = w;
    outH = h;
    outBgra.resize(static_cast<size_t>(w) * h * 4);
    hr = conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(outBgra.size()), outBgra.data());
    if (FAILED(hr)) return false;
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        outBgra[i * 4 + 3] = 0xFF;
    }
    return true;
}

bool LockBackBufferToBgra(void* pipeline, uint32_t& outW, uint32_t& outH, uint32_t& outPfId,
                          std::vector<uint8_t>& outBgra, Genresult* outGr = nullptr) {
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        if (outGr) *outGr = -1;
        return false;
    }
    RpLockData lock = {};
    const Genresult gr = g_OrigLockBuffer(pipeline, &lock);
    if (outGr) *outGr = gr;
    if (gr != kGrOk) {
        return false;
    }
    CaptureStats dummy{};
    const bool ok = CopyLockDataToBgra(lock, outBgra, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!ok || lock.width == 0 || lock.height == 0) {
        return false;
    }
    outW = lock.width;
    outH = lock.height;
    outPfId = lock.pfId;
    return true;
}

void ComputeDiffAndMask(const uint8_t* prevBgra, const uint8_t* currBgra, uint32_t w, uint32_t h,
                        uint32_t tw, uint32_t th, uint64_t& outChanged, bool& outHasBbox,
                        double outBbox[4], std::vector<uint8_t>& diffBits,
                        std::vector<uint8_t>& maskGray) {
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    diffBits.resize(total);
    uint64_t changed = 0;
    uint32_t minX = w, minY = h, maxX = 0, maxY = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const size_t rowBase = static_cast<size_t>(y) * w;
        const uint8_t* p0 = prevBgra + rowBase * 4;
        const uint8_t* p1 = currBgra + rowBase * 4;
        uint8_t* db = diffBits.data() + rowBase;
        for (uint32_t x = 0; x < w; ++x) {
            const bool diff = (p0[x * 4 + 0] != p1[x * 4 + 0]) ||
                              (p0[x * 4 + 1] != p1[x * 4 + 1]) ||
                              (p0[x * 4 + 2] != p1[x * 4 + 2]);
            if (diff) {
                db[x] = 1;
                ++changed;
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            } else {
                db[x] = 0;
            }
        }
    }

    outChanged = changed;
    if (changed > 0) {
        outHasBbox = true;
        outBbox[0] = static_cast<double>(minX) / static_cast<double>(w);
        outBbox[1] = static_cast<double>(minY) / static_cast<double>(h);
        outBbox[2] = static_cast<double>(maxX + 1) / static_cast<double>(w);
        outBbox[3] = static_cast<double>(maxY + 1) / static_cast<double>(h);
    } else {
        outHasBbox = false;
        outBbox[0] = outBbox[1] = outBbox[2] = outBbox[3] = 0.0;
    }

    maskGray.resize(static_cast<size_t>(tw) * static_cast<size_t>(th));
    for (uint32_t ty = 0; ty < th; ++ty) {
        const uint32_t y0 = (ty * h) / th;
        const uint32_t y1 = (std::max)(y0 + 1, ((ty + 1) * h) / th);
        for (uint32_t tx = 0; tx < tw; ++tx) {
            const uint32_t x0 = (tx * w) / tw;
            const uint32_t x1 = (std::max)(x0 + 1, ((tx + 1) * w) / tw);
            uint32_t cellChanged = 0;
            uint32_t cellTotal = 0;
            for (uint32_t y = y0; y < y1; ++y) {
                const uint8_t* db = diffBits.data() + static_cast<size_t>(y) * w;
                for (uint32_t x = x0; x < x1; ++x) {
                    cellChanged += db[x];
                    ++cellTotal;
                }
            }
            uint8_t val = 0;
            if (cellChanged > 0 && cellTotal > 0) {
                const uint32_t scaled = (cellChanged * 255u + cellTotal / 2u) / cellTotal;
                val = static_cast<uint8_t>((std::min)(255u, (std::max)(96u, scaled)));
            }
            maskGray[static_cast<size_t>(ty) * tw + tx] = val;
        }
    }
}

void SaveCandidateStageJpgIfNeeded(int drawNumber1Based) {
    if (drawNumber1Based <= 0) return;
    const size_t idx = static_cast<size_t>(drawNumber1Based - 1);
    if (idx >= g_DissectTmpSaved.size()) {
        g_DissectTmpSaved.resize(idx + 1, false);
    }
    if (g_DissectTmpSaved[idx]) return;
    if (g_DissectPrevBgra.empty() || g_DissectWidth == 0 || g_DissectHeight == 0) return;

    char rel[64];
    std::snprintf(rel, sizeof(rel), "d%04d.jpg", drawNumber1Based);
    const std::string fullPath = JoinPath(g_DissectTmpDir, rel);
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (SUCCEEDED(SaveBgraJpegWicFast(factory, fullPath, g_DissectWidth, g_DissectHeight,
                                      g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                      kDissectStageJpegQuality))) {
        g_DissectTmpSaved[idx] = true;
    }
}

bool ShouldSavePrevCandidate(const DissectDrawRecord& prev, const DissectDrawRecord& cur,
                             int eventsBetween) {
    if (eventsBetween > 0) return true;
    if (prev.transforms.projection != cur.transforms.projection) return true;
    if (prev.rsZEnable != cur.rsZEnable || prev.rsZWriteEnable != cur.rsZWriteEnable) return true;
    if (prev.rsAlphaBlendEnable != cur.rsAlphaBlendEnable) return true;
    if (prev.renderTarget != cur.renderTarget) return true;
    if (prev.viewport != cur.viewport) return true;
    if (prev.stackAddrs != cur.stackAddrs) return true;
    return false;
}

void RecordDissectDraw(void* pipeline, const char* apiName, unsigned long prim, unsigned int fvf,
                       bool hasFvf, bool hasVertCount, unsigned int vertCount, bool hasIdxCount,
                       unsigned int idxCount, unsigned int primCount) {
    DissectDrawRecord rec;
    rec.n = static_cast<int>(g_DissectDraws.size()) + 1;
    rec.api = apiName;
    rec.prim = prim;
    const char* pName = PrimTypeName(prim);
    if (pName) {
        rec.primName = pName;
    } else {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lu", prim);
        rec.primName = buf;
    }
    rec.primCount = primCount;
    rec.hasVertexCount = hasVertCount;
    rec.vertexCount = vertCount;
    rec.hasIndexCount = hasIdxCount;
    rec.indexCount = idxCount;
    rec.hasFvf = hasFvf;
    rec.fvf = fvf;

    auto readRs = [&](unsigned int id, int fallback) -> int {
        auto it = g_DissectCurState.renderStates.find(id);
        return (it != g_DissectCurState.renderStates.end()) ? it->second : fallback;
    };
    rec.rsZEnable = readRs(7, 1);
    rec.rsZWriteEnable = readRs(14, 1);
    rec.rsAlphaBlendEnable = readRs(27, 0);
    rec.rsSrcBlend = readRs(19, 2);
    rec.rsDestBlend = readRs(20, 1);
    rec.rsCullMode = readRs(22, 1);
    rec.rsFillMode = readRs(8, 3);
    rec.rsLighting = readRs(137, 0);
    rec.rsFogEnable = readRs(28, 0);
    rec.rsAlphaTestEnable = readRs(15, 0);

    const DissectStateShadow& cmpState =
        g_DissectHasPrevDrawState ? g_DissectPrevDrawState : g_DissectBeginState;
    for (const auto& kv : g_DissectCurState.renderStates) {
        auto itOld = cmpState.renderStates.find(kv.first);
        if (itOld == cmpState.renderStates.end() || itOld->second != kv.second) {
            const char* rsName = RenderStateName(kv.first);
            std::string key;
            if (rsName) {
                key = rsName;
            } else {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "RS_%u", kv.first);
                key = buf;
            }
            rec.stateDeltaJson.emplace_back(key, FormatRenderStateJsonValue(kv.first, kv.second));
        }
    }
    for (int s = 0; s < 8; ++s) {
        for (int t : kTrackedTssIds) {
            if (!g_DissectCurState.tssValid[s][t]) continue;
            const int curVal = g_DissectCurState.tssValues[s][t];
            if (!cmpState.tssValid[s][t] || cmpState.tssValues[s][t] != curVal) {
                rec.stateDeltaJson.emplace_back(TextureStageKeyName(s, t),
                                                FormatTssJsonValue(t, curVal));
            }
        }
    }
    g_DissectPrevDrawState = g_DissectCurState;
    g_DissectHasPrevDrawState = true;

    for (int s = 0; s < 8; ++s) {
        void* tex = g_DissectCurState.boundTextures[s];
        if (!tex) continue;
        auto it = g_DissectTexCache.find(tex);
        if (it == g_DissectTexCache.end()) {
            DissectTexMeta meta;
            int levels = 0;
            int pf = 0;
            if (g_OrigGetTextureDim &&
                g_OrigGetTextureDim(pipeline, tex, &meta.width, &meta.height, &levels) >= 0) {
                if (g_OrigGetTextureFormat && g_OrigGetTextureFormat(pipeline, tex, &pf) >= 0) {
                    const char* pfName = PixelFormatName(pf);
                    if (pfName) {
                        meta.format = pfName;
                    } else {
                        char fbuf[32];
                        std::snprintf(fbuf, sizeof(fbuf), "PF_%d", pf);
                        meta.format = fbuf;
                    }
                } else {
                    meta.format = "UNKNOWN";
                }
                meta.valid = true;
            }
            it = g_DissectTexCache.emplace(tex, meta).first;
        }
        DissectTextureEntry te;
        te.stage = s;
        te.handle = tex;
        te.width = it->second.width;
        te.height = it->second.height;
        te.format = it->second.valid ? it->second.format : "UNKNOWN";
        rec.textures.push_back(te);
    }

    RefreshDissectTransforms(pipeline);
    rec.transforms.world = g_EverSetWorld ? InternDissectMatrix(g_DissectWorldMat) : -1;
    rec.transforms.view = g_EverSetView ? InternDissectMatrix(g_DissectViewMat) : -1;
    rec.transforms.projection = g_EverSetProjection ? InternDissectMatrix(g_DissectProjMat) : -1;
    rec.viewport = g_DissectCurViewport;
    rec.renderTarget = g_DissectCurRenderTarget;

    CaptureFilteredStack(rec.stackAddrs);

    const int eventsSinceLast = static_cast<int>(g_DissectEvents.size()) - g_DissectLastEventCountAtDraw;
    g_DissectLastEventCountAtDraw = static_cast<int>(g_DissectEvents.size());
    if (!g_DissectDraws.empty()) {
        if (ShouldSavePrevCandidate(g_DissectDraws.back(), rec, eventsSinceLast)) {
            SaveCandidateStageJpgIfNeeded(g_DissectDraws.back().n);
        }
    }

    char thumbRel[64];
    char maskRel[64];
    std::snprintf(thumbRel, sizeof(thumbRel), "thumbs/d%04d.jpg", rec.n);
    std::snprintf(maskRel, sizeof(maskRel), "masks/d%04d.png", rec.n);
    rec.thumbRel = thumbRel;
    rec.maskRel = maskRel;

    if (g_DissectCurRenderTarget == nullptr) {
        uint32_t w = 0, h = 0, pfId = 0;
        Genresult lgr = 0;
        if (LockBackBufferToBgra(pipeline, w, h, pfId, g_DissectCurrBgra, &lgr) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            ComputeDiffAndMask(g_DissectPrevBgra.data(), g_DissectCurrBgra.data(), w, h,
                               g_DissectThumbW, g_DissectThumbH, rec.changedPixels, rec.hasBbox,
                               rec.bbox, g_DissectDiffBits, g_DissectMaskGray);
            g_DissectThumbBgra.resize(static_cast<size_t>(g_DissectThumbW) * g_DissectThumbH * 4);
            DownscaleBgraBilinear(g_DissectCurrBgra.data(), w, h, g_DissectThumbBgra.data(),
                                  g_DissectThumbW, g_DissectThumbH);

            IWICImagingFactory* factory = EnsureDissectWicFactory();
            SaveBgraJpegWicFast(factory, JoinPath(g_DissectBundleDir, rec.thumbRel),
                                g_DissectThumbW, g_DissectThumbH, g_DissectThumbBgra.data(),
                                g_DissectBgrScratch, g_DissectThumbQuality);
            SaveGray8PngWicFast(factory, JoinPath(g_DissectBundleDir, rec.maskRel), g_DissectThumbW,
                                g_DissectThumbH, g_DissectMaskGray.data());

            g_DissectPrevBgra.swap(g_DissectCurrBgra);
        } else {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"frame_dissect_lock_error\",\"draw\":%d,\"gr\":%ld",
                          rec.n, lgr);
            WriteLogLine(msg);
        }
    }

    g_DissectDraws.push_back(std::move(rec));
}

void ResolveAllDissectSymbols() {
    std::vector<uintptr_t> uniqueAddrs;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }
    for (const DissectEventRecord& ev : g_DissectEvents) {
        for (uintptr_t a : ev.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }

    const HANDLE proc = GetCurrentProcess();
    const std::string symSearchPath = GetExeDir();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    const BOOL symOk = SymInitialize(proc, symSearchPath.c_str(), TRUE);

    uint8_t symBuf[sizeof(SYMBOL_INFO) + MAX_SYM_NAME] = {};
    for (uintptr_t addr : uniqueAddrs) {
        DissectResolvedSymbol res;
        HMODULE mod = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(addr), &mod) &&
            mod) {
            uintptr_t b = 0, e = 0;
            res.module = ExtractModuleRange(mod, b, e);
        }
        if (symOk) {
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuf);
            std::memset(symBuf, 0, sizeof(symBuf));
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = MAX_SYM_NAME;
            DWORD64 disp64 = 0;
            if (SymFromAddr(proc, static_cast<DWORD64>(addr), &disp64, sym) && sym->Name[0] != '\0') {
                res.function = sym->Name;
                res.hasFunction = true;
            }
            IMAGEHLP_LINE64 lineInfo{};
            lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
            DWORD disp32 = 0;
            if (SymGetLineFromAddr64(proc, static_cast<DWORD64>(addr), &disp32, &lineInfo) &&
                lineInfo.FileName) {
                res.file = NormalizeRepoSourcePath(lineInfo.FileName);
                if (!res.file.empty() && lineInfo.LineNumber > 0) {
                    res.line = static_cast<int>(lineInfo.LineNumber);
                    res.hasLine = true;
                }
            }
        }
        g_DissectSymCache[addr] = std::move(res);
    }
    if (symOk) {
        SymCleanup(proc);
    }
}

bool ContainsCaseInsensitive(const std::string& hay, const char* needle) {
    return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

bool IsOrthoProjection(int projIdx) {
    if (projIdx < 0 || static_cast<size_t>(projIdx) >= g_DissectMatrices.size()) return false;
    const auto& m = g_DissectMatrices[static_cast<size_t>(projIdx)];
    return (std::fabs(m[14]) < 1e-4f && std::fabs(m[15] - 1.0f) < 1e-4f);
}

bool HasExplicitHudCaller(const DissectDrawRecord& d) {
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        if (ContainsCaseInsensitive(fn, "CHUD_Core") ||
            ContainsCaseInsensitive(fn, "Win3DDrawAll") ||
            ContainsCaseInsensitive(fn, "Win3DImmed") ||
            ContainsCaseInsensitive(fn, "UIOverlay") ||
            ContainsCaseInsensitive(fn, "NNMontage") ||
            ContainsCaseInsensitive(fn, "DrawFade") ||
            ContainsCaseInsensitive(fn, "DrawWidescreen") ||
            ContainsCaseInsensitive(fn, "CNNTextControl") ||
            ContainsCaseInsensitive(fn, "CWinControl") ||
            ContainsCaseInsensitive(fn, "MouseFrameUpdate")) {
            return true;
        }
        // CHUDCamera::DrawSceneAndHUD wraps the entire 3D space scene too; only match inner HUD methods.
        if (ContainsCaseInsensitive(fn, "CHUDCamera::") &&
            !ContainsCaseInsensitive(fn, "CHUDCamera::DrawSceneAndHUD")) {
            return true;
        }
    }
    return false;
}

std::string InferSubsystemBucket(const DissectDrawRecord& d, bool afterHudClear) {
    if (afterHudClear || HasExplicitHudCaller(d)) {
        return "hud";
    }
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        const std::string& mod = it->second.module;
        if (ContainsCaseInsensitive(fn, "StarSphere") ||
            ContainsCaseInsensitive(fn, "CBackdropMaterial") ||
            ContainsCaseInsensitive(fn, "TexturePanel")) {
            return "background_backdrop";
        }
        if (ContainsCaseInsensitive(fn, "AsteroidBand") ||
            ContainsCaseInsensitive(fn, "CliAsteroid") ||
            ContainsCaseInsensitive(fn, "CNebulaEffect")) {
            return "background_far";
        }
        if (ToLower(mod) == "alchemy.dll" ||
            ContainsCaseInsensitive(fn, "SpaceEffects") ||
            ContainsCaseInsensitive(fn, "EffectVertexBatch") ||
            ContainsCaseInsensitive(fn, "CFXEffectObject") ||
            ContainsCaseInsensitive(fn, "ScreenQuadBatchNode") ||
            ContainsCaseInsensitive(fn, "Fx")) {
            return "effects";
        }
    }
    if (d.rsZEnable == 0 && d.rsZWriteEnable == 0) {
        return "background_backdrop";
    }
    if (IsOrthoProjection(d.transforms.projection) && afterHudClear) {
        return "hud";
    }
    return "scene";
}

// What a stage draws, named from the functions on its draws' call stacks: the first entry of this
// table that a draw's stack holds names that draw; the names that cover at least a fifth of the
// stage's draws (at most three, the most frequent first) make the label. Checked in order, so a
// specific function comes before the general path it runs on.
struct DissectCallerLabel {
    const char* function;
    const char* label;
};

const DissectCallerLabel kDissectCallerLabels[] = {
    {"StarGlowDesc::DrawBillboard", "sun glow"},
    {"SpikeDesc", "sun flare spikes"},
    {"CStarSphere::Draw", "sun"},
    {"StarSphereDraw", "star sphere"},
    {"CBackdropMaterial", "star sphere"},
    {"AsteroidBand", "far asteroid band"},
    {"DrawFarPiece", "far asteroid field pieces"},
    {"CliDynamicAsteroid", "drifting asteroids"},
    {"CliAsteroid::DrawCube", "asteroid field rocks"},
    {"CliAsteroid", "asteroid field"},
    {"NebulaClouds", "nebula cloud puffs"},
    {"DrawFogShell", "nebula fog shells"},
    {"DrawFillSheets", "nebula fill sheets"},
    {"Lightning", "nebula lightning"},
    {"CNebulaEffect", "nebula"},
    {"TexturePanel", "texture panels"},
    {"CAtmosphereMaterial", "planet atmosphere"},
    {"CSphereAnim", "planet surface"},
    {"EffectVertexBatch", "weapon bolts (code beams)"},
    {"CBeamEffect", "weapon bolts (code beams)"},
    {"AlchemyImpl", "particle effects"},
    {"CParticleEffect", "particle effects"},
    {"CTradeLaneEffect", "trade lane effects"},
    {"MouseFrameUpdate", "mouse cursor"},
    {"MouseCursor", "mouse cursor"},
    {"UIOverlayPrepPipeline", "interface text"},
    {"CHUD_Steer", "HUD steering marks"},
    {"SubmitWin3DEngineInstance", "interface meshes"},
    {"CHUDCamera::DrawScene", "HUD elements"},
    {"HUDElementListRender", "HUD elements"},
    {"NNMontageFlushButtons", "interface buttons"},
    {"CHUD_Core::DrawBars", "HUD bars"},
    {"CHUD", "HUD elements"},
    {"Win3DDrawAll", "interface controls"},
    {"ImmedBatcher::Flush", "immediate-mode batch"},
    {"CDeformableCostume", "characters"},
    {"Costume", "characters"},
    {"CDeformable", "characters"},
    {"CDfm", "characters"},
    {"Dfm", "characters"},
    {"CRoom", "room"},
    {"BaseRoom", "room"},
    {"CClientShipGameobj", "ships"},
    {"CClientSolarGameobj", "solars"},
    {"CFVMeshPart::Draw", "meshes"},
    {"ScreenQuadFlush", "screen quads"},
};

std::string LabelStageFromCallers(const DissectStageRecord& st) {
    const size_t entries = sizeof(kDissectCallerLabels) / sizeof(kDissectCallerLabels[0]);
    std::map<std::string, int> votes;
    std::vector<std::string> order;
    int count = 0;
    for (int dIdx = st.firstDraw; dIdx <= st.lastDraw; ++dIdx) {
        const DissectDrawRecord& d = g_DissectDraws[static_cast<size_t>(dIdx - 1)];
        ++count;
        const char* found = nullptr;
        for (size_t e = 0; e < entries && found == nullptr; ++e) {
            for (uintptr_t addr : d.stackAddrs) {
                const auto it = g_DissectSymCache.find(addr);
                if (it != g_DissectSymCache.end() && it->second.hasFunction &&
                    it->second.function.find(kDissectCallerLabels[e].function) != std::string::npos) {
                    found = kDissectCallerLabels[e].label;
                    break;
                }
            }
        }
        if (found == nullptr) continue;
        if (votes[found]++ == 0) order.push_back(found);
    }
    std::vector<std::pair<int, std::string>> ranked;
    for (size_t i = 0; i < order.size(); ++i) {
        const int v = votes[order[i]];
        if (v * 5 >= count) ranked.emplace_back(-v * 1000 + static_cast<int>(i), order[i]);
    }
    std::sort(ranked.begin(), ranked.end());
    // The general mesh path names nothing when a more specific name is there.
    if (ranked.size() > 1) {
        ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                                    [](const std::pair<int, std::string>& r) { return r.second == "meshes"; }),
                     ranked.end());
    }
    std::string label;
    for (size_t i = 0; i < ranked.size() && i < 3; ++i) {
        label += (i == 0 ? "" : ", ") + ranked[i].second;
    }
    if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    return label;
}

void ClassifyAndLabelStage(DissectStageRecord& st, int firstHudClearDraw) {
    const int first = st.firstDraw;
    const int last = st.lastDraw;
    int count = 0;
    int alphaOn = 0;
    int zWriteOn = 0;
    int zEnableOn = 0;
    int additive = 0;
    int bgVotes = 0;
    int farBgVotes = 0;
    int fxVotes = 0;
    int hudVotes = 0;
    int orthoVotes = 0;
    int customVpVotes = 0;
    bool anyAfterHudClear = false;
    std::map<std::string, int> callerCounts;
    bool hasStarSphere = false;
    bool hasBackdrop = false;
    bool hasFarField = false;
    bool hasPlanetOrSolar = false;
    bool hasShipOrMesh = false;
    bool hasBeamOrThruster = false;

    for (int dIdx = first; dIdx <= last; ++dIdx) {
        const DissectDrawRecord& d = g_DissectDraws[static_cast<size_t>(dIdx - 1)];
        ++count;
        if (d.rsAlphaBlendEnable != 0) ++alphaOn;
        if (d.rsZWriteEnable != 0) ++zWriteOn;
        if (d.rsZEnable != 0) ++zEnableOn;
        if (d.rsAlphaBlendEnable != 0 && d.rsDestBlend == 2) ++additive;
        if (IsOrthoProjection(d.transforms.projection)) ++orthoVotes;
        if (d.viewport.w > 0 && d.viewport.h > 0 &&
            (d.viewport.x != 0 || d.viewport.y != 0 ||
             d.viewport.w != static_cast<int>(g_DissectWidth) ||
             d.viewport.h != static_cast<int>(g_DissectHeight))) {
            ++customVpVotes;
        }

        const bool afterHudClear = (firstHudClearDraw > 0 && dIdx > firstHudClearDraw);
        if (afterHudClear) anyAfterHudClear = true;
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (bucket == "background_backdrop") ++bgVotes;
        else if (bucket == "background_far") {
            ++bgVotes;
            ++farBgVotes;
        } else if (bucket == "effects") ++fxVotes;
        else if (bucket == "hud") ++hudVotes;

        std::vector<std::string> seenInDraw;
        for (size_t k = 0; k < d.stackAddrs.size(); ++k) {
            auto it = g_DissectSymCache.find(d.stackAddrs[k]);
            if (it == g_DissectSymCache.end()) continue;
            const DissectResolvedSymbol& sym = it->second;
            const std::string& labelName =
                sym.hasFunction ? sym.function : (sym.module.empty() ? std::string("unknown") : sym.module);
            if (ContainsCaseInsensitive(labelName, "StarSphere")) hasStarSphere = true;
            if (ContainsCaseInsensitive(labelName, "CBackdropMaterial") ||
                ContainsCaseInsensitive(labelName, "TexturePanel")) hasBackdrop = true;
            if (ContainsCaseInsensitive(labelName, "AsteroidBand") ||
                ContainsCaseInsensitive(labelName, "CliAsteroid") ||
                ContainsCaseInsensitive(labelName, "CNebulaEffect")) hasFarField = true;
            if (ContainsCaseInsensitive(labelName, "Solar") ||
                ContainsCaseInsensitive(labelName, "Planet") ||
                ContainsCaseInsensitive(labelName, "CSphereAnim")) hasPlanetOrSolar = true;
            if (ContainsCaseInsensitive(labelName, "Ship") ||
                ContainsCaseInsensitive(labelName, "FVMesh") ||
                ContainsCaseInsensitive(labelName, "MaterialBatcher")) hasShipOrMesh = true;
            if (ContainsCaseInsensitive(labelName, "Beam") ||
                ContainsCaseInsensitive(labelName, "Alchemy") ||
                ContainsCaseInsensitive(labelName, "Effect") ||
                ToLower(sym.module) == "alchemy.dll") hasBeamOrThruster = true;

            if (k < 3) {
                if (std::find(seenInDraw.begin(), seenInDraw.end(), labelName) == seenInDraw.end()) {
                    seenInDraw.push_back(labelName);
                    callerCounts[labelName] += (k == 0) ? 3 : ((k == 1) ? 2 : 1);
                }
            }
        }
    }

    std::vector<std::pair<int, std::string>> ranked;
    for (const auto& kv : callerCounts) {
        ranked.emplace_back(-kv.second, kv.first);
    }
    std::sort(ranked.begin(), ranked.end());
    for (size_t i = 0; i < ranked.size() && i < 3; ++i) {
        st.dominantCallers.push_back(ranked[i].second);
    }

    if (hudVotes * 2 >= count || (anyAfterHudClear && orthoVotes * 2 >= count)) {
        st.kind = "hud";
        if (customVpVotes * 2 >= count && orthoVotes * 2 < count) {
            st.label = "HUD inset view (target wireframe or comm portrait)";
        } else if (orthoVotes * 2 >= count) {
            st.label = "2D HUD overlays, text, and reticle";
        } else {
            st.label = "3D HUD frames, brackets, and gauges";
        }
    } else if (bgVotes * 2 >= count || (st.index == 0 && zEnableOn == 0 && zWriteOn == 0)) {
        st.kind = "background";
        if (farBgVotes * 2 >= count || (hasFarField && !hasStarSphere && !hasBackdrop)) {
            st.label = "Far asteroid bands and nebula fog shells";
        } else if (hasStarSphere || hasBackdrop) {
            st.label = "Star sphere and nebula backdrop";
        } else {
            st.label = "Star sphere, nebula, and space dust background";
        }
    } else if (fxVotes * 2 >= count || hasBeamOrThruster ||
               (zEnableOn > 0 && zWriteOn == 0 && additive * 2 >= count)) {
        st.kind = "effects";
        st.label = (additive * 2 >= count) ? "Additive thruster plumes, weapon bolts, and particle effects"
                                           : "Particle, beam, and thruster effects";
    } else if (zWriteOn == 0 && alphaOn * 2 > count) {
        st.kind = "scene_alpha";
        st.label = "Translucent scene geometry and planetary atmosphere";
    } else if (zEnableOn > 0) {
        st.kind = "scene_opaque";
        if (hasPlanetOrSolar && !hasShipOrMesh) {
            st.label = "Opaque planets and large solars";
        } else {
            st.label = "Opaque meshes";
        }
    } else {
        st.kind = "other";
        st.label = "Other draw pass";
    }
    // An inset view (its own viewport) keeps the label above.
    const bool inset = st.kind == "hud" && customVpVotes * 2 >= count && orthoVotes * 2 < count;
    const std::string named = inset ? std::string() : LabelStageFromCallers(st);
    if (!named.empty()) {
        st.label = named;
    }
}

std::vector<DissectStageRecord> BuildDissectStages() {
    std::vector<DissectStageRecord> stages;
    if (g_DissectDraws.empty()) return stages;

    int firstHudClearDraw = 0;
    for (const DissectEventRecord& ev : g_DissectEvents) {
        if (ev.afterDraw > 0 && ev.type == "clear") {
            firstHudClearDraw = ev.afterDraw;
            break;
        }
    }

    auto hadClearBetween = [&](int prevDrawN, int curDrawN) -> bool {
        for (const DissectEventRecord& ev : g_DissectEvents) {
            if (ev.afterDraw >= prevDrawN && ev.afterDraw < curDrawN && ev.type == "clear") {
                return true;
            }
        }
        return false;
    };

    struct RawGroup {
        int firstDraw = 1;
        int lastDraw = 1;
        std::string reason;
        std::string bucket;
        int projIdx = -1;
        int zEnable = 1;
        int zWrite = 1;
        int alpha = 0;
        void* rt = nullptr;
        DissectViewport vp;
    };

    std::vector<RawGroup> groups;
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        const bool afterHudClear = (firstHudClearDraw > 0 && d.n > firstHudClearDraw);
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (i == 0) {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = "first draw";
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
            continue;
        }

        RawGroup& prev = groups.back();
        std::string reason;
        if (d.renderTarget != prev.rt) {
            reason = "render target change";
        } else if (hadClearBetween(prev.lastDraw, d.n)) {
            reason = "z-state change";
        } else if (d.viewport != prev.vp ||
                   IsOrthoProjection(d.transforms.projection) != IsOrthoProjection(prev.projIdx)) {
            reason = "projection change";
        } else if (d.rsZEnable != prev.zEnable || d.rsZWriteEnable != prev.zWrite) {
            reason = "z-state change";
        } else if (bucket != prev.bucket) {
            reason = "caller change";
        }

        if (reason.empty()) {
            prev.lastDraw = d.n;
        } else {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = reason;
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
        }
    }

    // Merge tiny transient toggles (<= 2 draws sandwiched by matching Z/bucket neighbors without clear).
    bool changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 1; i + 1 < groups.size(); ++i) {
            const int len = groups[i].lastDraw - groups[i].firstDraw + 1;
            if (len <= 2 && groups[i - 1].bucket == groups[i + 1].bucket &&
                groups[i - 1].rt == groups[i + 1].rt &&
                groups[i - 1].vp == groups[i + 1].vp &&
                groups[i - 1].zEnable == groups[i + 1].zEnable &&
                groups[i - 1].zWrite == groups[i + 1].zWrite &&
                IsOrthoProjection(groups[i - 1].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i - 1].lastDraw, groups[i + 1].firstDraw)) {
                groups[i - 1].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i),
                             groups.begin() + static_cast<ptrdiff_t>(i + 2));
                changed = true;
                break;
            }
        }
    }

    // Merge adjacent HUD groups that share the same viewport and ortho/persp mode.
    changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 0; i + 1 < groups.size(); ++i) {
            if (groups[i].bucket == "hud" && groups[i + 1].bucket == "hud" &&
                groups[i].rt == groups[i + 1].rt && groups[i].vp == groups[i + 1].vp &&
                IsOrthoProjection(groups[i].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i].lastDraw, groups[i + 1].firstDraw)) {
                groups[i].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i + 1));
                changed = true;
                break;
            }
        }
    }

    stages.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        DissectStageRecord st;
        char idBuf[16];
        char imgBuf[64];
        std::snprintf(idBuf, sizeof(idBuf), "s%02u", static_cast<unsigned int>(i + 1));
        std::snprintf(imgBuf, sizeof(imgBuf), "stages/s%02u.jpg", static_cast<unsigned int>(i + 1));
        st.id = idBuf;
        st.index = static_cast<int>(i);
        st.reason = groups[i].reason;
        st.firstDraw = groups[i].firstDraw;
        st.lastDraw = groups[i].lastDraw;
        st.imageRel = imgBuf;
        ClassifyAndLabelStage(st, firstHudClearDraw);
        stages.push_back(std::move(st));
    }

    for (const DissectStageRecord& st : stages) {
        for (int d = st.firstDraw; d <= st.lastDraw; ++d) {
            g_DissectDraws[static_cast<size_t>(d - 1)].stageId = st.id;
        }
    }
    return stages;
}

uint64_t GetFileSizeBytes(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    return (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

void RemoveDirectoryTree(const std::string& dirPath) {
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA(JoinPath(dirPath, "*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (std::strcmp(fd.cFileName, ".") == 0 || std::strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            const std::string child = JoinPath(dirPath, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryTree(child);
            } else {
                DeleteFileA(child.c_str());
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dirPath.c_str());
}

bool GenerateAssemblyMp4(const std::string& outPath, const std::vector<DissectStageRecord>& stages,
                         uint32_t vw, uint32_t vh, uint32_t fps, uint32_t bitrate) {
    if (g_DissectDraws.empty()) return false;
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (!factory) return false;

    vw = (std::max)(64u, vw & ~1u);
    vh = (std::max)(64u, vh & ~1u);
    fps = (std::max)(1u, (std::min)(60u, fps));

    struct FramePlanItem {
        std::string filePath;
        int holdFrames = 1;
    };
    std::vector<FramePlanItem> plan;

    const int nDraws = static_cast<int>(g_DissectDraws.size());
    std::vector<bool> mustInclude(static_cast<size_t>(nDraws), false);
    std::map<int, std::string> stageEndImage;
    for (const DissectStageRecord& st : stages) {
        if (st.firstDraw >= 1 && st.firstDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.firstDraw - 1)] = true;
        }
        if (st.lastDraw >= 1 && st.lastDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.lastDraw - 1)] = true;
            stageEndImage[st.lastDraw] = JoinPath(g_DissectBundleDir, st.imageRel);
        }
    }

    const int targetDrawSlots = 200;
    const double step =
        (nDraws > targetDrawSlots) ? static_cast<double>(nDraws) / targetDrawSlots : 1.0;
    double nextPick = 1.0;
    const int perDrawHold = (nDraws < 90) ? 2 : 1;

    for (int d = 1; d <= nDraws; ++d) {
        const auto itEnd = stageEndImage.find(d);
        if (itEnd != stageEndImage.end()) {
            plan.push_back({itEnd->second, 10});
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
            continue;
        }
        bool pick = mustInclude[static_cast<size_t>(d - 1)];
        if (static_cast<double>(d) >= nextPick - 1e-6) {
            pick = true;
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
        }
        if (pick) {
            plan.push_back(
                {JoinPath(g_DissectBundleDir, g_DissectDraws[static_cast<size_t>(d - 1)].thumbRel),
                 perDrawHold});
        }
    }
    plan.push_back({JoinPath(g_DissectBundleDir, "final.png"), 24});

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }
    if (!g_MfStarted) {
        if (FAILED(MFStartup(MF_VERSION))) {
            return false;
        }
        g_MfStarted = true;
    }

    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return false;

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    HRESULT hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) attr->Release();
    if (FAILED(hr) || !writer) return false;

    DWORD streamIdx = 0;
    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr) && outType) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, vw, vh);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &streamIdx);
        outType->Release();
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr) && inType) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, vw, vh);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, vw * 4);
            hr = writer->SetInputMediaType(streamIdx, inType, nullptr);
            inType->Release();
        }
    }
    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }
    if (FAILED(hr)) {
        writer->Release();
        return false;
    }

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(fps);
    LONGLONG curTime100ns = 0;
    std::vector<uint8_t> loadedBgra;
    std::vector<uint8_t> scaledBgra(static_cast<size_t>(vw) * vh * 4);
    const DWORD dstStride = vw * 4;
    const DWORD dstBytes = dstStride * vh;

    for (const FramePlanItem& item : plan) {
        uint32_t iw = 0, ih = 0;
        if (!LoadImageToBgraWic(factory, item.filePath, iw, ih, loadedBgra)) {
            continue;
        }
        DownscaleBgraBilinear(loadedBgra.data(), iw, ih, scaledBgra.data(), vw, vh);
        for (int rep = 0; rep < item.holdFrames; ++rep) {
            IMFMediaBuffer* buf = nullptr;
            hr = MFCreateMemoryBuffer(dstBytes, &buf);
            if (FAILED(hr) || !buf) break;
            BYTE* dstPtr = nullptr;
            hr = buf->Lock(&dstPtr, nullptr, nullptr);
            if (SUCCEEDED(hr) && dstPtr) {
                MFCopyImage(dstPtr, static_cast<LONG>(dstStride), scaledBgra.data(),
                            static_cast<LONG>(dstStride), dstStride, vh);
                buf->Unlock();
                buf->SetCurrentLength(dstBytes);
            }
            IMFSample* sample = nullptr;
            if (SUCCEEDED(hr)) {
                hr = MFCreateSample(&sample);
            }
            if (SUCCEEDED(hr) && sample) {
                sample->AddBuffer(buf);
                sample->SetSampleTime(curTime100ns);
                sample->SetSampleDuration(frameDur100ns);
                writer->WriteSample(streamIdx, sample);
                sample->Release();
                curTime100ns += frameDur100ns;
            }
            buf->Release();
        }
    }

    hr = writer->Finalize();
    writer->Release();
    return SUCCEEDED(hr);
}

void WriteDissectFrameJson(const std::string& jsonPath, const std::vector<DissectStageRecord>& stages,
                           bool hasAssemblyVideo) {
    EnsureParentDirectories(jsonPath);
    FILE* f = std::fopen(jsonPath.c_str(), "wb");
    if (!f) return;

    auto writeFloat = [&](float v) {
        if (!std::isfinite(v) || v == 0.0f) v = 0.0f;
        std::fprintf(f, "%.7g", static_cast<double>(v));
    };

    const char* bbFmt = PixelFormatName(static_cast<int>(g_DissectPfId));
    if (!bbFmt) bbFmt = "X8R8G8B8";

    std::fprintf(f, "{\n");
    std::fprintf(f, "  \"schemaVersion\": 1,\n");
    std::fprintf(f, "  \"kind\": \"fl-frame-capture\",\n");
    std::fprintf(f, "  \"capture\": {\n");
    std::fprintf(f, "    \"scenario\": \"%s\",\n", JsonEscape(g_ScenarioRelPath).c_str());
    std::fprintf(f, "    \"frameIndex\": %d,\n", g_DissectFrameIndex);
    std::fprintf(f, "    \"width\": %u,\n", g_DissectWidth);
    std::fprintf(f, "    \"height\": %u,\n", g_DissectHeight);
    std::fprintf(f, "    \"thumbWidth\": %u,\n", g_DissectThumbW);
    std::fprintf(f, "    \"thumbHeight\": %u,\n", g_DissectThumbH);
    std::fprintf(f, "    \"pixelFormat\": \"%s\",\n", bbFmt);
    std::fprintf(f, "    \"final\": \"final.png\",\n");
    if (hasAssemblyVideo) {
        std::fprintf(f, "    \"assemblyVideo\": \"assembly.mp4\",\n");
    } else {
        std::fprintf(f, "    \"assemblyVideo\": null,\n");
    }
    std::fprintf(f, "    \"drawCount\": %u,\n", static_cast<unsigned int>(g_DissectDraws.size()));
    std::fprintf(f, "    \"stageCount\": %u\n", static_cast<unsigned int>(stages.size()));
    std::fprintf(f, "  },\n");

    std::fprintf(f, "  \"stages\": [\n");
    for (size_t i = 0; i < stages.size(); ++i) {
        const DissectStageRecord& st = stages[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"id\": \"%s\",\n", JsonEscape(st.id).c_str());
        std::fprintf(f, "      \"index\": %d,\n", st.index);
        std::fprintf(f, "      \"label\": \"%s\",\n", JsonEscape(st.label).c_str());
        std::fprintf(f, "      \"kind\": \"%s\",\n", JsonEscape(st.kind).c_str());
        std::fprintf(f, "      \"reason\": \"%s\",\n", JsonEscape(st.reason).c_str());
        std::fprintf(f, "      \"firstDraw\": %d,\n", st.firstDraw);
        std::fprintf(f, "      \"lastDraw\": %d,\n", st.lastDraw);
        std::fprintf(f, "      \"image\": \"%s\",\n", JsonEscape(st.imageRel).c_str());
        std::fprintf(f, "      \"dominantCallers\": [");
        for (size_t c = 0; c < st.dominantCallers.size(); ++c) {
            std::fprintf(f, "%s\"%s\"", (c > 0) ? ", " : "",
                         JsonEscape(st.dominantCallers[c]).c_str());
        }
        std::fprintf(f, "]\n");
        std::fprintf(f, "    }%s\n", (i + 1 < stages.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    auto writeStackArray = [&](const std::vector<uintptr_t>& addrs, const char* indent) {
        std::fprintf(f, "[\n");
        for (size_t k = 0; k < addrs.size(); ++k) {
            const DissectResolvedSymbol& sym = g_DissectSymCache[addrs[k]];
            std::fprintf(f, "%s  { \"module\": \"%s\", \"function\": ", indent,
                         JsonEscape(sym.module.empty() ? "unknown" : sym.module).c_str());
            if (sym.hasFunction) {
                std::fprintf(f, "\"%s\"", JsonEscape(sym.function).c_str());
            } else {
                std::fprintf(f, "null");
            }
            std::fprintf(f, ", \"file\": ");
            if (sym.hasLine && !sym.file.empty()) {
                std::fprintf(f, "\"%s\", \"line\": %d", JsonEscape(sym.file).c_str(), sym.line);
            } else {
                std::fprintf(f, "null, \"line\": null");
            }
            std::fprintf(f, ", \"symbolId\": null }%s\n", (k + 1 < addrs.size()) ? "," : "");
        }
        std::fprintf(f, "%s]", indent);
    };

    std::fprintf(f, "  \"draws\": [\n");
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"n\": %d,\n", d.n);
        std::fprintf(f, "      \"stage\": \"%s\",\n", JsonEscape(d.stageId).c_str());
        std::fprintf(f, "      \"api\": \"%s\",\n", JsonEscape(d.api).c_str());
        std::fprintf(f, "      \"prim\": \"%s\",\n", JsonEscape(d.primName).c_str());
        std::fprintf(f, "      \"primCount\": %u,\n", d.primCount);
        if (d.hasVertexCount) {
            std::fprintf(f, "      \"vertexCount\": %u,\n", d.vertexCount);
        } else {
            std::fprintf(f, "      \"vertexCount\": null,\n");
        }
        if (d.hasIndexCount) {
            std::fprintf(f, "      \"indexCount\": %u,\n", d.indexCount);
        } else {
            std::fprintf(f, "      \"indexCount\": null,\n");
        }
        if (d.hasFvf) {
            std::fprintf(f, "      \"fvf\": \"0x%08x\",\n", d.fvf);
        } else {
            std::fprintf(f, "      \"fvf\": null,\n");
        }

        const std::string srcBlendStr = FormatRenderStateJsonValue(19, d.rsSrcBlend);
        const std::string dstBlendStr = FormatRenderStateJsonValue(20, d.rsDestBlend);
        const std::string cullStr = FormatRenderStateJsonValue(22, d.rsCullMode);
        const std::string fillStr = FormatRenderStateJsonValue(8, d.rsFillMode);
        std::fprintf(
            f,
            "      \"state\": { \"ZENABLE\": %d, \"ZWRITEENABLE\": %d, \"ALPHABLENDENABLE\": %d, \"SRCBLEND\": %s, \"DESTBLEND\": %s, \"CULLMODE\": %s, \"FILLMODE\": %s, \"LIGHTING\": %d, \"FOGENABLE\": %d, \"ALPHATESTENABLE\": %d },\n",
            d.rsZEnable, d.rsZWriteEnable, d.rsAlphaBlendEnable, srcBlendStr.c_str(),
            dstBlendStr.c_str(), cullStr.c_str(), fillStr.c_str(), d.rsLighting, d.rsFogEnable,
            d.rsAlphaTestEnable);

        std::fprintf(f, "      \"stateDelta\": {");
        for (size_t j = 0; j < d.stateDeltaJson.size(); ++j) {
            std::fprintf(f, "%s \"%s\": %s", (j > 0) ? "," : "",
                         JsonEscape(d.stateDeltaJson[j].first).c_str(),
                         d.stateDeltaJson[j].second.c_str());
        }
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"textures\": [");
        for (size_t t = 0; t < d.textures.size(); ++t) {
            const DissectTextureEntry& te = d.textures[t];
            std::fprintf(
                f,
                "%s { \"stage\": %d, \"handle\": \"0x%08x\", \"width\": %u, \"height\": %u, \"format\": \"%s\", \"name\": null }",
                (t > 0) ? "," : "", te.stage,
                static_cast<unsigned int>(reinterpret_cast<uintptr_t>(te.handle)), te.width,
                te.height, JsonEscape(te.format).c_str());
        }
        std::fprintf(f, " ],\n");

        std::fprintf(f, "      \"transforms\": { \"world\": ");
        if (d.transforms.world >= 0) std::fprintf(f, "%d", d.transforms.world);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"view\": ");
        if (d.transforms.view >= 0) std::fprintf(f, "%d", d.transforms.view);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"projection\": ");
        if (d.transforms.projection >= 0) std::fprintf(f, "%d", d.transforms.projection);
        else std::fprintf(f, "null");
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"viewport\": [%d, %d, %d, %d, ", d.viewport.x, d.viewport.y,
                     d.viewport.w, d.viewport.h);
        writeFloat(d.viewport.minZ);
        std::fprintf(f, ", ");
        writeFloat(d.viewport.maxZ);
        std::fprintf(f, "],\n");

        std::fprintf(f, "      \"stack\": ");
        writeStackArray(d.stackAddrs, "      ");
        std::fprintf(f, ",\n");

        std::fprintf(f, "      \"thumb\": \"%s\",\n", JsonEscape(d.thumbRel).c_str());
        std::fprintf(f, "      \"mask\": \"%s\",\n", JsonEscape(d.maskRel).c_str());
        std::fprintf(f, "      \"changedPixels\": %llu,\n",
                     static_cast<unsigned long long>(d.changedPixels));
        if (d.hasBbox) {
            std::fprintf(f, "      \"bbox\": [%.4f, %.4f, %.4f, %.4f]\n", d.bbox[0], d.bbox[1],
                         d.bbox[2], d.bbox[3]);
        } else {
            std::fprintf(f, "      \"bbox\": null\n");
        }
        std::fprintf(f, "    }%s\n", (i + 1 < g_DissectDraws.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"events\": [\n");
    for (size_t i = 0; i < g_DissectEvents.size(); ++i) {
        const DissectEventRecord& ev = g_DissectEvents[i];
        std::fprintf(f, "    { \"afterDraw\": %d, \"type\": \"%s\"", ev.afterDraw,
                     JsonEscape(ev.type).c_str());
        if (ev.type == "clear") {
            std::fprintf(f, ", \"flags\": \"%s\", \"color\": \"%s\", \"z\": ",
                         JsonEscape(ev.flagsStr).c_str(), JsonEscape(ev.colorHex).c_str());
            writeFloat(ev.z);
            std::fprintf(f, ", \"stack\": ");
            writeStackArray(ev.stackAddrs, "    ");
        } else if (ev.type == "viewport") {
            std::fprintf(f, ", \"value\": [%d, %d, %d, %d, ", ev.viewport.x, ev.viewport.y,
                         ev.viewport.w, ev.viewport.h);
            writeFloat(ev.viewport.minZ);
            std::fprintf(f, ", ");
            writeFloat(ev.viewport.maxZ);
            std::fprintf(f, "]");
        } else if (ev.type == "render_target") {
            std::fprintf(f, ", \"value\": \"%s\"", JsonEscape(ev.renderTargetStr).c_str());
        }
        std::fprintf(f, " }%s\n", (i + 1 < g_DissectEvents.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"matrices\": [\n");
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        std::fprintf(f, "    [");
        for (int k = 0; k < 16; ++k) {
            if (k > 0) std::fprintf(f, ",");
            writeFloat(g_DissectMatrices[i][k]);
        }
        std::fprintf(f, "]%s\n", (i + 1 < g_DissectMatrices.size()) ? "," : "");
    }
    std::fprintf(f, "  ]\n");
    std::fprintf(f, "}\n");
    std::fclose(f);
}

void WriteDissectExtras(const std::vector<DissectStageRecord>& stages);

void FinalizeFrameDissect() {
    const ULONGLONG tStart = GetTickCount64();
    const int nDraws = static_cast<int>(g_DissectDraws.size());

    // Save final.png and ensure last draw has a candidate JPEG.
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    const std::string finalPngPath = JoinPath(g_DissectBundleDir, "final.png");
    SaveBgraPngWicFast(factory, finalPngPath, g_DissectWidth, g_DissectHeight,
                       g_DissectPrevBgra.data(), true);
    SaveCandidateStageJpgIfNeeded(nDraws);

    ResolveAllDissectSymbols();
    const std::vector<DissectStageRecord> stages = BuildDissectStages();

    // Promote each stage's lastDraw temp JPEG to stages/sNN.jpg.
    EnsureParentDirectories(JoinPath(g_DissectBundleDir, "stages\\placeholder"));
    uint64_t stagesBytes = 0;
    for (const DissectStageRecord& st : stages) {
        char tmpLeaf[64];
        std::snprintf(tmpLeaf, sizeof(tmpLeaf), "d%04d.jpg", st.lastDraw);
        const std::string srcTmp = JoinPath(g_DissectTmpDir, tmpLeaf);
        const std::string dstStage = JoinPath(g_DissectBundleDir, st.imageRel);
        if (!CopyFileA(srcTmp.c_str(), dstStage.c_str(), FALSE)) {
            SaveBgraJpegWicFast(factory, dstStage, g_DissectWidth, g_DissectHeight,
                                g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                kDissectStageJpegQuality);
        }
        stagesBytes += GetFileSizeBytes(dstStage);
    }
    RemoveDirectoryTree(g_DissectTmpDir);
    WriteDissectExtras(stages);

    uint64_t thumbsBytes = 0;
    uint64_t masksBytes = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        thumbsBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.thumbRel));
        masksBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.maskRel));
    }
    const uint64_t finalBytes = GetFileSizeBytes(finalPngPath);

    const std::string jsonPath = JoinPath(g_DissectBundleDir, "frame.json");
    WriteDissectFrameJson(jsonPath, stages, false);
    const uint64_t jsonBytesEst = GetFileSizeBytes(jsonPath);

    bool hasVideo = false;
    uint64_t videoBytes = 0;
    if (g_DissectAssemblyVideo) {
        const uint64_t nonVideoBytes = finalBytes + stagesBytes + thumbsBytes + masksBytes + jsonBytesEst;
        const uint64_t targetTotal = 5500000ULL;
        const uint64_t availForVideo =
            (nonVideoBytes + 450000ULL < targetTotal) ? (targetTotal - nonVideoBytes) : 650000ULL;
        uint32_t dynBitrate = static_cast<uint32_t>((availForVideo * 8ULL) / 10ULL);
        dynBitrate = (std::max)(400000u, (std::min)(g_DissectVideoBitrate, dynBitrate));

        const std::string videoPath = JoinPath(g_DissectBundleDir, "assembly.mp4");
        hasVideo = GenerateAssemblyMp4(videoPath, stages, g_DissectVideoW, g_DissectVideoH,
                                       g_DissectVideoFps, dynBitrate);
        if (hasVideo) {
            videoBytes = GetFileSizeBytes(videoPath);
            WriteDissectFrameJson(jsonPath, stages, true);
        }
    }
    const uint64_t jsonBytes = GetFileSizeBytes(jsonPath);
    const uint64_t totalBytes =
        finalBytes + stagesBytes + thumbsBytes + masksBytes + videoBytes + jsonBytes;

    size_t totalFrames = 0;
    size_t resolvedFuncs = 0;
    size_t resolvedLines = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            ++totalFrames;
            const auto it = g_DissectSymCache.find(a);
            if (it != g_DissectSymCache.end()) {
                if (it->second.hasFunction) ++resolvedFuncs;
                if (it->second.hasLine) ++resolvedLines;
            }
        }
    }

    const ULONGLONG elapsedMs = GetTickCount64() - tStart;
    char logMsg[768];
    std::snprintf(
        logMsg, sizeof(logMsg),
        "\"event\":\"frame_dissect\",\"step\":%d,\"ok\":true,\"frame\":%d,\"width\":%u,\"height\":%u,\"thumb_width\":%u,\"thumb_height\":%u,\"draw_count\":%u,\"stage_count\":%u,\"event_count\":%u,\"matrix_count\":%u,\"stack_frames\":%u,\"resolved_funcs\":%u,\"resolved_lines\":%u,\"unique_addrs\":%u,\"final_bytes\":%llu,\"stages_bytes\":%llu,\"thumbs_bytes\":%llu,\"masks_bytes\":%llu,\"video_bytes\":%llu,\"json_bytes\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%llu",
        g_DissectStepOrder, g_DissectFrameIndex, g_DissectWidth, g_DissectHeight, g_DissectThumbW,
        g_DissectThumbH, static_cast<unsigned int>(g_DissectDraws.size()),
        static_cast<unsigned int>(stages.size()),
        static_cast<unsigned int>(g_DissectEvents.size()),
        static_cast<unsigned int>(g_DissectMatrices.size()),
        static_cast<unsigned int>(totalFrames), static_cast<unsigned int>(resolvedFuncs),
        static_cast<unsigned int>(resolvedLines),
        static_cast<unsigned int>(g_DissectSymCache.size()),
        static_cast<unsigned long long>(finalBytes),
        static_cast<unsigned long long>(stagesBytes),
        static_cast<unsigned long long>(thumbsBytes),
        static_cast<unsigned long long>(masksBytes),
        static_cast<unsigned long long>(videoBytes),
        static_cast<unsigned long long>(jsonBytes),
        static_cast<unsigned long long>(totalBytes),
        static_cast<unsigned long long>(elapsedMs));
    WriteLogLine(logMsg);
}

void ResetDissectFrameState() {
    g_DissectDraws.clear();
    g_DissectEvents.clear();
    g_DissectMatrices.clear();
    g_DissectSymCache.clear();
    g_DissectTmpSaved.clear();
    g_DissectHasPrevDrawState = false;
    g_DissectLastEventCountAtDraw = 0;
}

// ---------------------------------------------------------------------------
// Scenario step runner
// ---------------------------------------------------------------------------

const char* StepActionName(StepAction action) {
    switch (action) {
    case StepAction::Wait: return "wait";
    case StepAction::FillMode: return "fill_mode";
    case StepAction::Screenshot: return "screenshot";
    case StepAction::FrameDissect: return "frame_dissect";
    case StepAction::VideoStart: return "video_start";
    case StepAction::VideoStop: return "video_stop";
    case StepAction::KeyDown: return "key_down";
    case StepAction::KeyUp: return "key_up";
    case StepAction::KeyTap: return "key_tap";
    case StepAction::MouseDown: return "mouse_down";
    case StepAction::MouseUp: return "mouse_up";
    case StepAction::MouseClick: return "mouse_click";
    case StepAction::MouseMove: return "mouse_move";
    case StepAction::WaitEvent: return "wait_event";
    case StepAction::DumpControls: return "dump_controls";
    case StepAction::WaitControl: return "wait_control";
    case StepAction::TypeText: return "type_text";
    case StepAction::WaitState: return "wait_state";
    case StepAction::Scene: return "scene";
    case StepAction::Quit: return "quit";
    }
    return "unknown";
}

// Ends the scenario at a failed step (on_failure = quit): logs `scenario_stopped` with the step
// and the reason, skips the remaining steps and closes the game.
// The overlay's line about a stopped scenario; the wait_state values of the current step.
std::string g_OverlayStopText;
std::string g_OverlayWaitStateText;

void StopScenarioOnFailure(const ProbeStep& step, const char* reason) {
    g_OverlayStopText = "Stopped at step " + std::to_string(step.order) + ": " + reason;
    char msg[640];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"scenario_stopped\",\"step\":%d,\"action\":\"%s\",\"reason\":\"%s\","
                  "\"control\":\"%s\",\"control_parent\":\"%s\",\"wait_for\":\"%s\",\"frame\":%d",
                  step.order, StepActionName(step.action), reason,
                  JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(),
                  JsonEscape(step.eventName).c_str(), g_TotalFrames);
    WriteLogLine(msg);
    g_StepIndex = g_Config.steps.size();
    RequestCleanQuit("scenario_stopped");
}

// The holders of the key focus at a key step: `"command_focus"` (s_HUDCmdMode1Filter) and
// `"key_focus"` (s_KeyFocus) as class names, "" when not set, "?" when unknown.
std::string KeyFocusJson() {
    auto describe = [](void* const* global) -> std::string {
        if (global == nullptr) {
            return "?";
        }
        void* holder = nullptr;
        if (!ReadDwordsGuarded(global, reinterpret_cast<unsigned int*>(&holder), 1)) {
            return "?";
        }
        if (holder == nullptr) {
            return "";
        }
        char name[128];
        bool unused = false;
        return ReadRttiClassName(holder, name, sizeof(name), "", &unused) ? std::string(name) : std::string("?");
    };
    return ",\"command_focus\":\"" + JsonEscape(describe(g_GameState.commandFocus)) + "\",\"key_focus\":\"" +
           JsonEscape(describe(g_GameState.keyFocus)) + "\"";
}

// The time limit of a control lookup (mouse_click with a selector, wait_control) in seconds.
double ControlTimeout(const ProbeStep& step) {
    return step.hasTimeout ? step.timeout : kDefaultControlTimeout;
}

// Starts a lookup of the step's control: sub-phase 0 checks the hover at the direct or
// remembered point (after the move), sub-phase 10 runs the sweeps, sub-phase 12 handles a
// control that is not there.
void StartLookupAttempt(const ProbeStep& step, bool first) {
    const LookupStart start = BeginControlLookup(step, first);
    if (start == LookupStart::CheckPoint) {
        // The game picks the hover object on a mouse move only, so a repeated check at the point
        // the mouse is already at goes one pixel aside.
        if (g_Lookup.x == g_VirtMouseX && g_Lookup.y == g_VirtMouseY) {
            g_Lookup.x += g_Lookup.x + 1 < g_ClientWidth ? 1 : -1;
        }
        SetVirtualMousePosition(g_Lookup.x, g_Lookup.y, true);
        g_StepSubPhase = 0;
    } else {
        g_StepSubPhase = start == LookupStart::Sweeping ? 10 : 12;
    }
    g_StepFrames = 0;
}

// Times a step of order `order` was entered again through wait_control's retry_from.
std::map<int, int> g_StepRetryCounts;

// wait_state moved: the player's position when the step started.
bool g_StepHasStartPos = false;
float g_StepStartPos[3] = {};

// Resets the per-step state and marks the step that starts now in the trace.
void BeginCurrentStep() {
    g_OverlayWaitStateText.clear();
    g_StepTimerStarted = false;
    g_StepStartMs = 0;
    g_StepFrames = 0;
    g_StepSceneFrames = 0;
    g_StepPhaseInitialized = false;
    g_StepSubPhase = 0;
    if (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];
        WriteTraceLine("\"event\":\"step\",\"step\":" + std::to_string(step.order) +
                       ",\"action\":\"" + StepActionName(step.action) + "\"");
    }
}

// A prompt the scenario does not answer stops the run (`prompt_open` with the dialog's text,
// then scenario_stopped with reason prompt_open) once it has been open for kPromptHoldMs real
// milliseconds while a step runs that neither clicks nor waits for a control inside it. A step
// with retry_from is left alone: its retries answer prompts that come again.
constexpr ULONGLONG kPromptHoldMs = 5000;
constexpr int kPromptCheckFrames = 10;
ULONGLONG g_PromptSinceMs = 0;
int g_PromptCheckFrame = -kPromptCheckFrames;

bool StepTargetsPrompt(const ProbeStep& step, const std::vector<OpenPrompt>& prompts) {
    if (!step.hasSelector) {
        return false;
    }
    for (const char* promptName : kPromptNames) {
        if (step.controlParent == promptName || step.controlName == promptName) {
            return true;
        }
    }
    RegistryControl rc;
    if (FindRegistryControl(step, false, rc) != RegistryFind::Found) {
        return false;
    }
    for (const OpenPrompt& prompt : prompts) {
        int depth = 0;
        for (const void* walk = rc.info.object; walk != nullptr && depth < 32; walk = Win3DParentOf(walk), ++depth) {
            if (walk == prompt.object) {
                return true;
            }
        }
    }
    return false;
}

bool CheckPromptHold(const ProbeStep& step) {
    if (g_QuitPosted || g_ProbeRole == "server" || step.retryFrom >= 0 || step.action == StepAction::Quit) {
        g_PromptSinceMs = 0;
        return false;
    }
    if (g_TotalFrames - g_PromptCheckFrame < kPromptCheckFrames) {
        return false;
    }
    g_PromptCheckFrame = g_TotalFrames;
    ResolveWin3DAccess();
    const std::vector<OpenPrompt> prompts = g_Win3D.registryOk ? FindOpenPrompts() : std::vector<OpenPrompt>();
    if (prompts.empty() || StepTargetsPrompt(step, prompts)) {
        g_PromptSinceMs = 0;
        return false;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (g_PromptSinceMs == 0) {
        g_PromptSinceMs = nowMs;
        return false;
    }
    if (nowMs - g_PromptSinceMs < kPromptHoldMs) {
        return false;
    }
    StopScenarioOnFailure(step, "prompt_open");
    return true;
}

void AdvanceScenarioPreSwap(void* pipeline) {
    if (!g_Config.valid) {
        return;
    }

    const ULONGLONG now = ProbeClockMs();
    if (g_StepIndex < g_Config.steps.size() && CheckPromptHold(g_Config.steps[g_StepIndex])) {
        return;
    }

    while (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];

        if (step.action == StepAction::Wait) {
            if (g_SceneFrames < step.minSceneFrames) {
                return;
            }
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_started\",\"step\":%d,\"frames\":%d,\"scene_frames\":%d",
                              step.order, g_TotalFrames, g_SceneFrames);
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (waitedSec < step.seconds || g_StepFrames < step.frames ||
                g_StepSceneFrames < step.sceneFrames) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"wait_done\",\"step\":%d,\"waited_s\":%.3f,\"step_frames\":%d,\"step_scene_frames\":%d",
                          step.order, waitedSec, g_StepFrames, g_StepSceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (g_NullRenderDevice &&
            (step.action == StepAction::Screenshot || step.action == StepAction::FrameDissect ||
             step.action == StepAction::VideoStart)) {
            const char* eventName = step.action == StepAction::Screenshot     ? "screenshot"
                                    : step.action == StepAction::FrameDissect ? "frame_dissect"
                                                                               : "video_start";
            const std::string msg =
                std::string("\"event\":\"") + eventName + "\",\"step\":" + std::to_string(step.order) +
                ",\"path\":\"" + JsonEscape(ResolveOutputPath(step.path)) +
                "\",\"ok\":false,\"error\":\"no_display_adapter\",\"detail\":\"" +
                kNoDisplayAdapterDetail + "\",\"frame\":" + std::to_string(g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Screenshot) {
            const std::string resolved = ResolveOutputPath(step.path);
            std::string annotateMode;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "annotate") annotateMode = ToLower(kv.second);
            }
            const int annotate = annotateMode == "both" ? 2 : (annotateMode == "only" || annotateMode == "true") ? 1 : 0;
            const CaptureStats stats = CaptureScreenshot(pipeline, resolved, annotate);
            g_LightsMaxSinceCapture = 0;
            char msg[1024];
            std::snprintf(
                msg, sizeof(msg),
                "\"event\":\"screenshot\",\"step\":%d,\"path\":\"%s\",\"ok\":%s,\"width\":%u,\"height\":%u,\"pf_id\":%u,\"fill_mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d,\"non_black_pixels\":%llu,\"total_pixels\":%llu,\"mean_luma\":%.2f,\"lock_gr\":%ld,\"wic_hr\":%ld",
                step.order, JsonEscape(resolved).c_str(), stats.ok ? "true" : "false", stats.width,
                stats.height, stats.pfId,
                g_CurrentFillMode == kD3dFillWireframe ? "wireframe" : "solid", g_TotalFrames,
                g_SceneFrames, static_cast<unsigned long long>(stats.nonBlackPixels),
                static_cast<unsigned long long>(stats.totalPixels), stats.meanLuma, stats.lockResult,
                stats.wicHr);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::FrameDissect) {
            if (g_DissectCompletedThisStep) {
                g_DissectCompletedThisStep = false;
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (!g_DissectArmed) {
                const std::string bundleDir =
                    (step.path.empty() || step.path == ".")
                        ? ResolveOutputPath("")
                        : ResolveOutputPath(step.path);
                g_DissectBundleDir = bundleDir;
                while (!g_DissectBundleDir.empty() &&
                       (g_DissectBundleDir.back() == '\\' || g_DissectBundleDir.back() == '/')) {
                    g_DissectBundleDir.pop_back();
                }
                g_DissectTmpDir = JoinPath(g_DissectBundleDir, "_tmp_stages");
                // Clean any stale capture subdirectories/files so orphan files never linger across runs.
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "stages"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "thumbs"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "masks"));
                RemoveDirectoryTree(g_DissectTmpDir);
                DeleteFileA(JoinPath(g_DissectBundleDir, "final.png").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "assembly.mp4").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "frame.json").c_str());

                g_DissectStepOrder = step.order;
                g_DissectThumbW = (step.thumbWidth > 0) ? step.thumbWidth : 384;
                g_DissectThumbH = (step.thumbHeight > 0) ? step.thumbHeight : 216;
                if (g_ClientWidth > 0 && g_ClientHeight > 0 && step.thumbWidth == 384 &&
                    step.thumbHeight == 216) {
                    const uint32_t aspectH =
                        static_cast<uint32_t>(std::lround(384.0 * g_ClientHeight / g_ClientWidth));
                    g_DissectThumbH = (std::max)(64u, aspectH & ~1u);
                }
                g_DissectThumbQuality = step.thumbQuality;
                g_DissectAssemblyVideo = step.assemblyVideo;
                g_DissectAnnotate = ToLower(StepValue(step, "annotate", "false")) == "true";
                g_DissectStageOverlays = ToLower(StepValue(step, "stage_overlays", "false")) == "true";
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "overlays"));
                DeleteFileA(JoinPath(g_DissectBundleDir, "final_annotated.png").c_str());
                g_DissectVideoW = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
                g_DissectVideoH = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
                g_DissectVideoFps = step.videoFps ? step.videoFps : g_Config.videoFps;
                g_DissectVideoBitrate =
                    step.videoBitrate ? step.videoBitrate : 1000000u;
                g_DissectArmed = true;
                WriteLogLine("\"event\":\"frame_dissect_armed\"");
            }
            return;
        }

        if (step.action == StepAction::FillMode) {
            g_CurrentFillMode = step.fillMode;
            if (g_OrigSetRenderState) {
                g_OrigSetRenderState(pipeline, kD3dRsFillMode, g_CurrentFillMode);
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"fill_mode\",\"step\":%d,\"mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d",
                          step.order, step.fillModeName.c_str(), g_TotalFrames, g_SceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Scene) {
            RunSceneStep(step);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStart) {
            g_VideoAnnotate = false;
            g_VideoSheet = false;
            bool framesOnly = false;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "annotate") g_VideoAnnotate = ToLower(kv.second) == "true";
                if (kv.first == "contact_sheet") g_VideoSheet = ToLower(kv.second) == "true";
                if (kv.first == "format") framesOnly = ToLower(kv.second) == "frames";
            }
            const std::string resolved = ResolveOutputPath(step.path);
            const uint32_t vw = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
            const uint32_t vh = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
            const uint32_t vfps = step.videoFps ? step.videoFps : g_Config.videoFps;
            const uint32_t vbr = step.videoBitrate ? step.videoBitrate : g_Config.videoBitrate;
            StartVideoCapture(resolved, vw, vh, vfps, vbr, step.order, framesOnly);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStop) {
            StopVideoCaptureIfActive("step", step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyDown) {
            if (g_HudPick == HudPick::Free && g_TotalFrames - g_HudPickSinceFrame < kHudSettleFrames) {
                return;
            }
            ApplyKeyComboList(step.keys, true);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_down\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyUp) {
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_up\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyTap) {
            if (!g_StepTimerStarted && g_HudPick == HudPick::Free &&
                g_TotalFrames - g_HudPickSinceFrame < kHudSettleFrames) {
                return;
            }
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                ApplyKeyComboList(step.keys, true);
            }
            const int needFrames = (step.frames > 0) ? step.frames : 2;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (g_StepFrames < needFrames || waitedSec < step.seconds) {
                return;
            }
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_tap\",\"step\":%d,\"key\":\"%s\",\"frames\":%d,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(), g_StepFrames, g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // type_text posts one WM_CHAR per character to the game window, as TranslateMessage does
        // for a key press; the game's message pump hands it to the focused control as a
        // character event. The sub-phase counts the characters posted, one every char_frames
        // frames; the step ends two frames after the last one.
        if (step.action == StepAction::TypeText) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
            }
            const int posted = g_StepSubPhase;
            if (posted < static_cast<int>(step.text.size())) {
                if (g_StepFrames >= posted * step.charFrames) {
                    PostTypedCharacter(static_cast<unsigned char>(step.text[static_cast<size_t>(posted)]));
                    ++g_StepSubPhase;
                }
                return;
            }
            if (g_StepFrames < posted * step.charFrames + 2) {
                return;
            }
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"type_text\",\"step\":%d,\"text\":\"%s\",\"chars\":%d,\"frame\":%d",
                          step.order, JsonEscape(step.text).c_str(), posted, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseDown) {
            if (step.hasTo) {
                int px = g_VirtMouseX;
                int py = g_VirtMouseY;
                ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                SetVirtualMousePosition(px, py, true);
            }
            SetVirtualMouseButton(step.mouseButton, true);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_down\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseUp) {
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_up\",\"step\":%d,\"button\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseClick) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_Lookup.startFrame = g_TotalFrames;
                g_Lookup.startRealMs = GetTickCount64();
                if (step.hasSelector) {
                    // The control's point comes from the registry or a remembered click (hover
                    // checked in sub-phase 0) or from sweeps (sub-phase 10); a lookup without a
                    // match is repeated after a pause (sub-phases 12 and 11) until the step's
                    // time limit.
                    StartLookupAttempt(step, true);
                } else if (step.hasTo) {
                    int px = g_VirtMouseX;
                    int py = g_VirtMouseY;
                    ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                    SetVirtualMousePosition(px, py, true);
                    g_StepSubPhase = 0;  // wait 2 frames so hover/ray updates before press
                } else {
                    SetVirtualMouseButton(step.mouseButton, true);
                    g_StepSubPhase = 1;
                    g_StepFrames = 0;
                }
            }
            // Sub-phase 11: the pause before the next lookup of a control not found.
            if (g_StepSubPhase == 11) {
                if (g_StepFrames < kLookupRetryFrames) {
                    return;
                }
                StartLookupAttempt(step, false);
                if (g_StepSubPhase != 12) {
                    return;
                }
            }
            if (g_StepSubPhase == 10) {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                if (found == LookupResult::Point) {
                    // A sweep ends with the mouse on the point and the hover read there: the
                    // press follows at once.
                    g_StepSubPhase = 0;
                    g_StepFrames = 2;
                } else {
                    g_StepSubPhase = 12;
                }
            }
            // Sub-phase 12: nothing found. The lookup is repeated until the time limit; then
            // control_not_found fails the run, and with on_failure = quit the scenario ends here,
            // otherwise the click is skipped.
            if (g_StepSubPhase == 12) {
                const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
                if (waitedSec < ControlTimeout(step)) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                    return;
                }
                // if_absent = skip: a control that may not come (a prompt a setting can switch
                // off) is no failure; the step ends without a click.
                if (ToLower(StepValue(step, "if_absent")) == "skip") {
                    WriteLogLine("\"event\":\"control_absent_skipped\",\"step\":" + std::to_string(step.order) +
                                 ",\"control\":\"" + JsonEscape(step.controlName) + "\",\"waited_s\":" +
                                 std::to_string(waitedSec) + ",\"frame\":" + std::to_string(g_TotalFrames));
                    CountGameEvent("control_absent_skipped");
                    ++g_StepIndex;
                    BeginCurrentStep();
                    continue;
                }
                LogControlNotFound(step, waitedSec, g_Lookup.attempt);
                if (g_Config.quitOnFailure) {
                    StopScenarioOnFailure(step, "control_not_found");
                    return;
                }
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = step.hasSelector ? ConfirmControlLookup(step) : CheckResult::Press;
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                SetVirtualMousePosition(g_VirtMouseX, g_VirtMouseY, false);
                SetVirtualMouseButton(step.mouseButton, true);
                g_StepSubPhase = 1;
                g_StepFrames = 0;
                return;
            }
            const int holdFrames = (step.frames > 0) ? step.frames : 2;
            if (g_StepFrames < holdFrames) {
                return;
            }
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_click\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d,"
                          "\"step_frames\":%d,\"step_ms\":%llu,\"lookups\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames,
                          g_TotalFrames - g_Lookup.startFrame, GetTickCount64() - g_Lookup.startRealMs,
                          step.hasSelector ? g_Lookup.attempt : 0);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseMove) {
            int tx = g_VirtMouseX;
            int ty = g_VirtMouseY;
            ResolveStepPoint(step.toX, step.toY, step.coordMode, tx, ty);

            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                if (step.hasFrom) {
                    ResolveStepPoint(step.fromX, step.fromY, step.coordMode, g_StepStartMouseX,
                                     g_StepStartMouseY);
                    SetVirtualMousePosition(g_StepStartMouseX, g_StepStartMouseY, true);
                } else {
                    g_StepStartMouseX = g_VirtMouseX;
                    g_StepStartMouseY = g_VirtMouseY;
                }
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"mouse_move_start\",\"step\":%d,\"from\":[%d,%d],\"to\":[%d,%d],\"seconds\":%.2f,\"frames\":%d",
                              step.order, g_StepStartMouseX, g_StepStartMouseY, tx, ty,
                              step.seconds, step.frames);
                WriteLogLine(msg);
            }

            const int minFrames = (step.frames > 0) ? step.frames : 1;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            double t = 1.0;
            if (step.seconds > 0.0) {
                const double timeFrac = waitedSec / step.seconds;
                const double frameFrac =
                    (step.frames > 0) ? static_cast<double>(g_StepFrames) / minFrames : 1.0;
                t = (std::min)(timeFrac, frameFrac);
            } else if (minFrames > 0) {
                t = static_cast<double>(g_StepFrames) / static_cast<double>(minFrames);
            }
            t = (std::max)(0.0, (std::min)(1.0, t));
            const double u =
                (step.curve == MoveCurve::Smoothstep) ? (t * t * (3.0 - 2.0 * t)) : t;

            const int curX = static_cast<int>(
                std::lround(g_StepStartMouseX + (tx - g_StepStartMouseX) * u));
            const int curY = static_cast<int>(
                std::lround(g_StepStartMouseY + (ty - g_StepStartMouseY) * u));
            const bool done = (waitedSec >= step.seconds) && (g_StepFrames >= minFrames);
            SetVirtualMousePosition(curX, curY, done);

            if (!done) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_move_done\",\"step\":%d,\"x\":%d,\"y\":%d,\"waited_s\":%.3f,\"step_frames\":%d",
                          step.order, g_VirtMouseX, g_VirtMouseY, waitedSec, g_StepFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::WaitEvent) {
            // server.<event>: the events of the server's log (multiplayer client).
            if (step.eventName.rfind("server.", 0) == 0) {
                OverlayReadServerLog();
            }
            // since_step = true: the events counted from the start of this step.
            static int eventBase = 0;
            bool sinceStep = false;
            for (const auto& kv : step.rawKeys) {
                if (kv.first == "since_step") sinceStep = ToLower(kv.second) == "true";
            }
            if (!g_StepTimerStarted) {
                eventBase = sinceStep ? GetGameEventCount(step.eventName) : 0;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[320];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_event_started\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"timeout\":%.1f,\"seen\":%d",
                              step.order, JsonEscape(step.eventName).c_str(), step.eventCount,
                              step.timeout, GetGameEventCount(step.eventName));
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const int seen = GetGameEventCount(step.eventName) - eventBase;
            const bool reached = seen >= step.eventCount;
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            // A timeout fails the run (wait_event_timeout); with on_failure = quit the scenario
            // ends here, otherwise the remaining steps still run. With on_timeout = continue it
            // ends the step (wait_event_elapsed).
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"seen\":%d,\"since_step\":%s,\"waited_s\":%.3f,\"frame\":%d",
                          reached ? "wait_event_done" : step.timeoutContinues ? "wait_event_elapsed" : "wait_event_timeout",
                          step.order,
                          JsonEscape(step.eventName).c_str(), step.eventCount, seen, sinceStep ? "true" : "false",
                          waitedSec, g_TotalFrames);
            WriteLogLine(msg);
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_event_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_state: until every condition of the step holds (animation = none, the player's
        // speed, position, distance flown), checked every frame; a timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitState) {
            float pos[3] = {};
            double speed = 0.0;
            const bool needShip = step.speedBelow >= 0.0 || step.speedAbove >= 0.0 || step.hasNear || step.moved >= 0.0;
            const bool haveShip = needShip && ReadPlayerMotion(pos, speed);
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepHasStartPos = haveShip;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
                WriteLogLine("\"event\":\"wait_state_started\",\"step\":" + std::to_string(step.order) +
                             ",\"timeout\":" + std::to_string(step.timeout) + ",\"frame\":" + std::to_string(g_TotalFrames));
            }
            if (needShip && haveShip && !g_StepHasStartPos) {
                g_StepHasStartPos = true;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
            }
            double distance = -1.0;
            double moved = -1.0;
            if (haveShip && step.hasNear) {
                const double dx = pos[0] - step.nearPoint[0];
                const double dy = pos[1] - step.nearPoint[1];
                const double dz = pos[2] - step.nearPoint[2];
                distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            if (haveShip && g_StepHasStartPos) {
                const double dx = pos[0] - g_StepStartPos[0];
                const double dy = pos[1] - g_StepStartPos[1];
                const double dz = pos[2] - g_StepStartPos[2];
                moved = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            const bool animationOk = !step.waitNoAnimation ||
                                     (!AnimationBusy(g_Animation) &&
                                      g_TotalFrames - g_AnimationBusyFrame >= kAnimationQuietFrames);
            bool npcMuted = false;
            const bool npcKnown = step.waitNpcUnmuted && ReadNpcCommMuted(npcMuted);
            const bool npcOk = !step.waitNpcUnmuted || (npcKnown && !npcMuted);
            const bool shipOk = !needShip ||
                                (haveShip && ((step.speedBelow < 0.0 && step.speedAbove < 0.0) || g_SpeedKnown) &&
                                 (step.speedBelow < 0.0 || speed < step.speedBelow) &&
                                 (step.speedAbove < 0.0 || speed > step.speedAbove) &&
                                 (!step.hasNear || distance <= step.nearPoint[3]) &&
                                 (step.moved < 0.0 || moved >= step.moved));
            const bool hudOk = !step.waitHudPickFree || g_HudPick != HudPick::Blocked;
            bool hasTarget = false;
            const bool targetKnown = step.waitTarget >= 0 && ReadClientShipTarget(hasTarget);
            const bool targetOk = step.waitTarget < 0 || (targetKnown && hasTarget == (step.waitTarget == 1));
            std::string effectsStatus;
            std::string effectsJson;
            bool effectsOk = true;
            if (!step.waitEffects.empty()) {
                PatchActiveCamera();
                effectsOk = EvaluateEffectConditions(step.waitEffects, effectsStatus, effectsJson);
                // Once a second while the step waits: what is on the screen.
                if (!effectsOk && g_TotalFrames % 60 == 0) {
                    WriteLogLine("\"event\":\"effects_waiting\",\"step\":" + std::to_string(step.order) +
                                 ",\"status\":\"" + JsonEscape(effectsStatus) + "\",\"frame\":" +
                                 std::to_string(g_TotalFrames));
                }
            }
            const bool reached = animationOk && shipOk && hudOk && targetOk && npcOk && effectsOk;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            {
                std::string status;
                char part[96];
                if (step.waitNoAnimation) {
                    status += animationOk ? "no animation" : "animation playing";
                }
                if (step.waitHudPickFree) {
                    status += std::string(status.empty() ? "" : ", ") + (hudOk ? "HUD clicks taken" : "HUD clicks blocked");
                }
                if (step.speedAbove >= 0.0 || step.speedBelow >= 0.0) {
                    std::snprintf(part, sizeof(part), "speed %.0f m/s", g_SpeedKnown ? speed : 0.0);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.hasNear && distance >= 0.0) {
                    std::snprintf(part, sizeof(part), "%.0f m from the point", distance);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.moved >= 0.0) {
                    std::snprintf(part, sizeof(part), "flown %.0f of %.0f m", moved < 0.0 ? 0.0 : moved, step.moved);
                    status += std::string(status.empty() ? "" : ", ") + part;
                }
                if (step.waitTarget >= 0) {
                    status += std::string(status.empty() ? "" : ", ") + (!targetKnown ? "target unknown" : hasTarget ? "target set" : "no target");
                }
                if (step.waitNpcUnmuted) {
                    status += std::string(status.empty() ? "" : ", ") + (npcOk ? "NPC comm unmuted" : "NPC comm muted");
                }
                if (!effectsStatus.empty()) {
                    status += std::string(status.empty() ? "" : ", ") + effectsStatus;
                }
                g_OverlayWaitStateText = status;
            }
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            char msg[512];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"waited_s\":%.3f,\"speed\":%.1f,\"distance\":%.0f,\"moved\":%.0f,"
                          "\"letterboxed\":%d,\"camera_moving\":%s,\"fading\":%s,\"ship\":%s,\"hud_pick\":\"%s\",\"target\":\"%s\","
                          "\"npc_comm\":\"%s\",\"frame\":%d",
                          reached ? "wait_state_done" : step.timeoutContinues ? "wait_state_elapsed" : "wait_state_timeout",
                          step.order, waitedSec, speed, distance,
                          moved, g_Animation.letterboxed, g_Animation.cameraMoving ? "true" : "false",
                          g_Animation.fading ? "true" : "false",
                          haveShip ? "true" : "false",
                          g_HudPick == HudPick::Free ? "free" : g_HudPick == HudPick::Blocked ? "blocked" : "unknown",
                          !targetKnown ? "-" : hasTarget ? "set" : "none",
                          !npcKnown ? "-" : npcMuted ? "muted" : "unmuted", g_TotalFrames);
            WriteLogLine(msg);
            if (!step.waitEffects.empty()) {
                WriteLogLine("\"event\":\"effects_in_view\",\"step\":" + std::to_string(step.order) + ",\"held\":" +
                             (effectsOk ? "true" : "false") + ",\"counts\":{" + effectsJson + "},\"frame\":" +
                             std::to_string(g_TotalFrames));
            }
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_state_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_control: until the selected control is there (state = present: in the registry,
        // active and visible with every ancestor visible) or not (absent), the registry read
        // every frame. Without registry access lookups as mouse_click's (without the press)
        // decide, one after the other. After the time limit the step goes back to step
        // retry_from, at most `retries` times; then wait_control_timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitControl) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_Lookup = ControlLookup();
                ResolveGameCursor();
                ResolveWin3DAccess();
                g_StepSubPhase = g_Win3D.registryOk ? 20 : 0;
                if (!g_Win3D.registryOk) {
                    StartLookupAttempt(step, true);
                }
            }
            bool present = false;
            if (g_StepSubPhase == 20) {
                RegistryControl rc;
                present = FindRegistryControl(step, false, rc) == RegistryFind::Found;
                ++g_Lookup.attempt;
            } else if (g_StepSubPhase == 11) {
                if (g_StepFrames >= kLookupRetryFrames) {
                    StartLookupAttempt(step, false);
                }
                return;
            } else if (g_StepSubPhase == 12) {
                present = false;
            } else if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = ConfirmControlLookup(step);
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                present = true;
            } else {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                present = found == LookupResult::Point;
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const bool done = present != step.expectAbsent;
            if (!done && waitedSec < ControlTimeout(step)) {
                // The registry is read again on the next frame; a lookup follows after a pause.
                if (g_StepSubPhase != 20) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                }
                return;
            }
            // A miss that goes back to retry_from is logged as wait_control_missed.
            const bool retrying =
                !done && step.retryFrom >= 0 && g_StepRetryCounts[step.order] < step.retries;
            if (retrying) {
                ++g_StepRetryCounts[step.order];
            }
            char msg[480];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"state\":\"%s\",\"control\":\"%s\",\"control_parent\":\"%s\","
                          "\"waited_s\":%.3f,\"lookups\":%d,\"retries\":%d,\"frame\":%d",
                          done ? "wait_control_done" : (retrying ? "wait_control_missed" : "wait_control_timeout"),
                          step.order, step.expectAbsent ? "absent" : "present",
                          JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(), waitedSec,
                          g_Lookup.attempt, g_StepRetryCounts[step.order], g_TotalFrames);
            WriteLogLine(msg);
            if (retrying) {
                for (size_t i = 0; i < g_Config.steps.size(); ++i) {
                    if (g_Config.steps[i].order == step.retryFrom) {
                        g_StepIndex = i;
                    }
                }
                BeginCurrentStep();
                continue;
            }
            if (!done && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_control_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // dump_controls: the registry's shown objects; without registry access a sweep.
        if (step.action == StepAction::DumpControls) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                ResolveGameCursor();
                ResolveWin3DAccess();
                std::vector<RegistryControl> controls;
                if (CollectRegistryControls(controls)) {
                    DumpRegistryControls(step, controls);
                    ++g_StepIndex;
                    BeginCurrentStep();
                    continue;
                }
                StartHoverSweep(step);
            }
            if (!AdvanceHoverSweep()) {
                return;
            }
            DumpSweptControls(step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Quit) {
            RequestCleanQuit("scenario_complete");
            ++g_StepIndex;
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// IRenderPipeline, IRPDraw, and IRPVertexBuffer vtable hooks
// ---------------------------------------------------------------------------

void InstallSubInterfaceVtableHooks(void* pipelineInstance);

Genresult __stdcall HookCreateBuffers(void* self, HWND hwnd, const RenderModeBlob* mode,
                                      RenderModeBlob* outMode) {
    g_PipelineSelf = self;
    if (hwnd) {
        g_Hwnd = hwnd;
    }
    const RenderModeBlob* preMode = mode ? mode : outMode;
    if (preMode && preMode->width > 0 && preMode->height > 0) {
        g_ClientWidth = preMode->width;
        g_ClientHeight = preMode->height;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = g_ClientWidth / 2;
    g_VirtMouseY = g_ClientHeight / 2;
    LeaveCriticalSection(&g_InputLock);

    InstallVirtualInputHooks();
    EnsureWindowSubclassAndFocus(false);
    EnsureWatchdogStarted();

    const Genresult gr = g_OrigCreateBuffers(self, hwnd, mode, outMode);
    if (gr >= 0) {
        InstallSubInterfaceVtableHooks(self);
    }
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_EverSetWorld = false;
    g_EverSetView = false;
    g_EverSetProjection = false;
    g_DissectTexCache.clear();

    const RenderModeBlob* active = outMode ? outMode : mode;
    if (active && active->width > 0 && active->height > 0) {
        g_ClientWidth = active->width;
        g_ClientHeight = active->height;
        EnterCriticalSection(&g_InputLock);
        g_VirtMouseX = g_ClientWidth / 2;
        g_VirtMouseY = g_ClientHeight / 2;
        LeaveCriticalSection(&g_InputLock);
    }

    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"create_buffers\",\"gr\":%ld,\"width\":%d,\"height\":%d,\"bpp\":%d,\"fullscreen\":%d",
                  gr, active ? active->width : 0, active ? active->height : 0,
                  active ? active->colorBpp : 0, active ? static_cast<int>(active->fullscreen) : 0);
    WriteLogLine(msg);
    return gr;
}

Genresult __stdcall HookDestroyGpuResources(void* self) {
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_DissectTexCache.clear();
    return g_OrigDestroyGpuResources(self);
}

Genresult __stdcall HookClearBuffers(void* self, unsigned long flags, const void* rects) {
    const Genresult gr = g_OrigClearBuffers(self, flags, rects);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }

    DissectEventRecord ev;
    ev.afterDraw = static_cast<int>(g_DissectDraws.size());
    ev.type = "clear";
    std::string fstr;
    if (flags & 1ul) fstr += "TARGET";
    if (flags & 2ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "ZBUFFER";
    }
    if (flags & 4ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "STENCIL";
    }
    ev.flagsStr = fstr.empty() ? "NONE" : fstr;

    int rawColor = 0;
    int rawZBits = 0x3F800000;
    if (g_OrigGetPipelineState) {
        g_OrigGetPipelineState(self, 8, &rawColor);
        g_OrigGetPipelineState(self, 9, &rawZBits);
    }
    const unsigned int uc = static_cast<unsigned int>(rawColor);
    char cbuf[16];
    std::snprintf(cbuf, sizeof(cbuf), "#%02x%02x%02x", (uc >> 16) & 0xFFu, (uc >> 8) & 0xFFu,
                  uc & 0xFFu);
    ev.colorHex = cbuf;
    std::memcpy(&ev.z, &rawZBits, sizeof(float));
    CaptureFilteredStack(ev.stackAddrs);
    g_DissectEvents.push_back(std::move(ev));

    if ((flags & 1ul) != 0 && g_DissectCurRenderTarget == nullptr) {
        uint32_t w = 0, h = 0, pfId = 0;
        std::vector<uint8_t> clearedBgra;
        if (LockBackBufferToBgra(self, w, h, pfId, clearedBgra) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            g_DissectPrevBgra.swap(clearedBgra);
        }
    }
    return gr;
}

Genresult __stdcall HookSetViewportRect(void* self, int x, int y, int w, int h) {
    const Genresult gr = g_OrigSetViewportRect(self, x, y, w, h);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetDepthRange(void* self, float minZ, float maxZ) {
    const Genresult gr = g_OrigSetDepthRange(self, minZ, maxZ);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetWorld(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    return g_OrigSetWorld(self, m12);
}

Genresult __stdcall HookSetView(void* self, const RpTransform12* m12) {
    g_EverSetView = true;
    return g_OrigSetView(self, m12);
}

Genresult __stdcall HookSetModelview(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetModelview(self, m12);
}

Genresult __stdcall HookSetProjection(void* self, const float* m16) {
    g_EverSetProjection = true;
    return g_OrigSetProjection(self, m16);
}

Genresult __stdcall HookSetLookat(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                  float atY, float atZ, float upX, float upY, float upZ) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetLookat(self, eyeX, eyeY, eyeZ, atX, atY, atZ, upX, upY, upZ);
}

Genresult __stdcall HookSetOrtho(void* self, float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane) {
    g_EverSetProjection = true;
    return g_OrigSetOrtho(self, left, right, bottom, top, nearPlane, farPlane);
}

Genresult __stdcall HookSetPerspective(void* self, float fovDeg, float aspect, float nearPlane,
                                       float farPlane) {
    g_EverSetProjection = true;
    if (g_InScene) {
        g_DrewPerspectiveThisFrame = true;
    }
    return g_OrigSetPerspective(self, fovDeg, aspect, nearPlane, farPlane);
}

Genresult __stdcall HookDestroyTexture(void* self, void* handle) {
    if (handle) {
        g_DissectTexCache.erase(handle);
        if (g_DissectActive) {
            for (int s = 0; s < 8; ++s) {
                if (g_DissectCurState.boundTextures[s] == handle) {
                    g_DissectCurState.boundTextures[s] = nullptr;
                }
            }
        }
    }
    return g_OrigDestroyTexture(self, handle);
}

Genresult __stdcall HookSetRenderTarget(void* self, void* handle, void* unusedA, void* unusedB) {
    const Genresult gr = g_OrigSetRenderTarget(self, handle, unusedA, unusedB);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    if (handle != g_DissectCurRenderTarget) {
        g_DissectCurRenderTarget = handle;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "render_target";
        if (handle == nullptr) {
            ev.renderTargetStr = "back_buffer";
        } else {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "0x%08x",
                          static_cast<unsigned int>(reinterpret_cast<uintptr_t>(handle)));
            ev.renderTargetStr = buf;
        }
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookBeginScene(void* self) {
    g_PipelineSelf = self;
    const Genresult gr = g_OrigBeginScene(self);
    if (gr >= 0) {
        g_InScene = true;
        g_DrewPerspectiveThisFrame = false;
        if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
            g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
        }
        if (g_DissectArmed && !g_DissectActive && !g_DissectCompletedThisStep) {
            ResetDissectFrameState();
            g_DissectFrameIndex = g_TotalFrames + 1;
            g_DissectCurRenderTarget = nullptr;
            g_DissectCurViewport = ReadViewportFromPipeline(self);
            RefreshDissectTransforms(self);
            ReadShadowFromPipeline(self, g_DissectBeginState);
            g_DissectCurState = g_DissectBeginState;
            uint32_t w = 0, h = 0, pfId = 0;
            Genresult lgr = 0;
            if (LockBackBufferToBgra(self, w, h, pfId, g_DissectPrevBgra, &lgr)) {
                g_DissectWidth = w;
                g_DissectHeight = h;
                g_DissectPfId = pfId;
                g_DissectActive = true;
            } else {
                char msg[160];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"frame_dissect_begin_lock_error\",\"gr\":%ld", lgr);
                WriteLogLine(msg);
            }
        }
    }
    return gr;
}

Genresult __stdcall HookEndScene(void* self) {
    g_InScene = false;
    return g_OrigEndScene(self);
}

Genresult __stdcall HookResetRenderStates(void* self) {
    const Genresult gr = g_OrigResetRenderStates(self);
    if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
        g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
    }
    if (g_DissectActive && gr >= 0) {
        DissectStateShadow refreshed;
        ReadShadowFromPipeline(self, refreshed);
        for (const auto& kv : refreshed.renderStates) {
            g_DissectCurState.renderStates[kv.first] = kv.second;
        }
        for (int s = 0; s < 8; ++s) {
            g_DissectCurState.boundTextures[s] = refreshed.boundTextures[s];
            for (int t = 0; t < 32; ++t) {
                if (refreshed.tssValid[s][t]) {
                    g_DissectCurState.tssValid[s][t] = true;
                    g_DissectCurState.tssValues[s][t] = refreshed.tssValues[s][t];
                }
            }
        }
    }
    return gr;
}

Genresult __stdcall HookSetRenderState(void* self, unsigned int state, int value) {
    if (state == kD3dRsFillMode && g_CurrentFillMode == kD3dFillWireframe) {
        value = kD3dFillWireframe;
    }
    const Genresult gr = g_OrigSetRenderState(self, state, value);
    if (g_DissectActive && gr >= 0) {
        g_DissectCurState.renderStates[state] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageState(void* self, int stage, int type, int value) {
    const Genresult gr = g_OrigSetTextureStageState(self, stage, type, value);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8 && type >= 0 && type < 32) {
        g_DissectCurState.tssValid[stage][type] = true;
        g_DissectCurState.tssValues[stage][type] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageTexture(void* self, int stage, void* handle) {
    const Genresult gr = g_OrigSetTextureStageTexture(self, stage, handle);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8) {
        int texEnabled = 1;
        if (g_OrigGetPipelineState) {
            g_OrigGetPipelineState(self, 0, &texEnabled);
        }
        if (texEnabled != 0) {
            g_DissectCurState.boundTextures[stage] = handle;
        }
    }
    return gr;
}

// Light count: the light handles that SetLightEnable turned on (DestroyLight drops one), sampled
// at every draw call: the most at one draw since the last `light_count` line and since the last
// screenshot ({lights} in annotations).
using FnSetLightEnable = Genresult(__stdcall*)(void* self, void* handle, int enable);
using FnDestroyLight = Genresult(__stdcall*)(void* self, void* handle);
constexpr size_t kSlotDestroyLight = 39;
constexpr size_t kSlotSetLightEnable = 41;
FnSetLightEnable g_OrigSetLightEnable = nullptr;
FnDestroyLight g_OrigDestroyLight = nullptr;
std::vector<void*> g_LightsOn;
int g_LightsMaxSinceLine = 0;
int g_LightsMaxSinceCapture = 0;
int g_LightDraws = 0;

void NoteLightsAtDraw() {
    const int on = static_cast<int>(g_LightsOn.size());
    ++g_LightDraws;
    g_LightsMaxSinceLine = (std::max)(g_LightsMaxSinceLine, on);
    g_LightsMaxSinceCapture = (std::max)(g_LightsMaxSinceCapture, on);
}

Genresult __stdcall HookSetLightEnable(void* self, void* handle, int enable) {
    const auto it = std::find(g_LightsOn.begin(), g_LightsOn.end(), handle);
    if (enable != 0 && it == g_LightsOn.end()) {
        g_LightsOn.push_back(handle);
    } else if (enable == 0 && it != g_LightsOn.end()) {
        g_LightsOn.erase(it);
    }
    return g_OrigSetLightEnable(self, handle, enable);
}

Genresult __stdcall HookDestroyLight(void* self, void* handle) {
    const auto it = std::find(g_LightsOn.begin(), g_LightsOn.end(), handle);
    if (it != g_LightsOn.end()) {
        g_LightsOn.erase(it);
    }
    return g_OrigDestroyLight(self, handle);
}

Genresult __stdcall HookDrawPrimitive(void* self, unsigned long prim, unsigned int fvf,
                                      const void* verts, unsigned int count, void* unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawPrimitive(self, prim, fvf, verts, count, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitive", prim, fvf, true, true, count, false, 0,
                              primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveUp(void* self, unsigned long prim, unsigned int fvf,
                                               const void* verts, unsigned int vertCount,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    NoteLightsAtDraw();
    const Genresult gr =
        g_OrigDrawIndexedPrimitiveUp(self, prim, fvf, verts, vertCount, indices, indexCount, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveUp", prim, fvf, true, true, vertCount,
                              true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawPrimitiveVB(void* self, unsigned long prim, void* vb,
                                        unsigned int startVertex, unsigned int count,
                                        void* unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawPrimitiveVB(self, prim, vb, startVertex, count, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, count, false, 0, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveVB(void* self, unsigned long prim, void* vb,
                                               unsigned int baseVertex, unsigned int numVerts,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawIndexedPrimitiveVB(self, prim, vb, baseVertex, numVerts,
                                                      indices, indexCount, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVerts, true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookSetWorldN(void* self, int worldIndex, const RpTransform12* m12) {
    return g_OrigSetWorldN(self, worldIndex, m12);
}

Genresult __stdcall HookRpDraw_DrawIndexedPrimitive(void* rpDrawSelf, unsigned long prim,
                                                    unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count) {
    const Genresult gr =
        g_OrigRpDraw_DrawIndexedPrimitive(rpDrawSelf, prim, minIndex, numVertices, startIndex, count);
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            void* pipeline = g_PipelineSelf;
            if (g_RpDrawOffset != 0) {
                pipeline = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(rpDrawSelf) -
                                                 static_cast<uintptr_t>(g_RpDrawOffset));
            }
            RecordDissectDraw(pipeline, "DrawIndexedPrimitive", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVertices, true, count, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookRpVb_CreateVB(void* vbSelf, unsigned int fvf, unsigned int count,
                                      unsigned int** out, unsigned int flags) {
    const Genresult gr = g_OrigRpVb_CreateVB(vbSelf, fvf, count, out, flags);
    if (gr >= 0 && (flags & 1u) != 0 && out && *out) {
        g_SelectedVb = *out;
        g_SelectedVbFvf = fvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_DestroyVB(void* vbSelf, void** handle) {
    void* old = handle ? *handle : nullptr;
    const Genresult gr = g_OrigRpVb_DestroyVB(vbSelf, handle);
    if (old && old == g_SelectedVb) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    }
    return gr;
}

Genresult __stdcall HookRpVb_CopyVertices(void* vbSelf, void* handle, unsigned int* outOffset,
                                          const void* srcData, unsigned int startVertex,
                                          unsigned int count) {
    const Genresult gr =
        g_OrigRpVb_CopyVertices(vbSelf, handle, outOffset, srcData, startVertex, count);
    if (gr >= 0 && handle == reinterpret_cast<void*>(static_cast<intptr_t>(-1)) && srcData) {
        // RpVertexSrcDesc::SrcFvf is at +0x68 (src/include/Render/IRenderPipeline.h).
        const unsigned int srcFvf =
            *reinterpret_cast<const unsigned int*>(static_cast<const uint8_t*>(srcData) + 0x68);
        g_SelectedVb = handle;
        g_SelectedVbFvf = srcFvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_SelectVB(void* vbSelf, void* handle) {
    const Genresult gr = g_OrigRpVb_SelectVB(vbSelf, handle);
    if (handle == nullptr) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    } else if (gr >= 0 && handle != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = handle;
        unsigned int fvf = 0;
        if (g_OrigRpVb_GetVBInfo && g_OrigRpVb_GetVBInfo(vbSelf, handle, &fvf, nullptr) >= 0) {
            g_SelectedVbFvf = fvf;
        }
    }
    return gr;
}

// ---------------------------------------------------------------------------
// Scene tools: cameras, markers, annotations, population spheres, objective zones
// ---------------------------------------------------------------------------
//
// Steps `camera`, `marker`, `annotate` and `pop_sphere` (StepAction::Scene) set state that the
// frames use:
// - A camera override: the active space camera's DrawScene (CGameCamera vtable slot 30, checked
//   against the DrawScene symbols of freelancer.pdb) is patched per camera class. While an
//   override is set, the hook writes the camera's WorldXform (rotation, then position) and marks
//   its view dirty before the original draws the scene; the HUD drawn after the scene uses the
//   same camera, and the probe puts the game's transform back after SwapBuffers, before the
//   camera's next Update. Modes: overview (from above, north up), free (position and target),
//   orbit (around an object, optionally turning), follow (behind an object along its heading).
// - Markers and annotations: drawn into captures only (screenshot `annotate`, video_start
//   `annotate`), never on the game's screen. World points are projected with the camera the
//   frame was drawn with: p = R^T (world - position), screen = (ScreenCenterX + XScale p.x / -p.z,
//   ScreenCenterY + YScale p.y / -p.z).
// - Objects come from Server.dll (pub::System::ScanObjects, pub::SpaceObj::GetLocation,
//   pub::SpaceObj::GetHardpoint), names from the nickname lines of DATA\UNIVERSE hashed with
//   Common.dll's CreateID. Single player only: a multiplayer client reaches its own ship.
// - pop_sphere calls Content.dll's SpacePopAddExclusionSphere / SpacePopRemoveExclusionSphere
//   (found in Content.pdb, with or without the systemID parameter of the build); the marker
//   `pop_spheres` reads g_SpacePopExclusionSpheres.
// - rm_objective_zone: Content.dll's import of pub::Zone::GetSystem is hooked; a call from the
//   last call site inside CRandomMissionLoader::PickObjectiveZone (Content.pdb) is the picked
//   zone of a random mission offer, the calls from its other site are the candidates.

constexpr size_t kCameraDrawSceneSlot = 30;  // CGameCamera::DrawScene (vtable offset 0x78)

struct SceneAccess {
    bool resolved = false;
    bool ok = false;
    const uint8_t* spaceApp = nullptr;  // &g_SpaceApp
    long activeCamera = -1;             // CSpaceApp::m_ActiveCamera
    long worldXform = -1;               // CSpaceCamera members
    long viewDirty = -1;
    long centerX = -1;
    long centerY = -1;
    long xScale = -1;
    long yScale = -1;
    long halfFovX = -1;
    std::vector<uintptr_t> drawSceneFns;
};

SceneAccess g_SceneAccess;

BOOL CALLBACK CollectDrawSceneSymbols(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* out = static_cast<std::vector<uintptr_t>*>(context);
    const size_t len = std::strlen(sym->Name);
    const char suffix[] = "::DrawScene";
    if (len >= sizeof(suffix) - 1 && std::strcmp(sym->Name + len - (sizeof(suffix) - 1), suffix) == 0) {
        out->push_back(static_cast<uintptr_t>(sym->Address));
    }
    return TRUE;
}

void ResolveSceneAccess() {
    SceneAccess& a = g_SceneAccess;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F6F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch app = {"g_SpaceApp", 0};
            SymEnumSymbols(symHandle, base, "*g_SpaceApp", FindPdbGlobal, &app);
            if (app.address != 0) {
                a.spaceApp = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(app.address));
                a.activeCamera = PdbMemberOffset(symHandle, base, app.typeIndex, L"m_ActiveCamera", 0);
            }
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CSpaceCamera", sym)) {
                const ULONG type = sym->TypeIndex;
                a.worldXform = PdbMemberOffset(symHandle, base, type, L"WorldXform", 0);
                a.viewDirty = PdbMemberOffset(symHandle, base, type, L"ViewDirty", 0);
                a.centerX = PdbMemberOffset(symHandle, base, type, L"ScreenCenterX", 0);
                a.centerY = PdbMemberOffset(symHandle, base, type, L"ScreenCenterY", 0);
                a.xScale = PdbMemberOffset(symHandle, base, type, L"XScale", 0);
                a.yScale = PdbMemberOffset(symHandle, base, type, L"YScale", 0);
                a.halfFovX = PdbMemberOffset(symHandle, base, type, L"HalfFovXDeg", 0);
            }
            SymEnumSymbols(symHandle, base, "*DrawScene", CollectDrawSceneSymbols, &a.drawSceneFns);
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    a.ok = a.spaceApp != nullptr && a.activeCamera >= 0 && a.worldXform >= 0 && a.viewDirty >= 0 &&
           a.centerX >= 0 && a.centerY >= 0 && a.xScale >= 0 && a.yScale >= 0 && a.halfFovX >= 0 &&
           !a.drawSceneFns.empty();
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_access\",\"source\":\"pdb\",\"ok\":%s,\"draw_scene_fns\":%u",
                  a.ok ? "true" : "false", static_cast<unsigned>(a.drawSceneFns.size()));
    WriteLogLine(msg);
}

// ---- Points, objects, names ----

using FnCreateId = unsigned int(__cdecl*)(const char* name);
using FnGetHardpoint = int(__cdecl*)(const unsigned int& obj, const char* name, float* position, float* orientation);

FnCreateId SceneCreateId() {
    static FnCreateId fn = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        HMODULE common = GetModuleHandleA("common.dll");
        if (common != nullptr) {
            fn = reinterpret_cast<FnCreateId>(GetProcAddress(common, "CreateID"));
            if (fn == nullptr) {
                fn = reinterpret_cast<FnCreateId>(GetProcAddress(common, "?CreateID@@YAIPBD@Z"));
            }
        }
    }
    return fn;
}

// Nickname of a hashed id: every `nickname = ` line of the ini files under DATA\UNIVERSE, read
// once.
std::unordered_map<unsigned int, std::string> g_SceneNicknames;
bool g_SceneNicknamesLoaded = false;

// The string values of every `nickname` entry of a BINI file: "BINI", version, offset of the
// string table; then sections (name offset u16, entry count u16), entries (name offset u16,
// value count u8) and values (type u8: 1 int, 2 float, 3 string offset; 4 bytes).
void ReadBiniNicknames(const std::vector<char>& data, std::vector<std::string>& out) {
    const size_t size = data.size();
    const auto u16 = [&](size_t at) { return static_cast<unsigned>(static_cast<uint8_t>(data[at])) |
                                             (static_cast<unsigned>(static_cast<uint8_t>(data[at + 1])) << 8); };
    uint32_t strings = 0;
    std::memcpy(&strings, data.data() + 8, 4);
    if (strings > size) {
        return;
    }
    const auto text = [&](size_t offset) -> std::string {
        const size_t at = strings + offset;
        if (at >= size) return std::string();
        const char* begin = data.data() + at;
        return std::string(begin, strnlen(begin, size - at));
    };
    size_t at = 12;
    while (at + 4 <= strings) {
        const unsigned entries = u16(at + 2);
        at += 4;
        for (unsigned e = 0; e < entries && at + 3 <= strings; ++e) {
            const std::string name = text(u16(at));
            const unsigned values = static_cast<uint8_t>(data[at + 2]);
            at += 3;
            for (unsigned v = 0; v < values && at + 5 <= strings; ++v) {
                uint32_t value = 0;
                std::memcpy(&value, data.data() + at + 1, 4);
                if (v == 0 && data[at] == 3 && _stricmp(name.c_str(), "nickname") == 0) {
                    out.push_back(text(value));
                }
                at += 5;
            }
        }
    }
}

void LoadNicknamesFrom(const std::string& dir, FnCreateId createId, int depth) {
    WIN32_FIND_DATAA fd = {};
    HANDLE find = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::string name = fd.cFileName;
        if (name == "." || name == "..") {
            continue;
        }
        const std::string full = dir + "\\" + name;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if (depth < 4) {
                LoadNicknamesFrom(full, createId, depth + 1);
            }
            continue;
        }
        if (ToLower(name).size() < 4 || ToLower(name).substr(name.size() - 4) != ".ini") {
            continue;
        }
        FILE* f = std::fopen(full.c_str(), "rb");
        if (f == nullptr) {
            continue;
        }
        std::vector<char> data;
        char chunk[65536];
        size_t got = 0;
        while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
            data.insert(data.end(), chunk, chunk + got);
        }
        std::fclose(f);
        std::vector<std::string> nicknames;
        if (data.size() >= 12 && std::memcmp(data.data(), "BINI", 4) == 0) {
            ReadBiniNicknames(data, nicknames);
        } else {
            data.push_back('\0');
            const char* at = data.data();
            while (*at != '\0') {
                const char* end = std::strchr(at, '\n');
                const std::string text = Trim(StripInlineComment(std::string(at, end == nullptr ? std::strlen(at) : end - at)));
                at = end == nullptr ? at + std::strlen(at) : end + 1;
                const size_t eq = text.find('=');
                if (eq != std::string::npos && ToLower(Trim(text.substr(0, eq))) == "nickname") {
                    nicknames.push_back(Trim(text.substr(eq + 1)));
                }
            }
        }
        for (const std::string& nick : nicknames) {
            if (!nick.empty()) {
                g_SceneNicknames.emplace(createId(nick.c_str()), nick);
            }
        }
    } while (FindNextFileA(find, &fd));
    FindClose(find);
}

std::string NicknameForId(unsigned int id) {
    if (!g_SceneNicknamesLoaded) {
        g_SceneNicknamesLoaded = true;
        const FnCreateId createId = SceneCreateId();
        if (createId != nullptr) {
            LoadNicknamesFrom(GetExeDir() + "\\..\\DATA\\UNIVERSE", createId, 0);
        }
        char msg[120];
        std::snprintf(msg, sizeof(msg), "\"event\":\"scene_nicknames\",\"create_id\":%s,\"count\":%u",
                      createId != nullptr ? "true" : "false", static_cast<unsigned>(g_SceneNicknames.size()));
        WriteLogLine(msg);
    }
    const auto it = g_SceneNicknames.find(id);
    return it == g_SceneNicknames.end() ? std::string() : it->second;
}

// ---- Objects of Common.dll (a multiplayer client's own objects; the server's ships) ----
//
// CObject::FindFirst and FindNext (Common.dll exports) walk the list of one object class. The
// fields read are fixed by the layout asserts of src/include/Common/Object.h and Simple.h: the
// orientation at +0x08, the position at +0x2c, the id at +0xb0 and the type bits at +0xe0. The
// owner of a gun round or missile comes from CProjectile::GetOwner. In a multiplayer client
// these are the objects the client draws; in the server's process the server's objects.
struct CommonObjectEntry {
    unsigned int id;
    unsigned int objectClass;
    unsigned int typeBits;
    unsigned int owner;
    float pos[3];
    float rot[9];
};
using FnObjectFindFirst = void*(__cdecl*)(int objectClass);
using FnObjectFindNext = void*(__cdecl*)();
using FnProjectileGetOwner = const unsigned int*(__fastcall*)(const void* self, void* edx);
struct CommonObjectAccess {
    bool resolved = false;
    FnObjectFindFirst findFirst = nullptr;
    FnObjectFindNext findNext = nullptr;
    FnProjectileGetOwner getOwner = nullptr;
};
CommonObjectAccess g_CommonObjects;
constexpr unsigned int kClassShip = 0x503;
constexpr unsigned int kClassSolar = 0x303;
constexpr unsigned int kClassLoot = 0x803;
constexpr unsigned int kClassGuided = 0xa7;
constexpr unsigned int kClassBeam = 0x67;

bool IsMultiplayerClient() {
    return g_ProbeRole == "client";
}

void ResolveCommonObjectAccess() {
    CommonObjectAccess& a = g_CommonObjects;
    if (a.resolved) {
        return;
    }
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    a.resolved = true;
    a.findFirst = reinterpret_cast<FnObjectFindFirst>(GetProcAddress(common, "?FindFirst@CObject@@SAPAU1@W4Class@1@@Z"));
    a.findNext = reinterpret_cast<FnObjectFindNext>(GetProcAddress(common, "?FindNext@CObject@@SAPAU1@XZ"));
    a.getOwner = reinterpret_cast<FnProjectileGetOwner>(GetProcAddress(common, "?GetOwner@CProjectile@@QBEABIXZ"));
    WriteLogLine(std::string("\"event\":\"common_objects_access\",\"find_first\":") +
                 (a.findFirst != nullptr ? "true" : "false") + ",\"find_next\":" +
                 (a.findNext != nullptr ? "true" : "false") + ",\"get_owner\":" +
                 (a.getOwner != nullptr ? "true" : "false") + ",\"role\":\"" + g_ProbeRole + "\"");
}

int ListCommonObjectsGuarded(unsigned int objectClass, const uint8_t** out, int max) {
    const CommonObjectAccess& a = g_CommonObjects;
    int count = 0;
    __try {
        for (void* object = a.findFirst(static_cast<int>(objectClass)); object != nullptr && count < max;
             object = a.findNext()) {
            out[count++] = static_cast<const uint8_t*>(object);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return count;
}

bool ReadCommonObjectGuarded(const uint8_t* object, unsigned int objectClass, CommonObjectEntry& e) {
    __try {
        e.objectClass = objectClass;
        std::memcpy(e.rot, object + 0x08, sizeof(e.rot));
        std::memcpy(e.pos, object + 0x2c, sizeof(e.pos));
        e.id = *reinterpret_cast<const unsigned int*>(object + 0xb0);
        e.typeBits = *reinterpret_cast<const unsigned int*>(object + 0xe0);
        e.owner = 0;
        if ((objectClass == kClassBeam || objectClass == kClassGuided) && g_CommonObjects.getOwner != nullptr) {
            const unsigned int* owner = g_CommonObjects.getOwner(object, nullptr);
            e.owner = owner != nullptr ? *owner : 0;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CollectCommonObjects(unsigned int objectClass, std::vector<CommonObjectEntry>& out) {
    ResolveCommonObjectAccess();
    if (g_CommonObjects.findFirst == nullptr || g_CommonObjects.findNext == nullptr) {
        return;
    }
    static const uint8_t* s_Objects[8192];
    const int count = ListCommonObjectsGuarded(objectClass, s_Objects, 8192);
    for (int i = 0; i < count; ++i) {
        CommonObjectEntry e = {};
        if (ReadCommonObjectGuarded(s_Objects[i], objectClass, e)) {
            out.push_back(e);
        }
    }
}

// A multiplayer client's ships, solars, loot, missiles and gun rounds, read once per frame.
const std::vector<CommonObjectEntry>& ClientObjects() {
    static std::vector<CommonObjectEntry> s_Objects;
    static int s_Frame = -1;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Objects.clear();
        for (unsigned int objectClass : {kClassShip, kClassSolar, kClassLoot, kClassGuided, kClassBeam}) {
            CollectCommonObjects(objectClass, s_Objects);
        }
    }
    return s_Objects;
}

// The gun rounds and missiles of this process (any role), read once per frame.
const std::vector<CommonObjectEntry>& SceneRounds() {
    static std::vector<CommonObjectEntry> s_Rounds;
    static int s_Frame = -1;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Rounds.clear();
        CollectCommonObjects(kClassBeam, s_Rounds);
        CollectCommonObjects(kClassGuided, s_Rounds);
    }
    return s_Rounds;
}

const CommonObjectEntry* FindClientObject(unsigned int id) {
    if (id == 0) {
        return nullptr;
    }
    for (const CommonObjectEntry& e : ClientObjects()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

bool ObjectMotionGuarded(unsigned int id, float vel[3], float angular[3]) {
    __try {
        return g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(id, vel, angular) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// server_objects (a multiplayer client): the newest block of the server's ships, read once per
// frame (in the frame's SwapBuffers before the scenario's captures), and the wall clock of the
// read.
double g_ServerObjectsReadWallMs = 0.0;

const SharedServerObjects* ServerObjectsNow() {
    static SharedServerObjects s_Copy;
    static int s_Frame = -1;
    static bool s_Valid = false;
    if (s_Frame != g_TotalFrames) {
        s_Frame = g_TotalFrames;
        s_Valid = ReadSharedServerObjects(s_Copy);
        g_ServerObjectsReadWallMs = WallClockMs();
    }
    return s_Valid ? &s_Copy : nullptr;
}

// The server's position of a ship (id 0: the server's first player's ship), carried forward along
// the ship's velocity from the server's tick to the moment of the frame's read; `ageMs` is the
// time carried (at most 250 ms).
bool ServerShipPosition(unsigned int id, float pos[3], double* ageMs = nullptr) {
    const SharedServerObjects* s = ServerObjectsNow();
    if (s == nullptr) {
        return false;
    }
    if (id == 0) {
        id = s->playerShip;
    }
    for (int i = 0; i < s->count; ++i) {
        const SharedServerObject& o = s->objects[i];
        if (o.id != id) {
            continue;
        }
        const double age = (std::max)(0.0, (std::min)(250.0, g_ServerObjectsReadWallMs - s->wallMs));
        for (int k = 0; k < 3; ++k) {
            pos[k] = o.pos[k] + o.vel[k] * static_cast<float>(age / 1000.0);
        }
        if (ageMs != nullptr) {
            *ageMs = age;
        }
        return true;
    }
    return false;
}

// server_objects = true, the server's process, every tick: every ship of the server with its
// position and velocity, and the first player's ship, into the shared block.
void ServerObjectsTick() {
    if (!g_Config.serverObjects || g_ProbeRole != "server") {
        return;
    }
    SharedServerObjects* view = OpenSharedServerObjects(true);
    if (view == nullptr) {
        return;
    }
    static std::vector<CommonObjectEntry> s_Ships;
    s_Ships.clear();
    CollectCommonObjects(kClassShip, s_Ships);
    unsigned int player = 0;
    const bool haveExports = ResolveTraceExports();
    if (haveExports && g_TraceFns.getShip(GamePlayerId(), player) != 0) {
        player = 0;
    }
    InterlockedIncrement(&view->seq);
    MemoryBarrier();
    const int count = (std::min)(static_cast<int>(s_Ships.size()), kSharedServerObjectsMax);
    for (int i = 0; i < count; ++i) {
        SharedServerObject& o = view->objects[i];
        o.id = s_Ships[i].id;
        o.typeBits = s_Ships[i].typeBits;
        std::memcpy(o.pos, s_Ships[i].pos, sizeof(o.pos));
        float angular[3] = {};
        if (!haveExports || !ObjectMotionGuarded(o.id, o.vel, angular)) {
            o.vel[0] = o.vel[1] = o.vel[2] = 0.0f;
        }
    }
    view->count = count;
    view->playerShip = player;
    view->tick = static_cast<unsigned int>(g_TotalFrames);
    view->wallMs = WallClockMs();
    MemoryBarrier();
    InterlockedIncrement(&view->seq);
    static bool s_Logged = false;
    if (!s_Logged && count > 0) {
        s_Logged = true;
        WriteLogLine("\"event\":\"server_objects\",\"ships\":" + std::to_string(count) + ",\"player\":" +
                     std::to_string(player));
    }
}

bool ObjectLocationGuarded(unsigned int id, float pos[3], float rot[9]) {
    if (IsMultiplayerClient()) {
        const CommonObjectEntry* e = FindClientObject(id);
        if (e == nullptr) {
            return false;
        }
        std::memcpy(pos, e->pos, sizeof(e->pos));
        std::memcpy(rot, e->rot, sizeof(e->rot));
        return true;
    }
    __try {
        return g_TraceFns.getLocation(id, pos, rot) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

unsigned int ScenePlayerShip() {
    if (IsMultiplayerClient()) {
        return g_ClientOwnShip;
    }
    if (!ResolveTraceExports()) {
        return 0;
    }
    unsigned int ship = 0;
    __try {
        if (g_TraceFns.getShip(GamePlayerId(), ship) != 0) {
            ship = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ship = 0;
    }
    return ship;
}

unsigned int ScenePlayerSystem() {
    if (!ResolveTraceExports()) {
        return 0;
    }
    unsigned int system = 0;
    __try {
        if (g_TraceFns.getSystem(GamePlayerId(), system) != 0) {
            system = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        system = 0;
    }
    return system;
}

unsigned int ScanObjectsGuarded(unsigned int system, unsigned int mask, unsigned int* buffer, unsigned int size) {
    unsigned int count = 0;
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    __try {
        if (g_TraceFns.scanObjects(system, buffer, size, origin, -1.0f, mask, count) != 0) {
            count = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        count = 0;
    }
    return count;
}

// The objects of the player's system whose type has a bit of mask (pub::System::ScanObjects).
std::vector<unsigned int> SceneScan(unsigned int mask) {
    std::vector<unsigned int> ids;
    if (IsMultiplayerClient()) {
        // A multiplayer client: the objects the client has.
        for (const CommonObjectEntry& e : ClientObjects()) {
            if ((e.typeBits & mask) != 0) {
                ids.push_back(e.id);
            }
        }
        return ids;
    }
    const unsigned int system = ScenePlayerSystem();
    if (system == 0 || g_TraceFns.scanObjects == nullptr) {
        return ids;
    }
    static unsigned int buffer[4096];
    const unsigned int count = ScanObjectsGuarded(system, mask, buffer, 4096);
    ids.assign(buffer, buffer + (std::min)(count, 4096u));
    return ids;
}

unsigned int SceneTypeMask(const std::string& name) {
    const std::string n = ToLower(name);
    if (n == "ship" || n == "ships") return 0x7f0000u;
    if (n == "guided" || n == "missile") return 0x1000000u;
    if (n == "loot") return 0x10000000u;
    if (n == "station" || n == "base") return 0x100u;
    if (n == "planet") return 0x3u;
    if (n == "solar") return 0x1 | 0x2 | 0x4 | 0x8 | 0x40 | 0x100 | 0x800;
    if (n == "lane") return 0x80u;
    return 0;
}

bool ParseTriple(const std::string& text, double out[3]) {
    double v[3] = {};
    char rest = 0;
    if (std::sscanf(text.c_str(), " %lf , %lf , %lf %c", &v[0], &v[1], &v[2], &rest) != 3) {
        return false;
    }
    out[0] = v[0];
    out[1] = v[1];
    out[2] = v[2];
    return true;
}

// The object id of a spec: player, ship:<id>, obj:<id>, object:<nickname>, nearest:<type>.
unsigned int SceneObjectOf(const std::string& spec) {
    const std::string s = ToLower(Trim(spec));
    if (s == "player") {
        return ScenePlayerShip();
    }
    const size_t colon = s.find(':');
    if (colon == std::string::npos) {
        return 0;
    }
    const std::string kind = s.substr(0, colon);
    const std::string value = Trim(spec.substr(colon + 1));
    if (kind == "ship" || kind == "obj") {
        return static_cast<unsigned int>(std::strtoul(value.c_str(), nullptr, 0));
    }
    if (kind == "object") {
        const FnCreateId createId = SceneCreateId();
        return createId != nullptr ? createId(value.c_str()) : 0;
    }
    if (kind == "nearest") {
        const unsigned int mask = SceneTypeMask(value);
        const unsigned int player = ScenePlayerShip();
        float origin[3] = {};
        float rot[9] = {};
        if (mask == 0 || player == 0 || !ObjectLocationGuarded(player, origin, rot)) {
            return 0;
        }
        unsigned int best = 0;
        double bestDist = 1e30;
        for (unsigned int id : SceneScan(mask)) {
            float p[3] = {};
            if (id == player || !ObjectLocationGuarded(id, p, rot)) {
                continue;
            }
            const double d = (p[0] - origin[0]) * (p[0] - origin[0]) + (p[1] - origin[1]) * (p[1] - origin[1]) +
                             (p[2] - origin[2]) * (p[2] - origin[2]);
            if (d < bestDist) {
                bestDist = d;
                best = id;
            }
        }
        return best;
    }
    return 0;
}

bool HardpointGuarded(FnGetHardpoint fn, unsigned int id, const char* name, float pos[3], float rot[9]) {
    __try {
        return fn(id, name, pos, rot) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A world point (and the object's rotation when the spec names an object): numbers "x, y, z",
// an object spec, or "<object spec>@<hardpoint>". pub::SpaceObj::GetHardpoint answers a point
// on the object; a point within 300 m of the object's origin is taken as world, any other as the
// object's local frame.
bool ScenePoint(const std::string& spec, double out[3], float* rotOut = nullptr) {
    double v[3] = {};
    if (ParseTriple(spec, v)) {
        std::memcpy(out, v, sizeof(v));
        return true;
    }
    // "<place>+local:x,y,z": the offset in the frame of the place's object (x right, y up,
    // z back).
    const size_t local = ToLower(spec).find("+local:");
    if (local != std::string::npos) {
        double offset[3] = {};
        float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (!ParseTriple(spec.substr(local + 7), offset) || !ScenePoint(spec.substr(0, local), out, rot)) {
            return false;
        }
        for (int i = 0; i < 3; ++i) {
            out[i] += rot[i * 3 + 0] * offset[0] + rot[i * 3 + 1] * offset[1] + rot[i * 3 + 2] * offset[2];
        }
        if (rotOut != nullptr) {
            std::memcpy(rotOut, rot, sizeof(rot));
        }
        return true;
    }
    // "server:player" / "server:<id>": the position the server holds (server_objects).
    const std::string lower = ToLower(Trim(spec));
    if (lower.rfind("server:", 0) == 0) {
        const std::string which = Trim(lower.substr(7));
        const unsigned int id =
            which == "player" ? 0u : static_cast<unsigned int>(std::strtoul(which.c_str(), nullptr, 0));
        float pos[3] = {};
        if (!ServerShipPosition(id, pos)) {
            return false;
        }
        out[0] = pos[0];
        out[1] = pos[1];
        out[2] = pos[2];
        return true;
    }
    std::string objectSpec = spec;
    std::string hardpoint;
    const size_t at = spec.find('@');
    if (at != std::string::npos) {
        objectSpec = spec.substr(0, at);
        hardpoint = Trim(spec.substr(at + 1));
    }
    const unsigned int id = SceneObjectOf(objectSpec);
    float pos[3] = {};
    float rot[9] = {};
    if (id == 0 || (!IsMultiplayerClient() && g_TraceFns.getLocation == nullptr) ||
        !ObjectLocationGuarded(id, pos, rot)) {
        // A multiplayer client: its own ship from the ship object.
        if (ToLower(Trim(objectSpec)) == "player" && hardpoint.empty() && ReadClientShipPosition(pos)) {
            out[0] = pos[0];
            out[1] = pos[1];
            out[2] = pos[2];
            return true;
        }
        return false;
    }
    if (rotOut != nullptr) {
        std::memcpy(rotOut, rot, sizeof(rot));
    }
    out[0] = pos[0];
    out[1] = pos[1];
    out[2] = pos[2];
    if (hardpoint.empty()) {
        return true;
    }
    static FnGetHardpoint getHardpoint = reinterpret_cast<FnGetHardpoint>(
        GetProcAddress(GetModuleHandleA("server.dll"), "?GetHardpoint@SpaceObj@pub@@YAHABIPBDPAVVector@@PAVMatrix@@@Z"));
    float hp[3] = {};
    float hpRot[9] = {};
    if (getHardpoint == nullptr || !HardpointGuarded(getHardpoint, id, hardpoint.c_str(), hp, hpRot)) {
        return false;
    }
    const double dx = hp[0] - pos[0];
    const double dy = hp[1] - pos[1];
    const double dz = hp[2] - pos[2];
    if (dx * dx + dy * dy + dz * dz < 300.0 * 300.0) {
        out[0] = hp[0];
        out[1] = hp[1];
        out[2] = hp[2];
    } else {
        for (int i = 0; i < 3; ++i) {
            out[i] = pos[i] + rot[i * 3 + 0] * hp[0] + rot[i * 3 + 1] * hp[1] + rot[i * 3 + 2] * hp[2];
        }
    }
    return true;
}

// ---- Camera override ----

struct SceneCameraSpec {
    std::string mode = "game";
    std::string target;
    double center[3] = {};
    bool hasCenter = false;
    double radius = 30000.0;
    double pos[3] = {};
    double lookAt[3] = {};
    double distance = 60.0;
    double yaw = 0.0;
    double pitch = 15.0;
    double spin = 0.0;  // degrees per second (orbit)
    bool targetFrame = false;  // orbit with frame = target: yaw and pitch in the target's frame
    double height = 15.0;
    double fov = 0.0;  // the half horizontal angle in degrees (4:3), 0 = the camera's own
    ULONGLONG startMs = 0;
};

SceneCameraSpec g_SceneCamera;

// The view the last scene was drawn with: rotation (rows of the camera's WorldXform), position,
// screen centre and scale.
struct SceneView {
    bool valid = false;
    float rotation[9] = {};
    float position[3] = {};
    float centerX = 0.0f;
    float centerY = 0.0f;
    float xScale = 0.0f;
    float yScale = 0.0f;
    float halfFovX = 35.0f;
    bool overview = false;
    double overviewRadius = 0.0;
    int frame = 0;
};

SceneView g_SceneView;

using FnCameraDrawScene = void(__fastcall*)(void* self, void* edx, unsigned int layers, unsigned int param);
std::map<void**, FnCameraDrawScene> g_CameraDrawSceneOrig;
uint8_t* g_CameraRestore = nullptr;
float g_CameraRestoreXform[12] = {};
float g_CameraRestoreHalfFov = 0.0f;  // the camera's half angle while a camera step's fov is set

// The camera's SetProperty (ICamera vtable slot 19) with "fovx" and the full angle.
using FnCameraSetProperty = int(__fastcall*)(void* self, void* edx, const char* key, const char* value);
void SetCameraHalfFovGuarded(void* camera, float halfFovDeg) {
    char value[32];
    std::snprintf(value, sizeof(value), "%.6f", 2.0 * halfFovDeg);
    __try {
        void** vtbl = *static_cast<void***>(camera);
        reinterpret_cast<FnCameraSetProperty>(vtbl[19])(camera, nullptr, "fovx", value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void Normalize3(double v[3]) {
    const double len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-9) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

// Rotation rows with the camera axes as columns: right, up, back (= -forward).
void LookRotation(const double from[3], const double to[3], float rot[9]) {
    double f[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    Normalize3(f);
    double r[3] = {f[1] * 0.0 - f[2] * 1.0, f[2] * 0.0 - f[0] * 0.0, f[0] * 1.0 - f[1] * 0.0};  // f x (0,1,0)
    if (r[0] * r[0] + r[1] * r[1] + r[2] * r[2] < 1e-9) {
        r[0] = 1.0;
        r[1] = 0.0;
        r[2] = 0.0;
    }
    Normalize3(r);
    const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    for (int i = 0; i < 3; ++i) {
        rot[i * 3 + 0] = static_cast<float>(r[i]);
        rot[i * 3 + 1] = static_cast<float>(u[i]);
        rot[i * 3 + 2] = static_cast<float>(-f[i]);
    }
}

// The override camera of this frame; false for mode game or a target that is not there.
bool SceneCameraTransform(float halfFovXDeg, float rot[9], float pos[3]) {
    SceneCameraSpec& c = g_SceneCamera;
    if (c.mode == "game") {
        return false;
    }
    double target[3] = {};
    float targetRot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const bool hasTarget = !c.target.empty() && ScenePoint(c.target, target, targetRot);
    if (c.mode == "overview") {
        const double* center = c.hasCenter ? c.center : (hasTarget ? target : nullptr);
        if (center == nullptr) {
            return false;
        }
        const double tanHalf = std::tan((std::max)(5.0, static_cast<double>(halfFovXDeg)) * 3.14159265358979 / 180.0);
        const double height = c.radius / tanHalf;
        pos[0] = static_cast<float>(center[0]);
        pos[1] = static_cast<float>(center[1] + height);
        pos[2] = static_cast<float>(center[2]);
        const float top[9] = {1, 0, 0, 0, 0, 1, 0, -1, 0};
        std::memcpy(rot, top, sizeof(top));
        return true;
    }
    if (c.mode == "free") {
        const double from[3] = {c.pos[0], c.pos[1], c.pos[2]};
        const double* to = hasTarget ? target : c.lookAt;
        LookRotation(from, to, rot);
        pos[0] = static_cast<float>(from[0]);
        pos[1] = static_cast<float>(from[1]);
        pos[2] = static_cast<float>(from[2]);
        return true;
    }
    if (!hasTarget) {
        return false;
    }
    double from[3] = {};
    if (c.mode == "orbit") {
        const double seconds = static_cast<double>(ProbeClockMs() - c.startMs) / 1000.0;
        const double yaw = (c.yaw + c.spin * seconds) * 3.14159265358979 / 180.0;
        const double pitch = c.pitch * 3.14159265358979 / 180.0;
        const double offset[3] = {c.distance * std::cos(pitch) * std::sin(yaw), c.distance * std::sin(pitch),
                                  c.distance * std::cos(pitch) * std::cos(yaw)};
        for (int i = 0; i < 3; ++i) {
            from[i] = target[i] + (c.targetFrame ? targetRot[i * 3 + 0] * offset[0] + targetRot[i * 3 + 1] * offset[1] +
                                                       targetRot[i * 3 + 2] * offset[2]
                                                 : offset[i]);
        }
    } else if (c.mode == "follow") {
        // Behind the object (its +z) and above it (its +y), looking at a point ahead of it.
        double ahead[3] = {};
        for (int i = 0; i < 3; ++i) {
            from[i] = target[i] + targetRot[i * 3 + 1] * c.height + targetRot[i * 3 + 2] * c.distance;
            ahead[i] = target[i] - targetRot[i * 3 + 2] * c.distance;
        }
        LookRotation(from, ahead, rot);
        pos[0] = static_cast<float>(from[0]);
        pos[1] = static_cast<float>(from[1]);
        pos[2] = static_cast<float>(from[2]);
        return true;
    } else {
        return false;
    }
    LookRotation(from, target, rot);
    pos[0] = static_cast<float>(from[0]);
    pos[1] = static_cast<float>(from[1]);
    pos[2] = static_cast<float>(from[2]);
    return true;
}

void RecordSceneViewGuarded(const uint8_t* cam) {
    const SceneAccess& a = g_SceneAccess;
    __try {
        std::memcpy(g_SceneView.rotation, cam + a.worldXform, sizeof(g_SceneView.rotation));
        std::memcpy(g_SceneView.position, cam + a.worldXform + 36, sizeof(g_SceneView.position));
        g_SceneView.centerX = *reinterpret_cast<const float*>(cam + a.centerX);
        g_SceneView.centerY = *reinterpret_cast<const float*>(cam + a.centerY);
        g_SceneView.xScale = *reinterpret_cast<const float*>(cam + a.xScale);
        g_SceneView.yScale = *reinterpret_cast<const float*>(cam + a.yScale);
        g_SceneView.halfFovX = *reinterpret_cast<const float*>(cam + a.halfFovX);
        g_SceneView.valid = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_SceneView.valid = false;
    }
}

void __fastcall HookCameraDrawScene(void* self, void* edx, unsigned int layers, unsigned int param) {
    void** vtbl = *static_cast<void***>(self);
    const auto it = g_CameraDrawSceneOrig.find(vtbl);
    if (it == g_CameraDrawSceneOrig.end()) {
        return;
    }
    const FnCameraDrawScene original = it->second;
    auto* cam = static_cast<uint8_t*>(self);
    const SceneAccess& a = g_SceneAccess;
    float rot[9] = {};
    float pos[3] = {};
    const float halfFov = *reinterpret_cast<const float*>(cam + a.halfFovX);
    if (g_CameraRestore == nullptr && SceneCameraTransform(halfFov, rot, pos)) {
        std::memcpy(g_CameraRestoreXform, cam + a.worldXform, sizeof(g_CameraRestoreXform));
        g_CameraRestore = cam;
        std::memcpy(cam + a.worldXform, rot, sizeof(rot));
        std::memcpy(cam + a.worldXform + 36, pos, sizeof(pos));
        cam[a.viewDirty] = 1;
        if (g_SceneCamera.fov > 0.0) {
            g_CameraRestoreHalfFov = halfFov;
            SetCameraHalfFovGuarded(cam, static_cast<float>(g_SceneCamera.fov));
        }
    }
    RecordSceneViewGuarded(cam);
    g_SceneView.overview = g_CameraRestore != nullptr && g_SceneCamera.mode == "overview";
    g_SceneView.overviewRadius = g_SceneCamera.radius;
    g_SceneView.frame = g_TotalFrames;
    original(self, edx, layers, param);
}

// The game's camera transform back, after the frame (before the camera's next Update).
void RestoreSceneCamera() {
    if (g_CameraRestore == nullptr) {
        return;
    }
    std::memcpy(g_CameraRestore + g_SceneAccess.worldXform, g_CameraRestoreXform, sizeof(g_CameraRestoreXform));
    g_CameraRestore[g_SceneAccess.viewDirty] = 1;
    if (g_CameraRestoreHalfFov > 0.0f) {
        SetCameraHalfFovGuarded(g_CameraRestore, g_CameraRestoreHalfFov);
        g_CameraRestoreHalfFov = 0.0f;
    }
    g_CameraRestore = nullptr;
}

void* ActiveSpaceCameraGuarded() {
    __try {
        return *reinterpret_cast<void* const*>(g_SceneAccess.spaceApp + g_SceneAccess.activeCamera);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The target of a relative jump (E9) at `code`, else `code`.
uintptr_t FollowJumpThunkGuarded(uintptr_t code) {
    __try {
        const auto* bytes = reinterpret_cast<const uint8_t*>(code);
        if (bytes[0] == 0xE9) {
            return code + 5 + *reinterpret_cast<const int32_t*>(bytes + 1);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return code;
}

// Patches the DrawScene slot of the active camera's class once.
void PatchActiveCamera() {
    if (g_ProbeRole == "server") {
        return;
    }
    ResolveSceneAccess();
    if (!g_SceneAccess.ok) {
        return;
    }
    void* cam = ActiveSpaceCameraGuarded();
    if (cam == nullptr) {
        return;
    }
    void** vtbl = *static_cast<void***>(cam);
    if (g_CameraDrawSceneOrig.count(vtbl) != 0) {
        return;
    }
    void* slot = vtbl[kCameraDrawSceneSlot];
    // An incrementally linked (Debug) build puts a jump thunk in the vtable; its target is the
    // function the PDB names.
    const uintptr_t target = FollowJumpThunkGuarded(reinterpret_cast<uintptr_t>(slot));
    const bool known = std::find(g_SceneAccess.drawSceneFns.begin(), g_SceneAccess.drawSceneFns.end(),
                                 target) != g_SceneAccess.drawSceneFns.end();
    if (!known) {
        g_CameraDrawSceneOrig[vtbl] = nullptr;
        WriteLogLine("\"event\":\"camera_hook\",\"ok\":false,\"detail\":\"slot 30 is not a DrawScene\"");
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(&vtbl[kCameraDrawSceneSlot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        return;
    }
    g_CameraDrawSceneOrig[vtbl] = reinterpret_cast<FnCameraDrawScene>(slot);
    vtbl[kCameraDrawSceneSlot] = reinterpret_cast<void*>(&HookCameraDrawScene);
    DWORD dummy = 0;
    VirtualProtect(&vtbl[kCameraDrawSceneSlot], sizeof(void*), oldProtect, &dummy);
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"camera_hook\",\"ok\":true,\"vtable\":\"0x%p\",\"frame\":%d",
                  static_cast<void*>(vtbl), g_TotalFrames);
    WriteLogLine(msg);
}

// ---- Population spheres (Content.dll) ----

struct PopSphereAccess {
    bool resolved = false;
    uintptr_t add = 0;
    uintptr_t remove = 0;
    int params = 0;  // 5 with the systemID parameter, 4 without
    const uint8_t* vector = nullptr;  // &g_SpacePopExclusionSpheres
    long firstOffset = 0;             // the vector's first and last pointers (_First, _Last)
    long size = 0;
    long xOffset = 0;  // the record's members, from the PDB
    long yOffset = 4;
    long zOffset = 8;
    long systemOffset = -1;
    long radiusOffset = -1;
    uintptr_t pickStart = 0;  // CRandomMissionLoader::PickObjectiveZone
    uintptr_t pickEnd = 0;
    uintptr_t createMission = 0;  // CRandomMissionLoader::CreateMission
    uintptr_t loaderVtable = 0;   // CRandomMissionLoader's vftable
    long enemyGroupOffset = -1;   // CRandomMissionData members
    long destSysOffset = -1;
    long objectiveZoneOffset = -1;
    long difficultyOffset = -1;
};

PopSphereAccess g_PopSpheres;

struct PdbFunctionSearch {
    const char* name;
    DWORD64 address = 0;
    ULONG size = 0;
    ULONG typeIndex = 0;
};

BOOL CALLBACK FindPdbFunction(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* search = static_cast<PdbFunctionSearch*>(context);
    const size_t nameLen = std::strlen(search->name);
    const size_t symLen = std::strlen(sym->Name);
    if (symLen < nameLen || std::strcmp(sym->Name + symLen - nameLen, search->name) != 0) {
        return TRUE;
    }
    if (symLen > nameLen && sym->Name[symLen - nameLen - 1] != ':') {
        return TRUE;
    }
    search->address = sym->Address;
    search->size = sym->Size;
    search->typeIndex = sym->TypeIndex;
    return FALSE;
}

void ResolvePopSpheres(HMODULE content) {
    PopSphereAccess& p = g_PopSpheres;
    if (p.resolved) {
        return;
    }
    p.resolved = true;
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F7F));
    if (!SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        return;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(content, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), content, &info, sizeof(info));
    const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(content)), info.SizeOfImage,
                                         nullptr, 0);
    if (base != 0) {
        PdbFunctionSearch add = {"SpacePopAddExclusionSphere"};
        PdbFunctionSearch remove = {"SpacePopRemoveExclusionSphere"};
        PdbFunctionSearch pick = {"CRandomMissionLoader::PickObjectiveZone"};
        SymEnumSymbols(symHandle, base, "*SpacePopAddExclusionSphere", FindPdbFunction, &add);
        SymEnumSymbols(symHandle, base, "*SpacePopRemoveExclusionSphere", FindPdbFunction, &remove);
        SymEnumSymbols(symHandle, base, "*PickObjectiveZone", FindPdbFunction, &pick);
        p.add = static_cast<uintptr_t>(add.address);
        p.remove = static_cast<uintptr_t>(remove.address);
        DWORD children = 0;
        if (add.typeIndex != 0 &&
            SymGetTypeInfo(symHandle, base, add.typeIndex, TI_GET_CHILDRENCOUNT, &children)) {
            p.params = static_cast<int>(children);
        }
        p.pickStart = static_cast<uintptr_t>(pick.address);
        p.pickEnd = p.pickStart + pick.size;
        PdbFunctionSearch create = {"CRandomMissionLoader::CreateMission"};
        SymEnumSymbols(symHandle, base, "*CreateMission", FindPdbFunction, &create);
        p.createMission = static_cast<uintptr_t>(create.address);
        PdbGlobalSearch vtable = {"CRandomMissionLoader::`vftable'", 0};
        SymEnumSymbols(symHandle, base, "*CRandomMissionLoader::`vftable'", FindPdbGlobal, &vtable);
        p.loaderVtable = static_cast<uintptr_t>(vtable.address);
        PdbGlobalSearch spheres = {"g_SpacePopExclusionSpheres", 0};
        SymEnumSymbols(symHandle, base, "*g_SpacePopExclusionSpheres", FindPdbGlobal, &spheres);
        p.vector = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(spheres.address));
        p.firstOffset = -1;
        if (spheres.typeIndex != 0) {
            p.firstOffset = PdbMemberOffset(symHandle, base, spheres.typeIndex, L"_First", 0);
            if (p.firstOffset < 0) {
                p.firstOffset = PdbMemberOffset(symHandle, base, spheres.typeIndex, L"_Myfirst", 0);
            }
        }
        std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "CRandomMissionData", sym)) {
            p.enemyGroupOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EnemyGroup", 0);
            p.destSysOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"DestSys", 0);
            p.objectiveZoneOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ObjectiveZone", 0);
            p.difficultyOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Difficulty", 0);
        }
        if (SymGetTypeFromName(symHandle, base, "SpacePopExclusionSphere", sym)) {
            ULONG64 length = 0;
            SymGetTypeInfo(symHandle, base, sym->TypeIndex, TI_GET_LENGTH, &length);
            p.size = static_cast<long>(length);
            p.systemOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"SystemID", 0);
            p.radiusOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Radius", 0);
            const long x = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"x", 0);
            const long y = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"y", 0);
            const long z = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"z", 0);
            if (x >= 0 && y >= 0 && z >= 0) {
                p.xOffset = x;
                p.yOffset = y;
                p.zOffset = z;
            }
        }
        SymUnloadModule64(symHandle, base);
    }
    SymCleanup(symHandle);
    char msg[300];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"pop_sphere_access\",\"add\":%s,\"remove\":%s,\"params\":%d,\"spheres\":%s,"
                  "\"record_size\":%ld,\"first_offset\":%ld,\"fields\":[%ld,%ld,%ld,%ld,%ld],\"system_field\":%s,\"pick_objective_zone\":%s",
                  p.add != 0 ? "true" : "false", p.remove != 0 ? "true" : "false", p.params,
                  p.vector != nullptr ? "true" : "false", p.size, p.firstOffset, p.xOffset, p.yOffset, p.zOffset,
                  p.radiusOffset, p.systemOffset, p.systemOffset >= 0 ? "true" : "false",
                  p.pickStart != 0 ? "true" : "false");
    WriteLogLine(msg);
}

struct PopSphere {
    float x, y, z, radius;
    unsigned int system;
};

bool ReadPopSpheresGuarded(PopSphere* out, int maxCount, int& count) {
    const PopSphereAccess& p = g_PopSpheres;
    count = 0;
    if (p.vector == nullptr || p.size < 16 || p.radiusOffset < 0) {
        return false;
    }
    __try {
        // Without the member in the PDB: the first of offsets 0 and 4 where first <= last <= end
        // and both spans hold whole records, at most 4096 (an allocator word may come before the
        // pointers).
        long offset = p.firstOffset;
        for (long k = 0; offset < 0 && k <= 4; k += 4) {
            const uintptr_t* w = reinterpret_cast<const uintptr_t*>(p.vector + k);
            if (w[0] <= w[1] && w[1] <= w[2] && (w[1] - w[0]) % p.size == 0 && (w[2] - w[0]) % p.size == 0 &&
                (w[2] - w[0]) / p.size <= 4096 && (w[0] != 0 || w[2] == 0)) {
                offset = k;
            }
        }
        if (offset < 0) {
            return false;
        }
        const uint8_t* first = *reinterpret_cast<const uint8_t* const*>(p.vector + offset);
        const uint8_t* last = *reinterpret_cast<const uint8_t* const*>(p.vector + offset + 4);
        for (const uint8_t* at = first; at != nullptr && at < last && count < maxCount; at += p.size) {
            PopSphere& s = out[count++];
            s.x = *reinterpret_cast<const float*>(at + p.xOffset);
            s.y = *reinterpret_cast<const float*>(at + p.yOffset);
            s.z = *reinterpret_cast<const float*>(at + p.zOffset);
            s.radius = *reinterpret_cast<const float*>(at + p.radiusOffset);
            s.system = p.systemOffset >= 0 ? *reinterpret_cast<const unsigned int*>(at + p.systemOffset) : 0;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// How SpacePopAddExclusionSphere / SpacePopRemoveExclusionSphere take their arguments. The
// functions are not exported, so link-time code generation may give them a register convention:
// a build with the system parameter passes it in ECX and the four floats on the stack.
enum class PopSphereCall {
    Unknown,
    Floats,        // (x, y, z, radius) on the stack, no system parameter
    SystemStack,   // (systemID, x, y, z, radius) on the stack
    SystemInEcx,   // systemID in ECX, (x, y, z, radius) on the stack
};
PopSphereCall g_PopSphereCall = PopSphereCall::Unknown;

const char* PopSphereCallName(PopSphereCall call) {
    switch (call) {
        case PopSphereCall::Floats: return "floats";
        case PopSphereCall::SystemStack: return "system_stack";
        case PopSphereCall::SystemInEcx: return "system_in_ecx";
        default: return "unknown";
    }
}

// The caller removes the arguments in every form, so a call in the wrong form leaves the stack
// as it was. ECX holds the system in every form, so a call in the wrong form stores the same
// values each time and a second call in that form finds them again.
bool CallPopSphereGuarded(uintptr_t fn, PopSphereCall call, unsigned int system, float x, float y, float z,
                          float radius) {
    __try {
        if (call == PopSphereCall::Floats) {
            reinterpret_cast<void(__cdecl*)(float, float, float, float)>(fn)(x, y, z, radius);
        } else if (call == PopSphereCall::SystemStack) {
            __asm {
                push radius
                push z
                push y
                push x
                push system
                mov ecx, system
                mov eax, fn
                call eax
                add esp, 20
            }
        } else {
            __asm {
                push radius
                push z
                push y
                push x
                mov ecx, system
                mov eax, fn
                call eax
                add esp, 16
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The spheres that hold x, y, z and the radius (each within 0.01; the radius within 1).
int CountPopSpheresAt(float x, float y, float z, float radius) {
    static PopSphere spheres[256];
    int count = 0;
    ReadPopSpheresGuarded(spheres, 256, count);
    int found = 0;
    for (int i = 0; i < count; ++i) {
        if (std::fabs(spheres[i].x - x) <= 0.01f && std::fabs(spheres[i].y - y) <= 0.01f &&
            std::fabs(spheres[i].z - z) <= 0.01f && std::fabs(spheres[i].radius - radius) < 1.0f) {
            ++found;
        }
    }
    return found;
}

// Adds or removes a sphere. A build with the system parameter is called in the stack form first;
// when the sphere list does not show the change, that call is undone with the opposite function
// in the same form, and the ECX form follows. The form that works is kept for the run.
bool PopSphereChange(bool add, unsigned int system, float x, float y, float z, float radius) {
    const PopSphereAccess& p = g_PopSpheres;
    const uintptr_t fn = add ? p.add : p.remove;
    const uintptr_t undo = add ? p.remove : p.add;
    if (fn == 0 || (p.params != 4 && p.params != 5)) {
        return false;
    }
    if (p.params == 4) {
        g_PopSphereCall = PopSphereCall::Floats;
    }
    if (g_PopSphereCall != PopSphereCall::Unknown) {
        return CallPopSphereGuarded(fn, g_PopSphereCall, system, x, y, z, radius);
    }
    const int before = CountPopSpheresAt(x, y, z, radius);
    for (PopSphereCall call : {PopSphereCall::SystemStack, PopSphereCall::SystemInEcx}) {
        if (!CallPopSphereGuarded(fn, call, system, x, y, z, radius)) {
            return false;
        }
        const int after = CountPopSpheresAt(x, y, z, radius);
        // An add leaves the sphere in the list; a remove takes one away (or finds none to take).
        const bool took = add ? after > 0 : (after < before || before == 0);
        if (took) {
            g_PopSphereCall = call;
            WriteLogLine(std::string("\"event\":\"pop_sphere_call\",\"form\":\"") + PopSphereCallName(call) + "\"");
            return true;
        }
        if (undo != 0) {
            CallPopSphereGuarded(undo, call, system, x, y, z, radius);
        }
    }
    return false;
}

// ---- rm_objective_zone (Content.dll's import of pub::Zone::GetSystem) ----

using FnZoneGetSystem = unsigned int(__cdecl*)(unsigned int zone);
FnZoneGetSystem g_OrigZoneGetSystem = nullptr;
uintptr_t g_PickZoneLastSite = 0;  // the last call site of PickObjectiveZone seen so far
int g_PickZoneCandidates = 0;      // calls from the other site since the last pick

// For the marker rm_offers: the objective zones of the offers created so far (CreateMission's
// RM_CREATE_OK) and the zones picked for an offer (PickObjectiveZone), each with its count.
struct RmOfferZone {
    unsigned int zone = 0;
    std::string nickname;
    int offers = 0;
};
std::vector<RmOfferZone> g_RmOfferZones;
std::vector<RmOfferZone> g_RmPickZones;

void CountRmZone(std::vector<RmOfferZone>& list, unsigned int zone, const std::string& nickname) {
    auto it = std::find_if(list.begin(), list.end(), [&](const RmOfferZone& z) { return z.zone == zone; });
    if (it == list.end()) {
        list.push_back({zone, nickname, 0});
        it = list.end() - 1;
    }
    ++it->offers;
}

unsigned int __cdecl HookZoneGetSystem(unsigned int zone) {
    const unsigned int system = g_OrigZoneGetSystem(zone);
    const uintptr_t site = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const PopSphereAccess& p = g_PopSpheres;
    if (p.pickStart == 0 || site < p.pickStart || site >= p.pickEnd) {
        return system;
    }
    if (site > g_PickZoneLastSite) {
        g_PickZoneLastSite = site;
    }
    if (site < g_PickZoneLastSite) {
        ++g_PickZoneCandidates;
        return system;
    }
    const std::string zoneName = NicknameForId(zone);
    const std::string systemName = NicknameForId(system);
    CountRmZone(g_RmPickZones, zone, zoneName);
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"rm_objective_zone\",\"frame\":%d,\"zone\":%u,\"nickname\":\"%s\",\"system\":\"%s\","
                  "\"exclusion\":%s,\"candidates\":%d,\"site\":\"0x%x\"",
                  g_TotalFrames, zone, JsonEscape(zoneName).c_str(), JsonEscape(systemName).c_str(),
                  ToLower(zoneName).find("_exclusion") != std::string::npos ? "true" : "false", g_PickZoneCandidates,
                  static_cast<unsigned int>(site - p.pickStart));
    WriteGameEvent(msg);
    CountGameEvent("rm_objective_zone");
    if (ToLower(zoneName).find("_exclusion") != std::string::npos) {
        CountGameEvent("rm_objective_zone.exclusion");
    }
    g_PickZoneCandidates = 0;
    return system;
}

// Content.dll is loaded: the population spheres and the objective zone hook.
// ---- rm_create (CRandomMissionLoader::CreateMission, a virtual of the loader) ----
//
// The vftable slot of CRandomMissionLoader that holds CreateMission (both from Content.pdb) is
// replaced; the hook calls the original and logs `rm_create` with the result code
// (RM_CREATE_OK 0, NO_ENEMY_GROUP 1, NO_OFFER 2, NO_OBJECTIVE 3), the request's difficulty and
// offer group, and the mission's objective zone, system and enemy group (counted as
// rm_create.<code>; the first 60 logged).

using FnCreateMission = int(__fastcall*)(void* self, void* edx, const void* request, void** outMission);
FnCreateMission g_OrigCreateMission = nullptr;
int g_RmCreateLogged = 0;

bool ReadRmMissionGuarded(const uint8_t* mission, unsigned& zone, unsigned& system, unsigned& group) {
    const PopSphereAccess& p = g_PopSpheres;
    __try {
        zone = p.objectiveZoneOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.objectiveZoneOffset) : 0;
        system = p.destSysOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.destSysOffset) : 0;
        group = p.enemyGroupOffset >= 0 ? *reinterpret_cast<const unsigned*>(mission + p.enemyGroupOffset) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// While a CreateMission runs, Content.dll's calls of pub::Zone::GetPopulation (the zone's
// population size and first groups) and of the group/group pub::Reputation::GetReputation
// (result and feeling) are logged as rm_population and rm_reputation, at most 200 each.
bool g_InRmCreate = false;
int g_RmPopulationLogged = 0;
int g_RmReputationLogged = 0;
using FnZoneGetPopulation = int(__cdecl*)(unsigned int zone, const void*& population);
using FnGroupReputation = int(__cdecl*)(const unsigned int& groupA, const unsigned int& groupB, float& value);
FnZoneGetPopulation g_OrigZoneGetPopulation = nullptr;
FnGroupReputation g_OrigGroupReputation = nullptr;

bool ReadPopulationGuarded(const void* population, int& count, unsigned groups[3], float weights[3]) {
    __try {
        const auto* items = static_cast<const uint8_t* const*>(population);
        const uint8_t* first = items[0];
        const uint8_t* last = items[1];
        count = first == nullptr ? 0 : static_cast<int>((last - first) / 8);
        for (int i = 0; i < 3 && i < count; ++i) {
            groups[i] = *reinterpret_cast<const unsigned*>(first + i * 8);
            weights[i] = *reinterpret_cast<const float*>(first + i * 8 + 4);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __cdecl HookZoneGetPopulation(unsigned int zone, const void*& population) {
    const int result = g_OrigZoneGetPopulation(zone, population);
    if (g_InRmCreate && g_RmPopulationLogged < 200) {
        ++g_RmPopulationLogged;
        int count = -1;
        unsigned groups[3] = {};
        float weights[3] = {};
        if (population != nullptr) ReadPopulationGuarded(population, count, groups, weights);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_population\",\"zone\":\"%s\",\"result\":%d,\"groups\":%d,"
                      "\"first\":[%u,%u,%u],\"frame\":%d",
                      JsonEscape(NicknameForId(zone)).c_str(), result, count, groups[0], groups[1], groups[2],
                      g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

int __cdecl HookGroupReputation(const unsigned int& groupA, const unsigned int& groupB, float& value) {
    const int result = g_OrigGroupReputation(groupA, groupB, value);
    if (g_InRmCreate && g_RmReputationLogged < 200) {
        ++g_RmReputationLogged;
        char msg[200];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_reputation\",\"a\":%u,\"b\":%u,\"result\":%d,\"value\":%.3f,\"frame\":%d",
                      groupA, groupB, result, static_cast<double>(value), g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

int __fastcall HookCreateMission(void* self, void* edx, const void* request, void** outMission) {
    g_InRmCreate = true;
    const int result = g_OrigCreateMission(self, edx, request, outMission);
    g_InRmCreate = false;
    if (result == 0 && outMission != nullptr && *outMission != nullptr) {
        unsigned zone = 0, system = 0, group = 0;
        if (ReadRmMissionGuarded(static_cast<const uint8_t*>(*outMission), zone, system, group) && zone != 0) {
            CountRmZone(g_RmOfferZones, zone, NicknameForId(zone));
        }
    }
    CountGameEvent("rm_create." + std::to_string(result));
    if (g_RmCreateLogged < 60) {
        ++g_RmCreateLogged;
        unsigned zone = 0, system = 0, group = 0;
        const uint8_t* mission = outMission != nullptr ? static_cast<const uint8_t*>(*outMission) : nullptr;
        if (mission != nullptr) {
            ReadRmMissionGuarded(mission, zone, system, group);
        }
        const auto* req = static_cast<const uint8_t*>(request);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"rm_create\",\"result\":%d,\"difficulty\":%.3f,\"offer_group\":%d,\"zone\":\"%s\","
                      "\"dest_system\":\"%s\",\"enemy_group\":\"0x%08x\",\"frame\":%d",
                      result, static_cast<double>(*reinterpret_cast<const float*>(req + 12)),
                      *reinterpret_cast<const int*>(req + 8), JsonEscape(NicknameForId(zone)).c_str(),
                      JsonEscape(NicknameForId(system)).c_str(), group, g_TotalFrames);
        WriteLogLine(msg);
    }
    return result;
}

void HookRmCreateMission() {
    const PopSphereAccess& p = g_PopSpheres;
    if (p.loaderVtable == 0 || p.createMission == 0) {
        WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":false,\"detail\":\"no vftable or CreateMission in Content.pdb\"");
        return;
    }
    void** vtbl = reinterpret_cast<void**>(p.loaderVtable);
    for (int slot = 0; slot < 16; ++slot) {
        const uintptr_t target = FollowJumpThunkGuarded(reinterpret_cast<uintptr_t>(vtbl[slot]));
        if (target != p.createMission) {
            continue;
        }
        DWORD oldProtect = 0;
        if (!VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
            break;
        }
        g_OrigCreateMission = reinterpret_cast<FnCreateMission>(vtbl[slot]);
        vtbl[slot] = reinterpret_cast<void*>(&HookCreateMission);
        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProtect, &dummy);
        WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":true,\"slot\":" + std::to_string(slot));
        return;
    }
    WriteLogLine("\"event\":\"rm_create_hook\",\"ok\":false,\"detail\":\"CreateMission not in the first 16 slots\"");
}

void SceneOnContentLoaded(HMODULE content) {
    ResolvePopSpheres(content);
    HookRmCreateMission();
    const bool population = PatchModuleIat(content, "Server.dll", "?GetPopulation@Zone@pub@@YAHIAAPBV?$WeightedVector@I@@@Z",
                                           reinterpret_cast<void*>(&HookZoneGetPopulation),
                                           reinterpret_cast<void**>(&g_OrigZoneGetPopulation));
    const bool reputation = PatchModuleIat(content, "Server.dll", "?GetReputation@Reputation@pub@@YAHABI0AAM@Z",
                                           reinterpret_cast<void*>(&HookGroupReputation),
                                           reinterpret_cast<void**>(&g_OrigGroupReputation));
    WriteLogLine(std::string("\"event\":\"rm_trace_hooks\",\"population\":") + (population ? "true" : "false") +
                 ",\"reputation\":" + (reputation ? "true" : "false"));
    if (g_PopSpheres.pickStart != 0) {
        const bool hooked = PatchModuleIat(content, "Server.dll", "?GetSystem@Zone@pub@@YAII@Z",
                                           reinterpret_cast<void*>(&HookZoneGetSystem),
                                           reinterpret_cast<void**>(&g_OrigZoneGetSystem));
        WriteLogLine(std::string("\"event\":\"rm_zone_hook\",\"ok\":") + (hooked ? "true" : "false"));
    }
}

// ---- Markers and annotations ----

struct SceneMarker {
    std::string id;
    std::string kind;
    std::string at;
    std::string to;
    std::string text;
    COLORREF color = RGB(255, 80, 60);
    int size = 18;
    double radius = 0.0;
    int offsetX = 40;
    int offsetY = -40;
    bool labels = false;
    std::vector<std::string> hardpoints;
    std::string control;
    std::vector<std::string> types;  // kind effects: the effect types shown
    bool scaled = false;             // kind effects: circles of the effect's radius, else `size` pixels
    // kind ships with `fresh = true`: the ships of the system when the marker was set; any other
    // ship is drawn in freshColor and counted as {<id>_new}.
    bool fresh = false;
    std::set<unsigned int> baseline;
    COLORREF freshColor = RGB(80, 255, 120);
    COLORREF alertColor = RGB(255, 60, 60);  // kind rm_offers: offers in an exclusion zone
    bool picks = false;                      // kind rm_offers: the picked zones, not the offers
    bool labelNames = false;                 // labels = name: the object's ids_name text
    // kind zones: `filter` (regex on the nickname, any case), `color_<kind>`, the kinds drawn
    // dashed, `numbers = path`, `fill` (opacity of the area, 0 = outline only), `width`.
    // kind ships, solars: `filter` as well. kind ships: `color_by = faction`, `color_<group>`.
    std::string filter;
    std::map<std::string, COLORREF> keyColors;
    std::set<std::string> dashed;
    std::string numbers;
    double fill = 0.0;
    int width = 2;
    std::string colorBy;
    double newSeconds = 0.0;  // kind ships: ships created in the last that many seconds
    COLORREF newColor = RGB(255, 255, 255);
    ULONGLONG setMs = 0;      // the probe clock when the marker was set (spawn_points, track)
    // kind ships: labels = type (the ship archetype's name) or faction_type (faction and type).
    std::string labelMode;
    std::string labelsSkip;   // kind ships, solars: no label for nicknames or names that match
    // kind surface: the .sur file below DATA, the part's name, the default colour of a piece and
    // the line width; keyColors by hardpoint or part name (color_<name>).
    std::string file;
    std::string part;
    // kind server_ships: the player's own ship too, only the ships the client lacks, lines from
    // the client's position.
    bool player = false;
    bool missing = false;
    bool lines = false;
};

struct SceneLegendItem {
    COLORREF color;
    std::string text;
};

struct SceneAnnotations {
    std::vector<SceneMarker> markers;
    std::string title;
    std::string caption;
    std::vector<SceneLegendItem> legend;
    bool scaleBar = true;
    bool margin = false;  // screenshots: title, legend and caption outside the game's picture
};

SceneAnnotations g_SceneAnnotations;
bool g_VideoAnnotate = false;
// Legend entries a marker adds while it is drawn (ships with color_by = faction); they follow
// the annotation's own legend lines.
std::vector<SceneLegendItem> g_SceneMarkerLegend;

std::string StepValue(const ProbeStep& step, const char* key, const std::string& fallback) {
    for (auto it = step.rawKeys.rbegin(); it != step.rawKeys.rend(); ++it) {
        if (it->first == key) {
            return it->second;
        }
    }
    return fallback;
}

std::vector<std::string> StepValues(const ProbeStep& step, const char* key) {
    std::vector<std::string> out;
    for (const auto& kv : step.rawKeys) {
        if (kv.first == key) {
            out.push_back(kv.second);
        }
    }
    return out;
}

COLORREF ParseSceneColor(const std::string& text, COLORREF fallback) {
    const std::string c = ToLower(Trim(text));
    if (c.empty()) return fallback;
    if (c == "red") return RGB(255, 70, 60);
    if (c == "orange") return RGB(255, 160, 40);
    if (c == "yellow") return RGB(255, 230, 60);
    if (c == "green") return RGB(80, 230, 100);
    if (c == "cyan") return RGB(70, 220, 255);
    if (c == "blue") return RGB(80, 140, 255);
    if (c == "magenta") return RGB(255, 90, 230);
    if (c == "white") return RGB(255, 255, 255);
    if (c == "grey" || c == "gray") return RGB(170, 170, 170);
    int r = 0, g = 0, b = 0;
    if (std::sscanf(c.c_str(), "%d , %d , %d", &r, &g, &b) == 3) {
        return RGB(r & 0xFF, g & 0xFF, b & 0xFF);
    }
    return fallback;
}

std::vector<std::string> SplitCommaList(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t comma = text.find(',', start);
        if (comma == std::string::npos) comma = text.size();
        const std::string item = Trim(text.substr(start, comma - start));
        if (!item.empty()) out.push_back(item);
        start = comma + 1;
    }
    return out;
}

bool ProjectScenePoint(const double world[3], double& x, double& y, double* depth = nullptr) {
    const SceneView& v = g_SceneView;
    if (!v.valid) {
        return false;
    }
    const double d[3] = {world[0] - v.position[0], world[1] - v.position[1], world[2] - v.position[2]};
    double axes[3];
    for (int i = 0; i < 3; ++i) {
        axes[i] = v.rotation[i] * d[0] + v.rotation[3 + i] * d[1] + v.rotation[6 + i] * d[2];
    }
    if (!(axes[2] < -1e-3)) {
        return false;
    }
    x = v.centerX + v.xScale * axes[0] / -axes[2];
    y = v.centerY + v.yScale * axes[1] / -axes[2];
    if (depth != nullptr) {
        *depth = -axes[2];
    }
    return true;
}

// ---- Effects in view (wait_state effects, marker effects) ----
//
// The client's live effects are the lists g_EffectTypeBuckets[] of freelancer.exe, one per effect
// type (count, head, tail; each node prev, next and the effect). The address comes from
// freelancer.pdb, the offsets of CEffectBase::EffectFlags and EffectTypeID from its type
// information. An effect's position is its own GetWorldPos (vtable slot 2, thiscall, returns the
// radius); it is in view when its centre projects onto the screen with the camera of the last
// drawn frame. Dead effects (EffectFlags bit 1) are left out.

const char* const kEffectTypeNames[] = {
    "EFT_NONE", "EFT_EXPLOSION_SMALL", "EFT_EXPLOSION_MEDIUM", "EFT_EXPLOSION_LARGE", "EFT_EXPLOSION_DEBRIS",
    "EFT_EXPLOSION_SHIP", "EFT_EXPLOSION_MISSILE", "EFT_EXPLOSION_MINE", "EFT_MUZZLE_FLASH", "EFT_MUZZLE_LARGE_FLASH",
    "EFT_MISSILE_DRIVE", "EFT_WEAPON_PROJ", "EFT_WEAPON_LARGE_PROJ", "EFT_WEAPON_IMPACT", "EFT_WEAPON_LARGE_IMPACT",
    "EFT_WEAPON_COUNTER_MEASURE", "EFT_WEAPON_MINE", "EFT_DAMAGE_HULL", "EFT_DAMAGE_LARGE_SHIELD", "EFT_DAMAGE_SHIELD",
    "EFT_DAMAGE_CRUISE", "EFT_DAMAGE_SMOKE", "EFT_DAMAGE_LARGE_SMOKE", "EFT_DEBRIS_TRAIL", "EFT_ENGINE_CONTRAIL",
    "EFT_ENGINE_TRAIL", "EFT_ENGINE_LARGE_TRAIL", "EFT_ENGINE_FIRE", "EFT_ENGINE_LARGE_FIRE", "EFT_ENGINE_THRUSTER",
    "EFT_EQUIP_CLOAK", "EFT_EQUIP_LARGE_CLOAK", "EFT_EQUIP_ATTACHED", "EFT_EQUIP_ATTACHED_LARGE",
    "EFT_EQUIP_ATTACHED_INSANELY_LARGE", "EFT_MISC_DUST", "EFT_MOTION_DUST", "EFT_JUMP_EFFECTS",
    "EFT_JUMP_GATE_EFFECTS", "EFT_LANE_ACTIVE", "EFT_LANE_TUBE", "EFT_LANE_SHIP", "EFT_LANE_SHIP_TRAVEL",
    "EFT_CUSTOM_EFFECTS", "EFT_CODE_PROJ_EFFECT", "EFT_TRACTORBEAM", "EFT_FLASHLIGHT"};
constexpr int kEffectTypeCount = static_cast<int>(sizeof(kEffectTypeNames) / sizeof(kEffectTypeNames[0]));
constexpr size_t kEffectBucketBytes = 12;  // EffectTypeBucket: Count, Head, Tail
constexpr size_t kEffectGetWorldPosSlot = 2;
constexpr int kEffectNodeLimit = 4096;

struct EffectAccess {
    bool resolved = false;
    bool ok = false;
    const uint8_t* buckets = nullptr;
    long flags = -1;
    long typeId = -1;
};

EffectAccess g_EffectAccess;

void ResolveEffectAccess() {
    EffectAccess& a = g_EffectAccess;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F71));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch buckets = {"g_EffectTypeBuckets", 0};
            SymEnumSymbols(symHandle, base, "*g_EffectTypeBuckets", FindPdbGlobal, &buckets);
            a.buckets = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(buckets.address));
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CEffectBase", sym)) {
                a.flags = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EffectFlags", 0);
                a.typeId = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"EffectTypeID", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    a.ok = a.buckets != nullptr && a.flags >= 0 && a.typeId >= 0;
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"effect_access\",\"ok\":%s,\"flags\":%ld,\"type_id\":%ld",
                  a.ok ? "true" : "false", a.flags, a.typeId);
    WriteLogLine(msg);
}

struct RawEffect {
    int type;
    float pos[3];
    float radius;
};

using FnEffectGetWorldPos = float(__thiscall*)(void* self, float* out);

// The live effects of every bucket into `out` (at most `capacity`); false on a fault.
bool ReadEffectsGuarded(RawEffect* out, int capacity, int& count) {
    const EffectAccess& a = g_EffectAccess;
    count = 0;
    __try {
        for (int t = 0; t < kEffectTypeCount; ++t) {
            const uint8_t* bucket = a.buckets + t * kEffectBucketBytes;
            const uint8_t* node = *reinterpret_cast<const uint8_t* const*>(bucket + 4);
            int guard = 0;
            while (node != nullptr && guard++ < kEffectNodeLimit && count < capacity) {
                uint8_t* effect = *reinterpret_cast<uint8_t* const*>(node + 8);
                node = *reinterpret_cast<const uint8_t* const*>(node + 4);
                if (effect == nullptr || (effect[a.flags] & 2) != 0) {
                    continue;
                }
                RawEffect& e = out[count];
                e.type = static_cast<int>(*reinterpret_cast<const unsigned*>(effect + a.typeId));
                void** vtbl = *reinterpret_cast<void***>(effect);
                const auto getWorldPos = reinterpret_cast<FnEffectGetWorldPos>(vtbl[kEffectGetWorldPosSlot]);
                e.radius = getWorldPos(effect, e.pos);
                ++count;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct SceneEffect {
    int type = 0;
    double world[3] = {};
    double radius = 0.0;
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    bool inView = false;
};

bool CollectSceneEffects(std::vector<SceneEffect>& out) {
    out.clear();
    ResolveEffectAccess();
    if (!g_EffectAccess.ok) {
        return false;
    }
    static RawEffect raw[kEffectNodeLimit];
    int count = 0;
    if (!ReadEffectsGuarded(raw, kEffectNodeLimit, count)) {
        return false;
    }
    const double width = 2.0 * g_SceneView.centerX;
    const double height = 2.0 * g_SceneView.centerY;
    for (int i = 0; i < count; ++i) {
        SceneEffect e;
        e.type = raw[i].type;
        e.radius = raw[i].radius;
        for (int k = 0; k < 3; ++k) e.world[k] = raw[i].pos[k];
        e.inView = ProjectScenePoint(e.world, e.x, e.y, &e.depth) && e.x >= 0.0 && e.y >= 0.0 && e.x < width &&
                   e.y < height;
        out.push_back(e);
    }
    return true;
}

// Whether the effect type `type` matches `pattern`: a type name with or without EFT_, any case;
// a trailing * matches every name with that prefix.
bool EffectTypeMatches(int type, const std::string& pattern) {
    if (type < 0 || type >= kEffectTypeCount) {
        return false;
    }
    std::string want = ToLower(Trim(pattern));
    if (want.rfind("eft_", 0) != 0) {
        want = "eft_" + want;
    }
    const std::string name = ToLower(kEffectTypeNames[type]);
    if (!want.empty() && want.back() == '*') {
        want.pop_back();
        return name.rfind(want, 0) == 0;
    }
    return name == want;
}

bool EffectTypeInList(int type, const std::vector<std::string>& patterns) {
    for (const std::string& p : patterns) {
        if (EffectTypeMatches(type, p)) {
            return true;
        }
    }
    return false;
}

// wait_state effects: `<names> >= <n>` items separated by commas; `status` for the overlay,
// `countsJson` the in-view and live count of every type that has a live effect.
bool EvaluateEffectConditions(const std::string& spec, std::string& status, std::string& countsJson) {
    std::vector<SceneEffect> effects;
    if (!CollectSceneEffects(effects) || !g_SceneView.valid) {
        status = "effects unknown";
        return false;
    }
    int inView[kEffectTypeCount] = {};
    int live[kEffectTypeCount] = {};
    for (const SceneEffect& e : effects) {
        if (e.type < 0 || e.type >= kEffectTypeCount) continue;
        ++live[e.type];
        if (e.inView) ++inView[e.type];
    }
    countsJson.clear();
    for (int t = 0; t < kEffectTypeCount; ++t) {
        if (live[t] == 0) continue;
        if (!countsJson.empty()) countsJson += ",";
        countsJson += "\"" + std::string(kEffectTypeNames[t]) + "\":[" + std::to_string(inView[t]) + "," +
                      std::to_string(live[t]) + "]";
    }
    bool all = true;
    status.clear();
    for (const std::string& item : SplitCommaList(spec)) {
        const size_t op = item.find(">=");
        if (op == std::string::npos) continue;
        std::vector<std::string> names;
        std::string rest = item.substr(0, op);
        size_t start = 0;
        while (start <= rest.size()) {
            const size_t bar = rest.find('|', start);
            const std::string part = Trim(rest.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
            if (!part.empty()) names.push_back(part);
            if (bar == std::string::npos) break;
            start = bar + 1;
        }
        const int want = std::atoi(item.substr(op + 2).c_str());
        int have = 0;
        for (int t = 0; t < kEffectTypeCount; ++t) {
            if (EffectTypeInList(t, names)) have += inView[t];
        }
        if (have < want) all = false;
        char part[160];
        std::snprintf(part, sizeof(part), "%s %d/%d", Trim(rest).c_str(), have, want);
        status += std::string(status.empty() ? "" : ", ") + part;
    }
    return all;
}

std::wstring SceneWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

struct ScenePainter {
    HDC dc = nullptr;
    int width = 0;
    int height = 0;
    HFONT labelFont = nullptr;
    HFONT smallFont = nullptr;
    HFONT titleFont = nullptr;
    HFONT captionFont = nullptr;
    std::vector<RECT> labels;    // the labels placed so far
    std::vector<RECT> reserved;  // title, caption, legend and scale bar: no label goes there

    bool OnScreen(double x, double y) const { return x >= 0 && y >= 0 && x < width && y < height; }

    static bool OverlapsAny(const RECT& r, const std::vector<RECT>& list) {
        for (const RECT& other : list) {
            RECT both = {};
            if (IntersectRect(&both, &r, &other)) {
                return true;
            }
        }
        return false;
    }

    // The place of a label at (x, y): moved down a line at a time, then up, while it overlaps
    // a label placed before or a reserved area. False (and nothing placed) when no free place
    // is found within twelve lines.
    bool Place(int x, int y, const std::string& text, HFONT font, RECT& out) {
        SelectObject(dc, font);
        const std::wstring w = SceneWide(text);
        SIZE extent = {};
        GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
        for (int tries = 0; tries < 25; ++tries) {
            // 0, +1, +2, ... +12 lines down, then -1 ... -12 lines up.
            const int lines = tries <= 12 ? tries : 12 - tries;
            RECT r = {x, y + lines * extent.cy, x + extent.cx, y + (lines + 1) * extent.cy};
            const RECT inner = {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};
            if (!OverlapsAny(inner, labels) && !OverlapsAny(inner, reserved)) {
                labels.push_back(r);
                out = r;
                return true;
            }
        }
        return false;
    }

    // A label at (x, y), placed by Place; left out when there is no free place for it.
    void Label(int x, int y, const std::string& text, COLORREF color, HFONT font) {
        RECT r = {};
        if (Place(x, y, text, font, r)) {
            Text(r.left, r.top, text, color, font);
        }
    }

    void Pen(COLORREF color, int penWidth, int style = PS_SOLID) {
        LOGBRUSH brush = {BS_SOLID, color, 0};
        HPEN pen = ExtCreatePen(PS_GEOMETRIC | style | PS_ENDCAP_ROUND | PS_JOIN_ROUND, penWidth, &brush, 0, nullptr);
        DeleteObject(SelectObject(dc, pen));
    }
    void Line(double x0, double y0, double x1, double y1, COLORREF color, int w = 2) {
        Pen(RGB(0, 0, 0), w + 2);
        MoveToEx(dc, static_cast<int>(x0), static_cast<int>(y0), nullptr);
        LineTo(dc, static_cast<int>(x1), static_cast<int>(y1));
        Pen(color, w);
        MoveToEx(dc, static_cast<int>(x0), static_cast<int>(y0), nullptr);
        LineTo(dc, static_cast<int>(x1), static_cast<int>(y1));
    }
    void Arrow(double x0, double y0, double x1, double y1, COLORREF color) {
        Line(x0, y0, x1, y1, color, 3);
        const double angle = std::atan2(y1 - y0, x1 - x0);
        for (int side = -1; side <= 1; side += 2) {
            const double a = angle + 3.14159265358979 + side * 0.45;
            Line(x1, y1, x1 + 14 * std::cos(a), y1 + 14 * std::sin(a), color, 3);
        }
    }
    void Box(double cx, double cy, int half, COLORREF color) {
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        Pen(RGB(0, 0, 0), 4);
        Rectangle(dc, static_cast<int>(cx) - half, static_cast<int>(cy) - half, static_cast<int>(cx) + half,
                  static_cast<int>(cy) + half);
        Pen(color, 2);
        Rectangle(dc, static_cast<int>(cx) - half, static_cast<int>(cy) - half, static_cast<int>(cx) + half,
                  static_cast<int>(cy) + half);
    }
    void Rect(int x0, int y0, int x1, int y1, COLORREF color, int w = 2) {
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        Pen(RGB(0, 0, 0), w + 2);
        Rectangle(dc, x0, y0, x1, y1);
        Pen(color, w);
        Rectangle(dc, x0, y0, x1, y1);
    }
    void Circle(double cx, double cy, double r, COLORREF color, int w = 2, int style = PS_SOLID) {
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        const int x0 = static_cast<int>(cx - r), y0 = static_cast<int>(cy - r);
        const int x1 = static_cast<int>(cx + r), y1 = static_cast<int>(cy + r);
        Pen(RGB(0, 0, 0), w + 2, style);
        Ellipse(dc, x0, y0, x1, y1);
        Pen(color, w, style);
        Ellipse(dc, x0, y0, x1, y1);
    }
    // Text with a dark outline; returns its extent.
    SIZE Text(int x, int y, const std::string& text, COLORREF color, HFONT font) {
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        const std::wstring w = SceneWide(text);
        SIZE extent = {};
        GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
        SetTextColor(dc, RGB(0, 0, 0));
        for (int dx = -2; dx <= 2; ++dx) {
            for (int dy = -2; dy <= 2; ++dy) {
                if (dx != 0 || dy != 0) {
                    TextOutW(dc, x + dx, y + dy, w.c_str(), static_cast<int>(w.size()));
                }
            }
        }
        SetTextColor(dc, color);
        TextOutW(dc, x, y, w.c_str(), static_cast<int>(w.size()));
        return extent;
    }
};

uint8_t* g_SceneBits = nullptr;

void DarkenRect(int width, int height, int x0, int y0, int x1, int y1) {
    GdiFlush();
    for (int y = (std::max)(0, y0); y < (std::min)(height, y1); ++y) {
        uint8_t* row = g_SceneBits + static_cast<size_t>(y) * width * 4;
        for (int x = (std::max)(0, x0); x < (std::min)(width, x1); ++x) {
            row[x * 4 + 0] = static_cast<uint8_t>(row[x * 4 + 0] * 0.35);
            row[x * 4 + 1] = static_cast<uint8_t>(row[x * 4 + 1] * 0.35);
            row[x * 4 + 2] = static_cast<uint8_t>(row[x * 4 + 2] * 0.35);
        }
    }
}

std::string FormatDistance(double metres) {
    char text[32];
    if (metres >= 1000.0) {
        std::snprintf(text, sizeof(text), "%.0f km", metres / 1000.0);
    } else {
        std::snprintf(text, sizeof(text), "%.0f m", metres);
    }
    return text;
}

// Counts for the {placeholders} of title and caption.
std::map<std::string, int> g_SceneCounts;

std::string ExpandSceneText(const std::string& text) {
    std::string out = text;
    for (const auto& kv : g_SceneCounts) {
        const std::string key = "{" + kv.first + "}";
        size_t at = 0;
        while ((at = out.find(key, at)) != std::string::npos) {
            const std::string value = std::to_string(kv.second);
            out.replace(at, key.size(), value);
            at += value.size();
        }
    }
    return out;
}

struct SceneVec3 {
    float x, y, z;
};

// ---- System data for the markers zones, solars (names) and ships (factions) ----

// One section of an ini file (text or BINI): its name and entries, every value as text.
struct IniEntry {
    std::string key;
    std::vector<std::string> values;
};

struct IniSection {
    std::string name;
    std::vector<IniEntry> entries;

    const IniEntry* Find(const char* key) const {
        for (const IniEntry& e : entries) {
            if (_stricmp(e.key.c_str(), key) == 0) return &e;
        }
        return nullptr;
    }
    std::string Value(const char* key, size_t index = 0) const {
        const IniEntry* e = Find(key);
        return e != nullptr && index < e->values.size() ? e->values[index] : std::string();
    }
    double Number(const char* key, size_t index, double fallback) const {
        const std::string v = Value(key, index);
        return v.empty() ? fallback : std::atof(v.c_str());
    }
};

bool ReadSceneFile(const std::string& path, std::vector<char>& data) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    char chunk[65536];
    size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        data.insert(data.end(), chunk, chunk + got);
    }
    std::fclose(f);
    return true;
}

// Every section of an ini file, text or BINI (layout as in ReadBiniNicknames).
bool ReadIniSections(const std::string& path, std::vector<IniSection>& out) {
    std::vector<char> data;
    if (!ReadSceneFile(path, data)) {
        return false;
    }
    if (data.size() >= 12 && std::memcmp(data.data(), "BINI", 4) == 0) {
        const size_t size = data.size();
        const auto u16 = [&](size_t at) { return static_cast<unsigned>(static_cast<uint8_t>(data[at])) |
                                                 (static_cast<unsigned>(static_cast<uint8_t>(data[at + 1])) << 8); };
        uint32_t strings = 0;
        std::memcpy(&strings, data.data() + 8, 4);
        if (strings > size) {
            return false;
        }
        const auto text = [&](size_t offset) -> std::string {
            const size_t at = strings + offset;
            if (at >= size) return std::string();
            const char* begin = data.data() + at;
            return std::string(begin, strnlen(begin, size - at));
        };
        size_t at = 12;
        while (at + 4 <= strings) {
            IniSection section;
            section.name = text(u16(at));
            const unsigned entries = u16(at + 2);
            at += 4;
            for (unsigned e = 0; e < entries && at + 3 <= strings; ++e) {
                IniEntry entry;
                entry.key = text(u16(at));
                const unsigned values = static_cast<uint8_t>(data[at + 2]);
                at += 3;
                for (unsigned v = 0; v < values && at + 5 <= strings; ++v) {
                    const char type = data[at];
                    uint32_t raw = 0;
                    std::memcpy(&raw, data.data() + at + 1, 4);
                    if (type == 1) {
                        entry.values.push_back(std::to_string(static_cast<int32_t>(raw)));
                    } else if (type == 2) {
                        float f = 0.0f;
                        std::memcpy(&f, &raw, 4);
                        char number[32];
                        std::snprintf(number, sizeof(number), "%.9g", f);
                        entry.values.push_back(number);
                    } else {
                        entry.values.push_back(text(raw));
                    }
                    at += 5;
                }
                section.entries.push_back(entry);
            }
            out.push_back(section);
        }
        return true;
    }
    data.push_back('\0');
    const char* at = data.data();
    while (*at != '\0') {
        const char* end = std::strchr(at, '\n');
        const std::string line = Trim(StripInlineComment(std::string(at, end == nullptr ? std::strlen(at) : end - at)));
        at = end == nullptr ? at + std::strlen(at) : end + 1;
        if (line.size() >= 2 && line.front() == '[') {
            const size_t close = line.find(']');
            out.push_back({Trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)), {}});
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos || out.empty()) {
            continue;
        }
        IniEntry entry;
        entry.key = Trim(line.substr(0, eq));
        entry.values = SplitCommaList(line.substr(eq + 1));
        out.back().entries.push_back(entry);
    }
    return true;
}

// Text of a resource string id: the DLL is id >> 16 (0 resources.dll, then the [Resources] DLL
// lines of freelancer.ini in order), the string id & 0xFFFF.
std::string SceneIdsText(unsigned int ids) {
    static std::vector<HMODULE> dlls;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const std::string dir = GetExeDir();
        dlls.push_back(LoadLibraryExA((dir + "\\resources.dll").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
        std::vector<IniSection> ini;
        ReadIniSections(dir + "\\freelancer.ini", ini);
        for (const IniSection& s : ini) {
            if (_stricmp(s.name.c_str(), "Resources") != 0) continue;
            for (const IniEntry& e : s.entries) {
                if (_stricmp(e.key.c_str(), "DLL") == 0 && !e.values.empty()) {
                    dlls.push_back(LoadLibraryExA((dir + "\\" + e.values[0]).c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
                }
            }
        }
    }
    const unsigned int index = ids >> 16;
    if (ids == 0 || index >= dlls.size() || dlls[index] == nullptr) {
        return std::string();
    }
    wchar_t buffer[512] = {};
    const int n = LoadStringW(dlls[index], ids & 0xFFFFu, buffer, 511);
    return n > 0 ? WideToUtf8(buffer) : std::string();
}

// A zone of the player's system as the system file gives it, with the kind the marker zones
// colours it by: path (path_label), field (named by an [Asteroids] or [Nebula] section),
// exclusion (property_flags 0x30000), mission (nickname with "vignette"), lane (nickname with
// "tradelane", a box), damage (damage key), population (encounter or density), other.
struct SceneZone {
    std::string nickname;
    std::string kind;
    std::string shape;
    double pos[3] = {};
    double rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};  // row-major, world = pos + rot * local
    double size[3] = {};
    int pathIndex = -1;
    std::string pathLabel;
};

struct SceneSystemData {
    unsigned int system = 0;
    bool loaded = false;
    std::vector<SceneZone> zones;
    std::unordered_map<unsigned int, unsigned int> objectNames;  // object id -> ids_name
};

SceneSystemData g_SceneSystem;

// The game's EulerMatrix (Common.dll, Csys.cpp) in double.
void SceneEulerMatrix(double pitchDeg, double yawDeg, double rollDeg, double m[9]) {
    const double k = 3.14159265358979 / 180.0;
    const double sp = std::sin(pitchDeg * k), cp = std::cos(pitchDeg * k);
    const double sy = std::sin(yawDeg * k), cy = std::cos(yawDeg * k);
    const double sr = std::sin(rollDeg * k), cr = std::cos(rollDeg * k);
    m[0] = cr * cy;
    m[1] = sy * sp * cr - sr * cp;
    m[2] = cr * cp * sy + sr * sp;
    m[3] = sr * cy;
    m[4] = sy * sp * sr + cr * cp;
    m[5] = sr * cp * sy - cr * sp;
    m[6] = -sy;
    m[7] = cy * sp;
    m[8] = cy * cp;
}

// The zones and object names of the player's system, read once per system from the file that
// DATA\UNIVERSE\universe.ini names for it.
const SceneSystemData& SceneSystem() {
    const unsigned int system = ScenePlayerSystem();
    SceneSystemData& d = g_SceneSystem;
    if (system == 0 || (d.loaded && d.system == system)) {
        return d;
    }
    d = SceneSystemData();
    d.system = system;
    d.loaded = true;
    const FnCreateId createId = SceneCreateId();
    const std::string universeDir = GetExeDir() + "\\..\\DATA\\UNIVERSE\\";
    std::vector<IniSection> universe;
    ReadIniSections(universeDir + "universe.ini", universe);
    std::string file;
    for (const IniSection& s : universe) {
        if (_stricmp(s.name.c_str(), "system") != 0 || createId == nullptr) continue;
        const std::string nickname = s.Value("nickname");
        if (!nickname.empty() && createId(nickname.c_str()) == system) {
            file = s.Value("file");
            break;
        }
    }
    std::vector<IniSection> sections;
    const bool read = !file.empty() && ReadIniSections(universeDir + file, sections);
    std::set<std::string> fieldZones;
    for (const IniSection& s : sections) {
        if (_stricmp(s.name.c_str(), "Asteroids") == 0 || _stricmp(s.name.c_str(), "Nebula") == 0) {
            fieldZones.insert(ToLower(s.Value("zone")));
        }
    }
    for (const IniSection& s : sections) {
        if (_stricmp(s.name.c_str(), "Object") == 0) {
            const std::string nickname = s.Value("nickname");
            const std::string idsName = s.Value("ids_name");
            if (!nickname.empty() && !idsName.empty() && createId != nullptr) {
                d.objectNames[createId(nickname.c_str())] = static_cast<unsigned int>(std::strtoul(idsName.c_str(), nullptr, 10));
            }
            continue;
        }
        if (_stricmp(s.name.c_str(), "zone") != 0) continue;
        SceneZone z;
        z.nickname = s.Value("nickname");
        z.shape = ToLower(s.Value("shape"));
        for (int i = 0; i < 3; ++i) {
            z.pos[i] = s.Number("pos", i, 0.0);
            z.size[i] = s.Number("size", i, 0.0);
        }
        SceneEulerMatrix(s.Number("rotate", 0, 0.0), s.Number("rotate", 1, 0.0), s.Number("rotate", 2, 0.0), z.rot);
        const std::string lower = ToLower(z.nickname);
        const unsigned long flags = std::strtoul(s.Value("property_flags").c_str(), nullptr, 10);
        if (s.Find("path_label") != nullptr) {
            z.kind = "path";
            z.pathLabel = ToLower(s.Value("path_label", 0));
            z.pathIndex = std::atoi(s.Value("path_label", 1).c_str());
        } else if (fieldZones.count(lower) != 0) {
            z.kind = "field";
        } else if ((flags & 0x30000u) != 0) {
            z.kind = "exclusion";
        } else if (lower.find("vignette") != std::string::npos) {
            z.kind = "mission";
        } else if (lower.find("tradelane") != std::string::npos && z.shape == "box") {
            z.kind = "lane";
        } else if (s.Find("damage") != nullptr) {
            z.kind = "damage";
        } else if (s.Find("encounter") != nullptr || s.Find("density") != nullptr) {
            z.kind = "population";
        } else {
            z.kind = "other";
        }
        d.zones.push_back(z);
    }
    char msg[400];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_system\",\"system\":%u,\"file\":\"%s\",\"read\":%s,\"zones\":%u,\"objects\":%u",
                  system, JsonEscape(file).c_str(), read ? "true" : "false", static_cast<unsigned>(d.zones.size()),
                  static_cast<unsigned>(d.objectNames.size()));
    WriteLogLine(msg);
    return d;
}

// The display name of a solar (its ids_name), else its nickname.
std::string SceneObjectName(unsigned int id) {
    const SceneSystemData& d = SceneSystem();
    const auto it = d.objectNames.find(id);
    if (it != d.objectNames.end()) {
        const std::string text = SceneIdsText(it->second);
        if (!text.empty()) return text;
    }
    return NicknameForId(id);
}

// The reputation group a ship belongs to (pub::SpaceObj::GetRep, Reputation::Vibe::GetAffiliation)
// with its nickname and name; false when the ship has none.
struct SceneFaction {
    unsigned int group = 0;
    std::string nickname;
    std::string name;
};

using FnGetRep = int(__cdecl*)(unsigned int, int&);
using FnGetAffiliation = int(__cdecl*)(const int&, unsigned int&, bool);
using FnGetGroupName = unsigned int(__cdecl*)(unsigned int);
using FnGetNickname = int(__cdecl*)(void*, const unsigned int&);

bool SceneShipGroupGuarded(FnGetRep getRep, FnGetAffiliation getAffiliation, unsigned int ship, unsigned int& group) {
    __try {
        int rep = 0;
        if (getRep(ship, rep) != 0 || rep == 0) {
            return false;
        }
        group = 0xffffffffu;
        return getAffiliation(rep, group, false) == 0 && group != 0xffffffffu && group != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The group's nickname (Reputation::GetNickname into a FixedString<16>: length, 16 chars) and
// name id.
void SceneGroupInfoGuarded(FnGetNickname getNickname, FnGetGroupName getName, unsigned int group, char nickname[17],
                           unsigned int& ids) {
    struct {
        unsigned int length;
        char data[16];
    } text = {};
    __try {
        if (getNickname != nullptr && getNickname(&text, group) == 0) {
            std::memcpy(nickname, text.data, 16);
        }
        if (getName != nullptr) {
            ids = getName(group);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    nickname[16] = '\0';
}

bool SceneShipFaction(unsigned int ship, SceneFaction& out) {
    static const HMODULE server = GetModuleHandleA("server.dll");
    static const HMODULE common = GetModuleHandleA("common.dll");
    static const auto getRep = reinterpret_cast<FnGetRep>(GetProcAddress(server, "?GetRep@SpaceObj@pub@@YAHIAAH@Z"));
    static const auto getAffiliation =
        reinterpret_cast<FnGetAffiliation>(GetProcAddress(common, "?GetAffiliation@Vibe@Reputation@@YAHABHAAI_N@Z"));
    static const auto getName = reinterpret_cast<FnGetGroupName>(GetProcAddress(common, "?GetName@Reputation@@YAII@Z"));
    static auto getNickname =
        reinterpret_cast<FnGetNickname>(GetProcAddress(common, "?GetNickname@Reputation@@YAHAAU?$FixedString@$0BA@@@ABI@Z"));
    if (getNickname == nullptr) {
        getNickname = reinterpret_cast<FnGetNickname>(GetProcAddress(common, "?GetNickname@Reputation@@YAHAAV?$TString@$0BA@@@ABI@Z"));
    }
    if (getRep == nullptr || getAffiliation == nullptr) {
        return false;
    }
    static std::map<unsigned int, SceneFaction> known;
    unsigned int group = 0;
    if (!SceneShipGroupGuarded(getRep, getAffiliation, ship, group)) {
        return false;
    }
    const auto it = known.find(group);
    if (it != known.end()) {
        out = it->second;
        return true;
    }
    out.group = group;
    char nickname[17] = {};
    unsigned int ids = 0;
    SceneGroupInfoGuarded(getNickname, getName, group, nickname, ids);
    out.nickname = nickname;
    out.name = SceneIdsText(ids);
    if (out.name.empty()) out.name = out.nickname;
    known[out.group] = out;
    return true;
}

// The name of a ship's archetype: CObject::Find (CLASS_SHIP), CObject::GetArchetype and the
// IDsName member of Archetype::CRootArchetype, its offset from Common.pdb; the text from the
// resource DLLs.
using FnObjectFind = void*(__cdecl*)(const unsigned int&, int);
using FnObjectMember = void*(__fastcall*)(void* self, void* edx);

struct ShipArchAccess {
    bool resolved = false;
    FnObjectFind find = nullptr;
    FnObjectMember getArchetype = nullptr;
    FnObjectMember release = nullptr;
    long idsName = -1;
};

ShipArchAccess g_ShipArch;

void ResolveShipArchAccess() {
    ShipArchAccess& a = g_ShipArch;
    if (a.resolved) {
        return;
    }
    a.resolved = true;
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    a.find = reinterpret_cast<FnObjectFind>(GetProcAddress(common, "?Find@CObject@@SAPAU1@ABIW4Class@1@@Z"));
    a.getArchetype = reinterpret_cast<FnObjectMember>(
        GetProcAddress(common, "?GetArchetype@CObject@@QBEPAUCRootArchetype@Archetype@@XZ"));
    a.release = reinterpret_cast<FnObjectMember>(GetProcAddress(common, "?Release@CObject@@QAEIXZ"));
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F75));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(common, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), common, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(common)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "Archetype::CRootArchetype", sym)) {
                a.idsName = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"IDsName", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"ship_arch_access\",\"find\":%s,\"get_archetype\":%s,\"ids_name\":%ld",
                  a.find != nullptr ? "true" : "false", a.getArchetype != nullptr ? "true" : "false", a.idsName);
    WriteLogLine(msg);
}

unsigned int ShipArchIdsGuarded(unsigned int ship) {
    const ShipArchAccess& a = g_ShipArch;
    unsigned int ids = 0;
    __try {
        void* object = a.find(ship, 0x503);
        if (object == nullptr) {
            return 0;
        }
        const auto* arch = static_cast<const uint8_t*>(a.getArchetype(object, nullptr));
        if (arch != nullptr) {
            ids = *reinterpret_cast<const unsigned int*>(arch + a.idsName);
        }
        if (a.release != nullptr) {
            a.release(object, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return ids;
}

std::string SceneShipTypeName(unsigned int ship) {
    ResolveShipArchAccess();
    const ShipArchAccess& a = g_ShipArch;
    if (a.find == nullptr || a.getArchetype == nullptr || a.idsName < 0) {
        return std::string();
    }
    return SceneIdsText(ShipArchIdsGuarded(ship));
}

bool SceneLabelSkipped(const SceneMarker& m, const std::string& nickname, const std::string& name) {
    if (m.labelsSkip.empty()) {
        return false;
    }
    try {
        const std::regex re(m.labelsSkip, std::regex::icase);
        return std::regex_search(nickname, re) || std::regex_search(name, re);
    } catch (const std::regex_error&) {
        return false;
    }
}

// Colours for factions without a color_<nickname> key, in the order the factions are first
// drawn.
const COLORREF kFactionPalette[] = {RGB(80, 140, 255),  RGB(255, 70, 60),   RGB(255, 160, 40), RGB(255, 230, 60),
                                    RGB(255, 90, 230),  RGB(70, 220, 255),  RGB(170, 120, 255), RGB(160, 255, 120),
                                    RGB(255, 180, 180), RGB(200, 160, 90),  RGB(120, 200, 180), RGB(255, 255, 255)};

COLORREF SceneFactionColor(const SceneMarker& m, const SceneFaction& f) {
    const auto it = m.keyColors.find(ToLower(f.nickname));
    if (it != m.keyColors.end()) {
        return it->second;
    }
    static std::map<unsigned int, COLORREF> assigned;
    const auto known = assigned.find(f.group);
    if (known != assigned.end()) {
        return known->second;
    }
    const COLORREF color = kFactionPalette[assigned.size() % (sizeof(kFactionPalette) / sizeof(kFactionPalette[0]))];
    assigned[f.group] = color;
    return color;
}

bool SceneNicknameMatches(const SceneMarker& m, const std::string& nickname) {
    if (m.filter.empty()) {
        return true;
    }
    try {
        return std::regex_search(nickname, std::regex(m.filter, std::regex::icase));
    } catch (const std::regex_error&) {
        return false;
    }
}

// The outline of a convex point set on the screen (Andrew's monotone chain).
std::vector<POINT> SceneConvexHull(std::vector<POINT> pts) {
    std::sort(pts.begin(), pts.end(), [](const POINT& a, const POINT& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const POINT& a, const POINT& b) { return a.x == b.x && a.y == b.y; }),
              pts.end());
    if (pts.size() < 3) {
        return pts;
    }
    const auto cross = [](const POINT& o, const POINT& a, const POINT& b) {
        return static_cast<long long>(a.x - o.x) * (b.y - o.y) - static_cast<long long>(a.y - o.y) * (b.x - o.x);
    };
    std::vector<POINT> hull(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) --k;
        hull[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) --k;
        hull[k++] = pts[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

// The screen outline of a zone: the hull of points on its surface; false when a point lies
// behind the camera.
bool SceneZoneOutline(const SceneZone& z, std::vector<POINT>& outline, double& cx, double& cy) {
    std::vector<std::array<double, 3>> local;
    const double pi = 3.14159265358979;
    if (z.shape == "sphere" || z.shape == "ellipsoid") {
        const double a = z.size[0];
        const double b = z.shape == "sphere" ? a : z.size[1];
        const double c = z.shape == "sphere" ? a : z.size[2];
        for (int i = 1; i < 12; ++i) {
            const double t = pi * i / 12.0;
            for (int j = 0; j < 32; ++j) {
                const double u = 2.0 * pi * j / 32.0;
                local.push_back({a * std::sin(t) * std::cos(u), b * std::cos(t), c * std::sin(t) * std::sin(u)});
            }
        }
        local.push_back({0, b, 0});
        local.push_back({0, -b, 0});
    } else if (z.shape == "box") {
        for (int i = 0; i < 8; ++i) {
            local.push_back({(i & 1 ? 0.5 : -0.5) * z.size[0], (i & 2 ? 0.5 : -0.5) * z.size[1], (i & 4 ? 0.5 : -0.5) * z.size[2]});
        }
    } else if (z.shape == "cylinder" || z.shape == "ring") {
        const double r = z.size[0];
        const double h = 0.5 * (z.shape == "ring" ? z.size[2] : z.size[1]);
        for (int j = 0; j < 32; ++j) {
            const double u = 2.0 * pi * j / 32.0;
            local.push_back({r * std::cos(u), h, r * std::sin(u)});
            local.push_back({r * std::cos(u), -h, r * std::sin(u)});
        }
    } else {
        for (int j = 0; j < 16; ++j) {
            const double u = 2.0 * pi * j / 16.0;
            local.push_back({200.0 * std::cos(u), 0.0, 200.0 * std::sin(u)});
        }
    }
    std::vector<POINT> pts;
    for (const auto& l : local) {
        double w[3];
        for (int i = 0; i < 3; ++i) {
            w[i] = z.pos[i] + z.rot[i * 3 + 0] * l[0] + z.rot[i * 3 + 1] * l[1] + z.rot[i * 3 + 2] * l[2];
        }
        double x = 0.0, y = 0.0;
        if (!ProjectScenePoint(w, x, y)) {
            return false;
        }
        pts.push_back({static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))});
    }
    if (!ProjectScenePoint(z.pos, cx, cy)) {
        return false;
    }
    outline = SceneConvexHull(pts);
    return outline.size() >= 2;
}

const char* const kZoneKindOrder[] = {"path", "population", "field", "lane", "mission", "exclusion", "damage", "other"};

COLORREF SceneZoneColor(const SceneMarker& m, const std::string& kind) {
    const auto it = m.keyColors.find(kind);
    if (it != m.keyColors.end()) return it->second;
    if (kind == "path") return RGB(170, 170, 170);
    if (kind == "lane") return RGB(70, 220, 255);
    if (kind == "field") return RGB(255, 160, 40);
    if (kind == "exclusion") return RGB(255, 70, 60);
    if (kind == "mission") return RGB(255, 230, 60);
    if (kind == "damage") return RGB(255, 90, 230);
    if (kind == "population") return RGB(80, 230, 100);
    return RGB(255, 255, 255);
}

// kind zones: every zone of the player's system that matches the filter, its area tinted with
// `fill` opacity and its outline drawn in the colour of its kind, the kinds of `dashed` dashed;
// `labels = true` names each, `numbers = path` gives a path zone its index. Counts {<id>} (zones
// drawn) and {<id>_<kind>} (zones of the kind that match the filter).
void DrawSceneZones(ScenePainter& p, const SceneMarker& m) {
    const SceneSystemData& d = SceneSystem();
    struct Drawn {
        const SceneZone* zone;
        std::vector<POINT> outline;
        double cx, cy;
    };
    std::vector<Drawn> drawn;
    std::map<std::string, int> perKind;
    for (const char* kind : kZoneKindOrder) {
        perKind[kind] = 0;
        for (const SceneZone& z : d.zones) {
            if (z.kind != kind || !SceneNicknameMatches(m, z.nickname)) continue;
            ++perKind[kind];
            Drawn item{&z, {}, 0.0, 0.0};
            if (!SceneZoneOutline(z, item.outline, item.cx, item.cy)) continue;
            bool onScreen = false;
            for (const POINT& pt : item.outline) {
                if (pt.x > -p.width && pt.x < 2 * p.width && pt.y > -p.height && pt.y < 2 * p.height) onScreen = true;
            }
            if (onScreen) drawn.push_back(item);
        }
    }
    if (m.fill > 0.0 && g_SceneBits != nullptr) {
        // The areas into a layer of their own (last drawn wins), then blended into the picture.
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = p.width;
        bmi.bmiHeader.biHeight = -p.height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP layer = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (layer != nullptr) {
            HGDIOBJ old = SelectObject(dc, layer);
            std::memset(bits, 0, static_cast<size_t>(p.width) * p.height * 4);
            SelectObject(dc, GetStockObject(NULL_PEN));
            for (const Drawn& item : drawn) {
                if (item.outline.size() < 3) continue;
                COLORREF color = SceneZoneColor(m, item.zone->kind);
                if (color == RGB(0, 0, 0)) color = RGB(1, 1, 1);
                HBRUSH brush = CreateSolidBrush(color);
                HGDIOBJ oldBrush = SelectObject(dc, brush);
                Polygon(dc, item.outline.data(), static_cast<int>(item.outline.size()));
                SelectObject(dc, oldBrush);
                DeleteObject(brush);
            }
            GdiFlush();
            const uint8_t* src = static_cast<const uint8_t*>(bits);
            const double a = (std::min)(1.0, m.fill);
            const size_t count = static_cast<size_t>(p.width) * p.height;
            for (size_t i = 0; i < count; ++i) {
                const uint8_t* s = src + i * 4;
                if (s[0] == 0 && s[1] == 0 && s[2] == 0) continue;
                uint8_t* t = g_SceneBits + i * 4;
                for (int c = 0; c < 3; ++c) {
                    t[c] = static_cast<uint8_t>(t[c] * (1.0 - a) + s[c] * a);
                }
            }
            SelectObject(dc, old);
            DeleteObject(layer);
        }
        DeleteDC(dc);
    }
    for (const Drawn& item : drawn) {
        const COLORREF color = SceneZoneColor(m, item.zone->kind);
        const int style = m.dashed.count(item.zone->kind) != 0 ? PS_DASH : PS_SOLID;
        std::vector<POINT> closed = item.outline;
        closed.push_back(item.outline.front());
        p.Pen(RGB(0, 0, 0), m.width + 2, style);
        Polyline(p.dc, closed.data(), static_cast<int>(closed.size()));
        p.Pen(color, m.width, style);
        Polyline(p.dc, closed.data(), static_cast<int>(closed.size()));
    }
    for (const Drawn& item : drawn) {
        const COLORREF color = SceneZoneColor(m, item.zone->kind);
        if (m.numbers == "path" && item.zone->pathIndex >= 0) {
            // An arrow along the cylinder towards the end nearer the next zone of the path (the
            // first one after the last), so the arrows give the order of the indices.
            const SceneZone& z = *item.zone;
            const SceneZone* next = nullptr;
            const SceneZone* first = nullptr;
            for (const SceneZone& other : d.zones) {
                if (other.kind != "path" || other.pathLabel != z.pathLabel || &other == &z) continue;
                if (other.pathIndex == z.pathIndex + 1) next = &other;
                if (first == nullptr || other.pathIndex < first->pathIndex) first = &other;
            }
            if (next == nullptr) next = first;
            if (next != nullptr && z.shape == "cylinder") {
                const double h = 0.5 * z.size[1];
                double ends[2][3];
                for (int i = 0; i < 3; ++i) {
                    ends[0][i] = z.pos[i] + z.rot[i * 3 + 1] * h;
                    ends[1][i] = z.pos[i] - z.rot[i * 3 + 1] * h;
                }
                double dist[2];
                for (int e = 0; e < 2; ++e) {
                    const double dx = ends[e][0] - next->pos[0], dz = ends[e][2] - next->pos[2];
                    dist[e] = dx * dx + dz * dz;
                }
                const double* exit = dist[0] < dist[1] ? ends[0] : ends[1];
                double ex = 0.0, ey = 0.0;
                if (ProjectScenePoint(exit, ex, ey)) {
                    const double dx = ex - item.cx, dy = ey - item.cy;
                    const double len = std::sqrt(dx * dx + dy * dy);
                    if (len > 60.0) {
                        const double ux = dx / len, uy = dy / len;
                        p.Arrow(item.cx + ux * 22, item.cy + uy * 22, item.cx + ux * 60, item.cy + uy * 60, color);
                    }
                }
            }
            const std::string number = std::to_string(item.zone->pathIndex);
            p.Text(static_cast<int>(item.cx) - 5 * static_cast<int>(number.size()), static_cast<int>(item.cy) - 12, number,
                   color, p.labelFont);
        }
        if (m.labels) {
            p.Label(static_cast<int>(item.cx) + 6, static_cast<int>(item.cy) - 9, item.zone->nickname, color, p.smallFont);
        }
    }
    g_SceneCounts[m.id] = static_cast<int>(drawn.size());
    int all = 0;
    for (const auto& kv : perKind) {
        g_SceneCounts[m.id + "_" + kv.first] = kv.second;
        all += kv.second;
    }
    g_SceneCounts[m.id + "_all"] = all;
}

// The player's positions every half second since the first track marker was set.
struct TrackPoint {
    ULONGLONG ms;
    float pos[3];
};
std::vector<TrackPoint> g_PlayerTrack;
bool g_PlayerTrackOn = false;

// Per frame: the positions of newly announced NPC ships and the player's track.
void SceneTrackTick() {
    if (!ResolveTraceExports() || g_TraceFns.getLocation == nullptr) {
        return;
    }
    for (NpcCreation& c : g_NpcCreations) {
        if (c.located || c.tries >= 30) continue;
        ++c.tries;
        float rot[9] = {};
        c.located = ObjectLocationGuarded(c.id, c.pos, rot);
    }
    if (!g_PlayerTrackOn) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    if (!g_PlayerTrack.empty() && now - g_PlayerTrack.back().ms < 500) {
        return;
    }
    const unsigned int ship = ScenePlayerShip();
    TrackPoint t = {now, {}};
    float rot[9] = {};
    if (ship != 0 && ObjectLocationGuarded(ship, t.pos, rot) && g_PlayerTrack.size() < 100000) {
        g_PlayerTrack.push_back(t);
    }
}

// ---- Collision hull (marker surface) ----
//
// A .sur file: "vers" and a version, then one record per part (the CRC of the part's name,
// SceneCrc32, the chunk count, chunks "exts", "!fxd", "hpid", "surf"). A surf chunk is an
// IVP_Compact_Surface: the ledge tree's root at +0x20, nodes of 28 bytes (offset of the right
// node, 0 for a terminal node, and of the compact ledge); a compact ledge has its point offset
// at +0, its client data (the CRC of the part or hardpoint the piece belongs to) at +4, the
// triangle count at +12 and the triangles from +16, 16 bytes each with three edges whose low 16
// bits are the start point's index; points are 16 bytes, three floats in the part's frame.

struct SurfacePiece {
    unsigned int id = 0;
    int triangles = 0;
    std::vector<std::array<float, 6>> edges;  // start and end point of each edge, part frame
};

// The CRC the data files name parts and hardpoints by: DACOM's (DACOM_CRC::GetCRC32, its own table,
// case folded); an IEEE CRC-32 of the lower-case text when DACOM.dll does not export it.
uint32_t SceneCrc32(const std::string& text) {
    using FnGetCrc32 = unsigned long(__cdecl*)(const char*);
    static const FnGetCrc32 dacomCrc = reinterpret_cast<FnGetCrc32>(
        GetProcAddress(GetModuleHandleA("dacom.dll"), "?GetCRC32@DACOM_CRC@@YAKPBD@Z"));
    if (dacomCrc != nullptr) {
        return static_cast<uint32_t>(dacomCrc(text.c_str()));
    }
    static uint32_t table[256] = {};
    if (table[1] == 0) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (char ch : ToLower(text)) {
        crc = table[(crc ^ static_cast<uint8_t>(ch)) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

// The pieces of the part `part` of the .sur file `file` (below DATA), read once per file and part.
const std::vector<SurfacePiece>& SceneSurfacePieces(const std::string& file, const std::string& part) {
    static std::map<std::string, std::vector<SurfacePiece>> cache;
    const std::string key = ToLower(file) + "|" + ToLower(part);
    const auto known = cache.find(key);
    if (known != cache.end()) {
        return known->second;
    }
    std::vector<SurfacePiece>& pieces = cache[key];
    std::vector<char> raw;
    const bool read = ReadSceneFile(GetExeDir() + "\\..\\DATA\\" + file, raw);
    const auto* d = reinterpret_cast<const uint8_t*>(raw.data());
    const size_t size = raw.size();
    const auto i32 = [&](size_t at) -> int32_t {
        int32_t v = 0;
        if (at + 4 <= size) std::memcpy(&v, d + at, 4);
        return v;
    };
    size_t pos = 8;
    const uint32_t want = SceneCrc32(part);
    bool found = false;
    while (read && !found && pos + 8 <= size) {
        const uint32_t partId = static_cast<uint32_t>(i32(pos));
        const int chunks = i32(pos + 4);
        pos += 8;
        for (int c = 0; c < chunks && pos + 4 <= size; ++c) {
            const std::string tag(reinterpret_cast<const char*>(d + pos), 4);
            pos += 4;
            if (tag == "exts") {
                pos += 24;
            } else if (tag == "hpid") {
                pos += 4 + 4 * static_cast<size_t>((std::max)(0, i32(pos)));
            } else if (tag == "surf") {
                const size_t bytes = static_cast<uint32_t>(i32(pos));
                const size_t s = pos + 4;
                pos = s + bytes;
                if (partId != want || s + bytes > size) continue;
                found = true;
                std::vector<size_t> stack = {s + static_cast<size_t>(i32(s + 0x20))};
                while (!stack.empty() && pieces.size() < 4096) {
                    const size_t node = stack.back();
                    stack.pop_back();
                    if (node + 28 > s + bytes) continue;
                    const int32_t right = i32(node);
                    if (right != 0) {
                        stack.push_back(node + static_cast<size_t>(right));
                        stack.push_back(node + 28);
                        continue;
                    }
                    const size_t ledge = node + static_cast<size_t>(i32(node + 4));
                    const size_t points = ledge + static_cast<size_t>(i32(ledge));
                    SurfacePiece piece;
                    piece.id = static_cast<uint32_t>(i32(ledge + 4));
                    int16_t triangles = 0;
                    if (ledge + 16 <= size) std::memcpy(&triangles, d + ledge + 12, 2);
                    piece.triangles = triangles;
                    for (int t = 0; t < triangles; ++t) {
                        const size_t tri = ledge + 16 + 16 * static_cast<size_t>(t);
                        size_t idx[3];
                        for (int e = 0; e < 3; ++e) idx[e] = static_cast<uint32_t>(i32(tri + 4 + 4 * e)) & 0xFFFF;
                        for (int e = 0; e < 3; ++e) {
                            const size_t a = points + 16 * idx[e];
                            const size_t b = points + 16 * idx[(e + 1) % 3];
                            if (a + 12 > size || b + 12 > size) continue;
                            std::array<float, 6> edge = {};
                            std::memcpy(edge.data(), d + a, 12);
                            std::memcpy(edge.data() + 3, d + b, 12);
                            piece.edges.push_back(edge);
                        }
                    }
                    pieces.push_back(piece);
                }
            }
        }
    }
    int triangles = 0;
    for (const SurfacePiece& piece : pieces) triangles += piece.triangles;
    char msg[400];
    std::snprintf(msg, sizeof(msg), "\"event\":\"scene_surface\",\"file\":\"%s\",\"part\":\"%s\",\"read\":%s,\"pieces\":%u,\"triangles\":%d",
                  JsonEscape(file).c_str(), JsonEscape(part).c_str(), read ? "true" : "false",
                  static_cast<unsigned>(pieces.size()), triangles);
    WriteLogLine(msg);
    return pieces;
}

// kind surface: the edges of every piece of the collision hull of `part` in `file`, placed with
// the position and rotation of the object `at`; a piece in color_<name> when its id is the CRC of
// that part or hardpoint name, else in `color`. `only = <name>, ...` draws those pieces alone.
// Counts {<id>} (pieces drawn) and {<id>_triangles}.
void DrawSceneSurface(ScenePainter& p, const SceneMarker& m) {
    double origin[3] = {};
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (!ScenePoint(m.at, origin, rot)) {
        return;
    }
    const std::vector<SurfacePiece>& pieces = SceneSurfacePieces(m.file, m.part);
    std::map<uint32_t, COLORREF> colors;
    for (const auto& kv : m.keyColors) {
        colors[SceneCrc32(kv.first)] = kv.second;
    }
    std::set<uint32_t> only;
    for (const std::string& name : m.hardpoints) {
        only.insert(SceneCrc32(name));
    }
    int drawn = 0;
    int triangles = 0;
    for (const SurfacePiece& piece : pieces) {
        if (!only.empty() && only.count(piece.id) == 0) continue;
        const auto c = colors.find(piece.id);
        const COLORREF color = c != colors.end() ? c->second : m.color;
        p.Pen(color, m.width);
        ++drawn;
        triangles += piece.triangles;
        for (const auto& e : piece.edges) {
            double ends[2][2];
            bool visible = true;
            for (int k = 0; k < 2 && visible; ++k) {
                double w[3];
                for (int i = 0; i < 3; ++i) {
                    w[i] = origin[i] + rot[i * 3 + 0] * e[k * 3 + 0] + rot[i * 3 + 1] * e[k * 3 + 1] + rot[i * 3 + 2] * e[k * 3 + 2];
                }
                visible = ProjectScenePoint(w, ends[k][0], ends[k][1]);
            }
            if (!visible) continue;
            MoveToEx(p.dc, static_cast<int>(std::lround(ends[0][0])), static_cast<int>(std::lround(ends[0][1])), nullptr);
            LineTo(p.dc, static_cast<int>(std::lround(ends[1][0])), static_cast<int>(std::lround(ends[1][1])));
        }
    }
    g_SceneCounts[m.id] = drawn;
    g_SceneCounts[m.id + "_triangles"] = triangles;
    static std::set<std::string> logged;
    const std::string logKey = m.id + "|" + std::to_string(colors.size()) + "|" + std::to_string(only.size());
    if (logged.insert(logKey).second) {
        int colored = 0;
        for (const SurfacePiece& piece : pieces) colored += colors.count(piece.id) != 0 ? 1 : 0;
        WriteLogLine("\"event\":\"scene_surface_draw\",\"id\":\"" + JsonEscape(m.id) + "\",\"colors\":" + std::to_string(colors.size()) +
                     ",\"pieces\":" + std::to_string(pieces.size()) + ",\"colored\":" + std::to_string(colored) +
                     ",\"drawn\":" + std::to_string(drawn));
    }
}

// "round:player" / "round:other": the gun round or missile of that owner in view nearest the
// middle of the screen (marker places only).
bool SceneRoundPoint(const std::string& spec, const ScenePainter& p, double out[3]) {
    const bool wantMine = ToLower(Trim(spec.substr(6))) == "player";
    const unsigned int player = ScenePlayerShip();
    double best = 1e30;
    bool found = false;
    for (const CommonObjectEntry& e : SceneRounds()) {
        const bool mine = player != 0 && e.owner == player;
        double x = 0.0, y = 0.0;
        const double w[3] = {e.pos[0], e.pos[1], e.pos[2]};
        if (mine != wantMine || !ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
        const double d = (x - p.width / 2.0) * (x - p.width / 2.0) + (y - p.height / 2.0) * (y - p.height / 2.0);
        if (d < best) {
            best = d;
            std::memcpy(out, w, sizeof(w));
            found = true;
        }
    }
    return found;
}

void DrawSceneMarker(ScenePainter& p, const SceneMarker& m) {
    const std::string kind = m.kind;
    if (kind == "surface") {
        DrawSceneSurface(p, m);
        return;
    }
    double world[3] = {};
    double x = 0.0, y = 0.0;
    if (kind == "ships" || kind == "solars" || kind == "lanes" || kind == "loot" || kind == "missiles") {
        const unsigned int mask = kind == "ships"    ? 0x7f0000u
                                  : kind == "solars" ? SceneTypeMask("solar")
                                  : kind == "lanes"  ? 0x80u
                                  : kind == "loot"   ? 0x10000000u
                                                     : 0x1000000u;
        const unsigned int player = ScenePlayerShip();
        int shown = 0;
        int freshShown = 0;
        int npcShown = 0;
        // color_by = faction: the ships of each faction drawn, for the legend.
        std::map<unsigned int, std::pair<SceneFaction, int>> factions;
        int noFaction = 0;
        std::set<unsigned int> recent;
        if (m.newSeconds > 0.0) {
            const ULONGLONG now = ProbeClockMs();
            for (const NpcCreation& c : g_NpcCreations) {
                if (static_cast<double>(now - c.ms) <= m.newSeconds * 1000.0) recent.insert(c.id);
            }
        }
        for (unsigned int id : SceneScan(mask)) {
            float pos[3] = {};
            float rot[9] = {};
            if (!ObjectLocationGuarded(id, pos, rot)) {
                continue;
            }
            const double w[3] = {pos[0], pos[1], pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) {
                continue;
            }
            if (!m.filter.empty() && !SceneNicknameMatches(m, NicknameForId(id))) {
                continue;
            }
            ++shown;
            if (kind == "lanes") {
                p.Circle(x, y, 4, m.color, 2);
                if (m.labels) {
                    // "ring <n>": the number at the end of the ring's nickname.
                    const std::string nickname = NicknameForId(id);
                    size_t digits = nickname.size();
                    while (digits > 0 && std::isdigit(static_cast<unsigned char>(nickname[digits - 1]))) --digits;
                    const std::string label = digits < nickname.size() ? "ring " + nickname.substr(digits) : nickname;
                    if (!label.empty()) {
                        p.Label(static_cast<int>(x) + 8, static_cast<int>(y) - 9, label, m.color, p.smallFont);
                    }
                }
                continue;
            }
            const bool isPlayer = id == player;
            const bool isFresh = m.fresh && !isPlayer && m.baseline.count(id) == 0;
            const bool isNew = !isPlayer && recent.count(id) != 0;
            if (isFresh || isNew) {
                ++freshShown;
            }
            if (!isPlayer) {
                ++npcShown;
            }
            COLORREF color = isPlayer ? RGB(80, 230, 100) : isFresh ? m.freshColor : m.color;
            SceneFaction f;
            const bool hasFaction = !isPlayer && kind == "ships" && SceneShipFaction(id, f);
            if (!isPlayer && m.colorBy == "faction") {
                if (hasFaction) {
                    color = SceneFactionColor(m, f);
                    auto& entry = factions[f.group];
                    entry.first = f;
                    ++entry.second;
                } else {
                    ++noFaction;
                }
            }
            p.Box(x, y, isPlayer ? m.size / 2 + 3 : m.size / 2, color);
            if (isNew) {
                p.Circle(x, y, m.size / 2 + 7, m.newColor, 2);
            }
            std::string label;
            if (isPlayer) {
                label = "you";
            } else if ((isFresh || isNew) && !m.labels) {
                label = "new";
            } else if (!m.labelMode.empty() && kind == "ships") {
                label = SceneShipTypeName(id);
                if (m.labelMode == "faction_type" && hasFaction) {
                    label = label.empty() ? f.name : f.name + " " + label;
                }
            } else if (m.labels) {
                label = m.labelNames && kind == "solars" ? SceneObjectName(id) : NicknameForId(id);
                if (label.empty()) {
                    label = m.text.empty() ? std::to_string(id) : m.text + " " + std::to_string(id);
                }
            }
            if (!label.empty() && !isPlayer && SceneLabelSkipped(m, NicknameForId(id), label)) {
                label.clear();
            }
            if (!label.empty()) {
                p.Label(static_cast<int>(x) + m.size / 2 + 4, static_cast<int>(y) - 9, label,
                        isNew && !m.labels ? m.newColor : color, p.smallFont);
            }
        }
        g_SceneCounts[kind] = shown;
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_others"] = npcShown;
        if (m.fresh || m.newSeconds > 0.0) {
            g_SceneCounts[m.id + "_new"] = freshShown;
        }
        if (m.colorBy == "faction") {
            std::vector<std::pair<SceneFaction, int>> list;
            for (const auto& kv : factions) list.push_back(kv.second);
            std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
                return a.second != b.second ? a.second > b.second : a.first.name < b.first.name;
            });
            for (const auto& item : list) {
                g_SceneMarkerLegend.push_back(
                    {SceneFactionColor(m, item.first), item.first.name + " (" + std::to_string(item.second) + ")"});
            }
            if (noFaction > 0) {
                g_SceneMarkerLegend.push_back({m.color, "no faction (" + std::to_string(noFaction) + ")"});
            }
        }
        return;
    }
    if (kind == "zones") {
        DrawSceneZones(p, m);
        return;
    }
    if (kind == "spawn_points") {
        // Where each NPC ship announced since the marker was set was created: a dot of `size`
        // pixels; counts {<id>} (in view) and {<id>_all}.
        int shown = 0;
        int all = 0;
        for (const NpcCreation& c : g_NpcCreations) {
            if (c.ms < m.setMs || !c.located) continue;
            ++all;
            const double w[3] = {c.pos[0], c.pos[1], c.pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            const int r = (std::max)(2, m.size / 2);
            SelectObject(p.dc, GetStockObject(BLACK_PEN));
            HBRUSH brush = CreateSolidBrush(m.color);
            HGDIOBJ oldBrush = SelectObject(p.dc, brush);
            Ellipse(p.dc, static_cast<int>(x) - r, static_cast<int>(y) - r, static_cast<int>(x) + r + 1,
                    static_cast<int>(y) + r + 1);
            SelectObject(p.dc, oldBrush);
            DeleteObject(brush);
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = all;
        return;
    }
    if (kind == "track") {
        // The player's flight since the marker was set, a line through the positions taken
        // every half second.
        std::vector<POINT> line;
        for (const TrackPoint& t : g_PlayerTrack) {
            if (t.ms < m.setMs) continue;
            const double w[3] = {t.pos[0], t.pos[1], t.pos[2]};
            if (!ProjectScenePoint(w, x, y)) continue;
            line.push_back({static_cast<LONG>(x), static_cast<LONG>(y)});
        }
        if (line.size() >= 2) {
            p.Pen(RGB(0, 0, 0), m.width + 2, PS_DOT);
            Polyline(p.dc, line.data(), static_cast<int>(line.size()));
            p.Pen(m.color, m.width, PS_DOT);
            Polyline(p.dc, line.data(), static_cast<int>(line.size()));
            if (!m.text.empty()) {
                p.Label(line.front().x + 8, line.front().y - 10, ExpandSceneText(m.text), m.color, p.smallFont);
            }
        }
        return;
    }
    if (kind == "sent_updates") {
        // A multiplayer client: a dot where the client's ship was in each UPDATEOBJECT it sent
        // since the marker was set; with labels = true the seconds since the previous one.
        // Counts {<id>} (in view) and {<id>_all}.
        std::vector<SentUpdate> sent;
        AcquireSRWLockShared(&g_SentUpdatesLock);
        for (const SentUpdate& u : g_SentUpdates) {
            if (u.ms >= m.setMs) sent.push_back(u);
        }
        ReleaseSRWLockShared(&g_SentUpdatesLock);
        int shown = 0;
        const int r = (std::max)(2, m.size / 2);
        for (size_t i = 0; i < sent.size(); ++i) {
            const double w[3] = {sent[i].pos[0], sent[i].pos[1], sent[i].pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            SelectObject(p.dc, GetStockObject(BLACK_PEN));
            HBRUSH brush = CreateSolidBrush(m.color);
            HGDIOBJ oldBrush = SelectObject(p.dc, brush);
            Ellipse(p.dc, static_cast<int>(x) - r, static_cast<int>(y) - r, static_cast<int>(x) + r + 1,
                    static_cast<int>(y) + r + 1);
            SelectObject(p.dc, oldBrush);
            DeleteObject(brush);
            if (m.labels && i > 0) {
                char gap[32];
                std::snprintf(gap, sizeof(gap), "%.1f s", static_cast<double>(sent[i].ms - sent[i - 1].ms) / 1000.0);
                p.Label(static_cast<int>(x) + r + 3, static_cast<int>(y) - 8, gap, m.color, p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = static_cast<int>(sent.size());
        return;
    }
    if (kind == "server_ships") {
        // server_objects (a multiplayer client): a box of `size` at the position the server holds
        // for each of its ships (carried forward to this moment), the player's own ship only with
        // `player = true`. With `missing = true` only the ships the client does not have, with
        // `label`; otherwise, with `lines = true`, a line from where the client draws the ship to
        // the server's position, labelled with the distance in metres. Counts {<id>} (drawn),
        // {<id>_all} (the server's ships), {<id>_missing} (of them not on the client), {<id>_age}
        // (ms carried forward).
        const SharedServerObjects* s = ServerObjectsNow();
        if (s == nullptr) return;
        const unsigned int player = s->playerShip;
        int shown = 0;
        int all = 0;
        int missing = 0;
        double age = 0.0;
        for (int i = 0; i < s->count; ++i) {
            const unsigned int id = s->objects[i].id;
            if (id == player && !m.player) continue;
            float pos[3] = {};
            if (!ServerShipPosition(id, pos, &age)) continue;
            ++all;
            const CommonObjectEntry* client = FindClientObject(id);
            if (client == nullptr) ++missing;
            if (m.missing && client != nullptr) continue;
            const double w[3] = {pos[0], pos[1], pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            ++shown;
            p.Box(x, y, m.size / 2, m.color);
            if (m.missing) {
                if (!m.text.empty()) {
                    p.Label(static_cast<int>(x) + m.size / 2 + 4, static_cast<int>(y) - 9, ExpandSceneText(m.text), m.color,
                            p.smallFont);
                }
                continue;
            }
            double cx = 0.0, cy = 0.0;
            const double c[3] = {client != nullptr ? client->pos[0] : 0.0, client != nullptr ? client->pos[1] : 0.0,
                                 client != nullptr ? client->pos[2] : 0.0};
            if (m.lines && client != nullptr && ProjectScenePoint(c, cx, cy)) {
                const double d = std::sqrt((c[0] - w[0]) * (c[0] - w[0]) + (c[1] - w[1]) * (c[1] - w[1]) +
                                           (c[2] - w[2]) * (c[2] - w[2]));
                p.Line(cx, cy, x, y, m.color, 2);
                char text[32];
                std::snprintf(text, sizeof(text), d < 10.0 ? "%.1f m" : "%.0f m", d);
                p.Label(static_cast<int>((cx + x) / 2) + 6, static_cast<int>((cy + y) / 2) + 4, text, m.color, p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_all"] = all;
        g_SceneCounts[m.id + "_missing"] = missing;
        g_SceneCounts[m.id + "_age"] = static_cast<int>(age + 0.5);
        return;
    }
    if (kind == "rounds") {
        // Every gun round (CBeam) and missile (CGuided) of this process in view, by the owner
        // (CProjectile::GetOwner): the player's ship's in color_player (default green), any
        // other's in `color`; a dot of `size` pixels. Counts {<id>_player}, {<id>_other}.
        const unsigned int player = ScenePlayerShip();
        const auto own = m.keyColors.find("player");
        const COLORREF playerColor = own != m.keyColors.end() ? own->second : RGB(80, 230, 100);
        int ownShown = 0;
        int otherShown = 0;
        for (const CommonObjectEntry& e : SceneRounds()) {
            const double w[3] = {e.pos[0], e.pos[1], e.pos[2]};
            if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
            const bool mine = player != 0 && e.owner == player;
            (mine ? ownShown : otherShown) += 1;
            p.Circle(x, y, (std::max)(3, m.size / 2), mine ? playerColor : m.color, 3);
        }
        g_SceneCounts[m.id + "_player"] = ownShown;
        g_SceneCounts[m.id + "_other"] = otherShown;
        return;
    }
    if (kind == "effects") {
        // Every live effect in view of the listed types (all types without a list): a circle of
        // `size` pixels, or with `scaled = true` of its radius on the screen (10 to 160 pixels),
        // and with `labels = true` its type or the marker's label.
        std::vector<SceneEffect> effects;
        CollectSceneEffects(effects);
        int shown = 0;
        for (const SceneEffect& e : effects) {
            if (!e.inView || (!m.types.empty() && !EffectTypeInList(e.type, m.types))) {
                continue;
            }
            ++shown;
            const double r = m.scaled ? (std::max)(10.0, (std::min)(160.0, std::fabs(g_SceneView.xScale) * e.radius / e.depth))
                                      : static_cast<double>(m.size);
            p.Circle(e.x, e.y, r, m.color, 2);
            if (m.labels) {
                std::string label = m.text;
                if (label.empty() && e.type >= 0 && e.type < kEffectTypeCount) {
                    label = ToLower(kEffectTypeNames[e.type] + 4);
                }
                p.Label(static_cast<int>(e.x + r * 0.7) + 4, static_cast<int>(e.y - r * 0.7) - 18, label, m.color,
                        p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        return;
    }
    if (kind == "rm_offers") {
        // The objective zone of every random mission offer created so far (rm_create), or with
        // `picks = true` every zone picked for an offer (rm_objective_zone): a circle of `size`
        // pixels at the zone's centre (pub::Zone::GetPos) with the count; a zone whose nickname
        // holds "_exclusion" in alert_color with its nickname, the others with it when
        // labels = true.
        using FnZoneGetPos = SceneVec3(__cdecl*)(unsigned int zone);
        static const auto getPos = reinterpret_cast<FnZoneGetPos>(
            GetProcAddress(GetModuleHandleA("server.dll"), "?GetPos@Zone@pub@@YA?AVVector@@I@Z"));
        int shown = 0;
        int alerts = 0;
        const bool picks = m.picks;
        // The exclusion zones last, larger, so that a zone at the same place does not hide them.
        for (int pass = 0; pass < 2; ++pass) {
            for (const RmOfferZone& z : picks ? g_RmPickZones : g_RmOfferZones) {
                if (getPos == nullptr) break;
                const bool alert = ToLower(z.nickname).find("_exclusion") != std::string::npos;
                if (alert != (pass == 1)) continue;
                const SceneVec3 c = getPos(z.zone);
                const double w[3] = {c.x, c.y, c.z};
                if (!ProjectScenePoint(w, x, y) || !p.OnScreen(x, y)) continue;
                const COLORREF color = alert ? m.alertColor : m.color;
                const int size = alert ? m.size + 6 : m.size;
                ++shown;
                if (alert) ++alerts;
                p.Circle(x, y, size, color, 3);
                const char* noun = picks ? (z.offers > 1 ? " picks" : " pick") : (z.offers > 1 ? " offers" : " offer");
                std::string label = std::to_string(z.offers) + noun;
                if (alert || m.labels) label = z.nickname + ": " + label;
                const int ly = alert ? static_cast<int>(y) - size - 22 : static_cast<int>(y) - 9;
                p.Label(static_cast<int>(x) + size + 4, ly, label, color, p.smallFont);
            }
        }
        g_SceneCounts[m.id] = shown;
        g_SceneCounts[m.id + "_exclusion"] = alerts;
        return;
    }
    if (kind == "pop_spheres") {
        static PopSphere spheres[256];
        int count = 0;
        ReadPopSpheresGuarded(spheres, 256, count);
        const unsigned int system = ScenePlayerSystem();
        int shown = 0;
        for (int i = 0; i < count; ++i) {
            const PopSphere& s = spheres[i];
            const double c[3] = {s.x, s.y, s.z};
            double depth = 0.0;
            if (!ProjectScenePoint(c, x, y, &depth)) {
                continue;
            }
            ++shown;
            const double r = std::fabs(g_SceneView.xScale) * s.radius / depth;
            // A sphere recorded for another system is dashed and named; whether it applies here
            // depends on [Fixes] population_sphere_per_system.
            const bool otherSystem = s.system != 0 && s.system != system;
            const COLORREF color = m.color;
            p.Circle(x, y, r, color, 3, otherSystem ? PS_DASH : PS_SOLID);
            p.Circle(x, y, (std::max)(2.0, r - 8.0), color, 1, PS_DOT);
            std::string label = m.text.empty() ? "no random spawns" : m.text;
            label += " (" + FormatDistance(s.radius) + ")";
            if (otherSystem) {
                label += ", recorded for " + NicknameForId(s.system);
            } else if (s.system == 0 && g_PopSpheres.systemOffset >= 0) {
                label += ", every system";
            }
            p.Label(static_cast<int>(x - r * 0.7), static_cast<int>(y - r * 0.7) - 22, label, color, p.smallFont);
        }
        g_SceneCounts["spheres"] = shown;
        g_SceneCounts["spheres_all"] = count;
        return;
    }
    if (kind == "control") {
        std::vector<RegistryControl> controls;
        if (!CollectRegistryControls(controls)) {
            return;
        }
        for (const RegistryControl& rc : controls) {
            if (!rc.shown || !rc.onScreen || rc.info.name != m.control) {
                continue;
            }
            const int halfW = m.size > 0 ? m.size : 60;
            const int halfH = static_cast<int>(m.radius > 0 ? m.radius : 24);
            p.Rect(rc.x - halfW, rc.y - halfH, rc.x + halfW, rc.y + halfH, m.color, 3);
            if (!m.text.empty()) {
                // The callout leaves the top corner on the side of the offset; to the left the
                // text ends at the leader line.
                const bool left = m.offsetX < 0;
                const int ax = left ? rc.x - halfW : rc.x + halfW;
                const int ay = rc.y - halfH;
                const int lx = ax + m.offsetX;
                const int ly = ay + m.offsetY;
                p.Line(ax, ay, lx, ly, m.color, 2);
                const std::string text = ExpandSceneText(m.text);
                SelectObject(p.dc, p.labelFont);
                const std::wstring w = SceneWide(text);
                SIZE extent = {};
                GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
                p.Label(left ? lx - 6 - extent.cx : lx + 6, ly - extent.cy / 2, text, m.color, p.labelFont);
            }
            return;
        }
        return;
    }
    if (kind == "hardpoints") {
        // Each label on the side of the point away from the object's origin.
        double origin[3] = {};
        double ox = 0.0, oy = 0.0;
        const bool haveOrigin = ScenePoint(m.at, origin) && ProjectScenePoint(origin, ox, oy);
        for (const std::string& hp : m.hardpoints) {
            if (!ScenePoint(m.at + "@" + hp, world) || !ProjectScenePoint(world, x, y)) {
                continue;
            }
            const bool left = haveOrigin && x < ox;
            const double lx = left ? x - 30 : x + 30;
            p.Circle(x, y, 5, m.color, 2);
            p.Line(x, y, lx, y - 24, m.color, 1);
            SelectObject(p.dc, p.smallFont);
            const std::wstring w = SceneWide(hp);
            SIZE extent = {};
            GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
            p.Label(left ? static_cast<int>(lx) - 2 - extent.cx : static_cast<int>(lx) + 2, static_cast<int>(y) - 36, hp,
                    m.color, p.smallFont);
        }
        return;
    }
    const bool atRound = ToLower(Trim(m.at)).rfind("round:", 0) == 0;
    if (atRound ? !SceneRoundPoint(Trim(m.at), p, world) : !ScenePoint(m.at, world)) {
        return;
    }
    double depth = 0.0;
    if (!ProjectScenePoint(world, x, y, &depth)) {
        return;
    }
    if (kind == "box") {
        p.Box(x, y, m.size, m.color);
    } else if (kind == "circle") {
        p.Circle(x, y, m.size, m.color, 3);
    } else if (kind == "sphere") {
        const double r = std::fabs(g_SceneView.xScale) * m.radius / depth;
        p.Circle(x, y, r, m.color, 3, m.dashed.count("true") != 0 ? PS_DASH : PS_SOLID);
        if (!m.text.empty()) {
            // The label above the circle's top right.
            p.Label(static_cast<int>(x + r * 0.71) + 4, static_cast<int>(y - r * 0.71) - 22, ExpandSceneText(m.text),
                    m.color, p.smallFont);
        }
        return;
    } else if (kind == "line" || kind == "arrow") {
        double to[3] = {};
        double x1 = 0.0, y1 = 0.0;
        if (!ScenePoint(m.to, to) || !ProjectScenePoint(to, x1, y1)) {
            return;
        }
        if (kind == "arrow") {
            p.Arrow(x, y, x1, y1, m.color);
        } else {
            p.Line(x, y, x1, y1, m.color, 3);
        }
        if (!m.text.empty()) {
            // "{m}" in the label: the distance between the two places in metres.
            std::string text = m.text;
            const size_t metres = text.find("{m}");
            if (metres != std::string::npos) {
                const double d = std::sqrt((to[0] - world[0]) * (to[0] - world[0]) + (to[1] - world[1]) * (to[1] - world[1]) +
                                           (to[2] - world[2]) * (to[2] - world[2]));
                char value[32];
                std::snprintf(value, sizeof(value), d < 10.0 ? "%.1f" : "%.0f", d);
                text.replace(metres, 3, value);
            }
            p.Text(static_cast<int>((x + x1) / 2) + 8, static_cast<int>((y + y1) / 2) - 10, ExpandSceneText(text),
                   m.color, p.labelFont);
        }
        return;
    } else if (kind != "label") {
        return;
    }
    if (!m.text.empty()) {
        // A callout: leader line from the point to the label.
        // The text is placed clear of other labels; the leader line ends at its near side.
        const std::string text = ExpandSceneText(m.text);
        SelectObject(p.dc, p.labelFont);
        const std::wstring w = SceneWide(text);
        SIZE extent = {};
        GetTextExtentPoint32W(p.dc, w.c_str(), static_cast<int>(w.size()), &extent);
        const int lx = static_cast<int>(x + m.offsetX);
        const int ly = static_cast<int>(y + m.offsetY);
        const bool left = m.offsetX < 0;
        RECT r = {};
        p.Circle(x, y, 4, m.color, 2);
        if (!p.Place(left ? lx - 4 - extent.cx : lx + 4, ly - extent.cy / 2, text, p.labelFont, r)) {
            // No free place: at the offset all the same (a callout is never left out).
            r = {left ? lx - 4 - extent.cx : lx + 4, ly - extent.cy / 2, 0, 0};
            r.right = r.left + extent.cx;
            r.bottom = r.top + extent.cy;
        }
        const int endX = left ? r.right + 4 : r.left - 4;
        p.Line(x, y, endX, (r.top + r.bottom) / 2, m.color, 2);
        p.Text(r.left, r.top, text, m.color, p.labelFont);
    }
}

// Draws the markers and annotations into a captured frame (BGRA, top-down); with `markersOnly`
// the markers and the scale bar only (title, legend and caption go into a margin).
void ComposeAnnotationsInto(uint8_t* bgra, uint32_t width, uint32_t height, bool markersOnly) {
    const SceneAnnotations& a = g_SceneAnnotations;
    if (a.markers.empty() && a.title.empty() && a.caption.empty() && a.legend.empty() && !g_SceneView.overview) {
        return;
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(width);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(height);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib == nullptr) {
        DeleteDC(dc);
        return;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, dib);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
    const size_t bytes = static_cast<size_t>(width) * height * 4;
    std::memcpy(bits, bgra, bytes);
    g_SceneBits = static_cast<uint8_t*>(bits);
    ScenePainter p;
    p.dc = dc;
    p.width = static_cast<int>(width);
    p.height = static_cast<int>(height);
    p.labelFont = CreateFontW(-20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    p.smallFont = CreateFontW(-16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    p.titleFont = CreateFontW(-30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    p.captionFont = CreateFontW(-22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_SceneCounts["lights"] = g_LightsMaxSinceCapture;
    // The legend lines markers added in the last composition give the legend box's size before
    // this one's markers are drawn.
    const std::vector<SceneLegendItem> previousMarkerLegend = g_SceneMarkerLegend;
    g_SceneMarkerLegend.clear();
    const bool inPicture = !markersOnly;

    // Overview: the scale bar and north arrow at the top left.
    RECT scaleBox = {};
    int scalePx = 0;
    double scaleMetres = 0.0;
    if (g_SceneView.overview && a.scaleBar && g_SceneView.xScale != 0.0f) {
        const double camHeight = g_SceneView.overviewRadius /
                                 std::tan((std::max)(5.0, static_cast<double>(g_SceneView.halfFovX)) * 3.14159265358979 / 180.0);
        const double metresPerPixel = camHeight / std::fabs(g_SceneView.xScale);
        scaleMetres = 1000.0;
        const double steps[] = {100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000};
        for (double s : steps) {
            if (s / metresPerPixel <= width * 0.2) scaleMetres = s;
        }
        scalePx = static_cast<int>(scaleMetres / metresPerPixel);
        const int x0 = 30;
        const int y0 = inPicture && !a.title.empty() ? 150 : 100;
        scaleBox = {x0 - 12, y0 - 70, x0 + scalePx + 110, y0 + 30};
        p.reserved.push_back(scaleBox);
    }
    // Legend box at the top right, title band and caption band: reserved before the markers.
    const auto legendLines = [&](const std::vector<SceneLegendItem>& fromMarkers) {
        std::vector<SceneLegendItem> lines = a.legend;
        lines.insert(lines.end(), fromMarkers.begin(), fromMarkers.end());
        return lines;
    };
    const auto legendBox = [&](const std::vector<SceneLegendItem>& lines) {
        int widest = 0;
        SelectObject(dc, p.smallFont);
        for (const SceneLegendItem& item : lines) {
            const std::wstring w = SceneWide(ExpandSceneText(item.text));
            SIZE extent = {};
            GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
            widest = (std::max)(widest, static_cast<int>(extent.cx));
        }
        const int boxW = widest + 60;
        const int boxH = static_cast<int>(lines.size()) * 26 + 16;
        const int x0 = p.width - boxW - 20;
        const int y0 = a.title.empty() ? 20 : 70;
        return RECT{x0, y0, x0 + boxW, y0 + boxH};
    };
    int captionHeight = 0;
    if (inPicture) {
        if (!a.title.empty()) {
            p.reserved.push_back({0, 0, p.width, 52});
        }
        const std::vector<SceneLegendItem> estimate = legendLines(previousMarkerLegend);
        if (!estimate.empty()) {
            p.reserved.push_back(legendBox(estimate));
        }
        if (!a.caption.empty()) {
            const std::wstring w = SceneWide(ExpandSceneText(a.caption));
            RECT r = {24, 0, p.width - 24, 0};
            SelectObject(dc, p.captionFont);
            DrawTextW(dc, w.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            captionHeight = r.bottom - r.top;
            p.reserved.push_back({0, p.height - captionHeight - 36, p.width, p.height});
        }
    }

    for (const SceneMarker& m : a.markers) {
        DrawSceneMarker(p, m);
    }
    if (scalePx > 0) {
        const int x0 = scaleBox.left + 12;
        const int y0 = scaleBox.bottom - 30;
        DarkenRect(p.width, p.height, scaleBox.left, scaleBox.top, scaleBox.right, scaleBox.bottom);
        p.Line(x0, y0, x0 + scalePx, y0, RGB(255, 255, 255), 3);
        p.Line(x0, y0 - 8, x0, y0 + 8, RGB(255, 255, 255), 3);
        p.Line(x0 + scalePx, y0 - 8, x0 + scalePx, y0 + 8, RGB(255, 255, 255), 3);
        p.Text(x0 + scalePx + 12, y0 - 12, FormatDistance(scaleMetres), RGB(255, 255, 255), p.smallFont);
        p.Arrow(x0 + 10, y0 - 22, x0 + 10, y0 - 62, RGB(255, 255, 255));
        p.Text(x0 + 24, y0 - 62, "north (-z)", RGB(255, 255, 255), p.smallFont);
    }
    const std::vector<SceneLegendItem> legend = legendLines(g_SceneMarkerLegend);
    if (inPicture && !legend.empty()) {
        const RECT box = legendBox(legend);
        DarkenRect(p.width, p.height, box.left, box.top, box.right, box.bottom);
        int y = box.top + 10;
        for (const SceneLegendItem& item : legend) {
            p.Box(box.left + 20, y + 10, 7, item.color);
            p.Text(box.left + 38, y, ExpandSceneText(item.text), RGB(235, 235, 235), p.smallFont);
            y += 26;
        }
    }
    if (inPicture && !a.title.empty()) {
        const std::string text = ExpandSceneText(a.title);
        DarkenRect(p.width, p.height, 0, 0, p.width, 52);
        p.Text(20, 10, text, RGB(255, 255, 255), p.titleFont);
    }
    if (inPicture && !a.caption.empty()) {
        const std::wstring w = SceneWide(ExpandSceneText(a.caption));
        SelectObject(dc, p.captionFont);
        const int top = p.height - captionHeight - 24;
        DarkenRect(p.width, p.height, 0, top - 12, p.width, p.height);
        RECT r = {24, top, p.width - 24, top + captionHeight};
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    }
    GdiFlush();
    uint8_t* src = static_cast<uint8_t*>(bits);
    for (size_t i = 0; i < bytes; i += 4) {
        bgra[i + 0] = src[i + 0];
        bgra[i + 1] = src[i + 1];
        bgra[i + 2] = src[i + 2];
        bgra[i + 3] = 0xFF;
    }
    g_SceneBits = nullptr;
    DeleteObject(SelectObject(dc, oldPen));
    SelectObject(dc, oldBitmap);
    DeleteObject(dib);
    DeleteObject(p.labelFont);
    DeleteObject(p.smallFont);
    DeleteObject(p.titleFont);
    DeleteObject(p.captionFont);
    DeleteDC(dc);
}

bool SceneAnnotationMargin() {
    return g_SceneAnnotations.margin;
}

// annotate margin = true: the frame with its markers and scale bar, a band above it with the
// title and a band below it with the legend (items side by side, wrapped into rows) and the
// caption. The picture grows by the bands; its width stays the frame's.
void ComposeMarginPicture(const std::vector<uint8_t>& frame, uint32_t width, uint32_t height, std::vector<uint8_t>& out,
                          uint32_t& outWidth, uint32_t& outHeight) {
    const SceneAnnotations& a = g_SceneAnnotations;
    std::vector<uint8_t> marked = frame;
    ComposeAnnotationsInto(marked.data(), width, height, true);
    std::vector<SceneLegendItem> legend = a.legend;
    legend.insert(legend.end(), g_SceneMarkerLegend.begin(), g_SceneMarkerLegend.end());

    HDC dc = CreateCompatibleDC(nullptr);
    HFONT titleFont = CreateFontW(-30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT legendFont = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT captionFont = CreateFontW(-22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                    CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const int pad = 24;
    const int titleH = a.title.empty() ? 0 : 54;
    // Legend items: a colour box and the text, laid out left to right and wrapped.
    struct Item {
        int x, y;
        std::string text;
        COLORREF color;
    };
    std::vector<Item> items;
    int legendH = 0;
    if (!legend.empty()) {
        SelectObject(dc, legendFont);
        int x = pad;
        int row = 0;
        for (const SceneLegendItem& item : legend) {
            const std::string text = ExpandSceneText(item.text);
            const std::wstring w = SceneWide(text);
            SIZE extent = {};
            GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &extent);
            const int itemW = 26 + extent.cx + 34;
            if (x > pad && x + itemW > static_cast<int>(width) - pad) {
                x = pad;
                ++row;
            }
            items.push_back({x, row * 30, text, item.color});
            x += itemW;
        }
        legendH = (row + 1) * 30 + 14;
    }
    int captionH = 0;
    std::wstring caption;
    if (!a.caption.empty()) {
        caption = SceneWide(ExpandSceneText(a.caption));
        RECT r = {pad, 0, static_cast<LONG>(width) - pad, 0};
        SelectObject(dc, captionFont);
        DrawTextW(dc, caption.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        captionH = r.bottom - r.top + 20;
    }
    const int bottomH = legendH + captionH + ((legendH + captionH) > 0 ? 12 : 0);
    outWidth = width;
    outHeight = height + titleH + bottomH;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(outWidth);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(outHeight);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    out.assign(static_cast<size_t>(outWidth) * outHeight * 4, 0);
    if (dib == nullptr) {
        out = marked;
        outWidth = width;
        outHeight = height;
    } else {
        HGDIOBJ oldBitmap = SelectObject(dc, dib);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        auto* px = static_cast<uint8_t*>(bits);
        for (size_t i = 0; i < out.size(); i += 4) {
            px[i + 0] = 30;
            px[i + 1] = 26;
            px[i + 2] = 24;
            px[i + 3] = 0xFF;
        }
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(px + (static_cast<size_t>(y + titleH) * outWidth) * 4, marked.data() + static_cast<size_t>(y) * width * 4,
                        static_cast<size_t>(width) * 4);
        }
        ScenePainter p;
        p.dc = dc;
        p.width = static_cast<int>(outWidth);
        p.height = static_cast<int>(outHeight);
        if (titleH > 0) {
            p.Text(pad - 4, 10, ExpandSceneText(a.title), RGB(255, 255, 255), titleFont);
        }
        const int legendTop = titleH + static_cast<int>(height) + 14;
        for (const Item& item : items) {
            p.Box(item.x + 8, legendTop + item.y + 12, 7, item.color);
            p.Text(item.x + 26, legendTop + item.y, item.text, RGB(235, 235, 235), legendFont);
        }
        if (!caption.empty()) {
            const int top = legendTop + legendH;
            RECT r = {pad, top, static_cast<LONG>(outWidth) - pad, static_cast<LONG>(outHeight) - 8};
            SelectObject(dc, captionFont);
            SetTextColor(dc, RGB(235, 235, 235));
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, caption.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        }
        GdiFlush();
        std::memcpy(out.data(), bits, out.size());
        for (size_t i = 3; i < out.size(); i += 4) {
            out[i] = 0xFF;
        }
        DeleteObject(SelectObject(dc, oldPen));
        SelectObject(dc, oldBitmap);
        DeleteObject(dib);
    }
    DeleteObject(titleFont);
    DeleteObject(legendFont);
    DeleteObject(captionFont);
    DeleteDC(dc);
}

bool LoadImageBgra(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint8_t>& bgra);

// The annotated final picture and the stage overlays of a frame dissection (frame_dissect
// annotate, stage_overlays). Called once the stages are known.
void WriteDissectExtras(const std::vector<DissectStageRecord>& stages) {
    const uint32_t w = g_DissectWidth;
    const uint32_t h = g_DissectHeight;
    if (g_DissectPrevBgra.size() < static_cast<size_t>(w) * h * 4) {
        return;
    }
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (g_DissectAnnotate) {
        std::vector<uint8_t> annotated(g_DissectPrevBgra.begin(), g_DissectPrevBgra.begin() + static_cast<size_t>(w) * h * 4);
        ComposeAnnotationsInto(annotated.data(), w, h);
        SaveBgraPngWicFast(factory, JoinPath(g_DissectBundleDir, "final_annotated.png"), w, h, annotated.data(), true);
    }
    if (!g_DissectStageOverlays) {
        return;
    }
    EnsureParentDirectories(JoinPath(g_DissectBundleDir, "overlays\\placeholder"));
    const uint32_t tw = g_DissectThumbW;
    const uint32_t th = g_DissectThumbH;
    std::vector<uint8_t> unionMask;
    std::vector<uint8_t> out;
    std::vector<uint8_t> scratch;
    for (const DissectStageRecord& st : stages) {
        unionMask.assign(static_cast<size_t>(tw) * th, 0);
        for (int d = st.firstDraw; d <= st.lastDraw; ++d) {
            const DissectDrawRecord& rec = g_DissectDraws[static_cast<size_t>(d - 1)];
            if (rec.changedPixels == 0) continue;
            uint32_t mw = 0, mh = 0;
            std::vector<uint8_t> mask;
            if (!LoadImageBgra(JoinPath(g_DissectBundleDir, rec.maskRel), mw, mh, mask) || mw != tw || mh != th) {
                continue;
            }
            for (size_t i = 0; i < unionMask.size(); ++i) {
                if (mask[i * 4 + 1] > 0) unionMask[i] = 1;
            }
        }
        out.assign(g_DissectPrevBgra.begin(), g_DissectPrevBgra.begin() + static_cast<size_t>(w) * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t my = (std::min)(th - 1, static_cast<uint32_t>(static_cast<uint64_t>(y) * th / h));
            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t mx = (std::min)(tw - 1, static_cast<uint32_t>(static_cast<uint64_t>(x) * tw / w));
                const size_t mi = static_cast<size_t>(my) * tw + mx;
                uint8_t* px = &out[(static_cast<size_t>(y) * w + x) * 4];
                if (unionMask[mi] == 0) {
                    px[0] = static_cast<uint8_t>(px[0] * 0.22);
                    px[1] = static_cast<uint8_t>(px[1] * 0.22);
                    px[2] = static_cast<uint8_t>(px[2] * 0.22);
                    continue;
                }
                const bool edge = mx == 0 || my == 0 || mx + 1 == tw || my + 1 == th || unionMask[mi - 1] == 0 ||
                                  unionMask[mi + 1] == 0 || unionMask[mi - tw] == 0 || unionMask[mi + tw] == 0;
                if (edge) {
                    px[0] = 255;
                    px[1] = 220;
                    px[2] = 40;
                }
            }
        }
        SceneAnnotations saved = g_SceneAnnotations;
        g_SceneAnnotations = SceneAnnotations();
        char title[400];
        std::snprintf(title, sizeof(title), "%s  draws %d-%d  %s", st.id.c_str(), st.firstDraw, st.lastDraw,
                      st.label.c_str());
        g_SceneAnnotations.title = title;
        const bool overview = g_SceneView.overview;
        g_SceneView.overview = false;
        ComposeAnnotationsInto(out.data(), w, h);
        g_SceneView.overview = overview;
        g_SceneAnnotations = saved;
        char leaf[64];
        std::snprintf(leaf, sizeof(leaf), "overlays\\%s.jpg", st.id.c_str());
        SaveBgraJpegWicFast(factory, JoinPath(g_DissectBundleDir, leaf), w, h, out.data(), scratch, 85);
    }
}

// ---- Contact sheet of a clip ----

// Eight frames of the clip, evenly spaced from the first to the last, in a 4 x 2 grid with the
// time of each.
bool ComposeContactSheet(const std::string& path, const std::vector<std::vector<uint8_t>>& frames,
                         const std::vector<double>& times, uint32_t tw, uint32_t th) {
    if (frames.empty() || tw == 0 || th == 0) {
        return false;
    }
    const int columns = 4;
    const int rows = 2;
    const int gap = 4;
    const int width = columns * static_cast<int>(tw) + (columns - 1) * gap;
    const int height = rows * static_cast<int>(th) + (rows - 1) * gap;
    std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
    const int count = columns * rows;
    std::vector<double> shownTimes;
    for (int i = 0; i < count; ++i) {
        const size_t index = frames.size() == 1 ? 0 : static_cast<size_t>(i) * (frames.size() - 1) / (count - 1);
        const int x0 = (i % columns) * (static_cast<int>(tw) + gap);
        const int y0 = (i / columns) * (static_cast<int>(th) + gap);
        for (uint32_t y = 0; y < th; ++y) {
            std::memcpy(&out[(static_cast<size_t>(y0 + y) * width + x0) * 4], &frames[index][static_cast<size_t>(y) * tw * 4],
                        static_cast<size_t>(tw) * 4);
        }
        shownTimes.push_back(times[index]);
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib != nullptr) {
        HGDIOBJ oldBitmap = SelectObject(dc, dib);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        std::memcpy(bits, out.data(), out.size());
        ScenePainter painter;
        painter.dc = dc;
        painter.width = width;
        painter.height = height;
        HFONT font = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        for (int i = 0; i < count; ++i) {
            char label[32];
            std::snprintf(label, sizeof(label), "%d   t = %.1f s", i + 1, shownTimes[static_cast<size_t>(i)]);
            painter.Text((i % columns) * (static_cast<int>(tw) + gap) + 6, (i / columns) * (static_cast<int>(th) + gap) + 4,
                         label, RGB(255, 255, 255), font);
        }
        GdiFlush();
        std::memcpy(out.data(), bits, out.size());
        DeleteObject(SelectObject(dc, oldPen));
        SelectObject(dc, oldBitmap);
        DeleteObject(dib);
        DeleteObject(font);
    }
    DeleteDC(dc);
    for (size_t i = 3; i < out.size(); i += 4) {
        out[i] = 0xFF;
    }
    return SUCCEEDED(SaveBgraPngWic(path, static_cast<uint32_t>(width), static_cast<uint32_t>(height), out.data()));
}

// ---- Before/after pairs ----

// A PNG (or any WIC format) as BGRA, top-down.
bool LoadImageBgra(const std::string& path, uint32_t& width, uint32_t& height, std::vector<uint8_t>& bgra) {
    const std::wstring wpath = ToWide(path);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(converter->GetSize(&width, &height))) {
        bgra.resize(static_cast<size_t>(width) * height * 4);
        ok = SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bgra.size()), bgra.data()));
    }
    if (converter != nullptr) converter->Release();
    if (frame != nullptr) frame->Release();
    if (decoder != nullptr) decoder->Release();
    if (factory != nullptr) factory->Release();
    return ok;
}

// pair: `left` and `right` (paths as for screenshot) at half size side by side, `left_label` and
// `right_label` in a band above each, an optional `caption` under both; saved as `path`. With
// `middle` (and `middle_label`) three panels at a third of the size.
// `pair` with `fit = height`: panels of different shapes side by side at one height, each keeping
// its shape (a game capture beside a server window, for example). Bands from the top: `title`,
// the panel labels (`<panel>_label` and a second line `<panel>_sublabel`), the panels with `gap`
// pixels between them, `legend` lines, `caption`. In each gap `gap_arrow = true` draws a
// double-headed arrow at mid-height with `gap_above` and `gap_below` wrapped above and below
// it. `box = <panel>, x0, y0, x1, y1, <n>` (repeatable) frames a rectangle given in the source
// picture's pixels and puts a numbered circle on its top-left corner. No text covers a panel.
void RunPairFitStep(const ProbeStep& step) {
    const char* names[3] = {"left", "middle", "right"};
    struct Panel {
        std::string name;
        uint32_t sw = 0, sh = 0, w = 0;
        std::vector<uint8_t> src;
        int x = 0;
    };
    std::vector<Panel> panels;
    bool loaded = true;
    for (const char* name : names) {
        const std::string spec = StepValue(step, name);
        if (spec.empty()) {
            continue;
        }
        Panel p;
        p.name = name;
        loaded = loaded && LoadImageBgra(ResolveOutputPath(spec), p.sw, p.sh, p.src);
        // crop = x0, y0, x1, y1: the same part of every panel, in source pixels.
        int c[4] = {};
        if (loaded && std::sscanf(StepValue(step, "crop").c_str(), "%d , %d , %d , %d", &c[0], &c[1], &c[2], &c[3]) == 4) {
            c[0] = (std::max)(0, c[0]);
            c[1] = (std::max)(0, c[1]);
            c[2] = (std::min)(static_cast<int>(p.sw), c[2]);
            c[3] = (std::min)(static_cast<int>(p.sh), c[3]);
            if (c[2] > c[0] && c[3] > c[1]) {
                const uint32_t cw = static_cast<uint32_t>(c[2] - c[0]), ch = static_cast<uint32_t>(c[3] - c[1]);
                std::vector<uint8_t> part(static_cast<size_t>(cw) * ch * 4);
                for (uint32_t y = 0; y < ch; ++y) {
                    std::memcpy(&part[static_cast<size_t>(y) * cw * 4],
                                &p.src[(static_cast<size_t>(y + c[1]) * p.sw + c[0]) * 4], static_cast<size_t>(cw) * 4);
                }
                p.src.swap(part);
                p.sw = cw;
                p.sh = ch;
            }
        }
        panels.push_back(std::move(p));
    }
    const std::string outPath = ResolveOutputPath(StepValue(step, "path", "pair.png"));
    bool ok = false;
    if (loaded && panels.size() >= 2) {
        uint32_t panelH = static_cast<uint32_t>(std::atoi(StepValue(step, "panel_height", "0").c_str()));
        if (panelH == 0) {
            panelH = panels[0].sh;
            for (const Panel& p : panels) panelH = (std::min)(panelH, p.sh);
        }
        const int gap = std::atoi(StepValue(step, "gap", "6").c_str());
        int width = 0;
        for (Panel& p : panels) {
            p.w = static_cast<uint32_t>(std::lround(static_cast<double>(p.sw) * panelH / p.sh));
            p.x = width;
            width += static_cast<int>(p.w) + gap;
        }
        width -= gap;
        const std::string title = StepValue(step, "title");
        const std::string caption = StepValue(step, "caption");
        const std::vector<std::string> legend = StepValues(step, "legend");
        bool sublabels = false;
        for (const Panel& p : panels) sublabels = sublabels || !StepValue(step, (p.name + "_sublabel").c_str()).empty();

        HDC dc = CreateCompatibleDC(nullptr);
        const auto makeFont = [](int size, int weight) {
            return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        };
        HFONT titleFont = makeFont(28, FW_BOLD);
        HFONT labelFont = makeFont(22, FW_BOLD);
        HFONT subFont = makeFont(17, FW_NORMAL);
        HFONT textFont = makeFont(18, FW_NORMAL);
        HFONT numberFont = makeFont(17, FW_BOLD);
        // The height a text takes when wrapped into a given width.
        const auto measure = [&](const std::string& text, HFONT font, int textWidth, UINT align) {
            if (text.empty()) return 0;
            SelectObject(dc, font);
            const std::wstring w = SceneWide(text);
            RECT r = {0, 0, textWidth, 0};
            DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT | align);
            return static_cast<int>(r.bottom);
        };
        const int titleH = title.empty() ? 0 : 50;
        const int labelH = sublabels ? 66 : 40;
        int legendH = 0;
        for (const std::string& line : legend) legendH += measure(line, textFont, width - 32, DT_LEFT) + 4;
        if (legendH > 0) legendH += 16;
        const int captionH = caption.empty() ? 0 : measure(caption, textFont, width - 32, DT_LEFT) + 20;
        const int panelTop = titleH + labelH;
        const int height = panelTop + static_cast<int>(panelH) + legendH + captionH;

        std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
        for (size_t i = 0; i < out.size(); i += 4) {
            out[i] = 30;
            out[i + 1] = 26;
            out[i + 2] = 24;
        }
        std::vector<uint8_t> scaled;
        for (const Panel& p : panels) {
            scaled.assign(static_cast<size_t>(p.w) * panelH * 4, 0);
            DownscaleBgraBilinear(p.src.data(), p.sw, p.sh, scaled.data(), p.w, panelH);
            for (uint32_t y = 0; y < panelH; ++y) {
                std::memcpy(&out[(static_cast<size_t>(y + panelTop) * width + p.x) * 4], &scaled[static_cast<size_t>(y) * p.w * 4],
                            static_cast<size_t>(p.w) * 4);
            }
        }

        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = -height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib != nullptr) {
            HGDIOBJ oldBitmap = SelectObject(dc, dib);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
            std::memcpy(bits, out.data(), out.size());
            g_SceneBits = static_cast<uint8_t*>(bits);
            ScenePainter painter;
            painter.dc = dc;
            painter.width = width;
            painter.height = height;
            SetBkMode(dc, TRANSPARENT);
            const auto wrapped = [&](const std::string& text, HFONT font, RECT r, COLORREF color, UINT align) {
                SelectObject(dc, font);
                SetTextColor(dc, color);
                const std::wstring w = SceneWide(text);
                DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX | align);
            };
            if (!title.empty()) {
                wrapped(title, titleFont, RECT{16, 9, width - 16, titleH}, RGB(240, 240, 240), DT_LEFT);
            }
            const COLORREF labelColors[3] = {RGB(255, 200, 90), RGB(120, 200, 255), RGB(110, 230, 140)};
            for (size_t i = 0; i < panels.size(); ++i) {
                const Panel& p = panels[i];
                const int slot = p.name == "left" ? 0 : p.name == "middle" ? 1 : 2;
                const std::string label = StepValue(step, (p.name + "_label").c_str());
                const std::string sub = StepValue(step, (p.name + "_sublabel").c_str());
                // A label box over the panel.
                painter.Rect(p.x + 2, titleH + 3, p.x + static_cast<int>(p.w) - 2, panelTop - 4, labelColors[slot], 1);
                wrapped(label, labelFont, RECT{p.x + 12, titleH + 7, p.x + static_cast<int>(p.w) - 8, titleH + 36},
                        labelColors[slot], DT_LEFT | DT_SINGLELINE);
                if (!sub.empty()) {
                    wrapped(sub, subFont, RECT{p.x + 12, titleH + 36, p.x + static_cast<int>(p.w) - 8, panelTop - 6},
                            RGB(220, 220, 220), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }
            if (ToLower(StepValue(step, "gap_arrow")) == "true" && gap >= 40) {
                const std::string above = StepValue(step, "gap_above");
                const std::string below = StepValue(step, "gap_below");
                for (size_t i = 0; i + 1 < panels.size(); ++i) {
                    const int gx0 = panels[i].x + static_cast<int>(panels[i].w);
                    const int gx1 = panels[i + 1].x;
                    const int midY = panelTop + static_cast<int>(panelH) / 2;
                    painter.Arrow(gx0 + 10, midY, gx1 - 10, midY, RGB(120, 220, 255));
                    painter.Arrow(gx1 - 10, midY, gx0 + 10, midY, RGB(120, 220, 255));
                    const int textW = gx1 - gx0 - 12;
                    const int aboveH = measure(above, textFont, textW, DT_CENTER);
                    wrapped(above, textFont, RECT{gx0 + 6, midY - 14 - aboveH, gx1 - 6, midY - 14}, RGB(235, 235, 235),
                            DT_CENTER);
                    wrapped(below, textFont, RECT{gx0 + 6, midY + 16, gx1 - 6, panelTop + static_cast<int>(panelH)},
                            RGB(235, 235, 235), DT_CENTER);
                }
            }
            int boxes = 0;
            for (const std::string& spec : StepValues(step, "box")) {
                char panelName[16] = {};
                double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                char number[16] = {};
                if (std::sscanf(spec.c_str(), " %15[a-z] , %lf , %lf , %lf , %lf , %15s", panelName, &x0, &y0, &x1, &y1,
                                number) < 5) {
                    continue;
                }
                const auto it = std::find_if(panels.begin(), panels.end(), [&](const Panel& p) { return p.name == panelName; });
                if (it == panels.end()) continue;
                const double scale = static_cast<double>(panelH) / it->sh;
                const int bx0 = it->x + static_cast<int>(x0 * scale), by0 = panelTop + static_cast<int>(y0 * scale);
                const int bx1 = it->x + static_cast<int>(x1 * scale), by1 = panelTop + static_cast<int>(y1 * scale);
                painter.Rect(bx0, by0, bx1, by1, RGB(255, 220, 60), 2);
                if (number[0] != 0) {
                    const int r = 13;
                    const int cx = (std::max)(it->x + r + 2, (std::min)(bx0, it->x + static_cast<int>(it->w) - r - 2));
                    const int cy = (std::max)(panelTop + r + 2, by0);
                    HBRUSH fill = CreateSolidBrush(RGB(255, 220, 60));
                    HGDIOBJ oldBrush = SelectObject(dc, fill);
                    painter.Pen(RGB(0, 0, 0), 2);
                    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
                    SelectObject(dc, oldBrush);
                    DeleteObject(fill);
                    wrapped(number, numberFont, RECT{cx - r, cy - r, cx + r, cy + r}, RGB(0, 0, 0),
                            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
                ++boxes;
            }
            int y = panelTop + static_cast<int>(panelH) + (legendH > 0 ? 10 : 0);
            for (const std::string& line : legend) {
                const int h = measure(line, textFont, width - 32, DT_LEFT);
                wrapped(line, textFont, RECT{16, y, width - 16, y + h}, RGB(255, 225, 120), DT_LEFT);
                y += h + 4;
            }
            if (!caption.empty()) {
                y = panelTop + static_cast<int>(panelH) + legendH + 10;
                wrapped(caption, textFont, RECT{16, y, width - 16, height - 4}, RGB(235, 235, 235), DT_LEFT);
            }
            GdiFlush();
            std::memcpy(out.data(), bits, out.size());
            for (size_t i = 3; i < out.size(); i += 4) {
                out[i] = 0xFF;
            }
            g_SceneBits = nullptr;
            DeleteObject(SelectObject(dc, oldPen));
            SelectObject(dc, oldBitmap);
            DeleteObject(dib);
            ok = SUCCEEDED(SaveBgraPngWic(outPath, static_cast<uint32_t>(width), static_cast<uint32_t>(height), out.data()));
            WriteLogLine("\"event\":\"pair_fit\",\"step\":" + std::to_string(step.order) + ",\"width\":" +
                         std::to_string(width) + ",\"height\":" + std::to_string(height) + ",\"boxes\":" +
                         std::to_string(boxes));
        }
        for (HFONT f : {titleFont, labelFont, subFont, textFont, numberFont}) DeleteObject(f);
        DeleteDC(dc);
    }
    WriteLogLine("\"event\":\"pair\",\"step\":" + std::to_string(step.order) + ",\"path\":\"" + JsonEscape(outPath) +
                 "\",\"ok\":" + (ok ? "true" : "false") + ",\"loaded\":" + (loaded ? "true" : "false"));
}

void RunPairStep(const ProbeStep& step) {
    if (ToLower(StepValue(step, "fit")) == "height") {
        RunPairFitStep(step);
        return;
    }
    const std::string leftPath = ResolveOutputPath(StepValue(step, "left"));
    const std::string rightPath = ResolveOutputPath(StepValue(step, "right"));
    const std::string middleSpec = StepValue(step, "middle");
    const std::string outPath = ResolveOutputPath(StepValue(step, "path", "pair.png"));
    uint32_t lw = 0, lh = 0, rw = 0, rh = 0, mw = 0, mh = 0;
    std::vector<uint8_t> left, right, middle;
    const bool three = !middleSpec.empty();
    const bool loaded = LoadImageBgra(leftPath, lw, lh, left) && LoadImageBgra(rightPath, rw, rh, right) &&
                        (!three || LoadImageBgra(ResolveOutputPath(middleSpec), mw, mh, middle));
    bool ok = false;
    if (loaded) {
        // Two panels at half size, three at a third.
        const uint32_t panels = three ? 3 : 2;
        const uint32_t halfW = (std::max)((std::max)(lw, rw), mw) / panels;
        const uint32_t halfH = (std::max)((std::max)(lh, rh), mh) / panels;
        const uint32_t gap = 6;
        const std::string caption = StepValue(step, "caption");
        const uint32_t captionH = caption.empty() ? 0 : 64;
        const uint32_t labelH = 40;
        const uint32_t width = halfW * panels + gap * (panels - 1);
        const uint32_t height = labelH + halfH + captionH;
        std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4, 0);
        std::vector<uint8_t> half(static_cast<size_t>(halfW) * halfH * 4);
        const auto place = [&](const std::vector<uint8_t>& src, uint32_t sw, uint32_t sh, uint32_t x0) {
            DownscaleBgraBilinear(src.data(), sw, sh, half.data(), halfW, halfH);
            for (uint32_t y = 0; y < halfH; ++y) {
                std::memcpy(&out[(static_cast<size_t>(y + labelH) * width + x0) * 4], &half[static_cast<size_t>(y) * halfW * 4],
                            static_cast<size_t>(halfW) * 4);
            }
        };
        place(left, lw, lh, 0);
        if (three) {
            place(middle, mw, mh, halfW + gap);
        }
        place(right, rw, rh, (halfW + gap) * (panels - 1));
        for (size_t i = 3; i < out.size(); i += 4) {
            out[i] = 0xFF;
        }
        // Labels and caption through a GDI section.
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = static_cast<LONG>(width);
        bmi.bmiHeader.biHeight = -static_cast<LONG>(height);
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib != nullptr) {
            HGDIOBJ oldBitmap = SelectObject(dc, dib);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
            std::memcpy(bits, out.data(), out.size());
            g_SceneBits = static_cast<uint8_t*>(bits);
            ScenePainter painter;
            painter.dc = dc;
            painter.width = static_cast<int>(width);
            painter.height = static_cast<int>(height);
            HFONT font = CreateFontW(-22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                     CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HFONT captionFont = CreateFontW(-19, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY,
                                            DEFAULT_PITCH, L"Segoe UI");
            const std::string labels[3] = {StepValue(step, "left_label", "before"), StepValue(step, "middle_label"),
                                           StepValue(step, "right_label", "after")};
            const COLORREF colors[3] = {RGB(255, 200, 90), RGB(120, 200, 255), RGB(110, 230, 140)};
            for (uint32_t i = 0; i < panels; ++i) {
                const int slot = three ? static_cast<int>(i) : (i == 0 ? 0 : 2);
                const int x0 = static_cast<int>((halfW + gap) * i);
                painter.Text(x0 + 12, 7, labels[slot], colors[slot], font);
            }
            if (!caption.empty()) {
                const std::wstring w = SceneWide(caption);
                RECT r = {16, static_cast<LONG>(labelH + halfH) + 8, static_cast<LONG>(width) - 16, static_cast<LONG>(height) - 4};
                SelectObject(dc, captionFont);
                SetTextColor(dc, RGB(235, 235, 235));
                SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, w.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
            }
            GdiFlush();
            std::memcpy(out.data(), bits, out.size());
            for (size_t i = 3; i < out.size(); i += 4) {
                out[i] = 0xFF;
            }
            g_SceneBits = nullptr;
            DeleteObject(SelectObject(dc, oldPen));
            SelectObject(dc, oldBitmap);
            DeleteObject(dib);
            DeleteObject(font);
            DeleteObject(captionFont);
        }
        DeleteDC(dc);
        ok = SUCCEEDED(SaveBgraPngWic(outPath, width, height, out.data()));
    }
    WriteLogLine("\"event\":\"pair\",\"step\":" + std::to_string(step.order) + ",\"path\":\"" + JsonEscape(outPath) +
                 "\",\"ok\":" + (ok ? "true" : "false") + ",\"loaded\":" + (loaded ? "true" : "false"));
}

// ---- Steps ----

// ---------------------------------------------------------------------------
// Deliberately wrong client reports (client_report, multiplayer client only)
// ---------------------------------------------------------------------------
//
// The step calls one method of the client's server interface (g_Server of freelancer.exe, in a
// multiplayer client an object of RemoteServer.dll, derived from its IServerImpl) with the session id the client uses
// (s_PlayerConnectionID), through RemoteServer.dll's exports, `count` times in one frame. It
// sends only when the client's last DirectPlay connect named host 127.0.0.1 and the object's
// vtable lies in RemoteServer.dll; otherwise it logs `client_report` with `ok` false and the reason and counts
// `client_report_refused`. Values: an object id is a number, `own_ship` (the id of the client's
// last position report) or `id:<nickname>` (CreateID); a float a number, `nan` or `bits:<hex>`; a
// position `x, y, z`, `own` (the last position report's) or `own_ahead:<m>` (that far along the
// ship's nose). Reports and keys (defaults in brackets):
//   obj_collision: source [own_ship], source_sub [1], target, target_sub [1], damage
//   badlands_collision: badlands [0], object, sub [1]
//   munition: munition, attacker [own_ship], object, sub [1], hit_pos [own]
//   obj_update: object [own_ship], orientation [own] (w, x, y, z), pos [own], time_add [0] (seconds
//     after the last report's time), throttle [own], with step_ahead (metres along the nose) and
//     step_time (seconds) added per repeat
//   mine: system, pos [own], loot, secondary, quantity
//   hail: ship, target [0], system [0]; launch_complete: base [0], object;
//   jump_in_complete: system, object
//   hull_status: value; add_item: arch, hardpoint [""], amount [1], health [1], mounted [0];
//   remove_item: equip, amount [1]; set_cash: cash; change_cash: delta;
//   good_buy / good_sell: base, good, amount; dock: base
// Logged as `client_report` (report, count, the values sent) and counted as `client_report` and
// `client_report.<report>`.

struct ClientReportAccess {
    bool resolved = false;
    void* const* server = nullptr;            // &g_Server
    const unsigned int* connection = nullptr;  // &s_PlayerConnectionID
};
ClientReportAccess g_ClientReport;

unsigned int ReportId(const std::string& text) {
    const std::string value = Trim(text);
    if (value == "own_ship") {
        return g_RemoteServer.lastUpdate.objectId;
    }
    if (value.rfind("id:", 0) == 0) {
        const auto createId = reinterpret_cast<FnCreateIdProbe>(
            GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
        return createId != nullptr ? createId(Trim(value.substr(3)).c_str()) : 0;
    }
    return static_cast<unsigned int>(std::strtoul(value.c_str(), nullptr, 0));
}

unsigned int ReportFloatBits(const std::string& text) {
    const std::string value = ToLower(Trim(text));
    if (value == "nan") {
        return 0x7fc00000u;
    }
    if (value.rfind("bits:", 0) == 0) {
        return static_cast<unsigned int>(std::strtoul(value.c_str() + 5, nullptr, 16));
    }
    const float number = static_cast<float>(std::atof(value.c_str()));
    unsigned int bits = 0;
    std::memcpy(&bits, &number, 4);
    return bits;
}

float ReportFloat(const std::string& text) {
    const unsigned int bits = ReportFloatBits(text);
    float value = 0.0f;
    std::memcpy(&value, &bits, 4);
    return value;
}

// The nose of the last position report: the ship's -z axis turned by its orientation.
void ReportNose(double out[3]) {
    const float* q = g_RemoteServer.lastUpdate.orientation;
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    out[0] = -(2.0 * (x * z + w * y));
    out[1] = -(2.0 * (y * z - w * x));
    out[2] = -(1.0 - 2.0 * (x * x + y * y));
}

bool ReportPosition(const std::string& text, float out[3]) {
    const std::string value = Trim(text);
    const float* own = g_RemoteServer.lastUpdate.position;
    if (value == "own" || value.rfind("own_ahead:", 0) == 0) {
        const double ahead = value == "own" ? 0.0 : std::atof(value.c_str() + 10);
        double nose[3] = {};
        ReportNose(nose);
        for (int axis = 0; axis < 3; ++axis) {
            out[axis] = static_cast<float>(own[axis] + ahead * nose[axis]);
        }
        return g_RemoteServer.updates > 0;
    }
    return std::sscanf(value.c_str(), "%f , %f , %f", &out[0], &out[1], &out[2]) == 3;
}

template <typename Fn>
Fn RemoteServerExport(const char* name) {
    return reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleA("remoteserver.dll"), name));
}

void ResolveClientReportAccess() {
    if (g_ClientReport.resolved || g_ProbeRole != "client") {
        return;
    }
    g_ClientReport.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    g_ClientReport.server = reinterpret_cast<void* const*>(ResolvePdbGlobalAddress(exe, "g_Server"));
    g_ClientReport.connection =
        reinterpret_cast<const unsigned int*>(ResolvePdbGlobalAddress(exe, "s_PlayerConnectionID"));
}

// Client role, every frame: keeps the position-report hook on the client's server object.
void ClientReportTick() {
    if (g_ProbeRole != "client" || g_RemoteServer.slot < 0) {
        return;
    }
    ResolveClientReportAccess();
    if (g_ClientReport.server != nullptr) {
        KeepRemoteObjUpdateHooked(*g_ClientReport.server);
    }
}

void RunClientReport(const ProbeStep& step) {
    const std::string report = ToLower(Trim(StepValue(step, "report")));
    const int count = (std::max)(1, std::atoi(StepValue(step, "count", "1").c_str()));
    ResolveClientReportAccess();
    void* server = g_ClientReport.server != nullptr ? *g_ClientReport.server : nullptr;
    const unsigned int session = g_ClientReport.connection != nullptr ? *g_ClientReport.connection : 0;
    std::string refused;
    if (g_ProbeRole != "client") {
        refused = "not a multiplayer client";
    } else if (g_LastConnectHost.find("hostname=127.0.0.1;") == std::string::npos) {
        refused = "server address is not 127.0.0.1";
    } else if (!IsRemoteServerObject(server)) {
        refused = "no RemoteServer.dll server interface";
    } else if (session == 0) {
        refused = "no session id";
    }
    if (!refused.empty()) {
        WriteLogLine("\"event\":\"client_report\",\"report\":\"" + JsonEscape(report) + "\",\"ok\":false,\"refused\":\"" +
                     JsonEscape(refused) + "\",\"host\":\"" + JsonEscape(g_LastConnectHost) + "\",\"step\":" +
                     std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("client_report_refused");
        return;
    }

    using FnInfoSession = void(__fastcall*)(void*, void*, const void*, unsigned int);
    char detail[400] = {};
    bool known = true;
    if (report == "obj_collision") {
        struct {
            unsigned int sourceId;
            unsigned short sourceSub, pad06;
            unsigned int targetId;
            unsigned short targetSub, pad0e;
            unsigned int damageBits;
        } info = {ReportId(StepValue(step, "source", "own_ship")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "source_sub", "1").c_str())), 0,
                  ReportId(StepValue(step, "target")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "target_sub", "1").c_str())), 0,
                  ReportFloatBits(StepValue(step, "damage", "0"))};
        const auto fn = RemoteServerExport<FnInfoSession>("?SPObjCollision@IServerImpl@@UAEXABUSPObjCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"source\":%u,\"target\":%u,\"damage_bits\":\"0x%08x\"", info.sourceId,
                      info.targetId, info.damageBits);
    } else if (report == "badlands_collision") {
        struct {
            unsigned int badlandsId;
            unsigned int objectId;
            unsigned short sub, pad;
        } info = {ReportId(StepValue(step, "badlands", "0")), ReportId(StepValue(step, "object")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "sub", "1").c_str())), 0};
        const auto fn = RemoteServerExport<FnInfoSession>(
            "?SPBadLandsObjCollision@IServerImpl@@UAEXABUSPBadLandsObjCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"object\":%u", info.objectId);
    } else if (report == "munition") {
        float hit[3] = {};
        ReportPosition(StepValue(step, "hit_pos", "own"), hit);
        struct {
            unsigned int munition;
            unsigned int attacker;
            unsigned int objectId;
            unsigned short sub, pad;
            float hitPos[3];
        } info = {ReportId(StepValue(step, "munition")), ReportId(StepValue(step, "attacker", "own_ship")),
                  ReportId(StepValue(step, "object")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "sub", "1").c_str())), 0,
                  {hit[0], hit[1], hit[2]}};
        const auto fn = RemoteServerExport<FnInfoSession>(
            "?SPMunitionCollision@IServerImpl@@UAEXABUSPMunitionCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"munition\":%u,\"attacker\":%u,\"object\":%u,\"hit_pos\":[%.1f,%.1f,%.1f]",
                      info.munition, info.attacker, info.objectId, hit[0], hit[1], hit[2]);
    } else if (report == "obj_update") {
        MtObjUpdateInfo info = g_RemoteServer.lastUpdate;
        info.objectId = ReportId(StepValue(step, "object", "own_ship"));
        const std::string orientation = Trim(StepValue(step, "orientation", "own"));
        if (orientation != "own") {
            std::sscanf(orientation.c_str(), "%f , %f , %f , %f", &info.orientation[0], &info.orientation[1],
                        &info.orientation[2], &info.orientation[3]);
        }
        float pos[3] = {};
        ReportPosition(StepValue(step, "pos", "own"), pos);
        const std::string throttle = Trim(StepValue(step, "throttle", "own"));
        if (throttle != "own") {
            info.throttleBits = ReportFloatBits(throttle);
        }
        const double time = g_RemoteServer.lastUpdate.timestamp + std::atof(StepValue(step, "time_add", "0").c_str());
        const double stepAhead = std::atof(StepValue(step, "step_ahead", "0").c_str());
        const double stepTime = std::atof(StepValue(step, "step_time", "0").c_str());
        double nose[3] = {};
        ReportNose(nose);
        const auto fn = RemoteServerExport<FnRemoteObjUpdate>("?SPObjUpdate@IServerImpl@@UAEXABUSPObjUpdateInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            for (int axis = 0; axis < 3; ++axis) {
                info.position[axis] = static_cast<float>(pos[axis] + stepAhead * i * nose[axis]);
            }
            info.timestamp = time + stepTime * i;
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail),
                      "\"object\":%u,\"orientation\":[%.3f,%.3f,%.3f,%.3f],\"pos\":[%.1f,%.1f,%.1f],\"time\":%.3f,"
                      "\"last_time\":%.3f,\"step_ahead\":%.1f,\"step_time\":%.3f",
                      info.objectId, info.orientation[0], info.orientation[1], info.orientation[2], info.orientation[3],
                      pos[0], pos[1], pos[2], time, g_RemoteServer.lastUpdate.timestamp, stepAhead, stepTime);
    } else if (report == "mine") {
        float pos[3] = {};
        ReportPosition(StepValue(step, "pos", "own"), pos);
        const unsigned int system = ReportId(StepValue(step, "system"));
        const unsigned int loot = ReportId(StepValue(step, "loot", "0"));
        const unsigned int secondary = ReportId(StepValue(step, "secondary", "0"));
        const unsigned int quantity = ReportId(StepValue(step, "quantity", "1"));
        using FnMine = void(__fastcall*)(void*, void*, unsigned int, const float*, unsigned int, unsigned int,
                                         unsigned int, unsigned int);
        const auto fn = RemoteServerExport<FnMine>("?MineAsteroid@IServerImpl@@UAEXIABVVector@@IIII@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, system, pos, loot, secondary, quantity, session);
        }
        std::snprintf(detail, sizeof(detail), "\"system\":%u,\"pos\":[%.1f,%.1f,%.1f],\"loot\":%u,\"secondary\":%u,\"quantity\":%u",
                      system, pos[0], pos[1], pos[2], loot, secondary, quantity);
    } else if (report == "hail" || report == "launch_complete" || report == "jump_in_complete") {
        unsigned int a = 0;
        unsigned int b = 0;
        unsigned int c = 0;
        if (report == "hail") {
            a = ReportId(StepValue(step, "ship"));
            b = ReportId(StepValue(step, "target", "0"));
            c = ReportId(StepValue(step, "system", "0"));
            using FnHail = void(__fastcall*)(void*, void*, unsigned int, unsigned int, unsigned int);
            const auto fn = RemoteServerExport<FnHail>("?Hail@IServerImpl@@UAEXIII@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, a, b, c);
            }
        } else {
            a = ReportId(StepValue(step, report == "launch_complete" ? "base" : "system", "0"));
            b = ReportId(StepValue(step, "object"));
            using FnTwo = void(__fastcall*)(void*, void*, unsigned int, unsigned int);
            const auto fn = RemoteServerExport<FnTwo>(report == "launch_complete" ? "?LaunchComplete@IServerImpl@@UAEXII@Z"
                                                                                : "?JumpInComplete@IServerImpl@@UAEXII@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, a, b);
            }
        }
        std::snprintf(detail, sizeof(detail), "\"a\":%u,\"b\":%u,\"c\":%u", a, b, c);
    } else if (report == "hull_status") {
        const float value = ReportFloat(StepValue(step, "value", "1"));
        using FnHull = void(__fastcall*)(void*, void*, float, unsigned int);
        const auto fn = RemoteServerExport<FnHull>("?ReqHullStatus@IServerImpl@@UAEXMI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, value, session);
        }
        std::snprintf(detail, sizeof(detail), "\"value\":%.3f", value);
    } else if (report == "add_item") {
        const unsigned int arch = ReportId(StepValue(step, "arch"));
        const std::string hardpoint = Trim(StepValue(step, "hardpoint"));
        const int amount = std::atoi(StepValue(step, "amount", "1").c_str());
        const float health = ReportFloat(StepValue(step, "health", "1"));
        const unsigned char mounted = static_cast<unsigned char>(std::atoi(StepValue(step, "mounted", "0").c_str()));
        using FnAdd = void(__fastcall*)(void*, void*, unsigned int, const char*, int, float, unsigned char, unsigned int);
        const auto fn = RemoteServerExport<FnAdd>("?ReqAddItem@IServerImpl@@UAEXIPBDHMEI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, arch, hardpoint.c_str(), amount, health, mounted, session);
        }
        std::snprintf(detail, sizeof(detail), "\"arch\":%u,\"hardpoint\":\"%s\",\"amount\":%d", arch,
                      JsonEscape(hardpoint).c_str(), amount);
    } else if (report == "remove_item") {
        const unsigned short equip = static_cast<unsigned short>(ReportId(StepValue(step, "equip")));
        const int amount = std::atoi(StepValue(step, "amount", "1").c_str());
        using FnRemove = void(__fastcall*)(void*, void*, unsigned short, int, unsigned int);
        const auto fn = RemoteServerExport<FnRemove>("?ReqRemoveItem@IServerImpl@@UAEXGHI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, equip, amount, session);
        }
        std::snprintf(detail, sizeof(detail), "\"equip\":%u,\"amount\":%d", equip, amount);
    } else if (report == "set_cash" || report == "change_cash") {
        const int value = std::atoi(StepValue(step, report == "set_cash" ? "cash" : "delta", "0").c_str());
        using FnCash = void(__fastcall*)(void*, void*, int, unsigned int);
        const auto fn = RemoteServerExport<FnCash>(report == "set_cash" ? "?ReqSetCash@IServerImpl@@UAEXHI@Z"
                                                                       : "?ReqChangeCash@IServerImpl@@UAEXHI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, value, session);
        }
        std::snprintf(detail, sizeof(detail), "\"value\":%d", value);
    } else if (report == "good_buy" || report == "good_sell") {
        const unsigned int base = ReportId(StepValue(step, "base"));
        const unsigned int good = ReportId(StepValue(step, "good"));
        const unsigned int amount = ReportId(StepValue(step, "amount", "1"));
        if (report == "good_buy") {
            const unsigned int info[4] = {base, 0, good, amount};
            const auto fn = RemoteServerExport<FnInfoSession>("?GFGoodBuy@IServerImpl@@UAEXABUGFGoodBuyInfo@@I@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, info, session);
            }
        } else {
            const unsigned int info[3] = {base, good, amount};
            const auto fn = RemoteServerExport<FnInfoSession>("?GFGoodSell@IServerImpl@@UAEXABUGFGoodSellInfo@@I@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, info, session);
            }
        }
        std::snprintf(detail, sizeof(detail), "\"base\":%u,\"good\":%u,\"amount\":%u", base, good, amount);
    } else if (report == "dock") {
        const unsigned int base = ReportId(StepValue(step, "base"));
        using FnDock = void(__fastcall*)(void*, void*, const unsigned int*, const unsigned int*);
        const auto fn = RemoteServerExport<FnDock>("?Dock@IServerImpl@@UAEXABI0@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &base, &session);
        }
        std::snprintf(detail, sizeof(detail), "\"base\":%u", base);
    } else {
        known = false;
    }
    WriteLogLine("\"event\":\"client_report\",\"report\":\"" + JsonEscape(report) + "\",\"ok\":" +
                 (known ? "true" : "false") + ",\"count\":" + std::to_string(count) + ",\"session\":" +
                 std::to_string(session) + (detail[0] != '\0' ? std::string(",") + detail : std::string()) +
                 ",\"step\":" + std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
    if (known) {
        CountGameEvent("client_report");
        CountGameEvent("client_report." + report);
    }
}

// ids_text: the texts of string ids as the client finds them. The modules are the resource DLLs
// the client has loaded, in the order of its list (the high word of an id indexes it), and each
// text is read as
// GetIDsStringWWithRawFallback reads it: the string table entry, else the resource of type 23
// with the same number. Logs `ids_text` per id with `module` (index), `kind` (`string`, `html`,
// `none`), `length` and `text` (UTF-8, cut at 2000 characters); counts `ids_text.empty` for each
// id with no text.
void RunIdsTextStep(const ProbeStep& step) {
    // The client's list: resources.dll (WinMain), then the DLL lines of freelancer.ini's
    // [Resources] in their order; a DLL that is not loaded keeps its index with no module.
    static std::vector<std::string> s_ModuleNames;
    static bool s_Resolved = false;
    if (!s_Resolved) {
        s_Resolved = true;
        s_ModuleNames.push_back("resources.dll");
        std::ifstream ini(GetExeDir() + "\\freelancer.ini");
        std::string line;
        bool inResources = false;
        while (std::getline(ini, line)) {
            const std::string trimmed = Trim(line.substr(0, line.find(';')));
            if (!trimmed.empty() && trimmed[0] == '[') {
                inResources = ToLower(trimmed) == "[resources]";
                continue;
            }
            const size_t eq = trimmed.find('=');
            if (inResources && eq != std::string::npos && ToLower(Trim(trimmed.substr(0, eq))) == "dll") {
                s_ModuleNames.push_back(Trim(trimmed.substr(eq + 1)));
            }
        }
        std::string names;
        for (const std::string& name : s_ModuleNames) {
            names += (names.empty() ? "\"" : ",\"") + JsonEscape(name) + "\"";
        }
        WriteLogLine("\"event\":\"ids_text_access\",\"modules\":[" + names + "]");
    }
    std::vector<std::string> ids;
    for (const std::string& value : StepValues(step, "ids")) {
        size_t start = 0;
        while (start <= value.size()) {
            const size_t comma = value.find(',', start);
            const std::string part = Trim(value.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!part.empty()) ids.push_back(part);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    const size_t moduleCount = s_ModuleNames.size();
    for (const std::string& idText : ids) {
        const unsigned int id = static_cast<unsigned int>(std::strtoul(idText.c_str(), nullptr, 0));
        const unsigned int index = id >> 16;
        const unsigned int local = id & 0xffff;
        HMODULE module = index < moduleCount ? GetModuleHandleA(s_ModuleNames[index].c_str()) : nullptr;
        std::wstring text;
        std::string kind = "none";
        if (module != nullptr) {
            HRSRC info = FindResourceExA(module, MAKEINTRESOURCEA(6), MAKEINTRESOURCEA((local >> 4) + 1), 0);
            const unsigned short* cursor = info != nullptr
                ? static_cast<const unsigned short*>(LockResource(LoadResource(module, info))) : nullptr;
            if (cursor != nullptr) {
                for (unsigned int entry = local & 0xf; entry != 0; --entry) cursor += cursor[0] + 1;
                if (cursor[0] != 0) {
                    text.assign(reinterpret_cast<const wchar_t*>(cursor + 1), cursor[0]);
                    kind = "string";
                }
            }
            if (text.empty()) {
                HRSRC raw = FindResourceExA(module, MAKEINTRESOURCEA(0x17), MAKEINTRESOURCEA(local), 0);
                if (raw != nullptr) {
                    const wchar_t* data = static_cast<const wchar_t*>(LockResource(LoadResource(module, raw)));
                    const DWORD words = SizeofResource(module, raw) / 2;
                    if (data != nullptr && words != 0) {
                        text.assign(data, words);
                        kind = "html";
                    }
                }
            }
        }
        const size_t length = text.size();
        if (text.size() > 2000) text.resize(2000);
        char moduleFile[MAX_PATH] = {};
        if (module != nullptr) GetModuleFileNameA(module, moduleFile, MAX_PATH);
        const char* moduleName = std::strrchr(moduleFile, '\\');
        moduleName = moduleName != nullptr ? moduleName + 1 : moduleFile;
        WriteLogLine("\"event\":\"ids_text\",\"id\":" + std::to_string(id) + ",\"module\":" + std::to_string(index) +
                     ",\"module_count\":" + std::to_string(moduleCount) + ",\"module_file\":\"" + JsonEscape(moduleName) +
                     "\",\"module_loaded\":" + (module != nullptr ? "true" : "false") + ",\"kind\":\"" + kind +
                     "\",\"length\":" + std::to_string(length) + ",\"text\":\"" + JsonEscape(WideToUtf8(text.c_str())) +
                     "\",\"step\":" + std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("ids_text");
        if (length == 0) CountGameEvent("ids_text.empty");
    }
}

void RunSceneStep(const ProbeStep& step) {
    if (step.sceneAction == "client_report") {
        RunClientReport(step);
        return;
    }
    if (step.sceneAction == "window") {
        RunWindowStep(step);
        return;
    }
    const std::string action = step.sceneAction;
    if (action == "camera") {
        SceneCameraSpec c;
        c.mode = ToLower(StepValue(step, "mode", "game"));
        c.target = StepValue(step, "target");
        c.hasCenter = ParseTriple(StepValue(step, "center"), c.center);
        c.radius = std::atof(StepValue(step, "radius", "30000").c_str());
        ParseTriple(StepValue(step, "pos"), c.pos);
        ParseTriple(StepValue(step, "look_at"), c.lookAt);
        c.distance = std::atof(StepValue(step, "distance", "60").c_str());
        c.yaw = std::atof(StepValue(step, "yaw", "0").c_str());
        c.pitch = std::atof(StepValue(step, "pitch", "15").c_str());
        c.spin = std::atof(StepValue(step, "spin", "0").c_str());
        c.height = std::atof(StepValue(step, "height", "15").c_str());
        c.fov = std::atof(StepValue(step, "fov", "0").c_str());
        c.startMs = ProbeClockMs();
        c.targetFrame = ToLower(StepValue(step, "frame", "world")) == "target";
        // lock_target = true: the object the target names now (nearest:ship) stays the target.
        if (ToLower(StepValue(step, "lock_target", "false")) == "true" && !c.target.empty()) {
            const unsigned int id = SceneObjectOf(c.target);
            if (id != 0) {
                c.target = "obj:" + std::to_string(id);
            }
        }
        if (c.mode == "overview" && !c.hasCenter && c.target.empty()) {
            c.target = "player";
        }
        g_SceneCamera = c;
        PatchActiveCamera();
        char msg[300];
        std::snprintf(msg, sizeof(msg), "\"event\":\"camera\",\"step\":%d,\"mode\":\"%s\",\"target\":\"%s\",\"ok\":%s,\"frame\":%d",
                      step.order, JsonEscape(c.mode).c_str(), JsonEscape(c.target).c_str(),
                      g_SceneAccess.ok ? "true" : "false", g_TotalFrames);
        WriteLogLine(msg);
        return;
    }
    if (action == "marker") {
        const std::string clear = StepValue(step, "clear");
        if (!clear.empty()) {
            auto& markers = g_SceneAnnotations.markers;
            if (ToLower(clear) == "true" || clear == "all") {
                markers.clear();
            } else {
                markers.erase(std::remove_if(markers.begin(), markers.end(),
                                             [&](const SceneMarker& m) { return m.id == clear; }),
                              markers.end());
            }
            WriteLogLine("\"event\":\"marker\",\"step\":" + std::to_string(step.order) + ",\"cleared\":\"" +
                         JsonEscape(clear) + "\"");
            return;
        }
        SceneMarker m;
        m.kind = ToLower(StepValue(step, "kind", "box"));
        m.id = StepValue(step, "id", m.kind + std::to_string(step.order));
        m.at = StepValue(step, "at");
        m.to = StepValue(step, "to");
        m.text = StepValue(step, "label");
        m.color = ParseSceneColor(StepValue(step, "color"), m.color);
        m.size = std::atoi(StepValue(step, "size", m.kind == "box" ? "14" : "18").c_str());
        m.radius = std::atof(StepValue(step, "radius", "0").c_str());
        m.labels = ToLower(StepValue(step, "labels", "false")) == "true";
        m.hardpoints = SplitCommaList(StepValue(step, "hardpoints"));
        m.control = StepValue(step, "control");
        m.types = SplitCommaList(StepValue(step, "types"));
        m.scaled = ToLower(StepValue(step, "scaled", "false")) == "true";
        m.fresh = ToLower(StepValue(step, "fresh", "false")) == "true";
        m.picks = ToLower(StepValue(step, "picks", "false")) == "true";
        m.freshColor = ParseSceneColor(StepValue(step, "fresh_color"), m.freshColor);
        m.alertColor = ParseSceneColor(StepValue(step, "alert_color"), m.alertColor);
        m.labelNames = ToLower(StepValue(step, "labels", "false")) == "name";
        m.labelMode = ToLower(StepValue(step, "labels", "false"));
        if (m.labelMode != "type" && m.labelMode != "faction_type") {
            m.labelMode.clear();
        }
        m.labels = m.labels || m.labelNames || !m.labelMode.empty();
        m.labelsSkip = StepValue(step, "labels_skip");
        m.file = StepValue(step, "file");
        if (m.kind == "surface") {
            m.hardpoints = SplitCommaList(StepValue(step, "only"));
        }
        m.part = StepValue(step, "part", "Root");
        m.player = ToLower(StepValue(step, "player", "false")) == "true";
        m.missing = ToLower(StepValue(step, "missing", "false")) == "true";
        m.lines = ToLower(StepValue(step, "lines", "false")) == "true";
        m.filter = StepValue(step, "filter");
        for (const auto& kv : step.rawKeys) {
            if (kv.first.rfind("color_", 0) == 0 && kv.first != "color_by") {
                m.keyColors[kv.first.substr(6)] = ParseSceneColor(kv.second, RGB(255, 255, 255));
            }
        }
        for (const std::string& kindName : SplitCommaList(ToLower(StepValue(step, "dashed")))) {
            m.dashed.insert(kindName);
        }
        m.numbers = ToLower(StepValue(step, "numbers"));
        m.fill = std::atof(StepValue(step, "fill", "0").c_str());
        m.width = std::atoi(StepValue(step, "width", "2").c_str());
        m.colorBy = ToLower(StepValue(step, "color_by"));
        m.newSeconds = std::atof(StepValue(step, "new_seconds", "0").c_str());
        m.newColor = ParseSceneColor(StepValue(step, "new_color"), m.newColor);
        m.setMs = ProbeClockMs();
        if (m.kind == "track") {
            g_PlayerTrackOn = true;
        }
        if (m.fresh) {
            for (unsigned int id : SceneScan(0x7f0000u)) {
                m.baseline.insert(id);
            }
        }
        const std::string offset = StepValue(step, "offset");
        if (!offset.empty()) {
            std::sscanf(offset.c_str(), "%d , %d", &m.offsetX, &m.offsetY);
        }
        auto& markers = g_SceneAnnotations.markers;
        markers.erase(std::remove_if(markers.begin(), markers.end(), [&](const SceneMarker& old) { return old.id == m.id; }),
                      markers.end());
        markers.push_back(m);
        // The view the markers are projected with is recorded by the camera hook.
        PatchActiveCamera();
        WriteLogLine("\"event\":\"marker\",\"step\":" + std::to_string(step.order) + ",\"id\":\"" + JsonEscape(m.id) +
                     "\",\"kind\":\"" + JsonEscape(m.kind) + "\",\"at\":\"" + JsonEscape(m.at) + "\"");
        return;
    }
    if (action == "annotate") {
        SceneAnnotations& a = g_SceneAnnotations;
        if (ToLower(StepValue(step, "clear")) == "true") {
            a.title.clear();
            a.caption.clear();
            a.legend.clear();
        }
        const std::string title = StepValue(step, "title", "\x01");
        if (title != "\x01") a.title = title;
        const std::string caption = StepValue(step, "caption", "\x01");
        if (caption != "\x01") a.caption = caption;
        const std::vector<std::string> legend = StepValues(step, "legend");
        if (!legend.empty()) {
            a.legend.clear();
            for (const std::string& entry : legend) {
                const size_t colon = entry.find(':');
                if (colon == std::string::npos) continue;
                a.legend.push_back({ParseSceneColor(entry.substr(0, colon), RGB(255, 255, 255)), Trim(entry.substr(colon + 1))});
            }
        }
        a.scaleBar = ToLower(StepValue(step, "scale_bar", a.scaleBar ? "true" : "false")) == "true";
        a.margin = ToLower(StepValue(step, "margin", a.margin ? "true" : "false")) == "true";
        WriteLogLine("\"event\":\"annotate\",\"step\":" + std::to_string(step.order) + ",\"title\":\"" +
                     JsonEscape(a.title) + "\",\"legend\":" + std::to_string(a.legend.size()));
        return;
    }
    if (action == "pair") {
        RunPairStep(step);
        return;
    }
    if (action == "ids_text") {
        RunIdsTextStep(step);
        return;
    }
    if (action == "server_window") {
        RunServerWindowStep(step);
        return;
    }
    if (action == "pop_sphere") {
        HMODULE content = GetModuleHandleA("content.dll");
        if (content != nullptr) {
            ResolvePopSpheres(content);
        }
        const PopSphereAccess& p = g_PopSpheres;
        // A remove without pos takes the sphere the probe added last for the system.
        static std::map<unsigned int, std::array<double, 4>> added;
        const std::string mode = ToLower(StepValue(step, "mode", "add"));
        const std::string systemName = StepValue(step, "system");
        unsigned int system = ScenePlayerSystem();
        if (!systemName.empty()) {
            const FnCreateId createId = SceneCreateId();
            system = createId != nullptr ? createId(systemName.c_str()) : 0;
        }
        double pos[3] = {};
        float radius = static_cast<float>(std::atof(StepValue(step, "radius", "10000").c_str()));
        bool havePos = false;
        const auto last = added.find(system);
        if (mode == "remove" && StepValue(step, "pos").empty() && last != added.end()) {
            pos[0] = last->second[0];
            pos[1] = last->second[1];
            pos[2] = last->second[2];
            if (StepValue(step, "radius").empty()) {
                radius = static_cast<float>(last->second[3]);
            }
            havePos = true;
        } else {
            havePos = ScenePoint(StepValue(step, "pos", "player"), pos);
        }
        if (mode == "add" && havePos) {
            added[system] = {static_cast<float>(pos[0]), static_cast<float>(pos[1]), static_cast<float>(pos[2]), radius};
        }
        bool ok = false;
        if (havePos) {
            ok = PopSphereChange(mode != "remove", system, static_cast<float>(pos[0]), static_cast<float>(pos[1]),
                                 static_cast<float>(pos[2]), radius);
        }
        static PopSphere spheres[256];
        int count = 0;
        ReadPopSpheresGuarded(spheres, 256, count);
        std::string list;
        for (int i = 0; i < count && i < 8; ++i) {
            char item[120];
            std::snprintf(item, sizeof(item), "%s[%.0f,%.0f,%.0f,%.0f,%u]", i == 0 ? "" : ",", spheres[i].x, spheres[i].y,
                          spheres[i].z, spheres[i].radius, spheres[i].system);
            list += item;
        }
        WriteLogLine("\"event\":\"pop_sphere_list\",\"step\":" + std::to_string(step.order) + ",\"spheres\":[" + list + "]");
        char msg[400];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"pop_sphere\",\"step\":%d,\"mode\":\"%s\",\"ok\":%s,\"system\":\"%s\",\"system_id\":%u,"
                      "\"system_param\":%s,\"call\":\"%s\",\"pos\":[%.0f,%.0f,%.0f],\"radius\":%.0f,\"spheres\":%d,\"frame\":%d",
                      step.order, JsonEscape(mode).c_str(), ok ? "true" : "false", JsonEscape(systemName).c_str(), system,
                      p.params == 5 ? "true" : "false", PopSphereCallName(g_PopSphereCall), pos[0], pos[1], pos[2],
                      radius, count, g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("pop_sphere");
        return;
    }
}

// Every frame on the game thread: the camera hook, the light count line.
ULONGLONG g_LightLineMs = 0;

void SceneTick() {
    if (g_ProbeRole == "server") {
        return;
    }
    if (g_SceneCamera.mode != "game") {
        PatchActiveCamera();
    }
    SceneTrackTick();
    if (g_Config.lightCount) {
        const ULONGLONG now = ProbeClockMs();
        if (g_LightLineMs == 0) {
            g_LightLineMs = now;
        }
        if (now - g_LightLineMs >= 1000) {
            g_LightLineMs = now;
            char msg[160];
            std::snprintf(msg, sizeof(msg), "\"event\":\"light_count\",\"max_on\":%d,\"draws\":%d,\"frame\":%d",
                          g_LightsMaxSinceLine, g_LightDraws, g_TotalFrames);
            WriteLogLine(msg);
            g_LightsMaxSinceLine = 0;
            g_LightDraws = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// Run overlay
// ---------------------------------------------------------------------------
// A layered window owned by the game's window shows what the run does: the scenario's title and
// purpose ([probe] title, purpose), the current step with a line about it ([step_N] info, or a
// text made from the step's keys) and its progress, the next steps, the run's progress, and in a
// multiplayer client the counts of chosen server events, read from the server's log
// (overlay_server_events). The window is not part of the back buffer, so screenshots, frame
// captures and videos leave it out; overlay_in_capture = true draws the same panel into
// screenshots and video frames. Drawn on the game thread at most five times a second, and only
// when its text changes.

constexpr int kOverlayWidth = 480;
constexpr int kOverlayPad = 12;
constexpr int kOverlayNextSteps = 4;
constexpr ULONGLONG kOverlayUpdateMs = 200;
constexpr BYTE kOverlayAlpha = 225;

enum class OverlayStyle { Title, Purpose, Run, NowHead, Now, Detail, NextHead, Next, ServerHead, Server, Stop };

struct OverlayLine {
    std::wstring text;
    OverlayStyle style;
};

struct OverlayState {
    bool disabled = false;
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    uint8_t* bits = nullptr;
    int width = 0;
    int height = 0;
    HFONT titleFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT boldFont = nullptr;
    HFONT monoFont = nullptr;
    ULONGLONG lastUpdateMs = 0;
    std::wstring lastContent;
    POINT lastPos = {LONG_MIN, LONG_MIN};
    bool shown = false;
    bool logged = false;
    // The server's log, read from where the last read ended.
    bool serverChecked = false;
    std::string serverLogPath;
    HANDLE serverLog = INVALID_HANDLE_VALUE;
    std::string serverPartial;
    std::map<std::string, int> serverCounts;
    std::string serverLast;
};
OverlayState g_Overlay;

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) {
        return std::wstring();
    }
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) {
        return std::wstring(s.begin(), s.end());
    }
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::string FormatNumber(double value) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", value);
    return buf;
}

// The selector of a step as text: "Name (Class) in Parent [0x1234]".
std::string DescribeSelector(const ProbeStep& step) {
    std::string text = step.controlName;
    if (!step.controlClass.empty()) {
        text += (text.empty() ? "" : " ") + std::string("(") + step.controlClass + ")";
    }
    if (!step.controlParent.empty()) {
        text += (text.empty() ? "a control of " : " in ") + step.controlParent;
    }
    if (step.hasControlData) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), " [0x%llx]", static_cast<unsigned long long>(step.controlData));
        text += buf;
    }
    return text.empty() ? "a control" : text;
}

// The conditions of a wait_state step as text.
std::string DescribeWaitState(const ProbeStep& step) {
    std::vector<std::string> parts;
    if (step.waitNoAnimation) parts.push_back("no animation");
    if (step.waitHudPickFree) parts.push_back("HUD clicks taken");
    if (step.waitTarget == 1) parts.push_back("a target set");
    if (step.waitTarget == 0) parts.push_back("no target");
    if (step.waitNpcUnmuted) parts.push_back("NPC comm unmuted");
    if (step.speedBelow >= 0.0) parts.push_back("speed below " + FormatNumber(step.speedBelow) + " m/s");
    if (step.speedAbove >= 0.0) parts.push_back("speed above " + FormatNumber(step.speedAbove) + " m/s");
    if (step.hasNear) parts.push_back("within " + FormatNumber(step.nearPoint[3]) + " m of a point");
    if (step.moved >= 0.0) parts.push_back("flown " + FormatNumber(step.moved) + " m");
    std::string text;
    for (size_t i = 0; i < parts.size(); ++i) {
        text += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    }
    return text.empty() ? "the game's state" : text;
}

// The step's line: its info key, or a text made from its action and keys.
std::string DescribeStep(const ProbeStep& step) {
    if (!step.info.empty()) {
        return step.info;
    }
    switch (step.action) {
    case StepAction::Wait:
        if (step.seconds > 0.0) return "wait " + FormatNumber(step.seconds) + " s";
        if (step.frames > 0) return "wait " + std::to_string(step.frames) + " frames";
        return "wait for the 3D scene";
    case StepAction::FillMode: return "fill mode " + step.fillModeName;
    case StepAction::Screenshot: return "screenshot " + step.path;
    case StepAction::FrameDissect: return "dissect one frame";
    case StepAction::VideoStart: return "start the video " + step.path;
    case StepAction::VideoStop: return "stop the video";
    case StepAction::KeyDown: return "hold " + step.keySpec;
    case StepAction::KeyUp: return "release " + step.keySpec;
    case StepAction::KeyTap: return "press " + step.keySpec;
    case StepAction::MouseDown: return "hold the mouse button";
    case StepAction::MouseUp: return "release the mouse button";
    case StepAction::MouseClick:
        return step.hasSelector ? "click " + DescribeSelector(step) : "click";
    case StepAction::MouseMove: return "move the mouse";
    case StepAction::WaitEvent:
        return "wait for " + step.eventName + (step.eventCount > 1 ? " (" + std::to_string(step.eventCount) + " times)" : "");
    case StepAction::DumpControls: return "list the interface controls";
    case StepAction::WaitControl:
        return "wait until " + DescribeSelector(step) + (step.expectAbsent ? " is gone" : " is there");
    case StepAction::TypeText: return "type \"" + step.text + "\"";
    case StepAction::WaitState: return "wait for " + DescribeWaitState(step);
    case StepAction::Scene: return step.sceneAction;
    case StepAction::Quit: return "quit the game";
    }
    return StepActionName(step.action);
}

// The current step's progress: time against its limit, events seen, the wait_state values.
std::string StepProgressText(const ProbeStep& step) {
    const double waited =
        g_StepTimerStarted ? static_cast<double>(ProbeClockMs() - g_StepStartMs) / 1000.0 : 0.0;
    char buf[256];
    switch (step.action) {
    case StepAction::Wait:
        if (step.seconds > 0.0) {
            std::snprintf(buf, sizeof(buf), "%.1f of %.1f s", waited, step.seconds);
            return buf;
        }
        if (step.frames > 0) {
            std::snprintf(buf, sizeof(buf), "frame %d of %d", g_StepFrames, step.frames);
            return buf;
        }
        return "";
    case StepAction::WaitEvent:
        std::snprintf(buf, sizeof(buf), "seen %d of %d, %.0f of %.0f s", GetGameEventCount(step.eventName),
                      step.eventCount, waited, step.timeout);
        return buf;
    case StepAction::WaitState:
        std::snprintf(buf, sizeof(buf), "%.0f of %.0f s", waited, step.timeout);
        return g_OverlayWaitStateText.empty() ? std::string(buf) : g_OverlayWaitStateText + "; " + buf;
    case StepAction::WaitControl:
    case StepAction::MouseClick:
        if (!step.hasSelector) {
            return "";
        }
        std::snprintf(buf, sizeof(buf), "%.0f of %.0f s", waited, step.timeout);
        if (step.retryFrom >= 0) {
            const auto it = g_StepRetryCounts.find(step.order);
            const int used = it == g_StepRetryCounts.end() ? 0 : it->second;
            return std::string(buf) + ", retry " + std::to_string(used) + " of " + std::to_string(step.retries);
        }
        return buf;
    default:
        return "";
    }
}

std::string ScenarioStem() {
    std::string name = g_ScenarioPath;
    const size_t slash = name.find_last_of("\\/");
    if (slash != std::string::npos) {
        name = name.substr(slash + 1);
    }
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

// New lines of the server's log since the last read: counts of the chosen events and the last
// of them.
void OverlayReadServerLog() {
    OverlayState& o = g_Overlay;
    if (!o.serverChecked) {
        o.serverChecked = true;
        o.serverLogPath = GetEnvString("FL_PROBE_SERVER_LOG");
    }
    if (o.serverLogPath.empty()) {
        return;
    }
    if (o.serverLog == INVALID_HANDLE_VALUE) {
        o.serverLog = CreateFileA(o.serverLogPath.c_str(), GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (o.serverLog == INVALID_HANDLE_VALUE) {
            return;
        }
    }
    const std::vector<std::string>& wanted = g_Config.overlayServerEvents;
    char chunk[16384];
    DWORD got = 0;
    while (ReadFile(o.serverLog, chunk, sizeof(chunk), &got, nullptr) && got > 0) {
        o.serverPartial.append(chunk, got);
        size_t lineEnd = 0;
        while ((lineEnd = o.serverPartial.find('\n')) != std::string::npos) {
            const std::string line = o.serverPartial.substr(0, lineEnd);
            o.serverPartial.erase(0, lineEnd + 1);
            const size_t at = line.find("\"event\":\"");
            if (at == std::string::npos) {
                continue;
            }
            const size_t nameStart = at + 9;
            const size_t nameEnd = line.find('"', nameStart);
            if (nameEnd == std::string::npos) {
                continue;
            }
            const std::string name = line.substr(nameStart, nameEnd - nameStart);
            CountGameEvent("server." + name);
            if (std::find(wanted.begin(), wanted.end(), name) == wanted.end()) {
                continue;
            }
            ++o.serverCounts[name];
            // The event's short fields: no frame or time, no hash ids (more than six digits),
            // no lists.
            std::string rest = line.substr(nameEnd + 1);
            rest.erase(std::remove_if(rest.begin(), rest.end(), [](char c) { return c == '"' || c == '{' || c == '}'; }),
                       rest.end());
            std::string shown;
            size_t start = 0;
            while (start < rest.size()) {
                size_t comma = rest.find(',', start);
                if (comma == std::string::npos) {
                    comma = rest.size();
                }
                const std::string field = rest.substr(start, comma - start);
                start = comma + 1;
                const size_t colon = field.find(':');
                if (field.empty() || colon == std::string::npos || field.find('[') != std::string::npos ||
                    field.find(']') != std::string::npos) {
                    continue;
                }
                const std::string key = field.substr(0, colon);
                const std::string value = field.substr(colon + 1);
                if (key == "frame" || key == "t_s" || key == "f" || key == "t" || value.size() > 6) {
                    continue;
                }
                shown += (shown.empty() ? "" : ", ") + key + " " + value;
            }
            if (shown.size() > 70) {
                shown = shown.substr(0, 70) + "...";
            }
            o.serverLast = name + (shown.empty() ? "" : " (" + shown + ")");
        }
    }
}

std::vector<OverlayLine> BuildOverlayLines(double& runFraction) {
    std::vector<OverlayLine> lines;
    const std::string stem = ScenarioStem();
    lines.push_back({Utf8ToWide(g_Config.title.empty() ? stem : g_Config.title), OverlayStyle::Title});
    for (const std::string& purpose : g_Config.purposeLines) {
        lines.push_back({Utf8ToWide(purpose), OverlayStyle::Purpose});
    }
    if (g_Config.purposeLines.empty() && !g_Config.headerText.empty()) {
        std::string first = g_Config.headerText;
        const size_t end = first.find(". ");
        if (end != std::string::npos) {
            first = first.substr(0, end + 1);
        }
        if (first.size() > 300) {
            first = first.substr(0, 300) + "...";
        }
        lines.push_back({Utf8ToWide(first), OverlayStyle::Purpose});
    }
    const size_t total = g_Config.steps.size();
    const size_t current = (std::min)(g_StepIndex, total);
    const double elapsed = ElapsedSec();
    char run[256];
    std::snprintf(run, sizeof(run), "%s: %zu of %zu steps done, %d:%02d of %d:%02d", stem.c_str(),
                  current, total, static_cast<int>(elapsed) / 60,
                  static_cast<int>(elapsed) % 60, static_cast<int>(g_Config.maxSeconds) / 60,
                  static_cast<int>(g_Config.maxSeconds) % 60);
    lines.push_back({Utf8ToWide(run), OverlayStyle::Run});
    runFraction = total == 0 ? 1.0 : static_cast<double>(current) / static_cast<double>(total);

    if (!g_OverlayStopText.empty()) {
        lines.push_back({Utf8ToWide(g_OverlayStopText), OverlayStyle::Stop});
    } else if (current >= total) {
        lines.push_back({L"All steps done; the game quits.", OverlayStyle::NowHead});
    } else {
        const ProbeStep& step = g_Config.steps[current];
        lines.push_back({L"Now: step " + std::to_wstring(step.order), OverlayStyle::NowHead});
        lines.push_back({Utf8ToWide(DescribeStep(step)), OverlayStyle::Now});
        const std::string progress = StepProgressText(step);
        if (!progress.empty()) {
            lines.push_back({Utf8ToWide(progress), OverlayStyle::Detail});
        }
        if (current + 1 < total) {
            lines.push_back({L"Next:", OverlayStyle::NextHead});
            for (size_t i = current + 1; i < total && i <= current + kOverlayNextSteps; ++i) {
                lines.push_back({L"step " + std::to_wstring(g_Config.steps[i].order) + L": " +
                                     Utf8ToWide(DescribeStep(g_Config.steps[i])),
                                 OverlayStyle::Next});
            }
        }
    }
    if (!g_Overlay.serverLogPath.empty()) {
        std::string counts = "Server:";
        for (const std::string& name : g_Config.overlayServerEvents) {
            const auto it = g_Overlay.serverCounts.find(name);
            counts += " " + name + " " + std::to_string(it == g_Overlay.serverCounts.end() ? 0 : it->second) + ",";
        }
        counts.pop_back();
        lines.push_back({Utf8ToWide(counts), OverlayStyle::ServerHead});
        if (!g_Overlay.serverLast.empty()) {
            lines.push_back({Utf8ToWide("last: " + g_Overlay.serverLast), OverlayStyle::Server});
        }
    }
    return lines;
}

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HFONT MakeOverlayFont(int height, int weight, const wchar_t* face) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH, face);
}

bool EnsureOverlayResources() {
    OverlayState& o = g_Overlay;
    if (o.dc != nullptr) {
        return true;
    }
    o.dc = CreateCompatibleDC(nullptr);
    if (o.dc == nullptr) {
        return false;
    }
    o.titleFont = MakeOverlayFont(20, FW_BOLD, L"Segoe UI");
    o.bodyFont = MakeOverlayFont(16, FW_NORMAL, L"Segoe UI");
    o.boldFont = MakeOverlayFont(16, FW_SEMIBOLD, L"Segoe UI");
    o.monoFont = MakeOverlayFont(14, FW_NORMAL, L"Consolas");
    return true;
}

bool EnsureOverlayDib(int width, int height) {
    OverlayState& o = g_Overlay;
    if (o.dib != nullptr && o.width == width && o.height == height) {
        return true;
    }
    if (o.dib != nullptr) {
        SelectObject(o.dc, o.oldBitmap);
        DeleteObject(o.dib);
        o.dib = nullptr;
        o.bits = nullptr;
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    o.dib = CreateDIBSection(o.dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (o.dib == nullptr) {
        return false;
    }
    o.bits = static_cast<uint8_t*>(bits);
    o.oldBitmap = SelectObject(o.dc, o.dib);
    o.width = width;
    o.height = height;
    return true;
}

HFONT OverlayFont(OverlayStyle style) {
    switch (style) {
    case OverlayStyle::Title: return g_Overlay.titleFont;
    case OverlayStyle::NowHead:
    case OverlayStyle::Now:
    case OverlayStyle::Stop: return g_Overlay.boldFont;
    case OverlayStyle::Run:
    case OverlayStyle::Detail:
    case OverlayStyle::ServerHead:
    case OverlayStyle::Server: return g_Overlay.monoFont;
    default: return g_Overlay.bodyFont;
    }
}

COLORREF OverlayColor(OverlayStyle style) {
    switch (style) {
    case OverlayStyle::Title: return RGB(255, 255, 255);
    case OverlayStyle::Purpose: return RGB(170, 195, 220);
    case OverlayStyle::Run: return RGB(210, 210, 210);
    case OverlayStyle::NowHead: return RGB(255, 205, 80);
    case OverlayStyle::Now: return RGB(255, 255, 255);
    case OverlayStyle::Detail: return RGB(140, 225, 140);
    case OverlayStyle::NextHead: return RGB(150, 150, 150);
    case OverlayStyle::Next: return RGB(185, 185, 185);
    case OverlayStyle::ServerHead:
    case OverlayStyle::Server: return RGB(120, 200, 255);
    case OverlayStyle::Stop: return RGB(255, 110, 90);
    }
    return RGB(255, 255, 255);
}

// Draws the lines into the panel bitmap (premultiplied BGRA, the panel's alpha everywhere).
bool RenderOverlay(const std::vector<OverlayLine>& lines, double runFraction, int maxHeight) {
    OverlayState& o = g_Overlay;
    const int inner = kOverlayWidth - 2 * kOverlayPad;
    std::vector<int> heights;
    int total = kOverlayPad;
    for (const OverlayLine& line : lines) {
        SelectObject(o.dc, OverlayFont(line.style));
        RECT r = {0, 0, inner, 0};
        DrawTextW(o.dc, line.text.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int h = r.bottom - r.top;
        if (line.style == OverlayStyle::Run) h += 8;
        if (line.style == OverlayStyle::Title || line.style == OverlayStyle::NowHead || line.style == OverlayStyle::NextHead ||
            line.style == OverlayStyle::Run || line.style == OverlayStyle::Stop || line.style == OverlayStyle::ServerHead) {
            total += 4;
        }
        heights.push_back(h);
        total += h + 2;
    }
    total += kOverlayPad;
    total = (std::min)(total, (std::max)(120, maxHeight));
    if (!EnsureOverlayDib(kOverlayWidth, total)) {
        return false;
    }
    const uint32_t background = 0x00161B24;  // B, G, R = 0x24, 0x1B, 0x16
    uint32_t* px = reinterpret_cast<uint32_t*>(o.bits);
    for (int i = 0; i < o.width * o.height; ++i) {
        px[i] = background;
    }
    SetBkMode(o.dc, TRANSPARENT);
    int y = kOverlayPad;
    for (size_t i = 0; i < lines.size() && y < total; ++i) {
        const OverlayLine& line = lines[i];
        if (line.style == OverlayStyle::Title || line.style == OverlayStyle::NowHead || line.style == OverlayStyle::NextHead ||
            line.style == OverlayStyle::Run || line.style == OverlayStyle::Stop || line.style == OverlayStyle::ServerHead) {
            y += 4;
        }
        SelectObject(o.dc, OverlayFont(line.style));
        SetTextColor(o.dc, OverlayColor(line.style));
        RECT r = {kOverlayPad, y, kOverlayPad + inner, y + heights[i]};
        DrawTextW(o.dc, line.text.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        if (line.style == OverlayStyle::Run) {
            const int barTop = y + heights[i] - 6;
            RECT back = {kOverlayPad, barTop, kOverlayPad + inner, barTop + 4};
            HBRUSH backBrush = CreateSolidBrush(RGB(60, 66, 80));
            FillRect(o.dc, &back, backBrush);
            DeleteObject(backBrush);
            RECT done = back;
            done.right = kOverlayPad + static_cast<int>(inner * (std::min)(1.0, (std::max)(0.0, runFraction)));
            HBRUSH doneBrush = CreateSolidBrush(RGB(255, 205, 80));
            FillRect(o.dc, &done, doneBrush);
            DeleteObject(doneBrush);
        }
        y += heights[i] + 2;
    }
    GdiFlush();
    for (int i = 0; i < o.width * o.height; ++i) {
        uint8_t* p = o.bits + static_cast<size_t>(i) * 4;
        p[0] = static_cast<uint8_t>(p[0] * kOverlayAlpha / 255);
        p[1] = static_cast<uint8_t>(p[1] * kOverlayAlpha / 255);
        p[2] = static_cast<uint8_t>(p[2] * kOverlayAlpha / 255);
        p[3] = kOverlayAlpha;
    }
    return true;
}

// The window's place: right of the game's window when the screen has room there
// (overlay_position = auto, right), else left of it, else inside its client area at the left
// edge (inside).
bool OverlayScreenPosition(int width, int height, POINT& out) {
    if (!IsWindow(g_Hwnd) || !IsWindowVisible(g_Hwnd) || IsIconic(g_Hwnd)) {
        return false;
    }
    RECT client = {};
    GetClientRect(g_Hwnd, &client);
    POINT origin = {0, 0};
    ClientToScreen(g_Hwnd, &origin);
    RECT frame = {};
    GetWindowRect(g_Hwnd, &frame);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(g_Hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    const std::string& where = g_Config.overlayPosition;
    const int y = (std::max)(static_cast<int>(mi.rcWork.top), (std::min)(static_cast<int>(origin.y),
                                                                         static_cast<int>(mi.rcWork.bottom) - height));
    if (where != "inside") {
        if (frame.right + 4 + width <= mi.rcWork.right) {
            out = {frame.right + 4, y};
            return true;
        }
        if (where == "auto" && frame.left - 4 - width >= mi.rcWork.left) {
            out = {frame.left - 4 - width, y};
            return true;
        }
    }
    out = {origin.x + 12, origin.y + (client.bottom - client.top) * 14 / 100};
    return true;
}

// Builds the overlay's lines and draws the panel when they changed; true when it was drawn.
bool RefreshOverlayPanel() {
    OverlayState& o = g_Overlay;
    if (!EnsureOverlayResources()) {
        return false;
    }
    double runFraction = 0.0;
    const std::vector<OverlayLine> lines = BuildOverlayLines(runFraction);
    std::wstring content;
    for (const OverlayLine& line : lines) {
        content += line.text + L"\n";
    }
    content += std::to_wstring(static_cast<int>(runFraction * 400.0));
    if (content == o.lastContent && o.bits != nullptr) {
        return false;
    }
    RECT client = {};
    if (g_Hwnd != nullptr) {
        GetClientRect(g_Hwnd, &client);
    }
    if (!RenderOverlay(lines, runFraction, client.bottom > 0 ? client.bottom - client.top : 900)) {
        return false;
    }
    o.lastContent = content;
    return true;
}

void OverlayTick() {
    OverlayState& o = g_Overlay;
    if (o.disabled || !g_Config.valid || !g_Config.overlay || g_ProbeRole == "server" || g_Hwnd == nullptr) {
        return;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (o.lastUpdateMs != 0 && nowMs - o.lastUpdateMs < kOverlayUpdateMs) {
        return;
    }
    o.lastUpdateMs = nowMs;
    OverlayReadServerLog();
    if (!EnsureOverlayResources()) {
        o.disabled = true;
        return;
    }
    if (o.hwnd == nullptr) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &OverlayWndProc;
        wc.hInstance = g_SelfModule;
        wc.lpszClassName = L"fl_probe_overlay";
        RegisterClassExW(&wc);
        o.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                 L"fl_probe_overlay", L"fl_probe", WS_POPUP, 0, 0, kOverlayWidth, 100, g_Hwnd,
                                 nullptr, g_SelfModule, nullptr);
        WriteLogLine(std::string("\"event\":\"overlay\",\"ok\":") + (o.hwnd != nullptr ? "true" : "false") +
                     ",\"in_capture\":" + (g_Config.overlayInCapture ? "true" : "false") + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        if (o.hwnd == nullptr) {
            o.disabled = true;
            return;
        }
    }
    const bool contentChanged = RefreshOverlayPanel();
    if (o.bits == nullptr) {
        return;
    }
    POINT pos = {};
    if (!OverlayScreenPosition(o.width, o.height, pos)) {
        if (o.shown) {
            ShowWindow(o.hwnd, SW_HIDE);
            o.shown = false;
        }
        return;
    }
    if (!contentChanged && pos.x == o.lastPos.x && pos.y == o.lastPos.y && o.shown) {
        return;
    }
    o.lastPos = pos;
    SIZE size = {o.width, o.height};
    POINT source = {0, 0};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(o.hwnd, nullptr, &pos, &size, o.dc, &source, 0, &blend, ULW_ALPHA);
    if (!o.shown) {
        ShowWindow(o.hwnd, SW_SHOWNOACTIVATE);
        o.shown = true;
        if (!o.logged) {
            o.logged = true;
            RECT frame = {};
            GetWindowRect(g_Hwnd, &frame);
            const char* place = pos.x >= frame.right ? "right" : pos.x + o.width <= frame.left ? "left" : "inside";
            WriteLogLine(std::string("\"event\":\"overlay_shown\",\"place\":\"") + place + "\",\"x\":" +
                         std::to_string(pos.x) + ",\"y\":" + std::to_string(pos.y) + ",\"frame\":" +
                         std::to_string(g_TotalFrames));
        }
    }
}

// overlay_in_capture = true: the panel drawn into a captured frame at the left edge, as the
// inside position on the screen.
void ComposeOverlayInto(uint8_t* bgra, uint32_t width, uint32_t height) {
    const OverlayState& o = g_Overlay;
    if (!g_Config.overlayInCapture) {
        return;
    }
    RefreshOverlayPanel();
    if (o.bits == nullptr) {
        return;
    }
    const int left = 12;
    const int top = static_cast<int>(height) * 14 / 100;
    for (int y = 0; y < o.height; ++y) {
        const int dy = top + y;
        if (dy < 0 || dy >= static_cast<int>(height)) {
            continue;
        }
        for (int x = 0; x < o.width; ++x) {
            const int dx = left + x;
            if (dx < 0 || dx >= static_cast<int>(width)) {
                continue;
            }
            const uint8_t* s = o.bits + (static_cast<size_t>(y) * o.width + x) * 4;
            uint8_t* d = bgra + (static_cast<size_t>(dy) * width + dx) * 4;
            const int inv = 255 - s[3];
            d[0] = static_cast<uint8_t>(s[0] + d[0] * inv / 255);
            d[1] = static_cast<uint8_t>(s[1] + d[1] * inv / 255);
            d[2] = static_cast<uint8_t>(s[2] + d[2] * inv / 255);
        }
    }
}

void MaybeCheckHeaps();

Genresult __stdcall HookSwapBuffers(void* self) {
    ++g_TotalFrames;
    MaybeCheckHeaps();
    StepVirtualClock();
    EnsureWindowSubclassAndFocus(true);
    if (g_StepTimerStarted) {
        ++g_StepFrames;
    }
    if (g_DrewPerspectiveThisFrame) {
        ++g_SceneFrames;
        if (g_StepTimerStarted) {
            ++g_StepSceneFrames;
        }
        if (g_SceneFrames == 1) {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"first_3d_scene_frame\",\"frame\":%d", g_TotalFrames);
            WriteGameEvent(msg);
        }
    }

    if (g_DissectActive) {
        g_DissectActive = false;
        if (g_DrewPerspectiveThisFrame && !g_DissectDraws.empty()) {
            g_DissectArmed = false;
            FinalizeFrameDissect();
            g_DissectCompletedThisStep = true;
        } else {
            RemoveDirectoryTree(g_DissectTmpDir);
            ResetDissectFrameState();
        }
    }

    NoteForegroundChange();
    // A character TranslateMessage made of a probe key press is taken within the frame.
    InterlockedExchange(&g_TranslatedChars, 0);
    PatchGameModules();
    InstallContentHooks();
    MaybeTracePositions();
    TraceTick();
    ServerSideTick();
    TickClientState();
    if (g_Config.serverObjects && IsMultiplayerClient()) {
        // The server's ships as of this frame, before a capture takes its time.
        ServerObjectsNow();
    }
    AdvanceScenarioPreSwap(self);
    OverlayTick();
    MaybeCaptureVideoFrame(self);
    SceneTick();

    const Genresult gr = g_OrigSwapBuffers(self);
    RestoreSceneCamera();
    g_DrewPerspectiveThisFrame = false;
    // Present results other than GR_OK (occluded, device lost) are logged when they change.
    static Genresult lastSwapResult = kGrOk;
    if (gr != lastSwapResult) {
        lastSwapResult = gr;
        char swapMsg[128];
        std::snprintf(swapMsg, sizeof(swapMsg),
                      "\"event\":\"swap_result\",\"frame\":%d,\"gr\":%ld,\"gr_hex\":\"0x%08lX\"",
                      g_TotalFrames, gr, static_cast<unsigned long>(gr));
        WriteLogLine(swapMsg);
    }
    // RenderMgr tests `SwapBuffers() == 0` strictly; S_PRESENT_OCCLUDED (>0) is a
    // success code on non-interactive desktops and must not trigger device-loss reset.
    return (gr > 0) ? kGrOk : gr;
}

void InstallSubInterfaceVtableHooks(void* pipelineInstance) {
    if (g_SubVtablesHooked || !pipelineInstance) {
        return;
    }
    auto* comp = static_cast<IDAComponent*>(pipelineInstance);
    void* rpDraw = nullptr;
    if (comp->QueryInterface("1.11_IRPDraw", &rpDraw) == kGrOk && rpDraw) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpDraw) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpDrawOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpDraw);
        if (vtbl && vtbl[kRpDrawSlotDrawIndexedPrimitive] !=
                        reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive)) {
            g_OrigRpDraw_DrawIndexedPrimitive = reinterpret_cast<FnRpDraw_DrawIndexedPrimitive>(
                vtbl[kRpDrawSlotDrawIndexedPrimitive]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpDrawSlotDrawIndexedPrimitive + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpDrawSlotDrawIndexedPrimitive] =
                    reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpDraw)->Release();
    }

    void* rpVb = nullptr;
    if (comp->QueryInterface("1.11_IRPVertexBuffer", &rpVb) == kGrOk && rpVb) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpVb) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpVbOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpVb);
        if (vtbl && vtbl[kRpVbSlotSelectVB] != reinterpret_cast<void*>(&HookRpVb_SelectVB)) {
            g_OrigRpVb_CreateVB = reinterpret_cast<FnRpVb_CreateVB>(vtbl[kRpVbSlotCreateVB]);
            g_OrigRpVb_DestroyVB = reinterpret_cast<FnRpVb_DestroyVB>(vtbl[kRpVbSlotDestroyVB]);
            g_OrigRpVb_CopyVertices =
                reinterpret_cast<FnRpVb_CopyVertices>(vtbl[kRpVbSlotCopyVertices]);
            g_OrigRpVb_SelectVB = reinterpret_cast<FnRpVb_SelectVB>(vtbl[kRpVbSlotSelectVB]);
            g_OrigRpVb_GetVBInfo = reinterpret_cast<FnRpVb_GetVBInfo>(vtbl[kRpVbSlotGetVBInfo]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpVbSlotGetVBInfo + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpVbSlotCreateVB] = reinterpret_cast<void*>(&HookRpVb_CreateVB);
                vtbl[kRpVbSlotDestroyVB] = reinterpret_cast<void*>(&HookRpVb_DestroyVB);
                vtbl[kRpVbSlotCopyVertices] = reinterpret_cast<void*>(&HookRpVb_CopyVertices);
                vtbl[kRpVbSlotSelectVB] = reinterpret_cast<void*>(&HookRpVb_SelectVB);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpVb)->Release();
    }
    g_SubVtablesHooked = true;
}

bool InstallPipelineVtableHooks(void* pipelineInstance) {
    if (g_VtableHooked || !pipelineInstance) {
        return g_VtableHooked;
    }
    g_PipelineSelf = pipelineInstance;
    void** vtbl = *reinterpret_cast<void***>(pipelineInstance);
    if (!vtbl) {
        return false;
    }

    g_HookedVtable = vtbl;
    g_OrigGetPipelineState = reinterpret_cast<FnGetPipelineState>(vtbl[kSlotGetPipelineState]);
    g_OrigCreateBuffers = reinterpret_cast<FnCreateBuffers>(vtbl[kSlotCreateBuffers]);
    g_OrigDestroyGpuResources =
        reinterpret_cast<FnDestroyGpuResources>(vtbl[kSlotDestroyGpuResources]);
    g_OrigClearBuffers = reinterpret_cast<FnClearBuffers>(vtbl[kSlotClearBuffers]);
    g_OrigSwapBuffers = reinterpret_cast<FnSwapBuffers>(vtbl[kSlotSwapBuffers]);
    g_OrigLockBuffer = reinterpret_cast<FnLockBuffer>(vtbl[kSlotLockBuffer]);
    g_OrigUnlockBuffer = reinterpret_cast<FnUnlockBuffer>(vtbl[kSlotUnlockBuffer]);
    g_OrigSetViewportRect = reinterpret_cast<FnSetViewportRect>(vtbl[kSlotSetViewportRect]);
    g_OrigGetViewportRect = reinterpret_cast<FnGetViewportRect>(vtbl[kSlotGetViewportRect]);
    g_OrigSetDepthRange = reinterpret_cast<FnSetDepthRange>(vtbl[kSlotSetDepthRange]);
    g_OrigGetDepthRange = reinterpret_cast<FnGetDepthRange>(vtbl[kSlotGetDepthRange]);
    g_OrigSetWorld = reinterpret_cast<FnSetWorld>(vtbl[kSlotSetWorld]);
    g_OrigGetWorld = reinterpret_cast<FnGetWorld>(vtbl[kSlotGetWorld]);
    g_OrigSetView = reinterpret_cast<FnSetView>(vtbl[kSlotSetView]);
    g_OrigGetView = reinterpret_cast<FnGetView>(vtbl[kSlotGetView]);
    g_OrigSetModelview = reinterpret_cast<FnSetModelview>(vtbl[kSlotSetModelview]);
    g_OrigSetProjection = reinterpret_cast<FnSetProjection>(vtbl[kSlotSetProjection]);
    g_OrigGetProjection = reinterpret_cast<FnGetProjection>(vtbl[kSlotGetProjection]);
    g_OrigSetLookat = reinterpret_cast<FnSetLookat>(vtbl[kSlotSetLookat]);
    g_OrigSetOrtho = reinterpret_cast<FnSetOrtho>(vtbl[kSlotSetOrtho]);
    g_OrigSetPerspective = reinterpret_cast<FnSetPerspective>(vtbl[kSlotSetPerspective]);
    g_OrigDestroyTexture = reinterpret_cast<FnDestroyTexture>(vtbl[kSlotDestroyTexture]);
    g_OrigGetTextureFormat = reinterpret_cast<FnGetTextureFormat>(vtbl[kSlotGetTextureFormat]);
    g_OrigGetTextureDim = reinterpret_cast<FnGetTextureDim>(vtbl[kSlotGetTextureDim]);
    g_OrigSetRenderTarget = reinterpret_cast<FnSetRenderTarget>(vtbl[kSlotSetRenderTarget]);
    g_OrigBeginScene = reinterpret_cast<FnBeginScene>(vtbl[kSlotBeginScene]);
    g_OrigEndScene = reinterpret_cast<FnEndScene>(vtbl[kSlotEndScene]);
    g_OrigResetRenderStates = reinterpret_cast<FnResetRenderStates>(vtbl[kSlotResetRenderStates]);
    g_OrigSetRenderState = reinterpret_cast<FnSetRenderState>(vtbl[kSlotSetRenderState]);
    g_OrigGetRenderState = reinterpret_cast<FnGetRenderState>(vtbl[kSlotGetRenderState]);
    g_OrigSetTextureStageState =
        reinterpret_cast<FnSetTextureStageState>(vtbl[kSlotSetTextureStageState]);
    g_OrigGetTextureStageState =
        reinterpret_cast<FnGetTextureStageState>(vtbl[kSlotGetTextureStageState]);
    g_OrigSetTextureStageTexture =
        reinterpret_cast<FnSetTextureStageTexture>(vtbl[kSlotSetTextureStageTexture]);
    g_OrigGetTextureStageTexture =
        reinterpret_cast<FnGetTextureStageTexture>(vtbl[kSlotGetTextureStageTexture]);
    g_OrigDrawPrimitive = reinterpret_cast<FnDrawPrimitive>(vtbl[kSlotDrawPrimitive]);
    g_OrigDrawIndexedPrimitiveUp =
        reinterpret_cast<FnDrawIndexedPrimitiveUp>(vtbl[kSlotDrawIndexedPrimitiveUp]);
    g_OrigDrawPrimitiveVB = reinterpret_cast<FnDrawPrimitiveVB>(vtbl[kSlotDrawPrimitiveVB]);
    g_OrigDrawIndexedPrimitiveVB =
        reinterpret_cast<FnDrawIndexedPrimitiveVB>(vtbl[kSlotDrawIndexedPrimitiveVB]);
    g_OrigSetWorldN = reinterpret_cast<FnSetWorldN>(vtbl[kSlotSetWorldN]);
    g_OrigSetLightEnable = reinterpret_cast<FnSetLightEnable>(vtbl[kSlotSetLightEnable]);
    g_OrigDestroyLight = reinterpret_cast<FnDestroyLight>(vtbl[kSlotDestroyLight]);

    DWORD oldProtect = 0;
    const size_t patchBytes = (kSlotSetWorldN + 1) * sizeof(void*);
    if (!VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    vtbl[kSlotCreateBuffers] = reinterpret_cast<void*>(&HookCreateBuffers);
    vtbl[kSlotDestroyGpuResources] = reinterpret_cast<void*>(&HookDestroyGpuResources);
    vtbl[kSlotClearBuffers] = reinterpret_cast<void*>(&HookClearBuffers);
    vtbl[kSlotSwapBuffers] = reinterpret_cast<void*>(&HookSwapBuffers);
    vtbl[kSlotSetViewportRect] = reinterpret_cast<void*>(&HookSetViewportRect);
    vtbl[kSlotSetDepthRange] = reinterpret_cast<void*>(&HookSetDepthRange);
    vtbl[kSlotSetWorld] = reinterpret_cast<void*>(&HookSetWorld);
    vtbl[kSlotSetView] = reinterpret_cast<void*>(&HookSetView);
    vtbl[kSlotSetModelview] = reinterpret_cast<void*>(&HookSetModelview);
    vtbl[kSlotSetProjection] = reinterpret_cast<void*>(&HookSetProjection);
    vtbl[kSlotSetLookat] = reinterpret_cast<void*>(&HookSetLookat);
    vtbl[kSlotSetOrtho] = reinterpret_cast<void*>(&HookSetOrtho);
    vtbl[kSlotSetPerspective] = reinterpret_cast<void*>(&HookSetPerspective);
    vtbl[kSlotDestroyTexture] = reinterpret_cast<void*>(&HookDestroyTexture);
    vtbl[kSlotSetRenderTarget] = reinterpret_cast<void*>(&HookSetRenderTarget);
    vtbl[kSlotBeginScene] = reinterpret_cast<void*>(&HookBeginScene);
    vtbl[kSlotEndScene] = reinterpret_cast<void*>(&HookEndScene);
    vtbl[kSlotResetRenderStates] = reinterpret_cast<void*>(&HookResetRenderStates);
    vtbl[kSlotSetRenderState] = reinterpret_cast<void*>(&HookSetRenderState);
    vtbl[kSlotSetTextureStageState] = reinterpret_cast<void*>(&HookSetTextureStageState);
    vtbl[kSlotSetTextureStageTexture] = reinterpret_cast<void*>(&HookSetTextureStageTexture);
    vtbl[kSlotDrawPrimitive] = reinterpret_cast<void*>(&HookDrawPrimitive);
    vtbl[kSlotDrawIndexedPrimitiveUp] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveUp);
    vtbl[kSlotDrawPrimitiveVB] = reinterpret_cast<void*>(&HookDrawPrimitiveVB);
    vtbl[kSlotDrawIndexedPrimitiveVB] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveVB);
    vtbl[kSlotSetWorldN] = reinterpret_cast<void*>(&HookSetWorldN);
    vtbl[kSlotSetLightEnable] = reinterpret_cast<void*>(&HookSetLightEnable);
    vtbl[kSlotDestroyLight] = reinterpret_cast<void*>(&HookDestroyLight);

    DWORD dummy = 0;
    VirtualProtect(vtbl, patchBytes, oldProtect, &dummy);
    g_VtableHooked = true;
    WriteLogLine(
        "\"event\":\"vtable_hooked\",\"slots\":[12,14,15,16,21,23,27,29,31,33,35,36,37,39,41,46,55,57,58,59,60,62,66,69,70,71,72,76]");
    return true;
}

// ---------------------------------------------------------------------------
// Render device selection: legacy D3D9, the D3D9Ex fallback for desktops where legacy D3D9
// has no HAL device, or the null device of null_d3d9.h for sessions without a D3D9 adapter.
// ---------------------------------------------------------------------------

using FnDirect3DCreate9 = IDirect3D9*(WINAPI*)(UINT sdkVersion);
using FnDirect3DCreate9Ex = HRESULT(WINAPI*)(UINT sdkVersion, IDirect3D9Ex** out);
using FnD3d9CreateDevice = HRESULT(__stdcall*)(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                               HWND focusWnd, DWORD behaviorFlags,
                                               D3DPRESENT_PARAMETERS* pp,
                                               IDirect3DDevice9** outDev);
using FnD3d9CreateTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                                DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                IDirect3DTexture9** outTex, HANDLE* shared);
using FnD3d9CreateCubeTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT edge, UINT levels,
                                                    DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                    IDirect3DCubeTexture9** outCube,
                                                    HANDLE* shared);

FnDirect3DCreate9Ex g_PfnDirect3DCreate9Ex = nullptr;
FnD3d9CreateDevice g_OrigD3d9CreateDevice = nullptr;
FnD3d9CreateTexture g_OrigD3d9CreateTexture = nullptr;
FnD3d9CreateCubeTexture g_OrigD3d9CreateCubeTexture = nullptr;

HRESULT __stdcall HookD3d9CreateTexture(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                        DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                        IDirect3DTexture9** outTex, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateTexture(self, w, h, levels, usage, fmt, pool, outTex, shared);
}

HRESULT __stdcall HookD3d9CreateCubeTexture(IDirect3DDevice9* self, UINT edge, UINT levels,
                                            DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                            IDirect3DCubeTexture9** outCube, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateCubeTexture(self, edge, levels, usage, fmt, pool, outCube, shared);
}

void PatchDeviceVtableFor9Ex(IDirect3DDevice9* dev) {
    if (!dev) {
        return;
    }
    void** vtbl = *reinterpret_cast<void***>(dev);
    if (!vtbl || vtbl[23] == reinterpret_cast<void*>(&HookD3d9CreateTexture)) {
        return;
    }
    g_OrigD3d9CreateTexture = reinterpret_cast<FnD3d9CreateTexture>(vtbl[23]);
    g_OrigD3d9CreateCubeTexture = reinterpret_cast<FnD3d9CreateCubeTexture>(vtbl[25]);
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[23], 3 * sizeof(void*), PAGE_READWRITE, &oldProt)) {
        vtbl[23] = reinterpret_cast<void*>(&HookD3d9CreateTexture);
        vtbl[25] = reinterpret_cast<void*>(&HookD3d9CreateCubeTexture);
        DWORD dummy = 0;
        VirtualProtect(&vtbl[23], 3 * sizeof(void*), oldProt, &dummy);
    }
}

HRESULT __stdcall HookD3d9CreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                       HWND focusWnd, DWORD behaviorFlags,
                                       D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    if (pp != nullptr && g_VirtualClock && !g_Config.virtualClockPaced) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigD3d9CreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev) {
        PatchDeviceVtableFor9Ex(*outDev);
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"d3d9ex_create_device\",\"hr\":\"0x%08lX\",\"adapter\":%u,\"dev_type\":%d,"
                  "\"behavior\":\"0x%08lX\",\"windowed\":%d,\"width\":%u,\"height\":%u,\"format\":%d,"
                  "\"swap_effect\":%d",
                  static_cast<unsigned long>(hr), adapter, static_cast<int>(devType),
                  static_cast<unsigned long>(behaviorFlags), pp ? pp->Windowed : -1,
                  pp ? pp->BackBufferWidth : 0u, pp ? pp->BackBufferHeight : 0u,
                  pp ? static_cast<int>(pp->BackBufferFormat) : 0,
                  pp ? static_cast<int>(pp->SwapEffect) : 0);
    WriteLogLine(msg);
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9(UINT sdkVersion) {
    if (!g_PfnDirect3DCreate9Ex) {
        return nullptr;
    }
    IDirect3D9Ex* ex = nullptr;
    const HRESULT hr = g_PfnDirect3DCreate9Ex(sdkVersion, &ex);
    if (FAILED(hr) || !ex) {
        return nullptr;
    }
    IDirect3D9* base = static_cast<IDirect3D9*>(ex);
    void** vtbl = *reinterpret_cast<void***>(base);
    if (vtbl && vtbl[16] != reinterpret_cast<void*>(&HookD3d9CreateDevice)) {
        g_OrigD3d9CreateDevice = reinterpret_cast<FnD3d9CreateDevice>(vtbl[16]);
        DWORD oldProt = 0;
        if (VirtualProtect(&vtbl[16], sizeof(void*), PAGE_READWRITE, &oldProt)) {
            vtbl[16] = reinterpret_cast<void*>(&HookD3d9CreateDevice);
            DWORD dummy = 0;
            VirtualProtect(&vtbl[16], sizeof(void*), oldProt, &dummy);
        }
    }
    return base;
}

IDirect3D9* WINAPI HookDirect3DCreate9Null(UINT /*sdkVersion*/) {
    return new nulld3d9::NullDirect3D9();
}

// virtual_clock_pace = none on a D3D9 display: the device presents at once instead of on the
// vertical blank, so frames are not held to the display's refresh rate.
using FnD3d9Reset = HRESULT(__stdcall*)(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp);
constexpr size_t kD3d9CreateDeviceSlot = 16;
constexpr size_t kD3d9DeviceResetSlot = 16;
FnDirect3DCreate9 g_PfnDirect3DCreate9 = nullptr;
FnD3d9CreateDevice g_OrigImmediateCreateDevice = nullptr;
FnD3d9Reset g_OrigImmediateReset = nullptr;

void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original) {
    void** vtbl = *static_cast<void***>(object);
    if (vtbl == nullptr || vtbl[slot] == replacement) {
        return;
    }
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProt)) {
        *original = vtbl[slot];
        vtbl[slot] = replacement;
        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProt, &dummy);
    }
}

// log_present = true: every CreateDevice and Reset is logged as `present_params` (call, result,
// windowed, size, presentation interval as RP9 asked for it and as passed on, swap effect,
// multisample type and quality, flags, back buffer count, and the refresh rate of the monitor the
// device window is on).
bool g_PresentForceImmediate = false;

unsigned int MonitorRefreshOf(HWND hwnd) {
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXA info = {};
    info.cbSize = sizeof(info);
    if (monitor == nullptr || !GetMonitorInfoA(monitor, &info)) {
        return 0;
    }
    DEVMODEA mode = {};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        return 0;
    }
    return mode.dmDisplayFrequency;
}

void LogPresentParams(const char* call, HRESULT hr, const D3DPRESENT_PARAMETERS* pp, UINT askedInterval) {
    if (!g_Config.logPresent) {
        return;
    }
    char msg[480];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"present_params\",\"call\":\"%s\",\"hr\":\"0x%08lX\",\"windowed\":%d,\"width\":%u,"
                  "\"height\":%u,\"interval_asked\":\"0x%08X\",\"interval\":\"0x%08X\",\"refresh\":%u,"
                  "\"swap_effect\":%u,\"multisample\":%u,\"multisample_quality\":%lu,\"flags\":\"0x%08lX\","
                  "\"back_buffers\":%u,\"monitor_refresh\":%u,\"frame\":%d",
                  call, static_cast<unsigned long>(hr), pp ? pp->Windowed : -1, pp ? pp->BackBufferWidth : 0u,
                  pp ? pp->BackBufferHeight : 0u, askedInterval, pp ? pp->PresentationInterval : 0u,
                  pp ? pp->FullScreen_RefreshRateInHz : 0u, pp ? static_cast<unsigned>(pp->SwapEffect) : 0u,
                  pp ? static_cast<unsigned>(pp->MultiSampleType) : 0u, pp ? pp->MultiSampleQuality : 0ul,
                  pp ? pp->Flags : 0ul, pp ? pp->BackBufferCount : 0u,
                  pp ? MonitorRefreshOf(pp->hDeviceWindow) : 0u, g_TotalFrames);
    WriteLogLine(msg);
    CountGameEvent(std::string("present_params.") + call);
}

HRESULT __stdcall HookD3d9ResetImmediate(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp) {
    const UINT asked = pp != nullptr ? pp->PresentationInterval : 0u;
    if (pp != nullptr && g_PresentForceImmediate) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr = g_OrigImmediateReset(self, pp);
    LogPresentParams("reset", hr, pp, asked);
    return hr;
}

HRESULT __stdcall HookD3d9CreateDeviceImmediate(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                                HWND focusWnd, DWORD behaviorFlags,
                                                D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    const UINT asked = pp != nullptr ? pp->PresentationInterval : 0u;
    if (pp != nullptr && g_PresentForceImmediate) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigImmediateCreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    LogPresentParams("create", hr, pp, asked);
    if (SUCCEEDED(hr) && outDev != nullptr && *outDev != nullptr) {
        ReplaceVtableSlot(*outDev, kD3d9DeviceResetSlot, reinterpret_cast<void*>(&HookD3d9ResetImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateReset));
    }
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9Immediate(UINT sdkVersion) {
    IDirect3D9* d3d = g_PfnDirect3DCreate9(sdkVersion);
    if (d3d != nullptr) {
        ReplaceVtableSlot(d3d, kD3d9CreateDeviceSlot, reinterpret_cast<void*>(&HookD3d9CreateDeviceImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateCreateDevice));
    }
    return d3d;
}

// Picks what RP9.dll's Direct3DCreate9 returns, before RP9.dll calls it:
// - "d3d9": legacy Direct3DCreate9 has a HAL adapter (an interactive desktop); left untouched.
// - "d3d9ex": legacy D3D9 reports no HAL device but Direct3DCreate9Ex has an adapter;
//   Direct3DCreate9 returns the D3D9Ex object (HookDirect3DCreate9).
// - "null": no D3D9 adapter at all (a disconnected session has no display output, so both
//   report none); Direct3DCreate9 returns nulld3d9::NullDirect3D9 and nothing is drawn.
void SelectRenderDevice() {
    static bool checked = false;
    if (checked) {
        return;
    }
    checked = true;
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    if (!d3d9) {
        d3d9 = LoadLibraryA("d3d9.dll");
    }
    HMODULE rp9 = GetModuleHandleA("RP9.dll");
    if (!d3d9 || !rp9) {
        return;
    }
    auto pfnCreate9 = reinterpret_cast<FnDirect3DCreate9>(GetProcAddress(d3d9, "Direct3DCreate9"));
    auto pfnCreate9Ex =
        reinterpret_cast<FnDirect3DCreate9Ex>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
    if (!pfnCreate9) {
        return;
    }
    IDirect3D9* legacy = pfnCreate9(D3D_SDK_VERSION);
    UINT legacyAdapters = 0;
    HRESULT capsHr = E_FAIL;
    if (legacy) {
        legacyAdapters = legacy->GetAdapterCount();
        D3DCAPS9 caps = {};
        capsHr = legacy->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps);
        legacy->Release();
    }

    HRESULT exHr = E_NOTIMPL;
    UINT exAdapters = 0;
    const char* mode = "d3d9";
    bool presentImmediately = false;
    if (g_Config.forceNullDevice) {
        // render_device = null: the null device whatever the session offers.
        if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    } else if (SUCCEEDED(capsHr) && g_VirtualClock && !g_Config.virtualClockPaced) {
        g_PfnDirect3DCreate9 = pfnCreate9;
        g_PresentForceImmediate = true;
        presentImmediately = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                            reinterpret_cast<void*>(&HookDirect3DCreate9Immediate));
    } else if (SUCCEEDED(capsHr) && g_Config.logPresent) {
        g_PfnDirect3DCreate9 = pfnCreate9;
        PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(&HookDirect3DCreate9Immediate));
    }
    if (FAILED(capsHr) && !g_NullRenderDevice) {
        IDirect3D9Ex* ex = nullptr;
        if (pfnCreate9Ex) {
            exHr = pfnCreate9Ex(D3D_SDK_VERSION, &ex);
        }
        if (SUCCEEDED(exHr) && ex) {
            exAdapters = ex->GetAdapterCount();
            ex->Release();
        }
        if (exAdapters > 0) {
            g_PfnDirect3DCreate9Ex = pfnCreate9Ex;
            mode = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9))
                       ? "d3d9ex"
                       : "d3d9";
        } else if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"render_device\",\"mode\":\"%s\",\"legacy_adapters\":%u,"
                  "\"legacy_caps_hr\":\"0x%08lX\",\"d3d9ex_hr\":\"0x%08lX\",\"d3d9ex_adapters\":%u,"
                  "\"present_immediately\":%s",
                  mode, legacyAdapters, static_cast<unsigned long>(capsHr),
                  static_cast<unsigned long>(exHr), exAdapters, presentImmediately ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// DACOM DirectX9 wrapper factory
// ---------------------------------------------------------------------------

class ProbeDirectX9Factory final : public IComponentFactory {
public:
    Genresult __stdcall QueryInterface(const char* iid, void** out) override {
        if (!out) {
            return kGrInterfaceUnsupported;
        }
        if (iid && std::strcmp(iid, "1.11_IComponentFactory") == 0) {
            AddRef();
            *out = static_cast<IComponentFactory*>(this);
            return kGrOk;
        }
        *out = nullptr;
        return kGrInterfaceUnsupported;
    }

    unsigned long __stdcall AddRef() override {
        return static_cast<unsigned long>(InterlockedIncrement(&m_RefCount));
    }

    unsigned long __stdcall Release() override {
        return static_cast<unsigned long>(InterlockedDecrement(&m_RefCount));
    }

    Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) override {
        if (!g_OrigDirectX9Factory) {
            if (instance) {
                *instance = nullptr;
            }
            return kGrInterfaceUnsupported;
        }
        SelectRenderDevice();
        const Genresult gr = g_OrigDirectX9Factory->CreateInstance(desc, instance);
        if (gr == kGrOk && instance && *instance) {
            InstallPipelineVtableHooks(*instance);
        }
        return gr;
    }

private:
    volatile LONG m_RefCount = 1;
};

ProbeDirectX9Factory g_ProbeFactory;

int __cdecl FindOriginalDirectX9Cb(IDAComponent* factory, const char* /*name*/, void* /*priority*/,
                                   void* /*context*/) {
    if (factory && factory != static_cast<IDAComponent*>(&g_ProbeFactory)) {
        factory->QueryInterface("1.11_IComponentFactory",
                                reinterpret_cast<void**>(&g_OrigDirectX9Factory));
        if (g_OrigDirectX9Factory) {
            return 0;  // stop walk
        }
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Fault log (fault_log) and heap checks (heap_check)
// ---------------------------------------------------------------------------
//
// The fault handler can run while the heap is already damaged, so it formats into stack
// buffers and writes the exception and a stack scan before it asks DbgHelp (which allocates)
// for the symbolised stack.

PVOID g_FaultHandler = nullptr;
volatile LONG g_FaultCount = 0;
volatile LONG g_FaultLogClosed = 0;
HANDLE g_FaultProcess = nullptr;
bool g_FaultSymbolsLoaded = false;
char g_FaultExeDir[MAX_PATH] = {};
bool g_HeapCorruptLogged = false;
int g_HeapLastGoodFrame = -1;

void WriteLogLineRaw(const char* body) {
    if (InterlockedCompareExchange(&g_FaultLogClosed, 0, 0) != 0) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), body);
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// "<module>+0x<offset>" without heap use; false when the address lies in no module.
bool DescribeCodeAddress(uintptr_t address, char* out, size_t outSize) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(address), &mod) ||
        mod == nullptr) {
        std::snprintf(out, outSize, "0x%08lx", static_cast<unsigned long>(address));
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    const char* name = std::strrchr(path, '\\');
    name = name != nullptr ? name + 1 : path;
    std::snprintf(out, outSize, "%s+0x%lx", name,
                  static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(mod)));
    return true;
}

// A stack value that points just behind a call instruction in a module of the game folder.
bool LooksLikeGameReturnAddress(uintptr_t value) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(value), &mod) ||
        mod == nullptr || mod == g_SelfModule) {
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    if (_strnicmp(path, g_FaultExeDir, std::strlen(g_FaultExeDir)) != 0) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(reinterpret_cast<void*>(value - 6), &mbi, sizeof(mbi)) == 0 ||
        (mbi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE | PAGE_EXECUTE_READWRITE)) == 0) {
        return false;
    }
    const auto* code = reinterpret_cast<const unsigned char*>(value);
    if (code[-5] == 0xE8) {
        return true;  // call rel32
    }
    if (code[-6] == 0xFF && (code[-5] & 0x38) == 0x10) {
        return true;  // call [disp32] / [reg+disp32]
    }
    if (code[-3] == 0xFF && (code[-2] & 0x38) == 0x10) {
        return true;  // call [reg+disp8]
    }
    return code[-2] == 0xFF && (code[-1] & 0x38) == 0x10;  // call reg / [reg]
}

void LogFaultSymbols(LONG faultIndex, const CONTEXT& context) {
    if (!g_FaultSymbolsLoaded) {
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        g_FaultSymbolsLoaded = SymInitialize(g_FaultProcess, g_FaultExeDir, TRUE) != FALSE;
    } else {
        SymRefreshModuleList(g_FaultProcess);
    }
    if (!g_FaultSymbolsLoaded) {
        WriteLogLineRaw("\"event\":\"fault_symbols\",\"ok\":false");
        return;
    }
    CONTEXT ctx = context;
    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = ctx.Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    alignas(SYMBOL_INFO) unsigned char symBuffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer);
    for (int depth = 0; depth < 40; ++depth) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_I386, g_FaultProcess, GetCurrentThread(), &frame, &ctx,
                         nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            frame.AddrPC.Offset == 0) {
            break;
        }
        const uintptr_t pc = static_cast<uintptr_t>(frame.AddrPC.Offset);
        char where[160];
        DescribeCodeAddress(pc, where, sizeof(where));
        char function[200] = "?";
        std::memset(symBuffer, 0, sizeof(symBuffer));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 displacement = 0;
        if (SymFromAddr(g_FaultProcess, frame.AddrPC.Offset, &displacement, sym)) {
            std::snprintf(function, sizeof(function), "%s+0x%llx", sym->Name,
                          static_cast<unsigned long long>(displacement));
        }
        char file[200] = "";
        IMAGEHLP_LINE64 line = {};
        line.SizeOfStruct = sizeof(line);
        DWORD lineDisplacement = 0;
        if (SymGetLineFromAddr64(g_FaultProcess, frame.AddrPC.Offset, &lineDisplacement, &line) &&
            line.FileName != nullptr) {
            const char* src = std::strstr(line.FileName, "\\src\\");
            std::snprintf(file, sizeof(file), "%s:%lu", src != nullptr ? src + 1 : line.FileName,
                          static_cast<unsigned long>(line.LineNumber));
        }
        for (char* p = file; *p != '\0'; ++p) {
            if (*p == '\\') *p = '/';
        }
        char msg[700];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"fault_frame\",\"fault\":%ld,\"depth\":%d,\"address\":\"%s\","
                      "\"function\":\"%s\",\"source\":\"%s\"",
                      faultIndex, depth, where, function, file);
        WriteLogLineRaw(msg);
    }
}

bool IsFatalExceptionCode(DWORD code) {
    switch (code) {
    case 0xC0000374:  // STATUS_HEAP_CORRUPTION
    case 0xC0000409:  // STATUS_STACK_BUFFER_OVERRUN
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
        return true;
    default:
        return false;
    }
}

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (!IsFatalExceptionCode(code)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const LONG index = InterlockedIncrement(&g_FaultCount);
    if (index > 4) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const uintptr_t address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    char where[160];
    DescribeCodeAddress(address, where, sizeof(where));
    char access[96] = "";
    if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        std::snprintf(access, sizeof(access), ",\"access\":%lu,\"target\":\"0x%08lx\"",
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[0]),
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[1]));
    }
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"fault\",\"fault\":%ld,\"frame\":%d,\"code\":\"0x%08lX\","
                  "\"address\":\"%s\",\"thread\":%lu,\"quit_posted\":%s%s",
                  index, g_TotalFrames, static_cast<unsigned long>(code), where,
                  static_cast<unsigned long>(GetCurrentThreadId()), g_QuitPosted ? "true" : "false",
                  access);
    WriteLogLineRaw(msg);

    // Stack scan: return addresses into game modules between ESP and ESP + 8 KB.
    const CONTEXT& ctx = *info->ContextRecord;
    char scan[1800];
    size_t used = static_cast<size_t>(
        std::snprintf(scan, sizeof(scan), "\"event\":\"fault_stack_scan\",\"fault\":%ld,\"addresses\":[",
                      index));
    int found = 0;
    const auto* stack = reinterpret_cast<const uintptr_t*>(static_cast<uintptr_t>(ctx.Esp));
    for (int i = 0; i < 2048 && found < 32; ++i) {
        MEMORY_BASIC_INFORMATION mbi = {};
        if (VirtualQuery(stack + i, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT) {
            break;
        }
        const uintptr_t value = stack[i];
        if (!LooksLikeGameReturnAddress(value)) {
            continue;
        }
        char entry[160];
        DescribeCodeAddress(value, entry, sizeof(entry));
        const int n = std::snprintf(scan + used, sizeof(scan) - used, "%s\"%s\"", found ? "," : "", entry);
        if (n < 0 || used + static_cast<size_t>(n) + 4 >= sizeof(scan)) {
            break;
        }
        used += static_cast<size_t>(n);
        ++found;
    }
    std::snprintf(scan + used, sizeof(scan) - used, "]");
    WriteLogLineRaw(scan);

    LogFaultSymbols(index, ctx);
    return EXCEPTION_CONTINUE_SEARCH;
}

void InstallFaultHandler() {
    GetModuleFileNameA(nullptr, g_FaultExeDir, MAX_PATH);
    char* slash = std::strrchr(g_FaultExeDir, '\\');
    if (slash != nullptr) {
        slash[1] = '\0';
    }
    // A handle of its own gives DbgHelp a session apart from the frame dissection's.
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &g_FaultProcess, 0,
                    FALSE, DUPLICATE_SAME_ACCESS);
    g_FaultHandler = AddVectoredExceptionHandler(1, FaultHandler);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"fault_log\",\"installed\":%s",
                  g_FaultHandler != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// HeapValidate on every heap of the process. Logs the first failure (with the last frame that
// passed) once; `where` names the check point.
bool ValidateProcessHeaps(const char* where) {
    HANDLE heaps[64];
    const DWORD count = GetProcessHeaps(64, heaps);
    const HANDLE processHeap = GetProcessHeap();
    for (DWORD i = 0; i < count && i < 64; ++i) {
        if (HeapValidate(heaps[i], 0, nullptr)) {
            continue;
        }
        if (!g_HeapCorruptLogged) {
            g_HeapCorruptLogged = true;
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"heap_check\",\"ok\":false,\"where\":\"%s\",\"frame\":%d,"
                          "\"last_good_frame\":%d,\"heap\":%lu,\"process_heap\":%s",
                          where, g_TotalFrames, g_HeapLastGoodFrame, static_cast<unsigned long>(i),
                          heaps[i] == processHeap ? "true" : "false");
            WriteLogLineRaw(msg);
        }
        return false;
    }
    g_HeapLastGoodFrame = g_TotalFrames;
    return true;
}

void MaybeCheckHeaps() {
    if (g_Config.heapCheckFrames <= 0 || g_HeapCorruptLogged ||
        g_TotalFrames % g_Config.heapCheckFrames != 0) {
        return;
    }
    ValidateProcessHeaps("frame");
}

void InitializeProbe() {
    g_AttachTickMs = GetTickCount64();
    InitializeCriticalSection(&g_Lock);
    InitializeCriticalSection(&g_InputLock);
    g_InputLockInitialized = true;
    InitializeCriticalSection(&g_VideoLock);
    g_VideoLockInitialized = true;

    const std::string exeDir = GetExeDir();
    g_ScenarioPath = GetEnvString("FL_PROBE_SCENARIO");
    if (g_ScenarioPath.empty()) {
        g_ScenarioPath = JoinPath(exeDir, "fl_probe.ini");
    }
    g_ScenarioRelPath = GetEnvString("FL_PROBE_SCENARIO_REL");
    if (g_ScenarioRelPath.empty()) {
        g_ScenarioRelPath = NormalizeScenarioRelPath(g_ScenarioPath);
    }
    g_LogPath = GetEnvString("FL_PROBE_LOG");
    if (g_LogPath.empty()) {
        g_LogPath = JoinPath(exeDir, "fl_probe.log");
    }
    g_OutDir = GetEnvString("FL_PROBE_OUT_DIR");
    g_TracePath = GetEnvString("FL_PROBE_TRACE");

    g_Config = LoadScenario(g_ScenarioPath);
    g_ProbeRole = ToLower(GetEnvString("FL_PROBE_ROLE"));
    if (g_ProbeRole.empty() && ToLower(ModuleNameOfAddress(GetModuleHandleA(nullptr))) == "flserver.exe") {
        g_ProbeRole = "server";
    }
    // Input isolation applies to the game; the server has no game input.
    g_InputIsolation = g_Config.valid && g_Config.inputIsolation && g_ProbeRole != "server";
    g_VirtualInputActive = g_Config.valid && (g_Config.virtualInput || g_InputIsolation);

    char initMsg[1024];
    std::snprintf(
        initMsg, sizeof(initMsg),
        "\"event\":\"dll_attach\",\"scenario\":\"%s\",\"valid\":%s,\"steps\":%u,\"max_seconds\":%.2f,\"virtual_input\":%s,"
        "\"input_isolation\":%s,\"skip_animations\":%s",
        JsonEscape(g_ScenarioRelPath).c_str(), g_Config.valid ? "true" : "false",
        static_cast<unsigned int>(g_Config.steps.size()), g_Config.maxSeconds,
        g_VirtualInputActive ? "true" : "false", g_InputIsolation ? "true" : "false",
        g_Config.skipAnimations ? "true" : "false");
    WriteLogLine(initMsg);
    // The network modules loaded before the guard goes in (none: nothing in the process could
    // reach the network before it).
    std::string netModulesBefore;
    for (const char* name : {"ws2_32.dll", "wsock32.dll", "mswsock.dll", "dpnet.dll", "dpnathlp.dll"}) {
        if (GetModuleHandleA(name) != nullptr) {
            netModulesBefore += std::string(netModulesBefore.empty() ? "" : ",") + "\"" + name + "\"";
        }
    }
    WriteLogLine("\"event\":\"net_modules_before_guard\",\"modules\":[" + netModulesBefore + "]");
    if (!InstallNetworkGuard()) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"network guard incomplete, process ended\"");
        TerminateProcess(GetCurrentProcess(), kNetGuardFailedExitCode);
    }
    // The probe stays loaded until the process ends: the guard lasts as long, and the watchdog
    // thread, which ends a run whose game does not exit after the quit, runs to the end.
    {
        HMODULE pinned = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCSTR>(&InitializeProbe), &pinned);
    }
    InstallDirectPlayHostHook();
    g_UserDirRoot = GetEnvString("FL_PROBE_USER_DIR");
    if (g_ProbeRole == "server") {
        g_FreelancerIniRedirect = GetEnvString("FL_PROBE_FREELANCER_INI");
    }
    if (g_ProbeRole == "client" || g_ProbeRole == "server") {
        StartVirtualRegistry();
        if (g_ProbeRole == "server") {
            // FLServer's MFC settings: the decomp's server uses MFC 14, the original MFC 4.2.
            PatchRegistryImports(GetModuleHandleA("mfc140.dll"));
            PatchRegistryImports(GetModuleHandleA("mfc42.dll"));
        }
    }

    if (!g_Config.valid) {
        return;
    }

    InstallModalDialogHooks();
    if (g_ProbeRole != "server") {
        InstallMovieHooks();
    }
    if (g_Config.faultLog) {
        InstallFaultHandler();
    }
    if (g_ProbeRole == "server") {
        // The server runs on the real clock, ticks in ServerTick and has no render pipeline.
        g_Config.virtualClockFps = 0.0;
        StartVirtualClock();
        return;
    }
    InstallVirtualInputHooks();
    StartVirtualClock();
    g_StepIndex = 0;
    BeginCurrentStep();

    HMODULE dacomMod = GetModuleHandleA("dacom.dll");
    if (!dacomMod) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"dacom.dll not loaded\"");
        return;
    }
    auto pfnAcquire = reinterpret_cast<DacomAcquireFn>(GetProcAddress(dacomMod, "DACOM_Acquire"));
    if (!pfnAcquire) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire missing\"");
        return;
    }
    ICOManager* dacom = pfnAcquire();
    if (!dacom) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire returned null\"");
        return;
    }

    dacom->EnumerateComponents("DirectX9", FindOriginalDirectX9Cb, nullptr);
    if (!g_OrigDirectX9Factory) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DirectX9 factory not registered\"");
        return;
    }

    // Priority 0x50000000 sorts ahead of RP9.dll's 0x40000000.
    const Genresult regGr = dacom->RegisterComponent(
        &g_ProbeFactory, "DirectX9", reinterpret_cast<void*>(static_cast<uintptr_t>(0x50000000)));
    char regMsg[128];
    std::snprintf(regMsg, sizeof(regMsg), "\"event\":\"factory_registered\",\"gr\":%ld", regGr);
    WriteLogLine(regMsg);
}

void ShutdownProbe(bool processTerminating) {
    InterlockedExchange(&g_ShutdownRequested, 1);
    InterlockedExchange(&g_ProbeDetaching, 1);
    if (g_FaultHandler != nullptr) {
        RemoveVectoredExceptionHandler(g_FaultHandler);
        g_FaultHandler = nullptr;
    }
    InterlockedExchange(&g_FaultLogClosed, 1);
    ClearAllVirtualInputs();
    if (!processTerminating && g_WatchdogThread) {
        WaitForSingleObject(g_WatchdogThread, 1000);
    }
    if (g_WatchdogThread) {
        CloseHandle(g_WatchdogThread);
        g_WatchdogThread = nullptr;
    }

    if (!processTerminating) {
        StopVideoCaptureIfActive("dll_detach", -1);
        if (g_DissectWicFactory) {
            g_DissectWicFactory->Release();
            g_DissectWicFactory = nullptr;
        }
        if (g_MfStarted) {
            MFShutdown();
            g_MfStarted = false;
        }
        if (g_ComInitializedByProbe) {
            CoUninitialize();
            g_ComInitializedByProbe = false;
        }
    }

    LogNetGuardSummary();
    char msg[160];
    if (!processTerminating) {
        RemoveNetworkGuard();
    }
    const ULONGLONG quitAt = static_cast<ULONGLONG>(g_QuitRequestedMs);
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"quit_to_exit_ms\":%lld",
                  g_TotalFrames, g_SceneFrames,
                  quitAt != 0 ? static_cast<long long>(GetTickCount64() - quitAt) : -1LL);
    WriteLogLine(msg);

    if (!processTerminating && g_OrigDirectX9Factory) {
        g_OrigDirectX9Factory->Release();
    }
    g_OrigDirectX9Factory = nullptr;

    if (g_VideoLockInitialized) {
        DeleteCriticalSection(&g_VideoLock);
        g_VideoLockInitialized = false;
    }
    if (g_InputLockInitialized) {
        DeleteCriticalSection(&g_InputLock);
        g_InputLockInitialized = false;
    }

    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    LeaveCriticalSection(&g_Lock);
    DeleteCriticalSection(&g_Lock);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_SelfModule = module;
        DisableThreadLibraryCalls(module);
        InitializeProbe();
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownProbe(reserved != nullptr);
    }
    return TRUE;
}
