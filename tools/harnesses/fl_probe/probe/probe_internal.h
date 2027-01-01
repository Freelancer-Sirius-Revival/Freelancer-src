// probe_internal.h -- Declarations shared by the probe's source files: types, constants,
// functions and globals used in more than one file, in the order of their definitions.

#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <d3d9.h>
#include <dsound.h>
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

#include "../export_lookup.h"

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
#include <functional>
#include <list>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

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

void ProbeChannelPlayback(void (*emit)(const char*));
void ProbeJointDump(void (*emit)(const char*));

namespace nulld3d9 {
extern bool g_PacePresent;  // null_d3d9.h, included by render_pipeline.cpp
}  // namespace nulld3d9

namespace probe {

// render_pipeline.cpp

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

using ComponentEnumCallback = int(__cdecl*)(IDAComponent* factory, const char* name,
                                             unsigned long priority, void* context);

struct ICOManager : IDAComponent {
    virtual Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) = 0;
    virtual Genresult __stdcall RegisterComponent(IDAComponent* factory, const char* name,
                                                  unsigned long priority) = 0;
    virtual Genresult __stdcall UnregisterComponent(IDAComponent* factory, const char* name) = 0;
    virtual Genresult __stdcall EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult __stdcall AddLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall RemoveLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall Shutdown() = 0;
    virtual Genresult __stdcall SetINIConfig(const char* iniPath, unsigned int flags) = 0;
};

using DacomAcquireFn = ICOManager*(__cdecl*)();

// Opaque pipeline texture handle (Render/IRenderPipeline.h).
struct RpTextureHandle;

// Matches RpLockedSurface, the out record of RP9::LockBuffer (Width, Height, Pitch, Bits, PixelFormatID).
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

constexpr size_t kSlotSetViewportRect = 19;

constexpr size_t kSlotGetViewportRect = 20;

constexpr size_t kSlotSetDepthRange = 21;

constexpr size_t kSlotGetDepthRange = 22;

constexpr size_t kSlotSetWorld = 25;

constexpr size_t kSlotGetWorld = 26;

constexpr size_t kSlotSetView = 27;

constexpr size_t kSlotGetView = 28;

constexpr size_t kSlotSetModelview = 29;

constexpr size_t kSlotSetProjection = 31;

constexpr size_t kSlotGetProjection = 32;

constexpr size_t kSlotSetLookat = 33;

constexpr size_t kSlotSetOrtho = 34;

constexpr size_t kSlotSetPerspective = 35;

constexpr size_t kSlotDestroyTexture = 44;

constexpr size_t kSlotGetTextureFormat = 48;

constexpr size_t kSlotGetTextureDim = 49;

constexpr size_t kSlotBeginScene = 52;

constexpr size_t kSlotEndScene = 53;

constexpr size_t kSlotResetRenderStates = 54;

constexpr size_t kSlotSetRenderState = 55;

constexpr size_t kSlotGetRenderState = 56;

constexpr size_t kSlotSetTextureStageState = 57;

constexpr size_t kSlotGetTextureStageState = 58;

constexpr size_t kSlotSetTextureStageTexture = 61;

constexpr size_t kSlotGetTextureStageTexture = 62;

constexpr size_t kSlotDrawPrimitive = 64;

constexpr size_t kSlotDrawIndexedPrimitiveUp = 65;

constexpr size_t kSlotDrawPrimitiveVB = 66;

constexpr size_t kSlotDrawIndexedPrimitiveVB = 67;

constexpr size_t kSlotSetWorldN = 71;

// Verified 0-based secondary interface vtable slot indices.
constexpr size_t kRpDrawSlotDrawIndexedPrimitive = 3;

constexpr size_t kRpVbSlotCreateVB = 3;

constexpr size_t kRpVbSlotDestroyVB = 4;

constexpr size_t kRpVbSlotCopyVertices = 6;

constexpr size_t kRpVbSlotSelectVB = 9;

constexpr size_t kRpVbSlotGetVBInfo = 10;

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

using FnDestroyTexture = Genresult(__stdcall*)(void* self, RpTextureHandle* handle);

using FnGetTextureFormat = Genresult(__stdcall*)(void* self, RpTextureHandle* handle, int* outFormat);

using FnGetTextureDim = Genresult(__stdcall*)(void* self, RpTextureHandle* handle, unsigned int* outW,
                                             unsigned int* outH, int* outLevels);

using FnBeginScene = Genresult(__stdcall*)(void* self);

using FnEndScene = Genresult(__stdcall*)(void* self);

using FnResetRenderStates = Genresult(__stdcall*)(void* self);

using FnSetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int value);

using FnGetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int* out);

using FnSetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int value);

using FnGetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int* out);

using FnSetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, RpTextureHandle* handle);

using FnGetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, RpTextureHandle** outHandle);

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
                                              void** out, unsigned int flags);

using FnRpVb_DestroyVB = Genresult(__stdcall*)(void* self, void** handle);

using FnRpVb_CopyVertices = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outOffset,
                                                  const void* srcData, unsigned int startVertex,
                                                  unsigned int count);

using FnRpVb_SelectVB = Genresult(__stdcall*)(void* self, void* handle);

using FnRpVb_GetVBInfo = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outFvf,
                                               unsigned int* outCount);

// scenario.cpp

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
    MouseWheel,
    WaitEvent,
    DumpControls,
    WaitControl,
    TypeText,
    WaitState,
    Scene,  // camera, marker, annotate, pop_sphere (RunSceneStep)
    Story,  // player_move, player_follow, player_fly, player_ring, player_target, player_shoot, protect, destroy, save_game (RunStoryStep)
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
    // near = objective, radius or destination, radius: the point moves with the mission's objectives.
    const float* nearMarker = nullptr;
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
    std::string controlText;    // the control's text (ControlText), any case
    int controlGrey = -1;       // 1: drawn in an override colour, 0: not (ControlGrey), -1: either
    int grid = 16;            // grid spacing in pixels
    double region[4] = {0.0, 0.0, 1.0, 1.0};  // swept area, normalized x0, y0, x1, y1

    // info = <text>: the step's line in the run overlay.
    std::string info;

    // label = <name> of dump_controls: the `kind` of the step's `control` events.
    std::string dumpLabel;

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
    // stop_event = <event>: a counted event that ends the scenario as a failed step does.
    std::string stopEvent;
    // seed = <n>: the value srand gets in freelancer.exe and Server.dll; seed = off keeps the
    // game's own. Default with the virtual clock: 1.
    bool seedFixed = false;
    bool seedExplicit = false;
    unsigned int seed = 1;
    // trace = true: the gameplay trace file (FL_PROBE_TRACE); trace_interval in game seconds
    // between `state` samples, trace_radius in metres around the player (negative: every ship
    // of the system).
    bool trace = false;
    // local_packet_trace = true: a `local_packet` trace line for every packet that crosses
    // rpclocal.dll (local_packets.cpp); written to the trace file also without trace = true.
    bool localPacketTrace = false;
    // local_packet_events = <text>, ...: a `local_packet` log event for every packet whose class
    // name contains one of the texts, case ignored.
    std::vector<std::string> localPacketEvents;
    bool channelTrace = false;
    // joint_dump: once in space, dump the joint blocks of every .cmp file (joint_probe.cpp).
    bool jointDump = false;
    bool laneTrace = false;
    bool audioFocusTest = false;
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
    // skip_animations = all: also the scenes of the story, which need [Cinematics] escape_skips_all.
    bool skipAllAnimations = false;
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
    double missileTestDelay = 15.0;       // real seconds from the end of the launch to the first
    std::string missileTestObject;
    std::string missileTestLoadout = "MP_ge_fighter";
    std::string missileTestHardpoint = "HpWeapon02";
    std::string missileTestLauncher = "missile01_mark01";
    std::string missileTestAmmo = "missile01_mark01_ammo";
    int missileTestAmmoCount = 60;
    // random_population = false: the process that runs the server keeps Content.dll's population
    // switch off (KeepRandomPopulationOff). player_invulnerable = true: the ship of player 1 is
    // kept invulnerable (KeepPlayerInvulnerable).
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
    // rc_trace = true (server): `rc_begin` and `rc_set` trace lines for Server.dll's calls of
    // PhySys::RCBegin and RCSet, the start and the samples of the copy of a player's ship
    // (InstallRcTraceHooks), and the log lines `rc_handover` and `launch_copy` of the copy's
    // first 3 s (LaunchCopyWatchTick).
    bool rcTrace = false;
    // server_objects = true: the server writes the position of every ship into shared memory
    // each tick (ServerObjectsTick), which the client's markers and places read.
    bool serverObjects = false;
    // hold_updates = <s> (client): an UPDATEOBJECT is dropped unless the last one sent is at
    // least that old (HookDpClientSend).
    double holdUpdatesSeconds = 0.0;
    // hold_player_stats = true (client): the game's requests for the player stats do not reach the
    // server until the step player_stats with hold = false (HookDpClientSend).
    bool holdPlayerStats = false;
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
    double solarWatchSeconds = 1.0;         // real seconds between `solar_state` lines (0: none)
    // solar_spawn_at = x, y, z: the solar at this place of the system instead of ahead of the ship.
    bool solarSpawnAtSet = false;
    float solarSpawnAt[3] = {};
    // watch_object = <label>, <object> (repeatable; server role and single player): the hull
    // and position of an object, logged as `watch` at every change (WatchObjectsTick). <object>
    // is `player` (the first player's ship), `id:<nickname>` or a number.
    struct WatchObject {
        std::string label;
        std::string object;
    };
    std::vector<WatchObject> watchObjects;
    // destroy_solar = <system>, <solar>, <start | base | space>, <seconds> (repeatable; server
    // role, needs trace): the server destroys the solar (DestroySolarsTick).
    struct DestroySolar {
        std::string system;
        std::string solar;
        std::string when;
        double seconds = 0.0;
    };
    std::vector<DestroySolar> destroySolars;
    // destroy_group = <system>, <solar>, <number>, <start | base | space>, <seconds> (repeatable;
    // server role, needs trace): the solar loses a collision group (DestroyGroupsTick).
    struct DestroyGroup {
        DestroySolar at;
        int number = 0;
    };
    std::vector<DestroyGroup> destroyGroups;
    // dynamic_solar = <system>, <nickname>, <archetype>, <hit points>, <x>, <y>, <z> (repeatable;
    // server role, needs trace): the server creates the solar at its start (DynamicSolarsTick).
    struct DynamicSolar {
        std::string system;
        std::string nickname;
        std::string archetype;
        int hitPts = 0;
        float pos[3] = {};
    };
    std::vector<DynamicSolar> dynamicSolars;
    // group_feeling = <label>, <group> or player, <group> (repeatable; needs trace): the feeling of the first
    // reputation group towards the second, logged when the player first enters a base or space, or the
    // player's reputation with the group, logged at every change.
    struct GroupFeeling {
        std::string label;
        std::string from;
        std::string to;
    };
    std::vector<GroupFeeling> groupFeelings;
    // read_value = <label>, <module>, <symbol>, <type> (repeatable): a global, or a member of the
    // object it points to, read from the module's PDB address every frame (ReadValuesTick).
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
std::string Trim(const std::string& s);
std::string ToLower(std::string s);
std::string StripInlineComment(const std::string& s);
std::string PathWithoutExtension(const std::string& path);
bool IsAbsolutePath(const std::string& p);
std::string GetExeDir();
std::string GetEnvString(const char* name);
std::string JoinPath(const std::string& dir, const std::string& leaf);
void EnsureParentDirectories(const std::string& filePath);
ProbeConfig LoadScenario(const std::string& iniPath);

// fl_probe.cpp
extern CRITICAL_SECTION g_Lock;
extern FILE* g_LogFile;
extern std::string g_LogPath;
extern std::string g_ScenarioPath;
extern std::string g_OutDir;
extern ProbeConfig g_Config;
extern ULONGLONG g_AttachTickMs;
extern std::string g_TracePath;
extern FILE* g_TraceFile;
std::string JsonEscape(const std::string& s);
double ElapsedSec();
void WriteLogLine(const std::string& jsonBody);
extern HMODULE g_SelfModule;
extern uintptr_t g_SelfBase;
extern uintptr_t g_SelfEnd;
extern uintptr_t g_Rp9Base;
extern uintptr_t g_Rp9End;
extern std::string g_ScenarioRelPath;
extern IComponentFactory* g_OrigDirectX9Factory;
extern bool g_VtableHooked;
extern bool g_SubVtablesHooked;
extern void** g_HookedVtable;
extern void* g_PipelineSelf;
extern ptrdiff_t g_RpDrawOffset;
extern ptrdiff_t g_RpVbOffset;
extern FnGetPipelineState g_OrigGetPipelineState;
extern FnCreateBuffers g_OrigCreateBuffers;
extern FnDestroyGpuResources g_OrigDestroyGpuResources;
extern FnClearBuffers g_OrigClearBuffers;
extern FnSwapBuffers g_OrigSwapBuffers;
extern FnLockBuffer g_OrigLockBuffer;
extern FnUnlockBuffer g_OrigUnlockBuffer;
extern FnSetViewportRect g_OrigSetViewportRect;
extern FnGetViewportRect g_OrigGetViewportRect;
extern FnSetDepthRange g_OrigSetDepthRange;
extern FnGetDepthRange g_OrigGetDepthRange;
extern FnSetWorld g_OrigSetWorld;
extern FnGetWorld g_OrigGetWorld;
extern FnSetView g_OrigSetView;
extern FnGetView g_OrigGetView;
extern FnSetModelview g_OrigSetModelview;
extern FnSetProjection g_OrigSetProjection;
extern FnGetProjection g_OrigGetProjection;
extern FnSetLookat g_OrigSetLookat;
extern FnSetOrtho g_OrigSetOrtho;
extern FnSetPerspective g_OrigSetPerspective;
extern FnDestroyTexture g_OrigDestroyTexture;
extern FnGetTextureFormat g_OrigGetTextureFormat;
extern FnGetTextureDim g_OrigGetTextureDim;
extern FnBeginScene g_OrigBeginScene;
extern FnEndScene g_OrigEndScene;
extern FnResetRenderStates g_OrigResetRenderStates;
extern FnSetRenderState g_OrigSetRenderState;
extern FnGetRenderState g_OrigGetRenderState;
extern FnSetTextureStageState g_OrigSetTextureStageState;
extern FnGetTextureStageState g_OrigGetTextureStageState;
extern FnSetTextureStageTexture g_OrigSetTextureStageTexture;
extern FnGetTextureStageTexture g_OrigGetTextureStageTexture;
extern FnDrawPrimitive g_OrigDrawPrimitive;
extern FnDrawIndexedPrimitiveUp g_OrigDrawIndexedPrimitiveUp;
extern FnDrawPrimitiveVB g_OrigDrawPrimitiveVB;
extern FnDrawIndexedPrimitiveVB g_OrigDrawIndexedPrimitiveVB;
extern FnSetWorldN g_OrigSetWorldN;
extern FnRpDraw_DrawIndexedPrimitive g_OrigRpDraw_DrawIndexedPrimitive;
extern FnRpVb_CreateVB g_OrigRpVb_CreateVB;
extern FnRpVb_DestroyVB g_OrigRpVb_DestroyVB;
extern FnRpVb_CopyVertices g_OrigRpVb_CopyVertices;
extern FnRpVb_SelectVB g_OrigRpVb_SelectVB;
extern FnRpVb_GetVBInfo g_OrigRpVb_GetVBInfo;
extern void* g_SelectedVb;
extern unsigned int g_SelectedVbFvf;
extern bool g_EverSetWorld;
extern bool g_EverSetView;
extern bool g_EverSetProjection;
extern HWND g_Hwnd;
extern int g_ClientWidth;
extern int g_ClientHeight;
extern HANDLE g_WatchdogThread;
extern volatile LONG g_ShutdownRequested;
extern bool g_VirtualInputActive;
extern bool g_RealActivation;
extern bool g_InScene;
extern bool g_DrewPerspectiveThisFrame;
extern int g_TotalFrames;
extern int g_SceneFrames;
extern int g_CurrentFillMode;
extern size_t g_StepIndex;
extern bool g_StepTimerStarted;
extern ULONGLONG g_StepStartMs;
extern int g_StepFrames;
extern int g_StepSceneFrames;
extern bool g_StepPhaseInitialized;
extern int g_StepSubPhase;
extern int g_StepStartMouseX;
extern int g_StepStartMouseY;
extern bool g_QuitPosted;
extern volatile LONGLONG g_QuitRequestedMs;
extern int g_QuitFrame;
extern volatile LONG g_ProbeDetaching;
extern bool g_NullRenderDevice;

constexpr const char* kNoDisplayAdapterDetail =
    "this session has no D3D9 display adapter (for example a disconnected remote session); the "
    "game runs on the probe's null render device and produces no picture";

bool PatchModuleIat(HMODULE mod, const char* dllName, const char* procName, void* replacement,
                    void** outOrig = nullptr);

// virtual_clock.cpp
std::string ModuleNameOfAddress(const void* address);

// input_and_window.cpp
std::string WideToUtf8(const wchar_t* text);

// net_guard.cpp
void LogNetGuardSummary();

// Exit code of a process whose guard could not be completed.
constexpr UINT kNetGuardFailedExitCode = 0x4E47;
extern std::string g_ProbeRole;
bool InstallNetworkGuard();
void RemoveNetworkGuard();

// render_pipeline.cpp
void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original);

// net_guard.cpp
std::string DirectPlayAddressUrl(void* address);

// game_trace.cpp
void CountGameEvent(const std::string& name);

// multiplayer.cpp
double WallClockMs();

// net_guard.cpp
extern std::string g_LastConnectHost;
void InstallDirectPlayHostHook();

// multiplayer.cpp
extern std::string g_UserDirRoot;
void StartVirtualRegistry();
void PatchRegistryImports(HMODULE mod);

// virtual_clock.cpp
void WriteTraceLine(const std::string& body);
// One trace line whether or not trace = true (the trace path set by the runner).
void AppendTraceLine(const std::string& body);

// multiplayer.cpp
// FNV-1a (32 bits) of a block of bytes.
uint32_t Fnv1a(const unsigned char* data, unsigned long size);

// local_packets.cpp
// local_packet_trace = true: replaces rpclocal.dll's two push slots once the module is loaded
// (again after a reload); does nothing while it is not loaded or already hooked.
void InstallLocalPacketHooks();

// server_tests.cpp
void NoteSolarPacket(const unsigned char* bytes, unsigned long size);
void NoteBayPacket(const unsigned char* bytes, unsigned long size);

// multiplayer.cpp
double WallClockMs();

// The client's own position reports as sent (marker sent_updates; the id of the client's ship
// for the places and markers of a multiplayer client).
struct SentUpdate {
    ULONGLONG ms;  // ProbeClockMs at the send
    float pos[3];
};
extern SRWLOCK g_SentUpdatesLock;
extern std::vector<SentUpdate> g_SentUpdates;
extern unsigned int g_ClientOwnShip;

// virtual_clock.cpp
ULONGLONG ProbeClockMs();

// multiplayer.cpp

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
SharedServerObjects* OpenSharedServerObjects(bool create);
bool ReadSharedServerObjects(SharedServerObjects& out);

// input_and_window.cpp
void ServerTick();

// scene_objects.cpp
void ServerObjectsTick();

// multiplayer.cpp
void PatchMultiplayerImports(HMODULE mod, const std::string& nameLower);

// virtual_clock.cpp
extern bool g_VirtualClock;
extern LONGLONG g_QpcFrequency;
extern DWORD g_GameThreadId;
extern int g_VirtualPollAdvances;
extern volatile LONG g_RandCalls;
ULONGLONG ProbeClockMs();
DWORD VirtualTickCount();
std::string ModuleNameOfAddress(const void* address);
void WriteTraceLine(const std::string& body);

// game_trace.cpp
void InstallContentHooks();

// input_and_window.cpp
void PatchInputIatOnModule(HMODULE mod);

// virtual_clock.cpp
extern std::string g_FreelancerIniRedirect;
void PatchGameModules();
void StartVirtualClock();
extern bool g_GameInForeground;
LONGLONG RealQpcNow();
extern LONGLONG g_PaceLastQpc;
void StepVirtualClock();
void LogFrameRate();
void WriteTraceLine(const std::string& body);
void WriteGameEvent(const std::string& body);

// game_trace.cpp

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
extern std::vector<NpcCreation> g_NpcCreations;
void CountGameEvent(const std::string& name);
// The events whose names begin with prefix count from 0 again.
void ForgetGameEvents(const std::string& prefix);
int GetGameEventCount(const std::string& name);
// The first and the last position in the objectives of the player's mission (mission_objectives).
extern float g_ObjectivePosition[3];
extern float g_DestinationPosition[3];
std::string PositionText(const float position[3]);
bool ReadDwordsGuarded(const void* src, unsigned int* out, int count);

// story.cpp
void StoryTick();

// test_plugins.cpp
void TestPluginsTick();
unsigned int StoryObjectOf(const std::string& label);
// False while the game does not accept the step yet.
bool RunStoryStep(const ProbeStep& step);

// scene_markers.cpp
void RecordNpcGoto(unsigned int ship, const float* destination);

// scene_objects.cpp
void SceneOnContentLoaded(HMODULE content);

// game_trace.cpp
void InstallContentHooks();

using FnSpaceObjGetLocation = int(__cdecl*)(unsigned int obj, float* position, float* orientation);
void MaybeTracePositions();
bool ReadNpcCommMuted(bool& anyMuted);

// trace_npc_comm = pdb: m_CommMuted and m_CommLinesLeft of CContentNpcShip, read from the
// Content.pdb next to the loaded Content.dll (DbgHelp type information, base classes
// included), so that two builds with different layouts can both be traced.
constexpr DWORD kSymTagData = 7;        // cvconst.h SymTagData

constexpr DWORD kSymTagBaseClass = 18;  // cvconst.h SymTagBaseClass

long PdbMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member,
                     int depth);
long PdbBaseClassOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName);
extern int* g_GameCursorX;
extern int* g_GameCursorY;

struct PdbGlobalSearch {
    const char* name;
    DWORD64 address;
    ULONG typeIndex = 0;  // the type of the global
};
BOOL CALLBACK FindPdbGlobal(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context);
LONG MouseMoveCounts();
void ResolveGameCursor();

// ui_controls.cpp

struct Win3DAccess {
    bool resolved = false;
    bool ok = false;
    void* const* hover = nullptr;
    long nameOffset = -1;
    long parentOffset = -1;
    long userDataOffset = -1;
    // The direct lookup: s_Registry (count, head, tail), the interface camera
    // s_Win3DSceneCamera, CWin3D::Flags and CWin3D::Placement, and the CSpaceCamera members of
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
    // whose first member is its text, a std::wstring), CRichTextWin::m_Content (a RenderDisplayList:
    // +4 the head of its std::list, cells next, previous, node), CTextNode::m_Text (std::wstring) and
    // CTextPtrNode::m_TextPtr / m_TextLen.
    long nnTextFontStringOffset = -1;
    // CNNTextControl::m_ColourOverride: set while the text is drawn in the colour of
    // WIN_PROP_COLOUR; the dealers grey a row that cannot be bought this way.
    long nnTextColourOverrideOffset = -1;
    // CNNNavMap::m_ShadeVertices (a std::vector) from its CWinControl part: the zone vertices of the
    // political and patrol views.
    long navShadeVerticesOffset = -1;
    // CNNNavMap::m_Items (a std::list of NavMapItem*) from its CWinControl part, and the item
    // members client_solar reads.
    long navItemsOffset = -1;
    long navItemIdOffset = -1;
    long navItemShownOffset = -1;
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
extern Win3DAccess g_Win3D;
extern const float* g_GameMouseSpeed;
extern const double* g_GameMouseAxisScale;
extern const unsigned* g_GameSurfaceWidth;
void ResolveWin3DAccess();

// client_state.cpp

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
    long objRWInShip = -1;
    long laneFlags = -1;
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
    // The game's option table, g_Display.Options (GameOptions.cpp: GetGameOption reads it); the
    // step interface switches its [INTERFACE], HUD and DRAW MOUSE entries.
    int* displayOptions = nullptr;
};
extern GameStateAccess g_GameState;
DWORD64 PdbGlobalAddress(HANDLE symHandle, DWORD64 modBase, const char* name, ULONG* typeIndex = nullptr);
void ResolveGameState();

// The HUD's pick state, the rule of HUDIsMousePickBlocked: blocked while a NeuroNet screen is up,
// the cursor is hidden (the cinematic camera modes), the local server tick is paused, a room
// transition runs, or the player is in space without a ship object (after the launch until the
// ship is created); free on a base. Unknown without the PDB symbols.
enum class HudPick { Unknown, Free, Blocked };
bool ReadClientShipPosition(float pos[3]);
bool ReadClientShipThrottle(float& throttle);
bool ReadClientShipTarget(bool& hasTarget);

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
int ReadTableEntryRows(const void* table);
bool RttiHasBase(const void* object, const char* decoratedName);
std::string Win3DNameOf(const void* object);
void* Win3DParentOf(const void* object);
int HudShiftPixels(const void* object);
extern AnimationState g_Animation;
extern int g_AnimationBusyFrame;

constexpr int kAnimationQuietFrames = 15;
bool AnimationBusy(const AnimationState& a);

// input_and_window.cpp
void InjectSingleKey(int vk, bool down);

// client_state.cpp
extern HudPick g_HudPick;

// The game drops a HUD command on the frame the HUD takes input again (CHUD_Maneuvers::OnEvent
// while the pick is blocked, as after the launch cinematic): a key step waits until the pick has
// been free for this many frames.
constexpr int kHudSettleFrames = 30;
extern const char* g_HudPickReason;
extern int g_HudPickSinceFrame;
void TickClientState();

bool ReadRttiClassName(const void* object, char* out, size_t outSize, const char* requiredBase,
                       bool* hasBase);
bool RttiHasBase(const void* object, const char* base);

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
std::string Win3DNameOf(const void* object);
void* Win3DParentOf(const void* object);

// input_and_window.cpp
void UpdateClientDimensionsFromWindow();
void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent);

// client_state.cpp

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
extern HoverSweep g_Sweep;

// The step's region in client pixels.
struct PixelRect {
    int x0, y0, x1, y1;
};
PixelRect StepRegionPixels(const ProbeStep& step);
bool StartHoverSweepGrid(const ProbeStep& step, int spacing, const PixelRect& area);
bool StartHoverSweep(const ProbeStep& step);
void DescribeControl(ControlInfo& info);
bool ControlMatches(const ControlInfo& info, const ProbeStep& step);
bool AdvanceHoverSweep();
std::string ControlText(const void* object);
int ControlGrey(const void* object);
bool ControlMatches(const ControlInfo& info, const ProbeStep& step);
std::string ControlJson(const ControlInfo& info, int x, int y);
void DumpSweptControls(int stepOrder);

// ui_controls.cpp

// A registry object: flags, shown (active, visible, every ancestor visible), screen point.
struct RegistryControl {
    ControlInfo info;
    unsigned char flags = 0;
    bool shown = false;
    bool onScreen = false;
    int x = 0;
    int y = 0;
};
bool CollectRegistryControls(std::vector<RegistryControl>& out);

enum class RegistryFind { Found, Absent, Unavailable };
RegistryFind FindRegistryControl(const ProbeStep& step, bool pickable, RegistryControl& found);
void DumpRegistryControls(const ProbeStep& step, const std::vector<RegistryControl>& controls);

//
// The NeuroNet dialogs that wait for an answer (NN_Prompt, NN_Error, NN_Confirm,
// NN_NetworkOperation) and their texts: the texts of the shown controls below the dialog, a
// CNNTextControl's FontString text and the text nodes of a CRichTextWin's content list.
const char* const kPromptNames[] = {"NN_Prompt", "NN_Error", "NN_Confirm", "NN_NetworkOperation"};

struct OpenPrompt {
    const void* object = nullptr;
    std::string name;
    std::string text;
};
std::vector<OpenPrompt> FindOpenPrompts();
size_t LogOpenPrompts(const char* when, int stepOrder);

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

constexpr int kLookupRetryFrames = 2;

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
extern ControlLookup g_Lookup;

// scene_markers.cpp

// A raw key of a step (the last one given), or fallback.
std::string StepValue(const ProbeStep& step, const char* key, const std::string& fallback = std::string());

// ui_controls.cpp
void LogControlNotFound(const ProbeStep& step, double waitedSec, int attempts);

enum class LookupStart { CheckPoint, Sweeping, Absent, Unsettled };
LookupStart BeginControlLookup(const ProbeStep& step, bool first);
bool FindCharacterPoint(unsigned int nameIds, int& x, int& y);

enum class LookupResult { Point, Sweeping, NotFound };
LookupResult ContinueControlLookup(const ProbeStep& step);

// The hover check before the press: Press (the hover is the object, or a sweep has just read it
// at this point), Sweeping (the spiral or the scan has started) or Retry (no object under the
// direct point yet, as while a screen fades in, or another one, as while controls slide in: the
// lookup is repeated from the registry, at most kDirectRechecks times, before the spiral).
enum class CheckResult { Press, Sweeping, Retry };
CheckResult ConfirmControlLookup(const ProbeStep& step);

// game_trace.cpp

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
    HMODULE server = nullptr;  // the Server.dll of the addresses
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
extern TraceExports g_TraceFns;
bool ResolveTraceExports();
unsigned int GamePlayerId();

// input_and_window.cpp
void TestAudioFocus();

// game_trace.cpp
extern bool g_SpeedKnown;
bool ReadPlayerMotion(float pos[3], double& speed);
void TraceTick();

// server_tests.cpp
void InstallMissileHooks(HMODULE serverDll);
void LaunchCopyWatchTick();
void InstallRcTraceHooks(HMODULE serverDll);
void MissileTick();

// server_log.cpp
// memberOffset receives the offset of `members` in the object that the global points to
// (PdbPointeeMemberOffset).
uintptr_t ResolvePdbGlobalAddress(HMODULE mod, const std::string& name, const std::string& members = std::string(),
                                  long* memberOffset = nullptr);
// The offset of a member of a member ("m_Part.Flash") in the type that a pointer type points to;
// -1 when there is none.
long PdbPointeeMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG pointerType, const std::string& members);

// server_tests.cpp

using FnCreateIdProbe = unsigned int(__cdecl*)(const char* name);
void InstallProjectileCount();
void LogProjectileSummary();
void LogWatchSummaries();
void NoteSolarPacket(const unsigned char* bytes, unsigned long size);
void SolarSpawnTick();
void DestroySolarsTick();
void DestroyGroupsTick();
void DynamicSolarsTick();

// multiplayer.cpp

// The server-side settings and the global reads of one frame. A multiplayer client runs no
// server: random population and invulnerability apply in the server's process or in single
// player only.
void ClientReportTick();

// input_and_window.cpp
extern int g_VirtMouseX;
extern int g_VirtMouseY;

// log_hover = true: the interface object under the cursor (s_Hover), logged as `hover` with its
// name, class and parent at every change (the client and single player).
HWND ResolveMainWindow();

// capture.cpp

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

// server_log.cpp
void RunServerWindowStep(const ProbeStep& step);
void RunWindowStep(const ProbeStep& step);
void ServerSideTick();

// input_and_window.cpp
extern CRITICAL_SECTION g_InputLock;
extern LONG g_VirtWheel;
extern bool g_InputLockInitialized;
void TestAudioFocus();
extern int g_VirtMouseX;
extern int g_VirtMouseY;
extern bool g_InputIsolation;
extern volatile LONG g_TranslatedChars;
void PatchInputIatOnModule(HMODULE mod);
void InstallVirtualInputHooks();
std::string WideToUtf8(const wchar_t* text);
void InstallModalDialogHooks();
void InstallMovieHooks();
void NoteForegroundChange();
void EnsureWindowSubclassAndFocus(bool pumpFocus);
void UpdateClientDimensionsFromWindow();
void InjectSingleKey(int vk, bool down);
void PostTypedCharacter(unsigned char ch);
void ApplyKeyComboList(const std::vector<KeyCombo>& combos, bool down);
void ResolveStepPoint(double rawX, double rawY, CoordMode mode, int& outX, int& outY);
void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent);
void SetVirtualMouseButton(int buttonIndex, bool down);
void ClearAllVirtualInputs();
HWND ResolveMainWindow();

// capture.cpp

// Forward declaration so watchdog / shutdown can finalize active MP4 cleanly.
void StopVideoCaptureIfActive(const char* reason, int stepOrder);

// input_and_window.cpp
extern bool g_VideoFrames;
extern std::string g_VideoFramesDir;
extern bool g_VideoSheet;
extern std::vector<std::vector<uint8_t>> g_VideoSheetFrames;
extern std::vector<double> g_VideoSheetTimes;

// scene_annotate.cpp

bool ComposeContactSheet(const std::string& path, const std::vector<std::vector<uint8_t>>& frames,
                         const std::vector<double>& times, uint32_t width, uint32_t height);

// fl_probe.cpp
bool ValidateProcessHeaps(const char* where);

// input_and_window.cpp
void EnsureWatchdogStarted();
void RequestCleanQuit(const char* reason);

// net_guard.cpp
void LogNetGuardSummary();

// input_and_window.cpp
void EnsureWatchdogStarted();

// game_trace.cpp
void InstallContentHooks();

// server_tests.cpp
void InstallMissileHooks(HMODULE serverDll);
void MissileTick();
void InstallRcTraceHooks(HMODULE serverDll);

// input_and_window.cpp
void ServerTick();

// capture.cpp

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

// overlay.cpp
void ComposeOverlayInto(uint8_t* bgra, uint32_t width, uint32_t height);
void OverlayReadServerLog();

// scene_annotate.cpp

// `scale`: the canvas scale of SceneCanvas (3 for pictures, 2 for clip frames).
void ComposeAnnotationsInto(uint8_t* bgra, uint32_t width, uint32_t height, bool markersOnly = false, int scale = 3);
bool SceneAnnotationMargin();

void ComposeMarginPicture(const std::vector<uint8_t>& frame, uint32_t width, uint32_t height, std::vector<uint8_t>& out,
                          uint32_t& outWidth, uint32_t& outHeight);

// scene_markers.cpp
bool EvaluateEffectConditions(const std::string& spec, std::string& status, std::string& countsJson);

// scene_objects.cpp
void PatchActiveCamera();

// multiplayer.cpp
void RunSceneStep(const ProbeStep& step);

// scene_markers.cpp
extern bool g_VideoAnnotate;
extern double g_SceneProgressSeconds;
extern double g_SceneProgressLength;

// capture.cpp
extern double g_VideoProgressLength;

// render_pipeline.cpp
extern int g_LightsMaxSinceCapture;

// capture.cpp

bool CopyLockDataToBgra(const RpLockData& lock, std::vector<uint8_t>& bgra, bool computeStats,
                        CaptureStats* outStats);
std::wstring ToWide(const std::string& s);
HRESULT SaveBgraPngWic(const std::string& outPath, uint32_t width, uint32_t height, uint8_t* bgraData);

// annotate: 0 the frame, 1 the frame with the scene annotations, 2 both (the annotated one as
// <name>_annotated.png).
// Each queue has one ordered consumer. Bound memory in the 32-bit game and
// apply backpressure instead of losing frames if the encoder falls behind.
class CaptureQueue {
    SRWLOCK lock = SRWLOCK_INIT;
    CONDITION_VARIABLE changed = CONDITION_VARIABLE_INIT;
    using Job = std::function<HRESULT()>;
    std::deque<Job> pending;
    PTP_WORK work = nullptr;
    bool busy = false;
    HRESULT result = S_OK;

    static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
        auto& queue = *static_cast<CaptureQueue*>(context);
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        AcquireSRWLockExclusive(&queue.lock);
        while (!queue.pending.empty()) {
            Job job = std::move(queue.pending.front());
            queue.pending.pop_front();
            WakeAllConditionVariable(&queue.changed);
            ReleaseSRWLockExclusive(&queue.lock);
            HRESULT hr = FAILED(com) ? com : job();
            job = nullptr;
            AcquireSRWLockExclusive(&queue.lock);
            if (FAILED(hr) && SUCCEEDED(queue.result)) queue.result = hr;
        }
        queue.busy = false;
        ReleaseSRWLockExclusive(&queue.lock);
        if (SUCCEEDED(com)) CoUninitialize();
    }

public:
    // The producer holds g_VideoLock through submission and shutdown.
    void Submit(Job job) {
        if (!work) work = CreateThreadpoolWork(Run, this, nullptr);
        if (!work) {
            HRESULT hr = job();
            if (FAILED(hr)) result = hr;
            return;
        }
        AcquireSRWLockExclusive(&lock);
        while (pending.size() >= 4) {
            SleepConditionVariableSRW(&changed, &lock, INFINITE, 0);
        }
        pending.push_back(std::move(job));
        if (!busy) {
            busy = true;
            SubmitThreadpoolWork(work);
        }
        ReleaseSRWLockExclusive(&lock);
    }

    void Flush() {
        if (work) WaitForThreadpoolWorkCallbacks(work, FALSE);
    }

    HRESULT Finish() {
        Flush();
        if (work) CloseThreadpoolWork(work);
        work = nullptr;
        HRESULT hr = result;
        result = S_OK;
        return hr;
    }
};
extern CaptureQueue g_PngQueue;
extern CRITICAL_SECTION g_VideoLock;
CaptureStats CaptureScreenshot(void* pipeline, const std::string& resolvedPath, int annotate = 0);
std::string ResolveOutputPath(const std::string& rawPath);
extern bool g_VideoLockInitialized;
extern bool g_MfStarted;
extern bool g_ComInitializedByProbe;
extern bool g_VideoFrameClock;

void DownscaleBgraBilinear(const uint8_t* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw,
                            uint32_t dh);

bool StartVideoCapture(const std::string& resolvedPath, uint32_t width, uint32_t height,
                       uint32_t fps, uint32_t bitrate, int stepOrder, bool framesOnly = false);
void StopVideoCaptureIfActive(const char* reason, int stepOrder);
void MaybeCaptureVideoFrame(void* pipeline);

// frame_dissect.cpp

struct DissectTextureEntry {
    int stage = 0;
    RpTextureHandle* handle = nullptr;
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

    std::vector<uintptr_t> stackAddrs;
    std::string thumbRel;
    std::string maskRel;
    uint64_t changedPixels = 0;
    bool hasBbox = false;
    double bbox[4] = {0.0, 0.0, 0.0, 0.0};
};

struct DissectEventRecord {
    int afterDraw = 0;
    std::string type;  // "clear", "viewport"
    std::string flagsStr;
    std::string colorHex;
    float z = 1.0f;
    DissectViewport viewport;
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
    RpTextureHandle* boundTextures[8] = {};
};
extern bool g_DissectArmed;
extern bool g_DissectActive;
extern bool g_DissectCompletedThisStep;
extern int g_DissectStepOrder;
extern std::string g_DissectBundleDir;
extern std::string g_DissectTmpDir;
extern uint32_t g_DissectThumbW;
extern uint32_t g_DissectThumbH;
extern int g_DissectThumbQuality;
extern bool g_DissectAssemblyVideo;
extern bool g_DissectAnnotate;
extern bool g_DissectStageOverlays;
extern uint32_t g_DissectVideoW;
extern uint32_t g_DissectVideoH;
extern uint32_t g_DissectVideoFps;
extern uint32_t g_DissectVideoBitrate;
extern int g_DissectFrameIndex;
extern uint32_t g_DissectWidth;
extern uint32_t g_DissectHeight;
extern uint32_t g_DissectPfId;
extern std::vector<uint8_t> g_DissectPrevBgra;
extern DissectStateShadow g_DissectBeginState;
extern DissectStateShadow g_DissectCurState;
extern DissectViewport g_DissectCurViewport;
extern std::vector<DissectDrawRecord> g_DissectDraws;
extern std::vector<DissectEventRecord> g_DissectEvents;
extern std::unordered_map<RpTextureHandle*, DissectTexMeta> g_DissectTexCache;
extern IWICImagingFactory* g_DissectWicFactory;
void CaptureFilteredStack(std::vector<uintptr_t>& outFrames);
std::string NormalizeScenarioRelPath(const std::string& raw);
unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count);
void RefreshDissectTransforms(void* pipeline);
void ReadShadowFromPipeline(void* pipeline, DissectStateShadow& out);
DissectViewport ReadViewportFromPipeline(void* pipeline);
IWICImagingFactory* EnsureDissectWicFactory();

HRESULT SaveBgraPngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                           uint32_t height, uint8_t* bgraData, bool adaptiveFilter);

HRESULT SaveBgraJpegWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, const uint8_t* bgraData, std::vector<uint8_t>& bgrScratch,
                            int qualityPct);

bool LockBackBufferToBgra(void* pipeline, uint32_t& outW, uint32_t& outH, uint32_t& outPfId,
                          std::vector<uint8_t>& outBgra, Genresult* outGr = nullptr);

void RecordDissectDraw(void* pipeline, const char* apiName, unsigned long prim, unsigned int fvf,
                       bool hasFvf, bool hasVertCount, unsigned int vertCount, bool hasIdxCount,
                       unsigned int idxCount, unsigned int primCount);
void RemoveDirectoryTree(const std::string& dirPath);

// scene_annotate.cpp
void WriteDissectExtras(const std::vector<DissectStageRecord>& stages);

// frame_dissect.cpp
void FinalizeFrameDissect();
void ResetDissectFrameState();

// step_runner.cpp
const char* StepActionName(StepAction action);
extern std::string g_OverlayStopText;
extern std::string g_OverlayWaitStateText;
extern std::map<int, int> g_StepRetryCounts;
void BeginCurrentStep();
void AdvanceScenarioPreSwap(void* pipeline);

// overlay.cpp
void InstallSubInterfaceVtableHooks(void* pipelineInstance);

// render_pipeline.cpp

Genresult __stdcall HookCreateBuffers(void* self, HWND hwnd, const RenderModeBlob* mode,
                                      RenderModeBlob* outMode);
Genresult __stdcall HookDestroyGpuResources(void* self);
Genresult __stdcall HookClearBuffers(void* self, unsigned long flags, const void* rects);
Genresult __stdcall HookSetViewportRect(void* self, int x, int y, int w, int h);
Genresult __stdcall HookSetDepthRange(void* self, float minZ, float maxZ);
Genresult __stdcall HookSetWorld(void* self, const RpTransform12* m12);
Genresult __stdcall HookSetView(void* self, const RpTransform12* m12);
Genresult __stdcall HookSetModelview(void* self, const RpTransform12* m12);
Genresult __stdcall HookSetProjection(void* self, const float* m16);

Genresult __stdcall HookSetLookat(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                  float atY, float atZ, float upX, float upY, float upZ);

Genresult __stdcall HookSetOrtho(void* self, float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane);

Genresult __stdcall HookSetPerspective(void* self, float fovDeg, float aspect, float nearPlane,
                                       float farPlane);
Genresult __stdcall HookDestroyTexture(void* self, RpTextureHandle* handle);
Genresult __stdcall HookBeginScene(void* self);
Genresult __stdcall HookEndScene(void* self);
Genresult __stdcall HookResetRenderStates(void* self);
Genresult __stdcall HookSetRenderState(void* self, unsigned int state, int value);
Genresult __stdcall HookSetTextureStageState(void* self, int stage, int type, int value);
Genresult __stdcall HookSetTextureStageTexture(void* self, int stage, RpTextureHandle* handle);

// Light count: the light handles that SetLightEnable turned on (DestroyLight drops one), sampled
// at every draw call: the most at one draw since the last `light_count` line and since the last
// screenshot ({lights} in annotations).
using FnSetLightEnable = Genresult(__stdcall*)(void* self, void* handle, int enable);

using FnDestroyLight = Genresult(__stdcall*)(void* self, void* handle);

constexpr size_t kSlotDestroyLight = 37;

constexpr size_t kSlotSetLightEnable = 39;
extern FnSetLightEnable g_OrigSetLightEnable;
extern FnDestroyLight g_OrigDestroyLight;
extern int g_LightsMaxSinceLine;
extern int g_LightsMaxSinceCapture;
extern int g_LightDraws;
Genresult __stdcall HookSetLightEnable(void* self, void* handle, int enable);
Genresult __stdcall HookDestroyLight(void* self, void* handle);

Genresult __stdcall HookDrawPrimitive(void* self, unsigned long prim, unsigned int fvf,
                                      const void* verts, unsigned int count, void* unused);

Genresult __stdcall HookDrawIndexedPrimitiveUp(void* self, unsigned long prim, unsigned int fvf,
                                               const void* verts, unsigned int vertCount,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused);

Genresult __stdcall HookDrawPrimitiveVB(void* self, unsigned long prim, void* vb,
                                        unsigned int startVertex, unsigned int count,
                                        void* unused);

Genresult __stdcall HookDrawIndexedPrimitiveVB(void* self, unsigned long prim, void* vb,
                                               unsigned int baseVertex, unsigned int numVerts,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused);
Genresult __stdcall HookSetWorldN(void* self, int worldIndex, const RpTransform12* m12);

Genresult __stdcall HookRpDraw_DrawIndexedPrimitive(void* rpDrawSelf, unsigned long prim,
                                                    unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count);

Genresult __stdcall HookRpVb_CreateVB(void* vbSelf, unsigned int fvf, unsigned int count,
                                      void** out, unsigned int flags);
Genresult __stdcall HookRpVb_DestroyVB(void* vbSelf, void** handle);

Genresult __stdcall HookRpVb_CopyVertices(void* vbSelf, void* handle, unsigned int* outOffset,
                                          const void* srcData, unsigned int startVertex,
                                          unsigned int count);
Genresult __stdcall HookRpVb_SelectVB(void* vbSelf, void* handle);

// scene_objects.cpp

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
extern SceneAccess g_SceneAccess;

using FnCreateId = unsigned int(__cdecl*)(const char* name);
FnCreateId SceneCreateId();
std::string NicknameForId(unsigned int id);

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
bool IsMultiplayerClient();
const std::vector<CommonObjectEntry>& SceneRounds();
const CommonObjectEntry* FindClientObject(unsigned int id);
const SharedServerObjects* ServerObjectsNow();
bool ServerShipPosition(unsigned int id, float pos[3], double* ageMs = nullptr);
void ServerObjectsTick();
bool ObjectLocationGuarded(unsigned int id, float pos[3], float rot[9]);
unsigned int ScenePlayerShip();
unsigned int ScenePlayerSystem();
std::vector<unsigned int> SceneScan(unsigned int mask);
unsigned int SceneTypeMask(const std::string& name);
bool ParseTriple(const std::string& text, double out[3]);
unsigned int SceneObjectOf(const std::string& spec);
bool ScenePoint(const std::string& spec, double out[3], float* rotOut = nullptr);
void LookRotation(const double from[3], const double to[3], float rot[9]);

struct SceneCameraSpec {
    std::string mode = "game";
    std::string target;
    double center[3] = {};
    bool hasCenter = false;
    double radius = 30000.0;
    double pos[3] = {};
    double lookAt[3] = {};
    double velocity[3] = {};  // free camera, world metres per second
    double distance = 60.0;
    double yaw = 0.0;
    double pitch = 15.0;
    double spin = 0.0;  // degrees per second (orbit)
    bool targetFrame = false;  // orbit with frame = target: yaw and pitch in the target's frame
    double height = 15.0;
    double fov = 0.0;  // the half horizontal angle in degrees (4:3), 0 = the camera's own
    ULONGLONG startMs = 0;
};
extern SceneCameraSpec g_SceneCamera;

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
extern SceneView g_SceneView;
void RestoreSceneCamera();
void PatchActiveCamera();

struct PopSphereAccess {
    HMODULE content = nullptr;  // the Content.dll of the addresses
    uintptr_t add = 0;
    uintptr_t remove = 0;
    int params = 0;  // 5 with the systemID parameter, 4 without
    const uint8_t* vector = nullptr;  // &s_SpacePopExclusionSpheres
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
extern PopSphereAccess g_PopSpheres;
void ResolvePopSpheres(HMODULE content);

struct PopSphere {
    float x, y, z, radius;
    unsigned int system;
};
bool ReadPopSpheresGuarded(PopSphere* out, int maxCount, int& count);

// How SpacePopAddExclusionSphere / SpacePopRemoveExclusionSphere take their arguments. The
// functions are not exported, so link-time code generation may give them a register convention:
// a build with the system parameter passes it in ECX and the four floats on the stack.
enum class PopSphereCall {
    Unknown,
    Floats,        // (x, y, z, radius) on the stack, no system parameter
    SystemStack,   // (systemID, x, y, z, radius) on the stack
    SystemInEcx,   // systemID in ECX, (x, y, z, radius) on the stack
};
extern PopSphereCall g_PopSphereCall;
const char* PopSphereCallName(PopSphereCall call);
bool PopSphereChange(bool add, unsigned int system, float x, float y, float z, float radius);

// For the marker rm_offers: the objective zones of the offers created so far (CreateMission's
// RM_CREATE_OK) and the zones picked for an offer (PickObjectiveZone), each with its count.
struct RmOfferZone {
    unsigned int zone = 0;
    std::string nickname;
    int offers = 0;
};
extern std::vector<RmOfferZone> g_RmOfferZones;
extern std::vector<RmOfferZone> g_RmPickZones;
void SceneOnContentLoaded(HMODULE content);

// scene_markers.cpp

struct TrackPoint {
    ULONGLONG ms;
    float pos[3];
};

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
    // npc_route locks onto one ship. The points are accepted GotoVec orders and
    // sampled server positions, both in world space so the camera can move.
    unsigned int npcId = 0;
    std::vector<std::array<float, 3>> waypoints;
    std::vector<std::array<float, 3>> flightPath;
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
    std::vector<TrackPoint> cameraTrack;  // camera_track: recorded until a probe camera takes over
    int tickSeconds = 0;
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
    // kind dim: the factor the colours outside the circle are multiplied by, and the width of
    // the soft edge in pixels.
    double dim = 0.4;
    double feather = 40.0;
};
extern double g_SceneProgressSeconds;
extern double g_SceneProgressLength;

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
extern SceneAnnotations g_SceneAnnotations;
void RecordNpcGoto(unsigned int ship, const float* destination);
extern bool g_VideoAnnotate;
extern std::vector<SceneLegendItem> g_SceneMarkerLegend;
std::string StepValue(const ProbeStep& step, const char* key, const std::string& fallback);
std::vector<std::string> StepValues(const ProbeStep& step, const char* key);
COLORREF ParseSceneColor(const std::string& text, COLORREF fallback);
std::vector<std::string> SplitCommaList(const std::string& text);
bool ProjectScenePoint(const double world[3], double& x, double& y, double* depth = nullptr);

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

struct SceneEffect {
    int type = 0;
    double world[3] = {};
    double radius = 0.0;
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    bool inView = false;
};
bool CollectSceneEffects(std::vector<SceneEffect>& out);
bool EffectTypeInList(int type, const std::vector<std::string>& patterns);
bool EvaluateEffectConditions(const std::string& spec, std::string& status, std::string& countsJson);
std::wstring SceneWide(const std::string& s);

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
        // Inside the picture: a label that would run over the right edge moves left.
        x = (std::max)(2, (std::min)(x, width - static_cast<int>(extent.cx) - 6));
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

    // A label at (x, y), placed by Place; left out when there is no free place for it. With an
    // anchor (the point the label names), a label that had to move away from (x, y) gets a thin
    // leader line from the anchor to its near end, so it still shows what it names.
    void Label(int x, int y, const std::string& text, COLORREF color, HFONT font, double anchorX = -1.0,
               double anchorY = -1.0) {
        RECT r = {};
        if (!Place(x, y, text, font, r)) {
            return;
        }
        if (anchorX >= 0.0 && (r.top != y || r.left != x)) {
            const int endY = (r.top + r.bottom) / 2;
            Line(anchorX, anchorY, r.left - 2, endY, color, 1);
        }
        Text(r.left, r.top, text, color, font);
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
    // A line with a filled head at (x1, y1), outlined in black.
    void Arrow(double x0, double y0, double x1, double y1, COLORREF color) {
        const double angle = std::atan2(y1 - y0, x1 - x0);
        const double headLength = 18.0;
        // The shaft ends inside the head, so its round cap does not show at the tip.
        Line(x0, y0, x1 - 0.6 * headLength * std::cos(angle), y1 - 0.6 * headLength * std::sin(angle), color, 3);
        POINT head[3] = {{static_cast<LONG>(x1), static_cast<LONG>(y1)}, {}, {}};
        for (int side = 0; side < 2; ++side) {
            const double a = angle + 3.14159265358979 + (side == 0 ? -0.42 : 0.42);
            head[side + 1] = {static_cast<LONG>(x1 + headLength * std::cos(a)), static_cast<LONG>(y1 + headLength * std::sin(a))};
        }
        HBRUSH brush = CreateSolidBrush(color);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        Pen(RGB(0, 0, 0), 2);
        Polygon(dc, head, 3);
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
    }
    // A filled dot of radius r with a black rim.
    void Dot(double cx, double cy, double r, COLORREF color) {
        HBRUSH brush = CreateSolidBrush(color);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        Pen(RGB(0, 0, 0), 1);
        Ellipse(dc, static_cast<int>(cx - r), static_cast<int>(cy - r), static_cast<int>(cx + r + 1),
                static_cast<int>(cy + r + 1));
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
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
extern uint8_t* g_SceneBits;
extern int g_SceneScale;
void DarkenRect(int width, int height, int x0, int y0, int x1, int y1, double factor = 0.35);
void DimOutsideCircle(int width, int height, double cx, double cy, double radius, double feather, double factor);
HFONT SceneFont(int pixels, int weight);

// Type sizes of every annotated picture, pair and sheet, in picture pixels.
constexpr int kSceneTitlePx = 34;

constexpr int kSceneTitleBandPx = 60;

constexpr int kSceneLabelPx = 24;

constexpr int kSceneSmallPx = 20;

constexpr int kSceneCaptionPx = 24;

constexpr int kSceneLegendPx = 22;

// A GDI section `scale` times the size of a picture, for anti-aliased annotations: Begin copies
// the picture in (each pixel as a scale x scale block) and sets a world transform, so drawing
// code works in picture pixels; End averages each block back into the picture. Pixels nothing
// was drawn on come back unchanged. Begin falls back to a smaller scale when the section cannot
// be had, down to 1.
struct SceneCanvas {
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    HGDIOBJ oldPen = nullptr;
    uint8_t* bits = nullptr;
    int width = 0;
    int height = 0;
    int scale = 1;

    bool Begin(const uint8_t* bgra, int w, int h, int wantScale) {
        width = w;
        height = h;
        dc = CreateCompatibleDC(nullptr);
        for (scale = (std::max)(1, wantScale); scale >= 1; --scale) {
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w * scale;
            bmi.bmiHeader.biHeight = -h * scale;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* p = nullptr;
            dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &p, nullptr, 0);
            if (dib != nullptr) {
                bits = static_cast<uint8_t*>(p);
                break;
            }
        }
        if (dib == nullptr) {
            DeleteDC(dc);
            dc = nullptr;
            return false;
        }
        const int sw = w * scale;
        for (int y = 0; y < h; ++y) {
            const uint32_t* src = reinterpret_cast<const uint32_t*>(bgra + static_cast<size_t>(y) * w * 4);
            uint32_t* first = reinterpret_cast<uint32_t*>(bits + static_cast<size_t>(y) * scale * sw * 4);
            if (scale == 1) {
                std::memcpy(first, src, static_cast<size_t>(w) * 4);
                continue;
            }
            for (int x = 0; x < w; ++x) {
                for (int k = 0; k < scale; ++k) first[x * scale + k] = src[x];
            }
            for (int k = 1; k < scale; ++k) {
                std::memcpy(first + static_cast<size_t>(k) * sw, first, static_cast<size_t>(sw) * 4);
            }
        }
        oldBitmap = SelectObject(dc, dib);
        oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        SetGraphicsMode(dc, GM_ADVANCED);
        const XFORM xf = {static_cast<FLOAT>(scale), 0.0f, 0.0f, static_cast<FLOAT>(scale), 0.0f, 0.0f};
        SetWorldTransform(dc, &xf);
        SetBkMode(dc, TRANSPARENT);
        g_SceneBits = bits;
        g_SceneScale = scale;
        return true;
    }

    // Averages the section back into `bgra` (alpha opaque) and frees it.
    void End(uint8_t* bgra) {
        if (dc == nullptr) return;
        GdiFlush();
        const int sw = width * scale;
        const int area = scale * scale;
        for (int y = 0; y < height; ++y) {
            uint8_t* out = bgra + static_cast<size_t>(y) * width * 4;
            if (scale == 1) {
                const auto* row = reinterpret_cast<const uint32_t*>(bits) + y * width;
                for (int x = 0; x < width; ++x) reinterpret_cast<uint32_t*>(out)[x] = row[x] | 0xff000000u;
                continue;
            }
            for (int x = 0; x < width; ++x) {
                int sum[3] = {};
                for (int ky = 0; ky < scale; ++ky) {
                    const uint8_t* s = bits + (static_cast<size_t>(y * scale + ky) * sw + static_cast<size_t>(x) * scale) * 4;
                    for (int kx = 0; kx < scale; ++kx) {
                        sum[0] += s[kx * 4 + 0];
                        sum[1] += s[kx * 4 + 1];
                        sum[2] += s[kx * 4 + 2];
                    }
                }
                out[x * 4 + 0] = static_cast<uint8_t>((sum[0] + area / 2) / area);
                out[x * 4 + 1] = static_cast<uint8_t>((sum[1] + area / 2) / area);
                out[x * 4 + 2] = static_cast<uint8_t>((sum[2] + area / 2) / area);
                out[x * 4 + 3] = 0xFF;
            }
        }
        g_SceneBits = nullptr;
        g_SceneScale = 1;
        DeleteObject(SelectObject(dc, oldPen));
        SelectObject(dc, oldBitmap);
        DeleteObject(dib);
        DeleteDC(dc);
        dc = nullptr;
        dib = nullptr;
        bits = nullptr;
    }
};
std::string FormatDistance(double metres);
extern std::map<std::string, int> g_SceneCounts;
std::string ExpandSceneText(const std::string& text);

struct SceneVec3 {
    float x, y, z;
};
bool ReadSceneFile(const std::string& path, std::vector<char>& data);
std::string SceneObjectName(unsigned int id);

// The reputation group a ship belongs to (pub::SpaceObj::GetRep, Reputation::Vibe::GetAffiliation)
// with its nickname and name; false when the ship has none.
struct SceneFaction {
    unsigned int group = 0;
    std::string nickname;
    std::string name;
};
bool SceneShipFaction(unsigned int ship, SceneFaction& out);
std::string SceneShipTypeName(unsigned int ship);
bool SceneLabelSkipped(const SceneMarker& m, const std::string& nickname, const std::string& name);
COLORREF SceneFactionColor(const SceneMarker& m, const SceneFaction& f);
bool SceneNicknameMatches(const SceneMarker& m, const std::string& nickname);
void DrawSceneZones(ScenePainter& p, const SceneMarker& m);
extern std::vector<TrackPoint> g_PlayerTrack;
extern bool g_PlayerTrackOn;
void SceneTrackTick();

// scene_annotate.cpp
void ComposeAnnotationsInto(uint8_t* bgra, uint32_t width, uint32_t height, bool markersOnly, int scale);
bool SceneAnnotationMargin();

void ComposeMarginPicture(const std::vector<uint8_t>& frame, uint32_t width, uint32_t height, std::vector<uint8_t>& out,
                          uint32_t& outWidth, uint32_t& outHeight);
void WriteDissectExtras(const std::vector<DissectStageRecord>& stages);

bool ComposeContactSheet(const std::string& path, const std::vector<std::vector<uint8_t>>& frames,
                         const std::vector<double>& times, uint32_t tw, uint32_t th);
void RunPairStep(const ProbeStep& step);

// multiplayer.cpp
void ClientReportTick();
void RunSceneStep(const ProbeStep& step);
void SceneTick();

// overlay.cpp
void OverlayReadServerLog();
void OverlayReadSecondLog();
void ComposeOverlayInto(uint8_t* bgra, uint32_t width, uint32_t height);

// fl_probe.cpp
void MaybeCheckHeaps();

// overlay.cpp
void InstallSubInterfaceVtableHooks(void* pipelineInstance);
bool InstallPipelineVtableHooks(void* pipelineInstance);

// render_pipeline.cpp
void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original);
void SelectRenderDevice();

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
extern ProbeDirectX9Factory g_ProbeFactory;

int __cdecl FindOriginalDirectX9Cb(IDAComponent* factory, const char* /*name*/,
                                   unsigned long /*priority*/, void* /*context*/);

// fl_probe.cpp
bool ValidateProcessHeaps(const char* where);
void MaybeCheckHeaps();
void RegisterProbePipeline();

// original_client.cpp
extern bool g_OriginalClient;
bool CheckOriginalClient();
void CheckGuardedImports(HMODULE mod, const std::string& nameLower);
void PatchOriginalClientImports(HMODULE exe);
void DecompClassName(const char* original, char* out, size_t outSize);
void ResolveOriginalWin3D();
void ResolveOriginalGameState();
void ResolveOriginalCursor();

}  // namespace probe
