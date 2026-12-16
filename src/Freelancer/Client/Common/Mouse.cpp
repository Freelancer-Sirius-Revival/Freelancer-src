// The DirectInput mouse: device creation, polling and the buffered event queue, the software
// cursor and the named cursors of mouse.ini, and the cursor drawing.
//
// The state and the flags byte are described in Mouse.h.
//
// Retail: freelancer.exe, Client\cmn\mouse.cpp.

// x87 note: retail evaluates every axis and quad formula on the x87 stack and rounds only where
// it stores to a float. The decomp evaluates them in double and rounds at the same stores.

#include "Mouse.h"

#include "Core/GameOptions.h"
#include "Core/Globals.h"
#include "Core/IEnvironment.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // decomp-only (widescreen)
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "NeuroNet/NNModal.h"
#include "Space/PlayerBehavior.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "Common/INIReader.h"
#include "Common/FixedString.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <list>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DirectInput8Create, and IID_IDirectInput8A / GUID_SysMouse / c_dfDIMouse2 (linked statically,
// as in the original).
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

static_assert(sizeof(DIDEVICEOBJECTDATA) == 0x14, "DirectInput buffered mouse event size");
static_assert(sizeof(DIMOUSESTATE2) == 0x14, "DirectInput immediate mouse state size");

// Types and helpers local to this file.
namespace
{
    char const MOUSE_CPP[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\mouse.cpp";

    // The bits of MouseDevice::Flags.
    unsigned char const MOUSE_ACTIVE = 0x01;
    unsigned char const MOUSE_ABSOLUTE = 0x02;
    unsigned char const MOUSE_ACQUIRED = 0x04;
    unsigned char const MOUSE_EXCLUSIVE = 0x08;
    unsigned char const MOUSE_CLAMP_TO_SURFACE = 0x10;
    unsigned char const MOUSE_NEEDS_POLL = 0x20;
    unsigned char const MOUSE_BUFFERED = 0x40;

    // The buffered-data size CreateDevice asks for.
    unsigned const MOUSE_BUFFER_ENTRIES = 128;
    unsigned const MOUSE_BUTTON_COUNT = 8;
    // MouseFrameUpdate queues the wheel as "button" 8.
    unsigned const MOUSE_WHEEL_BUTTON = 8;
    // The double-click slop, in pixels, per axis.
    int const DOUBLE_CLICK_SLOP = 4;
    // LoadCursors keeps at most 20 cursors.
    unsigned const MAX_CURSORS = 20;

    // The cursor movement per mouse count as a fraction of the surface width, before the mouse
    // speed option ([Mouse] cursor_speed of decomp_extended.ini).
    double s_MouseAxisScale = 0.00125;

    // The mouse speed multiplier with the mouse speed option at 0, and how much it rises up to
    // the option at 1 ([Mouse] speed_min, speed_span).
    float s_MouseSpeedMin = 0.25f;
    float s_MouseSpeedSpan = 1.75f;

    const DecompExtended::Key MOUSE_KEYS[] = {
        DecompExtended::Float("Mouse", "speed_min", &s_MouseSpeedMin, 0.25f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "Mouse speed multiplier with the mouse speed slider of the options at "
                            "its lowest setting.")
            .AtLeast(0.0),
        DecompExtended::Float("Mouse", "speed_span", &s_MouseSpeedSpan, 1.75f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "How much the mouse speed multiplier rises from the lowest to the "
                            "highest setting of the mouse speed slider (speed_min + speed_span at "
                            "the top).")
            .AtLeast(0.0),
        DecompExtended::Double("Mouse", "cursor_speed", &s_MouseAxisScale, 0.00125,
                             DecompExtended::SIDE_CLIENT, "surface widths per count",
                             "Cursor movement per mouse count as a fraction of the screen width, "
                             "multiplied by the mouse speed option (0.00125 moves 1 pixel per "
                             "count at 800 pixels).")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_MouseKeysRegistration(MOUSE_KEYS);

    // Whether the game's cursor is hidden outside a windowed game's client area and the Windows
    // cursor shown only there ([Mouse] hide_cursor_outside_window).
    bool s_HideCursorOutsideWindow = false;

    const DecompExtended::Key MOUSE_WINDOW_KEYS[] = {
        DecompExtended::Bool("Mouse", "hide_cursor_outside_window", &s_HideCursorOutsideWindow,
                           false, DecompExtended::SIDE_CLIENT,
                           "In a window the game's cursor is not drawn while it is outside the "
                           "window, and the Windows cursor is shown only outside it, which stops "
                           "it flickering at the window's edges."),
    };

    DecompExtended::Registration s_MouseWindowKeysRegistration(MOUSE_WINDOW_KEYS);

    // Whether the game window's WM_MOUSEWHEEL deltas count as wheel movement besides
    // DirectInput's ([Mouse] touchpad_scrolling), and those deltas since the last frame.
    // MouseFrameUpdate takes them only while DirectInput reports no wheel movement, which it
    // notes per frame.
    bool s_TouchpadScrolling = false;
    int s_WindowWheelDelta = 0;
    bool s_DeviceWheelLastFrame = false;

    bool s_ConfineCursor = false;

    const DecompExtended::Key MOUSE_WHEEL_KEYS[] = {
        DecompExtended::Bool("Mouse", "touchpad_scrolling", &s_TouchpadScrolling, false,
                           DecompExtended::SIDE_CLIENT,
                           "Use Windows wheel events to support "
                           "touchpads that DirectInput misses. "
                           "Mouse wheel scrolling still works."),
        DecompExtended::Bool("Mouse", "confine_cursor", &s_ConfineCursor, false,
                           DecompExtended::SIDE_CLIENT,
                           "In a framed or borderless window, false keeps the cursor inside only "
                           "during mouse flight. Set true to keep it inside whenever the game has "
                           "focus. Exclusive full screen always keeps it inside."),
    };

    DecompExtended::Registration s_MouseWheelKeysRegistration(MOUSE_WHEEL_KEYS);

    // The wheel scale (float, 1/120).
    float const WHEEL_SCALE = 0.008333333767950535f;
    // The cursor quad's surface-width scale (float) in ComputeQuad.
    float const CURSOR_QUAD_SCALE = 0.0012499999720603228f;

    enum CursorForm
    {
        CURSOR_FORM_NONE = -1,
        CURSOR_FORM_ATTITUDE,
        CURSOR_FORM_FIRE,
        CURSOR_FORM_COUNT
    };

    // The mouse object. The original constructs it on first use; its constructor has no effect
    // beyond the stores below, so here it is a namespace-scope object: zero-initialised, then
    // those stores.
    struct MouseDevice
    {
        // Events are queued at the back; MouseDispatchEvents pops the front.
        std::list<MouseEvent> Events;
        IDirectInput8A* DirectInput;
        IDirectInputDevice8A* Device;
        unsigned char Flags;
        int AbsoluteBase[3];           // set by Acquire, absolute mode only
        unsigned BufferSize;
        DIDEVICEOBJECTDATA* Buffer;
        DIMOUSESTATE2 State;
        unsigned DoubleClickTime;
        unsigned LastPressTime[MOUSE_BUTTON_COUNT];
        float Remainder[3];            // sub-pixel carry per axis
        bool Moved;                   // written only

        // Remainder[2], AbsoluteBase, State and DoubleClickTime keep their zero initialisation.
        // Retail: 0x0041e740
        MouseDevice()
            : DirectInput(nullptr)
            , Device(nullptr)
            , Flags(0)
            , BufferSize(0)
            , Buffer(nullptr)
            , Moved(false)
        {
            Remainder[1] = 0.0f;
            Remainder[0] = 0.0f;
            unsigned index = 0;
            for (; index < MOUSE_BUTTON_COUNT; ++index)
                LastPressTime[index] = 0;
        }
    };

    MouseDevice s_Mouse;

    bool s_DeviceCreated = false;
    bool s_CursorsReady = false;
    bool s_InputActive = false;
    int s_DispatchDepth = 0;           // MouseDispatchEvents nesting; written only

    int s_CursorX = 0;
    int s_CursorY = 0;
    int s_CursorZ = 0;
    int s_MouseWheel = 0;
    unsigned s_MouseButtons = 0;

    // The axis multiplier; written only by ApplyMouseSpeedOption.
    float s_MouseSpeed = 1.0f;
    // The cursor position at the last press.
    int s_LastClickX = -777;
    int s_LastClickY = -777;
    // The software-cursor draw latch (GetClientMouseCursorDrawFlag /
    // SetClientMouseCursorDrawFlag).
    unsigned char s_MouseCursorDrawFlag = 1;

    // Blend mode of a cursor ("blend" in mouse.ini), named by the source and destination blend
    // factors the cursor draw selects.
    enum CursorBlend
    {
        CURSOR_BLEND_NONE = 0,                    // alpha blending off
        CURSOR_BLEND_ONE_ONE = 1,
        CURSOR_BLEND_ONE_INVSRCCOLOR = 2,
        CURSOR_BLEND_SRCALPHA_ONE = 3,
        CURSOR_BLEND_SRCALPHA_INVSRCALPHA = 4,
        CURSOR_BLEND_SRCALPHA_INVSRCCOLOR = 5,
    };

    // A named cursor of mouse.ini, allocated by LoadCursors and set up by Construct.
    struct MouseCursor
    {
    private:
        FixedString<32> m_Name;       // "nickname"
        TexShape* m_Shape;       // resolved by Animate from m_ShapeName
        FixedString<24> m_ShapeName;  // "shape"
        float m_HotspotX;         // "hotspot" [0]
        float m_HotspotY;         // "hotspot" [1]
        unsigned char m_Color[4]; // "color" R, G, B, A (each 0..0xff; A 0 reads as 0xff)
        CursorBlend m_Blend;      // "blend" -- the DrawCursor blend-mode switch
        float m_Scale;            // "scale"
        float m_Angle;            // "angle", or m_Spin * time
        float m_Spin;             // "spin"
        unsigned m_FrameCount;    // "anim" [1]
        unsigned m_Frame;
        float m_Fps;              // "anim" [2]
        FixedString<32> m_AnimName;   // "anim" [0] -- a printf format taking the frame

    public:
        // The constructor LoadCursors runs on the new record.
        void Construct();
        // Frame, shape name and shape from the elapsed time.
        void Animate(ShapeDB* shapeDB, float time);
        // The four corners of the cursor quad at X, Y.
        bool ComputeQuad(float* out, int x, int y) const;
        static void DrawCursor();
        static void LoadCursors(char const* path, IFileSystem* baseDir);

        FixedString<32> const& GetName() const { return m_Name; }
        unsigned GetFrameCount() const { return m_FrameCount; }
        unsigned GetFrame() const { return m_Frame; }
        void SetFrame(unsigned frame) { m_Frame = frame; }
        // This cursor's name with suffix appended (cut to the name's size).
        void AppendToName(char const* suffix)
        {
            strncat(m_Name.Data, suffix, sizeof(m_Name.Data) - 1 - m_Name.Length);
            m_Name.Length = (unsigned)strlen(m_Name.Data);
        }
        // The colour as R, G, B, A bytes in memory order (the NeuroNet palette's layout).
        void SetColour(unsigned long rgba) { memcpy(m_Color, &rgba, sizeof(m_Color)); }
    };

    // The original leaves m_Fps unset; here it starts at zero. It is read only after "anim" has
    // stored it (Animate tests m_AnimName first).
    // Retail: 0x0041e550
    void MouseCursor::Construct()
    {
        m_Name.Length = 0;
        m_Name.Data[0] = '\0';
        m_ShapeName.Length = 0;
        m_ShapeName.Data[0] = '\0';
        m_AnimName.Length = 0;
        m_AnimName.Data[0] = '\0';
        m_Shape = nullptr;
        m_HotspotX = 0.0f;
        m_HotspotY = 0.0f;
        m_Color[3] = 0xff;
        m_Color[2] = 0xff;
        m_Color[1] = 0xff;
        m_Color[0] = 0xff;
        m_Blend = CURSOR_BLEND_ONE_ONE;
        m_Scale = 1.0f;
        m_Spin = 0.0f;
        m_Angle = 0.0f;
        m_FrameCount = 0;
        m_Frame = 0;
        m_Fps = 0.0f;
    }

    MouseCursor* s_Cursors[MAX_CURSORS] = {};
    unsigned s_CursorCount = 0;
    MouseCursor* s_CurrentCursor = nullptr;
    FixedString<32> s_DefaultCursorName = {0, {0}};

    // Retail: 0x0041e5a0
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }

    // Vsprintf into a 0x18-byte stack buffer, then FixedString<24> assignment
    // (length clamped to 0x17). The original's vsprintf is unbounded and a longer result overruns
    // its frame; here the format is bounded to the same buffer, which gives the same string for
    // every result the original survives.
    // Retail: 0x00420620
    void FormatShapeName(FixedString<24>* out, char const* format, ...)
    {
        char buffer[0x18];
        va_list args;
        va_start(args, format);
        _vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        buffer[sizeof(buffer) - 1] = '\0';
        *out = buffer;
    }

    // A button event: -1 - button in Key (0 for an index past the table, which then leaves the
    // three flag bytes unwritten), the flags, move 0, the index. The original builds it in an
    // unset stack slot; the fields no reader touches are zero here.
    void BuildButtonEvent(MouseEvent* event, unsigned buttonIndex, bool down, bool doubleFlag)
    {
        memset(event, 0, sizeof(*event));
        event->Move = 0;
        event->ButtonIndex = buttonIndex;
        if (buttonIndex > MOUSE_WHEEL_BUTTON)
        {
            event->Record.Key = 0;
            return;
        }
        // The nine-entry table on the stack: -1, -2, ... -9.
        event->Record.Key = (unsigned)(-1 - (int)buttonIndex);
        event->Record.KeyDown = down ? 1 : 0;
        event->Record.Repeat = 0;
        event->Record.DoubleClick = doubleFlag ? 1 : 0;
    }

    // Build and queue a button / wheel event.
    // Retail: 0x0041f8a0
    void QueueButtonEvent(unsigned buttonIndex, bool down, bool doubleFlag)
    {
        MouseEvent event;
        BuildButtonEvent(&event, buttonIndex, down, doubleFlag);
        s_Mouse.Events.push_back(event);
    }

    // Queue a move event -- only Move is written.
    // Retail: 0x0041f850
    void QueueMoveEvent()
    {
        MouseEvent event;
        memset(&event, 0, sizeof(event));
        event.Move = 1;
        s_Mouse.Events.push_back(event);
    }

    // Unacquire the device (when there is one), drop the acquired / exclusive bits and empty the
    // queue: the prologue SetBufferSize, SetExclusive and SetActive(false) share.
    void UnacquireAndFlush()
    {
        if (s_Mouse.Device != nullptr)
            s_Mouse.Device->Unacquire();
        s_Mouse.Flags = (unsigned char)(s_Mouse.Flags & ~(MOUSE_ACQUIRED | MOUSE_EXCLUSIVE));
        s_Mouse.Events.clear();
    }

    // Resize the DirectInput buffer. Nothing happens when the
    // size is already right. SetProperty is called on the device without a null test.
    // Retail: 0x0041e790
    bool SetBufferSize(unsigned entries)
    {
        if (s_Mouse.BufferSize == entries)
            return false;

        UnacquireAndFlush();

        DIPROPDWORD property;
        property.diph.dwSize = sizeof(property);
        property.diph.dwHeaderSize = sizeof(property.diph);
        property.diph.dwObj = 0;
        property.diph.dwHow = DIPH_DEVICE;
        property.dwData = entries;
        if (s_Mouse.Device->SetProperty(DIPROP_BUFFERSIZE, &property.diph) < 0)
            return false;

        s_Mouse.BufferSize = entries;
        operator delete(s_Mouse.Buffer);
        s_Mouse.Buffer = nullptr;
        if (s_Mouse.BufferSize != 0)
        {
            s_Mouse.Buffer = static_cast<DIDEVICEOBJECTDATA*>(
                operator new(s_Mouse.BufferSize * sizeof(DIDEVICEOBJECTDATA)));
        }
        return true;
    }

    // The original assumes both creation calls succeed. Report a fatal error here
    // if DirectInput or its system mouse is unavailable.
    // Retail: 0x00420060
    void CreateDevice(bool buffered)
    {
        s_Mouse.DoubleClickTime = GetDoubleClickTime();
        // The game cannot be played without the mouse device.
        HRESULT result = DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION,
                                            IID_IDirectInput8A,
                                            reinterpret_cast<void**>(&s_Mouse.DirectInput),
                                            nullptr);
        if (FAILED(result) || s_Mouse.DirectInput == nullptr)
        {
            DACOM_FatalError(MOUSE_CPP, __LINE__,
                             "DirectInput 8 cannot be created (error 0x%08x); the game cannot go "
                             "on without the mouse",
                             (unsigned)result);
        }
        result = s_Mouse.DirectInput->CreateDevice(GUID_SysMouse, &s_Mouse.Device, nullptr);
        if (FAILED(result) || s_Mouse.Device == nullptr)
        {
            DACOM_FatalError(MOUSE_CPP, __LINE__,
                             "DirectInput 8 has no system mouse device (error 0x%08x); the game "
                             "cannot go on without the mouse",
                             (unsigned)result);
        }
        s_Mouse.Device->SetDataFormat(&c_dfDIMouse2);

        unsigned char const flags = (unsigned char)(s_Mouse.Flags | MOUSE_NEEDS_POLL);
        s_Mouse.Flags = (unsigned char)((flags & ~MOUSE_BUFFERED) |
                                                   (buffered ? MOUSE_BUFFERED : 0));
        if ((s_Mouse.Flags & MOUSE_BUFFERED) != 0)
            SetBufferSize(MOUSE_BUFFER_ENTRIES);
    }

    // The create-once block every entry point opens with.
    void EnsureDevice()
    {
        if (s_DeviceCreated)
            return;
        s_DeviceCreated = true;
        CreateDevice(true);
    }

    // The game's cursor lies inside the window's client area.
    bool IsCursorInsideWindow()
    {
        return s_CursorX >= 0 && s_CursorY >= 0 && s_CursorX < (int)g_Display.Width &&
               s_CursorY < (int)g_Display.Height;
    }

    // hide_cursor_outside_window, when the cursor has left the window: the Windows cursor is
    // shown only when it is outside the client area (showing it at the edge made it flicker
    // there), and the game's cursor follows it.
    void ShowSystemCursorOutsideWindow()
    {
        POINT point;
        if (GetCursorPos(&point) == 0 || ScreenToClient(g_ClientGlobals.Window, &point) == 0)
            return;
        if (point.x < 0 || point.y < 0 || point.x >= (int)g_Display.Width ||
            point.y > (int)g_Display.Height)
        {
            while (ShowCursor(TRUE) <= 0)
            {
            }
        }
        s_CursorX = point.x;
        s_CursorY = point.y;
    }

    // edgeCrossing: the call comes from the cursor entering the window (a mouse move) or
    // leaving it (MouseFrameUpdate); hide_cursor_outside_window changes only those.
    // Retail: 0x004201a0
    void SetActive(bool active, bool edgeCrossing = false)
    {
        if (active)
        {
            s_Mouse.Flags = (unsigned char)(s_Mouse.Flags | MOUSE_ACTIVE);
            s_Mouse.Remainder[1] = 0.0f;
            s_Mouse.Remainder[0] = 0.0f;

            // A windowed session picks the cursor up where the OS pointer is.
            POINT point;
            if (g_Display.Width != 0 && g_Display.Height != 0 && g_Display.Fullscreen == 0 &&
                GetCursorPos(&point) != 0 && ScreenToClient(g_ClientGlobals.Window, &point) != 0)
            {
                s_CursorX = point.x;
                s_CursorY = point.y;
                s_CursorZ = 0;
            }

            int const width = (int)g_RenderSurfaceWidth;
            int const height = (int)g_RenderSurfaceHeight;
            if (s_CursorX < 0)
                s_CursorX = 0;
            else if (s_CursorX >= width)
                s_CursorX = width - 1;
            if (s_CursorY < 0)
                s_CursorY = 0;
            else if (s_CursorY >= height && !(edgeCrossing && s_HideCursorOutsideWindow))
                s_CursorY = height - 1;

            while (ShowCursor(FALSE) >= 0)
            {
            }
            return;
        }

        s_Mouse.Flags = (unsigned char)(s_Mouse.Flags & ~MOUSE_ACTIVE);
        UnacquireAndFlush();
        if (s_Mouse.Device != nullptr)
        {
            s_Mouse.Device->SetCooperativeLevel(g_ClientGlobals.Window,
                                                DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
            s_Mouse.Flags = (unsigned char)(s_Mouse.Flags & ~MOUSE_EXCLUSIVE);
        }

        CURSORINFO info;
        info.cbSize = sizeof(info);
        GetCursorInfo(&info);
        if ((info.flags & CURSOR_SHOWING) != 0)
            return;

        POINT point;
        point.x = s_CursorX;
        point.y = s_CursorY;
        if (ClientToScreen(g_ClientGlobals.Window, &point) != 0)
            SetCursorPos(point.x, point.y);
        if (edgeCrossing && s_HideCursorOutsideWindow)
        {
            ShowSystemCursorOutsideWindow();
            return;
        }
        while (ShowCursor(TRUE) <= 0)
        {
        }
    }

    // Take the device exclusive and foreground once. SetCooperativeLevel is called
    // without a null test on the device.
    // Retail: 0x0041f720
    bool SetExclusive()
    {
        if ((s_Mouse.Flags & MOUSE_EXCLUSIVE) != 0)
            return (s_Mouse.Flags & MOUSE_EXCLUSIVE) != 0;

        UnacquireAndFlush();
        HRESULT const result = s_Mouse.Device->SetCooperativeLevel(
            g_ClientGlobals.Window, DISCL_EXCLUSIVE | DISCL_FOREGROUND);
        s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_EXCLUSIVE) |
                                                   (result >= 0 ? MOUSE_EXCLUSIVE : 0));
        return (s_Mouse.Flags & MOUSE_EXCLUSIVE) != 0;
    }

    // Acquire while the game window is in front, retrying up to 100 times while
    // DirectInput answers DIERR_INPUTLOST; in absolute mode latch the axis base.
    // Retail: 0x0041f7b0
    bool Acquire()
    {
        if ((s_Mouse.Flags & MOUSE_ACQUIRED) != 0 || GetForegroundWindow() != g_ClientGlobals.Window)
            return (s_Mouse.Flags & MOUSE_ACQUIRED) != 0;

        HRESULT result = 0;
        int attempt = 0;
        do
        {
            result = s_Mouse.Device->Acquire();
            if (result != DIERR_INPUTLOST)
                break;
            ++attempt;
        } while (attempt < 100);
        // In a window, taking the device can move the Windows cursor to the window's centre;
        // it is put back under the game's cursor.
        if (result == DI_OK && g_Display.Fullscreen == 0)
        {
            POINT point;
            point.x = s_CursorX;
            point.y = s_CursorY;
            if (ClientToScreen(g_ClientGlobals.Window, &point) != 0)
                SetCursorPos(point.x, point.y);
        }

        s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                   (result >= 0 ? MOUSE_ACQUIRED : 0));
        if ((s_Mouse.Flags & MOUSE_ACQUIRED) != 0 && (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0 &&
            s_Mouse.Device->GetDeviceState(sizeof(s_Mouse.State), &s_Mouse.State) >= 0)
        {
            s_Mouse.AbsoluteBase[0] = s_Mouse.State.lX - s_CursorX;
            s_Mouse.AbsoluteBase[1] = s_Mouse.State.lY - s_CursorY;
            s_Mouse.AbsoluteBase[2] = s_Mouse.State.lZ - s_CursorZ;
        }
        return (s_Mouse.Flags & MOUSE_ACQUIRED) != 0;
    }

    // Surface width * s_MouseAxisScale * s_MouseSpeed, kept unrounded in double (x87).
    double AxisScale()
    {
        return (double)(int)g_RenderSurfaceWidth * s_MouseAxisScale * (double)s_MouseSpeed;
    }

    // One X / Y / Z step. Absolute mode: the position is (value - base) * scale, truncated.
    // Relative mode: value * scale plus the carried fraction; the whole part (truncated)
    // moves the cursor and the rest is stored back as a float.
    void ApplyAxis(int value, bool absolute, int base, double scale, float* remainder, int* pos)
    {
        if (absolute)
        {
            *pos = (int)((double)(value - base) * scale);
            return;
        }
        double const moved = scale * (double)value + (double)(*remainder);
        int const whole = (int)moved;
        *remainder = (float)(moved - (double)whole);
        *pos += whole;
    }

    // Each button has its own timestamp, but all buttons share the last press position.
    // Backdate a double click so the next press cannot pair with it.
    bool DetectDoubleClick(unsigned buttonIndex, unsigned timestamp)
    {
        unsigned const previous = s_Mouse.LastPressTime[buttonIndex];
        unsigned const elapsed = (timestamp > previous) ? timestamp - previous : 0;
        int const dx = s_CursorX - s_LastClickX;
        int const dy = s_CursorY - s_LastClickY;
        s_LastClickX = s_CursorX;
        s_LastClickY = s_CursorY;
        if (elapsed < s_Mouse.DoubleClickTime && abs(dx) <= DOUBLE_CLICK_SLOP &&
            abs(dy) <= DOUBLE_CLICK_SLOP)
        {
            s_Mouse.LastPressTime[buttonIndex] = timestamp - s_Mouse.DoubleClickTime;
            return true;
        }
        s_Mouse.LastPressTime[buttonIndex] = timestamp;
        return false;
    }

    // A button changed state: keep s_MouseButtons, detect the double click on a press, queue it.
    void OnButtonChange(unsigned buttonIndex, bool down, unsigned timestamp)
    {
        unsigned const bit = 1u << buttonIndex;
        if (down)
            s_MouseButtons |= bit;
        else
            s_MouseButtons &= ~bit;

        bool doubleFlag = false;
        if (down)
            doubleFlag = DetectDoubleClick(buttonIndex, timestamp);
        QueueButtonEvent(buttonIndex, down, doubleFlag);
    }

    // Drain the DirectInput buffer. Axis records are skipped in buffered mode (ReadImmediate
    // reads the axes from the immediate state instead); buttons always count, with the record's
    // own timestamp.
    // Retail: 0x0041fa10
    bool ReadBuffered()
    {
        DWORD count = s_Mouse.BufferSize;
        HRESULT const result = s_Mouse.Device->GetDeviceData(sizeof(DIDEVICEOBJECTDATA),
                                                             s_Mouse.Buffer, &count, 0);
        bool const ok = result >= 0;
        if (!ok || count == 0)
            return ok;

        DWORD index = 0;
        for (; index < count; ++index)
        {
            DIDEVICEOBJECTDATA const* const entry = &s_Mouse.Buffer[index];
            bool const absolute = (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0;
            switch (entry->dwOfs)
            {
            case DIMOFS_X:
                if ((s_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis((int)entry->dwData, absolute, s_Mouse.AbsoluteBase[0],
                              AxisScale(), &s_Mouse.Remainder[0], &s_CursorX);
                }
                break;
            case DIMOFS_Y:
                if ((s_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis((int)entry->dwData, absolute, s_Mouse.AbsoluteBase[1],
                              AxisScale(), &s_Mouse.Remainder[1], &s_CursorY);
                }
                break;
            case DIMOFS_Z:
                if ((s_Mouse.Flags & MOUSE_BUFFERED) == 0)
                {
                    ApplyAxis((int)entry->dwData, absolute, s_Mouse.AbsoluteBase[2],
                              (double)WHEEL_SCALE, &s_Mouse.Remainder[2],
                              &s_CursorZ);
                }
                break;
            case DIMOFS_BUTTON0:
            case DIMOFS_BUTTON1:
            case DIMOFS_BUTTON2:
            case DIMOFS_BUTTON3:
            case DIMOFS_BUTTON4:
            case DIMOFS_BUTTON5:
            case DIMOFS_BUTTON6:
            case DIMOFS_BUTTON7:
                OnButtonChange(entry->dwOfs - DIMOFS_BUTTON0, ((entry->dwData >> 7) & 1) != 0,
                               entry->dwTimeStamp);
                break;
            default:
                break;
            }
        }
        return ok;
    }

    // The immediate state -- all three axes, then every button whose bit in s_MouseButtons
    // disagrees with the device, stamped with the frame time.
    // Retail: 0x0041fd90
    bool ReadImmediate()
    {
        HRESULT const result = s_Mouse.Device->GetDeviceState(sizeof(s_Mouse.State), &s_Mouse.State);
        bool const ok = result >= 0;
        if (!ok)
            return false;

        ApplyAxis(s_Mouse.State.lX, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[0], AxisScale(), &s_Mouse.Remainder[0], &s_CursorX);
        ApplyAxis(s_Mouse.State.lY, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[1], AxisScale(), &s_Mouse.Remainder[1], &s_CursorY);
        ApplyAxis(s_Mouse.State.lZ, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[2], (double)WHEEL_SCALE,
                  &s_Mouse.Remainder[2], &s_CursorZ);

        unsigned const timestamp = (unsigned)GetClientFrameTimestampMs();
        unsigned index = 0;
        for (; index < MOUSE_BUTTON_COUNT; ++index)
        {
            bool const down = (s_Mouse.State.rgbButtons[index] >> 7) != 0;
            bool const held = (s_MouseButtons & (1u << index)) != 0;
            if (down == held)
                continue;
            OnButtonChange(index, down, timestamp);
        }
        return ok;
    }

    // A window hands the pointer back to Windows at the edge unless flight or the
    // user's settings keep it inside. Exclusive full screen always clamps.
    // Retail: 0x0041f970
    bool ClampOrRelease(int dx, int dy)
    {
        bool const mayRelease = (s_Mouse.Flags & MOUSE_CLAMP_TO_SURFACE) == 0 &&
                                !MouseConfinedInWindow();
        bool release = false;
        if (dx != 0)
        {
            if (s_CursorX < 0)
            {
                if (mayRelease)
                    release = true;
                else
                    s_CursorX = 0;
            }
            else if (s_CursorX >= (int)g_RenderSurfaceWidth)
            {
                if (mayRelease)
                    release = true;
                else
                    s_CursorX = (int)g_RenderSurfaceWidth - 1;
            }
        }
        if (dy == 0)
            return release;

        if (s_CursorY < 0)
        {
            if (mayRelease)
                release = true;
            else
                s_CursorY = 0;
        }
        else if (s_CursorY >= (int)g_RenderSurfaceHeight)
        {
            if (mayRelease)
                release = true;
            else
                s_CursorY = (int)g_RenderSurfaceHeight - 1;
        }
        return release;
    }

    // An animated cursor picks its frame from the elapsed time and re-formats its shape name;
    // the shape is looked up whenever it is not resolved; a spinning cursor's angle follows the
    // time.
    // Retail: 0x0041dae0
    void MouseCursor::Animate(ShapeDB* shapeDB, float time)
    {
        if (m_AnimName.Length != 0 &&
            (m_FrameCount > 1 || m_ShapeName.Length == 0))
        {
            // x87 equality test: skipped only when m_Fps equals 0 (a NaN does not skip).
            if (!(m_Fps == 0.0f))
            {
                unsigned const tick =
                    (unsigned)(int)((double)time *
                                                           (double)m_Fps);
                m_Frame = tick % m_FrameCount;
            }
            FormatShapeName(&m_ShapeName, m_AnimName.Data, m_Frame);
            m_Shape = nullptr;
        }

        if (m_Shape == nullptr)
        {
            // The ShapeDB find, warning with ShapeDB.h's full path.
            TexShape* const found = shapeDB->Find(m_ShapeName.Data, SHAPE_DB_HEADER_FULL);
            m_Shape = found;
            if (found == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor shape (%s)\n", MOUSE_CPP,
                      0x430, m_ShapeName.Data);
            }
        }

        // The same equality test on m_Spin.
        if (!(m_Spin == 0.0f))
            m_Angle = time * m_Spin;
    }

    // The four corners of the cursor quad into out[8], rotated by m_Angle about the hotspot and
    // scaled by m_Scale and the surface width.
    // Retail: 0x0041d9c0
    bool MouseCursor::ComputeQuad(float* out, int x, int y) const
    {
        // Decomp-only Hor+: the cursor keeps its size relative to the height-scaled interface
        // (retail scales by the surface width itself).
        float const surfaceScale = (float)(
            WidescreenEquivalentSurfaceWidth() * (double)CURSOR_QUAD_SCALE);
        if (m_Shape == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing shape (%s)\n", MOUSE_CPP, 0x401,
                  m_Name.Data);
            return m_Shape != nullptr;
        }

        double const width = (double)m_Shape->PixelW;
        double const height = (double)m_Shape->PixelH;
        // The sine stays in double (x87); the cosine is rounded to float first.
        double const sine = sin((double)m_Angle) *
                            (double)m_Scale *
                            (double)surfaceScale;
        float const cosine = (float)(cos((double)m_Angle) *
                                                (double)m_Scale *
                                                (double)surfaceScale);

        float const ax = (float)((double)x -
                                            (double)cosine * m_HotspotX +
                                            sine * m_HotspotY);
        float const ay = (float)((double)y - sine * m_HotspotX -
                                            (double)cosine * m_HotspotY);

        double const rightX = (double)ax + (double)cosine * width;
        float const sineWidth = (float)(sine * width);
        float const sineHeight = (float)(sine * height);
        double const cosineHeight = (double)cosine * height;

        out[0] = ax;
        out[1] = ay;
        out[2] = (float)rightX;
        out[3] = (float)(sine * width + (double)ay);
        out[4] = (float)(rightX - (double)sineHeight);
        out[5] = (float)((double)sineWidth + cosineHeight +
                                    (double)ay);
        out[6] = (float)((double)ax - (double)sineHeight);
        out[7] = (float)(cosineHeight + (double)ay);
        return m_Shape != nullptr;
    }

    // A saved render state: built in place by RenderStateSaveAndSet (GetRenderState) and
    // restored by RenderStateRestore (SetRenderState).
    struct RenderStateSave
    {
        IRenderPipeline* Pipeline;
        D3DRENDERSTATETYPE State;
        int Saved;
    };

    // Build the saver from the current DALib::g_Pipeline, then force Value through the saver's own
    // pipeline and state, as retail does after every GetRenderState.
    void RenderStateSaveAndSet(RenderStateSave* save, D3DRENDERSTATETYPE state, int value)
    {
        save->Pipeline = DALib::g_Pipeline;
        save->State = state;
        save->Pipeline->GetRenderState(state, &save->Saved);
        save->Pipeline->SetRenderState(save->State, value);
    }

    // Retail: 0x00405840
    void RenderStateRestore(RenderStateSave* save)
    {
        save->Pipeline->SetRenderState(save->State, save->Saved);
    }

    // The tail of MouseFrameUpdate: animate and draw the cursor in use.
    void MouseCursor::DrawCursor()
    {
        if (s_MouseCursorDrawFlag == 0)
            return;
        if (s_HideCursorOutsideWindow && !IsCursorInsideWindow())
            return;

        if (s_CurrentCursor != nullptr)
        {
            float const time = (float)GetClientElapsedTime();
            s_CurrentCursor->Animate(&g_MouseShapeDB, time);
        }

        if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_DRAW_MOUSE) == 0)
            return;
        if (s_CurrentCursor == nullptr)
            return;
        TexShape* const shape = s_CurrentCursor->m_Shape;
        if (shape == nullptr)
            return;

        Win3DSetOrtho2D();

        RenderStateSave zEnable;
        RenderStateSaveAndSet(&zEnable, D3DRS_ZENABLE, 0);
        RenderStateSave cullMode;
        RenderStateSaveAndSet(&cullMode, D3DRS_CULLMODE, D3DCULL_NONE);
        RenderStateSave alphaTest;
        RenderStateSaveAndSet(&alphaTest, D3DRS_ALPHATESTENABLE, 0);

        Win3DBindTexture(shape->GetGPUHandle(0));
        unsigned char token = 0; // The clamp call returns this address unchanged.
        Win3DClampTextureCoordinates(&token);
        Win3DWrapTextureCoordinates();
        Win3DColor4Ubv(s_CurrentCursor->m_Color);

        // Select the blend mode from m_Blend.
        int sourceBlend = D3DBLEND_ONE;
        int destBlend = D3DBLEND_ZERO;
        switch (s_CurrentCursor->m_Blend)
        {
        case CURSOR_BLEND_ONE_ONE:
            sourceBlend = D3DBLEND_ONE;
            destBlend = D3DBLEND_ONE;
            break;
        case CURSOR_BLEND_ONE_INVSRCCOLOR:
            sourceBlend = D3DBLEND_ONE;
            destBlend = D3DBLEND_INVSRCCOLOR;
            break;
        case CURSOR_BLEND_SRCALPHA_ONE:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_ONE;
            break;
        case CURSOR_BLEND_SRCALPHA_INVSRCALPHA:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_INVSRCALPHA;
            break;
        case CURSOR_BLEND_SRCALPHA_INVSRCCOLOR:
            sourceBlend = D3DBLEND_SRCALPHA;
            destBlend = D3DBLEND_INVSRCCOLOR;
            break;
        default:
            break;
        }

        RenderStateSave srcBlend;
        RenderStateSaveAndSet(&srcBlend, D3DRS_SRCBLEND, sourceBlend);
        RenderStateSave dstBlend;
        RenderStateSaveAndSet(&dstBlend, D3DRS_DESTBLEND, destBlend);
        RenderStateSave alphaBlend;
        RenderStateSaveAndSet(&alphaBlend, D3DRS_ALPHABLENDENABLE,
                              s_CurrentCursor->m_Blend != CURSOR_BLEND_NONE ? 1 : 0);

        float quad[8];
        if (s_CurrentCursor->ComputeQuad(quad, s_CursorX, s_CursorY))
        {
            Win3DBegin(WIN3D_QUADS);
            Win3DTexCoord2f(shape->u0, shape->v0);
            Win3DVertex3f(quad[0], quad[1], 0.0f);
            Win3DTexCoord2f(shape->u1, shape->v0);
            Win3DVertex3f(quad[2], quad[3], 0.0f);
            Win3DTexCoord2f(shape->u1, shape->v1);
            Win3DVertex3f(quad[4], quad[5], 0.0f);
            Win3DTexCoord2f(shape->u0, shape->v1);
            Win3DVertex3f(quad[6], quad[7], 0.0f);
            Win3DEnd();
        }

        RenderStateRestore(&alphaBlend);
        RenderStateRestore(&dstBlend);
        RenderStateRestore(&srcBlend);
        RenderStateRestore(&alphaTest);
        RenderStateRestore(&cullMode);
        RenderStateRestore(&zEnable);
    }

    // Every [Cursor] section with a nickname becomes a cursor record.
    // Retail: 0x0041df30
    void MouseCursor::LoadCursors(char const* path, IFileSystem* baseDir)
    {
        INIReader reader;

        char fullPath[MAX_PATH];
        if (baseDir != nullptr)
        {
            char baseDirPath[MAX_PATH];
            baseDir->GetFileSysPath(baseDirPath, MAX_PATH);
            _makepath(fullPath, nullptr, baseDirPath, path, nullptr);
        }
        else
        {
            strcpy(fullPath, path);
        }

        if (!reader.Open(fullPath, false) || !reader.ReadHeader())
            return;

        do
        {
            if (!reader.IsHeader("Cursor") || !reader.ReadValue())
                continue;

            // Skip to the nickname; a section without one is dropped.
            bool hasNickname = false;
            do
            {
                if (reader.IsValue("nickname"))
                {
                    hasNickname = true;
                    break;
                }
            } while (reader.ReadValue());
            if (!hasNickname)
                continue;

            char const* const nickname = reader.GetValueString(0);
            MouseCursor* const cursor = static_cast<MouseCursor*>(operator new(sizeof(MouseCursor)));
            cursor->Construct();
            cursor->m_Name = nickname;

            // Past 20 cursors the record is still filled but never stored.
            if (s_CursorCount < MAX_CURSORS)
            {
                s_Cursors[s_CursorCount] = cursor;
                ++s_CursorCount;
            }

            while (reader.ReadValue())
            {
                if (reader.IsValue("shape"))
                {
                    char const* const shape = reader.GetValueString(0);
                    if (shape == nullptr)
                    {
                        cursor->m_ShapeName.Length = 0;
                        cursor->m_ShapeName.Data[0] = '\0';
                    }
                    else
                    {
                        cursor->m_ShapeName.Length =
                            CopyBoundedString(cursor->m_ShapeName.Data, sizeof(cursor->m_ShapeName.Data), shape);
                    }
                }
                else if (reader.IsValue("hotspot"))
                {
                    float const hotspotX = reader.GetValueFloat(0);
                    cursor->m_HotspotY = reader.GetValueFloat(1);
                    cursor->m_HotspotX = hotspotX;
                }
                else if (reader.IsValue("blend"))
                {
                    cursor->m_Blend = (CursorBlend)(int)reader.GetValueFloat(0);
                }
                else if (reader.IsValue("color"))
                {
                    int const red = (int)reader.GetValueFloat(0);
                    int const green = (int)reader.GetValueFloat(1);
                    int const blue = (int)reader.GetValueFloat(2);
                    int alpha = (int)reader.GetValueFloat(3);
                    if (alpha == 0)
                        alpha = 0xff;
                    cursor->m_Color[0] = (unsigned char)ClampColorByte(red);
                    cursor->m_Color[1] = (unsigned char)ClampColorByte(green);
                    cursor->m_Color[2] = (unsigned char)ClampColorByte(blue);
                    cursor->m_Color[3] = (unsigned char)ClampColorByte(alpha);
                }
                else if (reader.IsValue("anim"))
                {
                    // A FixedString<0x80> on the stack, then the frame count and the rate.
                    FixedString<0x80> format;
                    format.Length = 0;
                    format.Data[0] = '\0';
                    char const* const text = reader.GetValueString(0);
                    if (text != nullptr)
                        format.Length = CopyBoundedString(format.Data, sizeof(format.Data), text);
                    double const frames = (double)reader.GetValueFloat(1);
                    float const fps = reader.GetValueFloat(2);
                    cursor->m_AnimName = format.Data;
                    cursor->m_FrameCount = (unsigned)(int)frames;
                    cursor->m_Fps = fps;
                }
                else if (reader.IsValue("angle"))
                {
                    cursor->m_Angle = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("spin"))
                {
                    cursor->m_Spin = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("scale"))
                {
                    cursor->m_Scale = reader.GetValueFloat(0);
                }
            }
        } while (reader.ReadHeader());
    }
} // namespace

// Types and helpers local to this file.
namespace
{
    // MouseUseTargetCursorVariant's cursors: [variant][0] a copy of "neutral", [variant][1] one
    // of "fire_neutral", built at the first use after the cursors are loaded.
    MouseCursor s_TargetCursorVariants[TARGET_CURSOR_VARIANT_COUNT][CURSOR_FORM_COUNT];
    bool s_TargetCursorVariantValid[TARGET_CURSOR_VARIANT_COUNT][CURSOR_FORM_COUNT] = {};
    bool s_TargetCursorVariantsBuilt = false;

    MouseCursor* FindCursor(char const* name)
    {
        for (unsigned index = 0; index < s_CursorCount; ++index)
        {
            if (_stricmp(s_Cursors[index]->GetName().Data, name) == 0)
                return s_Cursors[index];
        }
        return nullptr;
    }

    // Copy the neutral cursors so group and trade colours leave the originals intact.
    void BuildTargetCursorVariants()
    {
        char const* const BASES[CURSOR_FORM_COUNT] = {"neutral", "fire_neutral"};
        char const* const SUFFIXES[TARGET_CURSOR_VARIANT_COUNT] = {"_group", "_trade"};
        for (int variant = 0; variant < TARGET_CURSOR_VARIANT_COUNT; ++variant)
        {
            for (int form = 0; form < CURSOR_FORM_COUNT; ++form)
            {
                MouseCursor const* const base = FindCursor(BASES[form]);
                s_TargetCursorVariantValid[variant][form] = base != nullptr;
                if (base == nullptr)
                    continue;
                s_TargetCursorVariants[variant][form] = *base;
                s_TargetCursorVariants[variant][form].AppendToName(SUFFIXES[variant]);
            }
        }
        s_TargetCursorVariantsBuilt = true;
    }

    // Group the attitude and fire cursors by the neutral shape each variant uses.
    int TargetCursorForm(char const* name)
    {
        if (_stricmp(name, "friendly") == 0 || _stricmp(name, "neutral") == 0 ||
            _stricmp(name, "hostile") == 0)
            return CURSOR_FORM_ATTITUDE;
        if (_stricmp(name, "fire_friendly") == 0 || _stricmp(name, "fire_neutral") == 0 ||
            _stricmp(name, "fire") == 0)
            return CURSOR_FORM_FIRE;
        return CURSOR_FORM_NONE;
    }
} // namespace

bool MouseConfinedInWindow()
{
    if (s_ConfineCursor)
        return true;

    IEnvironment* const state = g_ClientGlobals.CurrentState;
    return state != nullptr && state->GetEnvironmentType() == ENVIRONMENT_SPACE &&
           MouseFlightUsesCursor();
}

// Retail: 0x0041e890
void ClientInputOnMouseMove()
{
    // Gated on s_InputActive.
    if (!s_InputActive)
        return;
    EnsureDevice();
    SetActive(true, true);
}

// Retail: 0x0041eac0
void ClientInputOnFocusGained()
{
    EnsureDevice();
    SetActive(true);
    s_InputActive = true;
}

// Retail: 0x0041ecf0
void ClientInputOnFocusLost()
{
    EnsureDevice();
    SetActive(false);
    s_InputActive = false;
}

// A window needs focus to enable input. Fullscreen also confines the software cursor.
// Retail: 0x00420350
void MouseSetEnabled(bool enable, int width, int height, bool fullscreen)
{
    // width and height are passed by both callers and never read.
    (void)width;
    (void)height;

    if (!enable)
    {
        EnsureDevice();
        SetActive(false);
        s_InputActive = false;
        return;
    }

    // A windowed session only takes the mouse while the window has the focus.
    if (!fullscreen && GetFocus() != g_ClientGlobals.Window)
        return;

    EnsureDevice();
    s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_CLAMP_TO_SURFACE) |
                                               (fullscreen ? MOUSE_CLAMP_TO_SURFACE : 0));
    // The original repeats the object / device ensure; both are no-ops at this point.
    EnsureDevice();
    SetActive(true);
    s_InputActive = true;
}

// Remove each event before dispatch. Only an unclaimed left press falls through to NeuroNet.
// Retail: 0x0041ef20
void MouseDispatchEvents()
{
    EnsureDevice();
    ++s_DispatchDepth;
    while (!s_Mouse.Events.empty())
    {
        MouseEvent event = s_Mouse.Events.front();
        s_Mouse.Events.pop_front();

        if (event.Move != 0)
        {
            HUDPostCommand(USER_MOVE, 0);
            continue;
        }
        if (event.Record.Key == 0)
            continue;
        // An unclaimed left press goes to NNMainButtonOnUnclaimedMouse(WM_LBUTTONDOWN, 0, 0).
        if (!KeyMapRouteMouseEvent(&event.Record) && event.ButtonIndex == 0 &&
            event.Record.KeyDown != 0)
        {
            NNMainButtonOnUnclaimedMouse(WM_LBUTTONDOWN, 0, 0);
        }
    }
    --s_DispatchDepth;
}

// Queue button changes before movement and wheel events. Draw the cursor even if
// the device could not be acquired this frame.
// Retail: 0x0041f150
void MouseFrameUpdate()
{
    // Nothing at all until the cursors are loaded.
    if (!s_CursorsReady)
        return;

    EnsureDevice();
    if (s_Mouse.Device != nullptr && (s_Mouse.Flags & MOUSE_ACTIVE) != 0 && SetExclusive() &&
        Acquire())
    {
        if ((s_Mouse.Flags & MOUSE_NEEDS_POLL) != 0)
            s_Mouse.Device->Poll();

        int const startX = s_CursorX;
        int const startY = s_CursorY;
        int const startZ = s_CursorZ;

        // Buffered mode reads the buffer (its result lands in MOUSE_ACQUIRED for a moment) and
        // then the immediate state; otherwise the buffer when there is one, else the immediate
        // state. The last read decides MOUSE_ACQUIRED.
        bool read = false;
        if ((s_Mouse.Flags & MOUSE_BUFFERED) != 0)
        {
            read = ReadBuffered();
            s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                       (read ? MOUSE_ACQUIRED : 0));
            read = ReadImmediate();
        }
        else if (s_Mouse.BufferSize != 0)
        {
            read = ReadBuffered();
        }
        else
        {
            read = ReadImmediate();
        }
        s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                   (read ? MOUSE_ACQUIRED : 0));

        // touchpad_scrolling: the window's wheel deltas count only when the device reports no
        // wheel movement in this frame and the one before, so a wheel that reaches both is
        // counted once.
        bool const deviceWheel = s_CursorZ != startZ;
        if (s_WindowWheelDelta != 0 && !deviceWheel && !s_DeviceWheelLastFrame)
            ApplyAxis(s_WindowWheelDelta, false, 0, (double)WHEEL_SCALE, &s_Mouse.Remainder[2],
                      &s_CursorZ);
        s_DeviceWheelLastFrame = deviceWheel;

        int const dx = s_CursorX - startX;
        int const dy = s_CursorY - startY;
        int wheel = s_CursorZ - startZ;
        if (dx == 0 && dy == 0)
        {
            s_Mouse.Moved = false;
        }
        else
        {
            s_Mouse.Moved = true;
            if (ClampOrRelease(dx, dy))
            {
                // Steering can end after the frame's clip check. Release the Windows
                // cursor before SetActive places it just beyond the window edge.
                RenderMgrReleaseCursorClip();
                SetActive(false, true);
            }
            QueueMoveEvent();
        }

        // The wheel delta is published and queued one notch at a time.
        s_MouseWheel = wheel;
        if (wheel < 0)
            wheel = -wheel;
        for (; wheel > 0; --wheel)
            QueueButtonEvent(MOUSE_WHEEL_BUTTON, s_MouseWheel < 0, false);
    }
    // The window's wheel deltas are used in this frame or dropped (also while the mouse is
    // not active).
    s_WindowWheelDelta = 0;

    MouseCursor::DrawCursor();
}

// Retail: 0x0041e5c0
void MouseInitCursors()
{
    g_MouseShapeDB.Load("mouse.ini", DALib::g_DataFileSystem);
    MouseCursor::LoadCursors("mouse.ini", DALib::g_DataFileSystem);
    s_CursorsReady = true;
    MouseSetCursor("DEFAULT", false);
}

// Retail: 0x0041e610
void MouseShutdown()
{
    // The device ensure runs first, so a session that never created the device
    // creates it here only to release it.
    EnsureDevice();
    if (s_Mouse.Device != nullptr)
    {
        s_Mouse.Device->Unacquire();
        if (s_Mouse.Device != nullptr)
        {
            s_Mouse.Device->Release();
            s_Mouse.Device = nullptr;
        }
    }
    if (s_Mouse.DirectInput != nullptr)
    {
        s_Mouse.DirectInput->Release();
        s_Mouse.DirectInput = nullptr;
    }

    s_CurrentCursor = nullptr;
    unsigned index = 0;
    for (; index < s_CursorCount; ++index)
    {
        operator delete(s_Cursors[index]);
        s_Cursors[index] = nullptr;
    }
    s_CursorCount = 0;
    s_TargetCursorVariantsBuilt = false;
    g_MouseShapeDB.Clear();
    s_CursorsReady = false;
}

// Store the default even before loading. A failed lookup clears the current cursor.
// Retail: 0x0041dde0
void MouseSetCursor(char const* name, bool setDefault)
{
    if (setDefault)
        s_DefaultCursorName = name;

    if (!s_CursorsReady)
        return;
    // The cursor already in use is left alone. (A null name reaches _stricmp here only while a
    // cursor is set; no caller passes one.)
    if (s_CurrentCursor != nullptr && _stricmp(s_CurrentCursor->GetName().Data, name) == 0)
        return;

    MouseCursor* found = nullptr;
    if (name != nullptr)
    {
        char const* wanted = name;
        if (_stricmp(name, "DEFAULT") == 0)
            wanted = s_DefaultCursorName.Data;
        unsigned index = 0;
        for (; index < s_CursorCount; ++index)
        {
            if (_stricmp(s_Cursors[index]->GetName().Data, wanted) == 0)
            {
                found = s_Cursors[index];
                break;
            }
        }
    }

    if (found == nullptr && name != nullptr && name[0] != '\0' && _stricmp(name, "DEFAULT") != 0)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor (%s)\n", MOUSE_CPP, 0x4ad, name);

    if (found == s_CurrentCursor)
        return;
    s_CurrentCursor = found;
    // Restart the animation (0 % FrameCount).
    if (found != nullptr && found->GetFrameCount() != 0)
        found->SetFrame(0 % found->GetFrameCount());
}

// Retail: 0x0041ddb0
bool MouseIsArrowCursor()
{
    return s_CurrentCursor != nullptr && _stricmp(s_CurrentCursor->GetName().Data, "Arrow") == 0;
}

int GetClientMouseWheel()
{
    return s_MouseWheel;
}

bool MouseOnWindowWheel(int delta)
{
    if (!s_TouchpadScrolling)
        return false;
    s_WindowWheelDelta += delta;
    return true;
}

unsigned GetClientMouseButtons()
{
    return s_MouseButtons;
}

// Apply of the perf option "mouse_speed": clamp to [0.0, 1.0], then * s_MouseSpeedSpan +
// s_MouseSpeedMin (1.75 and 0.25) into s_MouseSpeed, rounded once to float (x87). A NaN fails
// both compares and passes through, as in the original.
// Retail: 0x0041d970
void ApplyMouseSpeedOption(float value)
{
    float clamped = value;
    if (value < 0.0f)
        clamped = 0.0f;
    else if (value > 1.0f)
        clamped = 1.0f;
    s_MouseSpeed = (float)((double)clamped * (double)s_MouseSpeedSpan + (double)s_MouseSpeedMin);
}

void GetClientSoftwareCursor(int* outX, int* outY, int* outZ)
{
    if (outX != nullptr)
        *outX = s_CursorX;
    if (outY != nullptr)
        *outY = s_CursorY;
    if (outZ != nullptr)
        *outZ = s_CursorZ;
}

// In full screen, place the software cursor at the Windows pointer in client coordinates.
void MouseCursorToSystemCursor()
{
    if (g_Display.Fullscreen == 0)
        return;
    POINT point;
    if (GetCursorPos(&point) == 0 || ScreenToClient(g_ClientGlobals.Window, &point) == 0)
        return;
    s_CursorX = point.x;
    s_CursorY = point.y;
}

// Preserve the animation frame when substituting a tinted targeting cursor.
void MouseUseTargetCursorVariant(TargetCursorVariant variant, unsigned long rgba)
{
    if (!s_CursorsReady || s_CurrentCursor == nullptr)
        return;
    int const form = TargetCursorForm(s_CurrentCursor->GetName().Data);
    if (form == CURSOR_FORM_NONE)
        return;
    if (!s_TargetCursorVariantsBuilt)
        BuildTargetCursorVariants();
    if (!s_TargetCursorVariantValid[variant][form])
        return;
    MouseCursor* const cursor = &s_TargetCursorVariants[variant][form];
    cursor->SetColour(rgba);
    cursor->SetFrame(s_CurrentCursor->GetFrame());
    s_CurrentCursor = cursor;
}

// Retail: 0x0041dd90
unsigned char GetClientMouseCursorDrawFlag()
{
    return s_MouseCursorDrawFlag;
}

// Retail: 0x0041dda0
void SetClientMouseCursorDrawFlag(unsigned char value)
{
    s_MouseCursorDrawFlag = value;
}
