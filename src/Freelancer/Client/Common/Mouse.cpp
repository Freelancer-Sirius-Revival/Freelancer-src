// The DirectInput mouse, its event queue, and the software cursor with the named cursors of
// mouse.ini.
//
// Retail: freelancer.exe, Client\cmn\mouse.cpp.

#include "Mouse.h"

#include "Core/GameOptions.h"
#include "Core/Globals.h"
#include "Core/IEnvironment.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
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

#include <algorithm>
#include <list>
#include <vector>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

static_assert(sizeof(DIDEVICEOBJECTDATA) == 0x14, "DirectInput buffered mouse event size");
static_assert(sizeof(DIMOUSESTATE2) == 0x14, "DirectInput immediate mouse state size");

namespace
{
    // MouseDevice::Flags. MOUSE_ACQUIRED: the last read succeeded. MOUSE_CLAMP_TO_SURFACE: the
    // cursor stops at the edge instead of leaving the window. MOUSE_ABSOLUTE is never set.
    unsigned char const MOUSE_ACTIVE = 0x01;
    unsigned char const MOUSE_ABSOLUTE = 0x02;
    unsigned char const MOUSE_ACQUIRED = 0x04;
    unsigned char const MOUSE_EXCLUSIVE = 0x08;
    unsigned char const MOUSE_CLAMP_TO_SURFACE = 0x10;
    unsigned char const MOUSE_NEEDS_POLL = 0x20;
    unsigned char const MOUSE_BUFFERED = 0x40;

    unsigned const MOUSE_BUFFER_ENTRIES = 128;
    unsigned const MOUSE_BUTTON_COUNT = 8;
    unsigned const MOUSE_WHEEL_BUTTON = 8;
    // The largest distance between the presses of a double click, in pixels per axis.
    int const DOUBLE_CLICK_SLOP = 4;
    unsigned const MAX_CURSORS = 20;
    int const ACQUIRE_ATTEMPTS = 100;
    unsigned const BUTTON_DOWN_SHIFT = 7;
    int const COLOR_BYTE_MAX = 0xff;
    // Far from every cursor position.
    int const NO_LAST_CLICK = -777;

    // The cursor movement per mouse count as a fraction of the surface width ([Mouse] cursor_speed
    // of decomp_extended.ini).
    double s_MouseAxisScale = 0.00125;

    // The mouse speed at the option value 0, and the increase up to the value 1 ([Mouse] speed_min,
    // speed_span).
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

    // [Mouse] hide_cursor_outside_window: in a window, only one of the two cursors is visible, the
    // game's inside and the Windows cursor outside.
    bool s_HideCursorOutsideWindow = true;

    const DecompExtended::Key MOUSE_WINDOW_KEYS[] = {
        DecompExtended::Bool("Mouse", "hide_cursor_outside_window", &s_HideCursorOutsideWindow,
                           true, DecompExtended::SIDE_CLIENT,
                           "In a window the game's cursor is not drawn while it is outside the "
                           "window, and the Windows cursor is shown only outside it, which stops "
                           "it flickering at the window's edges."),
    };

    DecompExtended::Registration s_MouseWindowKeysRegistration(MOUSE_WINDOW_KEYS);

    // [Mouse] touchpad_scrolling, the wheel movement of the window messages since the last frame,
    // and whether DirectInput reported wheel movement in the last frame.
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

    // Notches per unit of the wheel (1/120).
    float const WHEEL_SCALE = 0.008333333767950535f;
    // The cursor has its natural size at a surface width of 800.
    float const CURSOR_QUAD_SCALE = 0.0012499999720603228f;

    enum CursorForm
    {
        CURSOR_FORM_NONE = -1,
        CURSOR_FORM_ATTITUDE,
        CURSOR_FORM_FIRE,
        CURSOR_FORM_COUNT
    };

    struct MouseDevice
    {
        std::list<MouseEvent> Events;
        IDirectInput8A* DirectInput;
        IDirectInputDevice8A* Device;
        unsigned char Flags;
        int AbsoluteBase[3];           // only for MOUSE_ABSOLUTE
        std::vector<DIDEVICEOBJECTDATA> Buffer;
        DIMOUSESTATE2 State;
        unsigned DoubleClickTime;
        unsigned LastPressTime[MOUSE_BUTTON_COUNT];
        float Remainder[3];            // the part of a pixel left over per axis

        // Retail: 0x0041e740
        MouseDevice()
            : DirectInput(nullptr)
            , Device(nullptr)
            , Flags(0)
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

    int s_CursorX = 0;
    int s_CursorY = 0;
    int s_CursorZ = 0;
    int s_MouseWheel = 0;
    unsigned s_MouseButtons = 0;

    // From the option.
    float s_MouseSpeed = 1.0f;
    int s_LastClickX = NO_LAST_CLICK;
    int s_LastClickY = NO_LAST_CLICK;
    bool s_MouseCursorDrawFlag = true;

    // "blend" in mouse.ini, named by the source and destination blend factors.
    enum CursorBlend
    {
        CURSOR_BLEND_NONE = 0,
        CURSOR_BLEND_ONE_ONE = 1,
        CURSOR_BLEND_ONE_INVSRCCOLOR = 2,
        CURSOR_BLEND_SRCALPHA_ONE = 3,
        CURSOR_BLEND_SRCALPHA_INVSRCALPHA = 4,
        CURSOR_BLEND_SRCALPHA_INVSRCCOLOR = 5,
    };

    // A cursor of mouse.ini. The comments give the INI keys.
    struct MouseCursor
    {
    private:
        FixedString<32> m_Name;       // "nickname"
        TexShape* m_Shape;
        FixedString<24> m_ShapeName;  // "shape"
        float m_HotspotX;         // "hotspot" [0]
        float m_HotspotY;         // "hotspot" [1]
        ColorRGBA8 m_Color;       // "color", 0..255 each; alpha 0 means 255
        CursorBlend m_Blend;      // "blend"
        float m_Scale;            // "scale"
        float m_Angle;            // "angle", or from m_Spin and the time
        float m_Spin;             // "spin"
        unsigned m_FrameCount;    // "anim" [1]
        unsigned m_Frame;
        float m_Fps;              // "anim" [2]
        FixedString<32> m_AnimName;   // "anim" [0], a printf format that takes the frame

        void ReadValues(INIReader& reader);

    public:
        MouseCursor();
        // Set the frame, the shape and the angle for the time.
        void Animate(ShapeDB* shapeDB, float time);
        // The four corners of the cursor at x, y.
        bool ComputeQuad(float* out, int x, int y) const;
        static void DrawCursor();
        static void LoadCursors(char const* path, IFileSystem* baseDir);

        FixedString<32> const& GetName() const { return m_Name; }
        unsigned GetFrameCount() const { return m_FrameCount; }
        unsigned GetFrame() const { return m_Frame; }
        void SetFrame(unsigned frame) { m_Frame = frame; }
        // Cut to the size of the name.
        void AppendToName(char const* suffix)
        {
            strncat(m_Name.Data, suffix, sizeof(m_Name.Data) - 1 - m_Name.Length);
            m_Name.Length = (unsigned)strlen(m_Name.Data);
        }
        void SetColour(ColorRGBA8 const& colour) { m_Color = colour; }
    };

    // Retail: 0x0041e550
    MouseCursor::MouseCursor()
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
        m_Color = {0xff, 0xff, 0xff, 0xff};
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
        if (value > COLOR_BYTE_MAX)
            return COLOR_BYTE_MAX;
        return value;
    }

    // The result is cut to the size of the name.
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

    void BuildButtonEvent(MouseEvent* event, unsigned buttonIndex, bool down, bool doubleFlag)
    {
        memset(event, 0, sizeof(*event));
        event->ButtonIndex = buttonIndex;
        if (buttonIndex > MOUSE_WHEEL_BUTTON)
        {
            return;
        }
        event->Record.Key = (unsigned)(-1 - (int)buttonIndex);
        event->Record.KeyDown = down;
        event->Record.DoubleClick = doubleFlag;
    }

    // Retail: 0x0041f8a0
    void QueueButtonEvent(unsigned buttonIndex, bool down, bool doubleFlag)
    {
        MouseEvent event;
        BuildButtonEvent(&event, buttonIndex, down, doubleFlag);
        s_Mouse.Events.push_back(event);
    }

    // Retail: 0x0041f850
    void QueueMoveEvent()
    {
        MouseEvent event;
        memset(&event, 0, sizeof(event));
        event.Move = true;
        s_Mouse.Events.push_back(event);
    }

    void UnacquireAndFlush()
    {
        if (s_Mouse.Device != nullptr)
            s_Mouse.Device->Unacquire();
        s_Mouse.Flags = (unsigned char)(s_Mouse.Flags & ~(MOUSE_ACQUIRED | MOUSE_EXCLUSIVE));
        s_Mouse.Events.clear();
    }

    // Retail: 0x0041e790
    bool SetBufferSize(unsigned entries)
    {
        if (s_Mouse.Buffer.size() == entries)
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

        s_Mouse.Buffer.assign(entries, DIDEVICEOBJECTDATA());
        return true;
    }

    // Without DirectInput or its mouse the game ends with an error.
    // Retail: 0x00420060
    void CreateDevice(bool buffered)
    {
        s_Mouse.DoubleClickTime = GetDoubleClickTime();
        HRESULT result = DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION,
                                            IID_IDirectInput8A,
                                            reinterpret_cast<void**>(&s_Mouse.DirectInput),
                                            nullptr);
        if (FAILED(result) || s_Mouse.DirectInput == nullptr)
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "DirectInput 8 cannot be created (error 0x%08x); the game cannot go "
                             "on without the mouse",
                             (unsigned)result);
        }
        result = s_Mouse.DirectInput->CreateDevice(GUID_SysMouse, &s_Mouse.Device, nullptr);
        if (FAILED(result) || s_Mouse.Device == nullptr)
        {
            DACOM_FatalError(__FILE__, __LINE__,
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

    void EnsureDevice()
    {
        if (s_DeviceCreated)
            return;
        s_DeviceCreated = true;
        CreateDevice(true);
    }

    bool IsCursorInsideWindow()
    {
        return s_CursorX >= 0 && s_CursorY >= 0 && s_CursorX < (int)g_Display.Width &&
               s_CursorY < (int)g_Display.Height;
    }

    // The cursor has left the window. The Windows cursor is shown only when it is outside the
    // client area; at the edge it would flicker. The game's cursor follows it.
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

    // edgeCrossing: the cursor enters or leaves the window. hide_cursor_outside_window applies only
    // then.
    // Retail: 0x004201a0
    void SetActive(bool active, bool edgeCrossing = false)
    {
        if (active)
        {
            s_Mouse.Flags = (unsigned char)(s_Mouse.Flags | MOUSE_ACTIVE);
            s_Mouse.Remainder[1] = 0.0f;
            s_Mouse.Remainder[0] = 0.0f;

            // In a window, start at the Windows cursor.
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

    // Retail: 0x0041f720
    bool SetExclusive()
    {
        if ((s_Mouse.Flags & MOUSE_EXCLUSIVE) != 0)
            return true;

        UnacquireAndFlush();
        HRESULT const result = s_Mouse.Device->SetCooperativeLevel(
            g_ClientGlobals.Window, DISCL_EXCLUSIVE | DISCL_FOREGROUND);
        s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_EXCLUSIVE) |
                                                   (result >= 0 ? MOUSE_EXCLUSIVE : 0));
        return (s_Mouse.Flags & MOUSE_EXCLUSIVE) != 0;
    }

    // Take the device while the game window is in front.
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
        } while (attempt < ACQUIRE_ATTEMPTS);
        // In a window, taking the device can move the Windows cursor to the centre; put it back
        // under the game's cursor.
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

    // Pixels per mouse count.
    double AxisScale()
    {
        return (int)g_RenderSurfaceWidth * s_MouseAxisScale * s_MouseSpeed;
    }

    // Move one axis. In relative mode, the fraction of a pixel is kept for the next call.
    void ApplyAxis(int value, bool absolute, int base, double scale, float* remainder, int* pos)
    {
        if (absolute)
        {
            *pos = (int)((value - base) * scale);
            return;
        }
        double const moved = scale * value + *remainder;
        int const whole = (int)moved;
        *remainder = (float)(moved - whole);
        *pos += whole;
    }

    // All buttons share the last press position. After a double click the time is set back, so that
    // the next press does not make another one.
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

    // The buttons from the buffered data. In buffered mode ReadImmediate reads the axes.
    // Retail: 0x0041fa10
    bool ReadBuffered()
    {
        DWORD count = (DWORD)s_Mouse.Buffer.size();
        HRESULT const result = s_Mouse.Device->GetDeviceData(sizeof(DIDEVICEOBJECTDATA),
                                                             s_Mouse.Buffer.data(), &count, 0);
        bool const ok = result >= 0;
        if (!ok || count == 0)
            return ok;

        for (DWORD index = 0; index < count; ++index)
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
                              WHEEL_SCALE, &s_Mouse.Remainder[2],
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
                OnButtonChange(entry->dwOfs - DIMOFS_BUTTON0, ((entry->dwData >> BUTTON_DOWN_SHIFT) & 1) != 0,
                               entry->dwTimeStamp);
                break;
            default:
                break;
            }
        }
        return ok;
    }

    // The axes, and every button whose state differs from s_MouseButtons.
    // Retail: 0x0041fd90
    bool ReadImmediate()
    {
        HRESULT const result = s_Mouse.Device->GetDeviceState(sizeof(s_Mouse.State), &s_Mouse.State);
        if (result < 0)
            return false;

        ApplyAxis(s_Mouse.State.lX, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[0], AxisScale(), &s_Mouse.Remainder[0], &s_CursorX);
        ApplyAxis(s_Mouse.State.lY, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[1], AxisScale(), &s_Mouse.Remainder[1], &s_CursorY);
        ApplyAxis(s_Mouse.State.lZ, (s_Mouse.Flags & MOUSE_ABSOLUTE) != 0,
                  s_Mouse.AbsoluteBase[2], WHEEL_SCALE,
                  &s_Mouse.Remainder[2], &s_CursorZ);

        unsigned const timestamp = (unsigned)GetClientFrameTimestampMs();
        unsigned index = 0;
        for (; index < MOUSE_BUTTON_COUNT; ++index)
        {
            bool const down = (s_Mouse.State.rgbButtons[index] >> BUTTON_DOWN_SHIFT) != 0;
            bool const held = (s_MouseButtons & (1u << index)) != 0;
            if (down == held)
                continue;
            OnButtonChange(index, down, timestamp);
        }
        return true;
    }

    // In a window the cursor may leave at the edge, except in mouse flight or with [Mouse]
    // confine_cursor. Returns whether it left.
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

    // Retail: 0x0041dae0
    void MouseCursor::Animate(ShapeDB* shapeDB, float time)
    {
        if (m_AnimName.Length != 0 &&
            (m_FrameCount > 1 || m_ShapeName.Length == 0))
        {
            if (m_Fps != 0.0f)
                m_Frame = (unsigned)(int)(time * m_Fps) % m_FrameCount;
            FormatShapeName(&m_ShapeName, m_AnimName.Data, m_Frame);
            m_Shape = nullptr;
        }

        if (m_Shape == nullptr)
        {
            TexShape* const found = shapeDB->Find(m_ShapeName.Data);
            m_Shape = found;
            if (found == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor shape (%s)\n", __FILE__, __LINE__, m_ShapeName.Data);
            }
        }

        if (m_Spin != 0.0f)
            m_Angle = time * m_Spin;
    }

    // The corners, rotated about the hotspot and scaled.
    // Retail: 0x0041d9c0
    bool MouseCursor::ComputeQuad(float* out, int x, int y) const
    {
        // Decomp-only (widescreen): the cursor keeps its size relative to the interface.
        float const surfaceScale = (float)WidescreenEquivalentSurfaceWidth() * CURSOR_QUAD_SCALE;
        if (m_Shape == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing shape (%s)\n", __FILE__, __LINE__,
                  m_Name.Data);
            return false;
        }

        float const width = m_Shape->PixelW;
        float const height = m_Shape->PixelH;
        float const sine = sinf(m_Angle) * m_Scale * surfaceScale;
        float const cosine = cosf(m_Angle) * m_Scale * surfaceScale;

        float const left = x - cosine * m_HotspotX + sine * m_HotspotY;
        float const top = y - sine * m_HotspotX - cosine * m_HotspotY;
        out[0] = left;
        out[1] = top;
        out[2] = left + cosine * width;
        out[3] = top + sine * width;
        out[4] = left + cosine * width - sine * height;
        out[5] = top + sine * width + cosine * height;
        out[6] = left - sine * height;
        out[7] = top + cosine * height;
        return true;
    }

    // A render state to be restored.
    struct RenderStateSave
    {
        IRenderPipeline* Pipeline;
        D3DRENDERSTATETYPE State;
        int Saved;
    };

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

    void MouseCursor::DrawCursor()
    {
        if (!s_MouseCursorDrawFlag)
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
        unsigned char token = 0;
        Win3DClampTextureCoordinates(&token);
        Win3DWrapTextureCoordinates();
        Win3DColor4Ubv(s_CurrentCursor->m_Color);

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

    // Read the values after the nickname.
    void MouseCursor::ReadValues(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("shape"))
            {
                char const* const shape = reader.GetValueString(0);
                if (shape == nullptr)
                {
                    m_ShapeName.Length = 0;
                    m_ShapeName.Data[0] = '\0';
                }
                else
                {
                    m_ShapeName.Length =
                        CopyBoundedString(m_ShapeName.Data, sizeof(m_ShapeName.Data), shape);
                }
            }
            else if (reader.IsValue("hotspot"))
            {
                float const hotspotX = reader.GetValueFloat(0);
                m_HotspotY = reader.GetValueFloat(1);
                m_HotspotX = hotspotX;
            }
            else if (reader.IsValue("blend"))
            {
                m_Blend = (CursorBlend)(int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("color"))
            {
                int const red = (int)reader.GetValueFloat(0);
                int const green = (int)reader.GetValueFloat(1);
                int const blue = (int)reader.GetValueFloat(2);
                int alpha = (int)reader.GetValueFloat(3);
                if (alpha == 0)
                    alpha = COLOR_BYTE_MAX;
                m_Color.r = (unsigned char)ClampColorByte(red);
                m_Color.g = (unsigned char)ClampColorByte(green);
                m_Color.b = (unsigned char)ClampColorByte(blue);
                m_Color.a = (unsigned char)ClampColorByte(alpha);
            }
            else if (reader.IsValue("anim"))
            {
                FixedString<0x80> format;
                format.Length = 0;
                format.Data[0] = '\0';
                char const* const text = reader.GetValueString(0);
                if (text != nullptr)
                    format.Length = CopyBoundedString(format.Data, sizeof(format.Data), text);
                int frameCount = (int)reader.GetValueFloat(1);
                if (frameCount < 1)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [Cursor] %s: anim has %d frames; 1 is used\n",
                            __FILE__, __LINE__, reader.GetFileName(), m_Name.Data, frameCount);
                    frameCount = 1;
                }
                m_FrameCount = (unsigned)frameCount;
                m_Fps = reader.GetValueFloat(2);
                m_AnimName = format.Data;
            }
            else if (reader.IsValue("angle"))
            {
                m_Angle = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("spin"))
            {
                m_Spin = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("scale"))
            {
                m_Scale = reader.GetValueFloat(0);
            }
        }
    }

    // False when the section has no nickname.
    bool SkipToNickname(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
                return true;
        }
        return false;
    }

    // Load the first MAX_CURSORS cursors.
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
            if (!reader.IsHeader("Cursor") || !SkipToNickname(reader))
                continue;

            if (s_CursorCount == MAX_CURSORS)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Ignoring cursors after the first %u in %s\n",
                        __FILE__, __LINE__, MAX_CURSORS, fullPath);
                break;
            }
            char const* const nickname = reader.GetValueString(0);
            MouseCursor* const cursor = new MouseCursor;
            cursor->m_Name = nickname;

            s_Cursors[s_CursorCount] = cursor;
            ++s_CursorCount;

            cursor->ReadValues(reader);
        } while (reader.ReadHeader());
    }
} // namespace

namespace
{
    // The coloured copies for MouseUseTargetCursorVariant, built at the first use after the cursors
    // are loaded.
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

    // Copies, so that the colours do not change the originals.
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

    CursorForm TargetCursorForm(char const* name)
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

// Retail: 0x00420350
void MouseSetEnabled(bool enable, int, int, bool fullscreen)
{
    if (!enable)
    {
        EnsureDevice();
        SetActive(false);
        s_InputActive = false;
        return;
    }

    if (!fullscreen && GetFocus() != g_ClientGlobals.Window)
        return;

    EnsureDevice();
    s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_CLAMP_TO_SURFACE) |
                                               (fullscreen ? MOUSE_CLAMP_TO_SURFACE : 0));
    SetActive(true);
    s_InputActive = true;
}

// Each event is removed before it is handled.
// Retail: 0x0041ef20
void MouseDispatchEvents()
{
    EnsureDevice();
    while (!s_Mouse.Events.empty())
    {
        MouseEvent event = s_Mouse.Events.front();
        s_Mouse.Events.pop_front();

        if (event.Move)
        {
            HUDPostCommand(USER_MOVE, false);
            continue;
        }
        if (event.Record.Key == 0)
            continue;
        if (!KeyMapRouteMouseEvent(&event.Record) && event.ButtonIndex == 0 &&
            event.Record.KeyDown)
        {
            NNMainButtonOnUnclaimedMouse(WM_LBUTTONDOWN, 0, 0);
        }
    }
}

// The cursor is drawn even if the device could not be read in this frame.
// Retail: 0x0041f150
void MouseFrameUpdate()
{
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

        bool read = false;
        if ((s_Mouse.Flags & MOUSE_BUFFERED) != 0)
        {
            ReadBuffered();
            read = ReadImmediate();
        }
        else if (!s_Mouse.Buffer.empty())
        {
            read = ReadBuffered();
        }
        else
        {
            read = ReadImmediate();
        }
        s_Mouse.Flags = (unsigned char)((s_Mouse.Flags & ~MOUSE_ACQUIRED) |
                                                   (read ? MOUSE_ACQUIRED : 0));

        // The window's wheel movement counts only when the device reported none in this frame and
        // the last, so that a wheel that reaches both counts once.
        bool const deviceWheel = s_CursorZ != startZ;
        if (s_WindowWheelDelta != 0 && !deviceWheel && !s_DeviceWheelLastFrame)
            ApplyAxis(s_WindowWheelDelta, false, 0, WHEEL_SCALE, &s_Mouse.Remainder[2],
                      &s_CursorZ);
        s_DeviceWheelLastFrame = deviceWheel;

        int const dx = s_CursorX - startX;
        int const dy = s_CursorY - startY;
        int wheel = s_CursorZ - startZ;
        if (dx != 0 || dy != 0)
        {
            if (ClampOrRelease(dx, dy))
            {
                // Release the Windows cursor's clip before SetActive places the cursor outside the
                // window.
                RenderMgrReleaseCursorClip();
                SetActive(false, true);
            }
            QueueMoveEvent();
        }

        // One event per notch.
        s_MouseWheel = wheel;
        if (wheel < 0)
            wheel = -wheel;
        for (; wheel > 0; --wheel)
            QueueButtonEvent(MOUSE_WHEEL_BUTTON, s_MouseWheel < 0, false);
    }
    // Wheel movement that was not used is dropped.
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
    EnsureDevice();
    if (s_Mouse.Device != nullptr)
    {
        s_Mouse.Device->Unacquire();
        s_Mouse.Device->Release();
        s_Mouse.Device = nullptr;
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
        delete s_Cursors[index];
        s_Cursors[index] = nullptr;
    }
    s_CursorCount = 0;
    s_TargetCursorVariantsBuilt = false;
    g_MouseShapeDB.Clear();
    s_CursorsReady = false;
}

// The default is stored even before the cursors are loaded.
// Retail: 0x0041dde0
void MouseSetCursor(char const* name, bool setDefault)
{
    if (setDefault)
        s_DefaultCursorName = name;

    if (!s_CursorsReady)
        return;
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
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing cursor (%s)\n", __FILE__, __LINE__, name);

    if (found == s_CurrentCursor)
        return;
    s_CurrentCursor = found;
    // Restart the animation.
    if (found != nullptr && found->GetFrameCount() != 0)
        found->SetFrame(0);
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

// Retail: 0x0041d970
void ApplyMouseSpeedOption(float value)
{
    s_MouseSpeed = std::clamp(value, 0.0f, 1.0f) * s_MouseSpeedSpan + s_MouseSpeedMin;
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

// The copy continues the animation of the cursor it replaces.
void MouseUseTargetCursorVariant(TargetCursorVariant variant, ColorRGBA8 const& colour)
{
    if (!s_CursorsReady || s_CurrentCursor == nullptr)
        return;
    CursorForm const form = TargetCursorForm(s_CurrentCursor->GetName().Data);
    if (form == CURSOR_FORM_NONE)
        return;
    if (!s_TargetCursorVariantsBuilt)
        BuildTargetCursorVariants();
    if (!s_TargetCursorVariantValid[variant][form])
        return;
    MouseCursor* const cursor = &s_TargetCursorVariants[variant][form];
    cursor->SetColour(colour);
    cursor->SetFrame(s_CurrentCursor->GetFrame());
    s_CurrentCursor = cursor;
}

// Retail: 0x0041dd90
bool GetClientMouseCursorDrawFlag()
{
    return s_MouseCursorDrawFlag;
}

// Retail: 0x0041dda0
void SetClientMouseCursorDrawFlag(bool value)
{
    s_MouseCursorDrawFlag = value;
}
