// CWinControl, a window with a mesh: the base of the controls and of most HUD and NeuroNet panels.
//
// Retail: freelancer.exe, class WinControl.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/ColorRGBA8.h"
#include "Common/Fonts/IFont.h"
#include "Win3D.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class CRichTextWin;
class CRichTextEditWin;
class CUIScroll;
class CCargoBarControl;
class CNNButtonControl;
class CNNEditControl;
class CNNStaticControl;
class CNNTextControl;
class CNNToggleButtonControl;
class CRichTextWireButtonControl;
class CScrollControl;
class CShipViewControl;
class CWireButtonControl;
class CWireStaticControl;

// Property ids of all controls. CWinControl has typed functions for them (SetVisible, SetText,
// ...); derived classes have further ids.
enum WinControlProperty
{
    WIN_PROP_HIDE = 1,            // value == 1 hides, others show
    WIN_PROP_DISABLE = 2,         // value != 0 disables
    WIN_PROP_TOOL_TIP = 3,         // value = string id
    WIN_PROP_OFFSET = 6,          // value = Vector const*; does not move the children
    WIN_PROP_ORIENTATION = 8,     // value = Matrix const* for the mesh
    WIN_PROP_GET_INSTANCE = 10,    // returns the engine instance of the mesh
};

// Property ids of CNNTextControl and CNNEditControl.
enum WinTextProperty
{
    TEXT_PROP_SET_TEXT = 0x1d,      // value = wchar_t const*
    TEXT_PROP_SET_IDS = 0x1e,       // value = string id
    TEXT_PROP_GET_TEXT = 0x1f,      // returns the text
    TEXT_PROP_GET_LENGTH = 0x20,    // returns the number of characters
    TEXT_PROP_GET_LINE_COUNT = 0x21,
    TEXT_PROP_TRIM = 0x23,         // value, extra = left and right, as float bits
    TEXT_PROP_CLICKABLE = 0x24,    // value != 0
    TEXT_PROP_TYPEWRITER = 0x50,   // value == 1 switches on, extra = milliseconds per character
};

// Property ids of CNNEditControl.
enum WinEditProperty
{
    // value == 0 makes it read-only. extra is the new maximum length, 0 keeps the old one.
    EDIT_PROP_EDITABLE = 0x43,
    EDIT_PROP_DIGITS_ONLY = 0x44,   // value & 1
};

// Property ids of CNNStaticControl.
enum WinStaticProperty
{
    STATIC_PROP_SET_ROLL = 0x0d,        // value = float bits
    STATIC_PROP_GET_ROLL = 0x0e,
    STATIC_PROP_SET_PITCH = 0x0f,
    STATIC_PROP_GET_PITCH = 0x10,
    STATIC_PROP_SET_YAW = 0x11,
    STATIC_PROP_GET_YAW = 0x12,
    STATIC_PROP_SET_INSTANCE = 0x17,    // value = engine instance; resets the angles
    STATIC_PROP_COLOURS = 0x18,        // value = colour of the mesh, extra = of the wires
    STATIC_PROP_ENABLE_ROTATION = 0x1c, // value == 1; others also reset the orientation
    STATIC_PROP_FORCE_RADIUS = 0x4d,    // value = unsigned
};

// Property ids of the buttons.
enum WinButtonProperty
{
    BUTTON_PROP_GET_COMMAND = 0x2e,     // *value = command
    BUTTON_TOGGLE_PROP_GET_STATE = 0x2f,       // *value = in the second state (bool)
    BUTTON_TOGGLE_PROP_SET_STATE = 0x30,       // value == 0 selects the second state
    // value, extra = sound names of the two states, null keeps the old one.
    BUTTON_TOGGLE_PROP_SOUNDS = 0x31,
    BUTTON_PROP_NO_MESH_RENDER = 0x32,   // value != 0
    BUTTON_PROP_GLOW = 0x35,           // value != 0
    BUTTON_PROP_SPIN = 0x36,           // value == 1
};

// Property ids of CCargoBarControl.
enum WinCargoBarProperty
{
    BAR_PROP_COLOUR = 0x3f,            // value = PackRGBA value
    BAR_PROP_FILL = 0x40,              // value = capacity, extra = used
    BAR_PROP_SEGMENTS = 0x41,          // value = last segment, extra = first segment
};

// Property ids of CScrollControl and CUIScroll.
enum WinScrollProperty
{
    SCROLL_PROP_SET_RANGE = 0x37,   // value = minimum, extra = maximum
    SCROLL_PROP_SET_VALUE = 0x38,
    SCROLL_PROP_GET_MAX = 0x39,     // only CScrollControl
    SCROLL_PROP_GET_MIN = 0x3a,     // only CScrollControl
    SCROLL_PROP_GET_VALUE = 0x3b,
    // Only CScrollControl. value = page size, extra = step of the buttons (0 = 1).
    SCROLL_PROP_SET_PAGE = 0x3c,
    SCROLL_PROP_GET_PAGE = 0x3d,    // only CScrollControl
};

// value and extra of WIN_PROP_RENDER_FLAGS: two flags in the 16-bit halves of each.
enum WinRenderFlagsArg
{
    RENDER_ARG_NO_MESH_RENDER = 0x1,       // value
    RENDER_ARG_NO_WIRE_RENDER = 0x10000,   // value
    RENDER_ARG_NO_Z_ENABLE = 0x1,          // extra
    RENDER_ARG_NO_COLORING = 0x10000,     // extra
};

// Property ids of several controls.
enum WinSharedProperty
{
    // value != 0 shows the control as selected.
    WIN_PROP_LIT = 0x0c,
    // WinRenderFlagsArg. CNNStaticControl uses all flags, CCargoBarControl only
    // RENDER_ARG_NO_WIRE_RENDER, which hides its border.
    WIN_PROP_RENDER_FLAGS = 0x19,
    // value = ColorRGBA8 const*; extra == 1 uses it in place of the normal colour.
    WIN_PROP_COLOUR = 0x33,
    // value != 0 draws a disabled control too.
    WIN_PROP_DRAW_INACTIVE = 0x34,
    // Closes a NeuroNet panel without a call of its close callback.
    WIN_PROP_CLOSE_FROM_OUTSIDE = 0x4e,
    WIN_PROP_BLINK = 0x51,         // value != 0
};

// Sent by a control to SetProperty of its parent. value is the control unless noted.
enum WinControlNotify
{
    WIN_NOTIFY_SHIP_VIEW_PICK = 0x15,   // CShipViewControl: value = engine instance
    // CShipViewControl: an item was dropped on the hardpoint; value = its name.
    WIN_NOTIFY_SHIP_VIEW_DROP = 0x16,
    WIN_NOTIFY_STATIC_CLICK = 0x1a,     // CNNStaticControl: left button
    WIN_NOTIFY_STATIC_DOUBLE_CLICK = 0x1b, // CNNStaticControl: left button
    WIN_NOTIFY_HOVER = 0x25,          // the mouse is over the control
    WIN_NOTIFY_CLICK = 0x26,
    // When the parent of a CWireButtonControl returns non-zero, no WIN_NOTIFY_CLICK follows.
    WIN_NOTIFY_DOUBLE_CLICK = 0x27,
    WIN_NOTIFY_PRESS = 0x28,          // left button on a button
    // A release that is not a click. CUIScroll sends it for every release.
    WIN_NOTIFY_RELEASE = 0x29,
    WIN_NOTIFY_CAPTURED_LEAVE = 0x2a,  // the mouse left the pressed button
    WIN_NOTIFY_CAPTURED_ENTER = 0x2b,  // the mouse came back to it
    WIN_NOTIFY_HIGHLIGHT = 0x2c,      // show the look under the mouse
    WIN_NOTIFY_UNHIGHLIGHT = 0x2d,    // end it
    // CNNToggleButtonControl: extra = the new state. The number is that of
    // BUTTON_TOGGLE_PROP_SET_STATE.
    WIN_NOTIFY_TOGGLED = 0x30,
    WIN_NOTIFY_SCROLL_VALUE = 0x3e,    // extra = the new value
    WIN_NOTIFY_EDIT_CHANGED = 0x45,    // CNNEditControl: value = the text, null when it is empty
    WIN_NOTIFY_TEXT_HOVER = 0x46,      // CNNTextControl
    // Asked before the tool tip of the control is shown. Non-zero suppresses it.
    WIN_NOTIFY_TOOL_TIP = 0x4f,
};

// Sets x and y from the size of the mesh.
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder);

// Switches of CreateStaticControl, named after their ini keys.
enum StaticControlFlags
{
    STATIC_FLAGS_NONE = 0x00,
    // Draws the mesh with the depth test.
    STATIC_FLAG_NO_Z_ENABLE = 0x01,
    // With NO_Z_ENABLE: draws the mesh without the depth test, and it writes to the depth buffer.
    STATIC_FLAG_Z_CLEAR = 0x02,
    STATIC_FLAG_NO_MESH_RENDER = 0x04,
    STATIC_FLAG_NO_WIRE_RENDER = 0x08,
    STATIC_FLAG_NO_COLORING = 0x10,        // draws the mesh white
    STATIC_FLAG_RENDER_TO_WINDOW = 0x20,   // draws within the box of the control
    STATIC_FLAG_NO_CLEAR_RENDER = 0x40,    // not used
    STATIC_FLAG_ENABLE_ROTATION = 0x80,    // turns the mesh at rotationSpeed
};

// Switches of the button functions, named after their ini keys.
enum ButtonControlFlags
{
    BUTTON_FLAGS_NONE = 0x00,
    // Only the glow is drawn.
    BUTTON_FLAG_NO_MESH_RENDER = 0x01,
    // The mesh takes the colour of action buttons when the button is selected.
    BUTTON_FLAG_ACTION = 0x02,
    BUTTON_FLAG_NO_COLOR_CHANGE = 0x04,    // draws the mesh white
    BUTTON_FLAG_NO_Z_ENABLE = 0x08,        // not used
};

// Switches of the functions for wire controls.
enum WireControlFlags
{
    WIRE_FLAGS_NONE = 0x00,
    WIRE_FLAG_ALWAYS_WHITE = 0x01,         // draws the box white in all states
    WIRE_FLAG_NO_Z_ENABLE = 0x02,          // not used
};

constexpr StaticControlFlags operator|(StaticControlFlags a, StaticControlFlags b)
{
    return (StaticControlFlags)((unsigned)a | (unsigned)b);
}
constexpr ButtonControlFlags operator|(ButtonControlFlags a, ButtonControlFlags b)
{
    return (ButtonControlFlags)((unsigned)a | (unsigned)b);
}
constexpr WireControlFlags operator|(WireControlFlags a, WireControlFlags b)
{
    return (WireControlFlags)((unsigned)a | (unsigned)b);
}

// The point of the text that is at the position.
enum TextAnchor
{
    TEXT_ANCHOR_CENTER = 0,
    TEXT_ANCHOR_TOP_LEFT = 1,
};

enum WinOrientation
{
    WIN_VERTICAL = 0,
    WIN_HORIZONTAL = 1,
};

// Whether a scroll bar appears when the text is higher than the window.
constexpr bool RICH_TEXT_AUTO_SCROLLBAR = true;
constexpr bool RICH_TEXT_NO_AUTO_SCROLLBAR = false;

// Values for arguments that are not used.
constexpr unsigned NO_TEXT = 0;            // string id
constexpr int NO_TOOL_TIP = 0;             // string id
constexpr int NO_COMMAND = 0;              // a click tells the parent
constexpr int WIRE_EDGE_DEFAULT = 0;       // all four edges

class CWinControl : public CWin3D  // retail: WinControl
{
public:
    CWinControl();
    ~CWinControl() override;

    // CWin3D
    CWinControl* AsWinControl() override;
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    void Destroy() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;

    // Reads [BaseFrame] of the file, then creates a child for each further section, with the class
    // of its class_name.
    virtual void LoadINI(char const* path);
    // Only CNavBar writes something.
    virtual void SaveINI(FILE* file);
    virtual void SetOffset(float x, float y, float z);
    virtual void CaptureMouse();
    virtual void ReleaseMouse();
    virtual void ShowToolTip();
    virtual void RefreshAttachment();
    virtual bool GetHardpointTransform(char const* name, Transform* outXform);
    virtual CWinControl* FindChild(char const* name);
    // materialPath can be null.
    virtual void SetMesh(char const* path, char const* materialPath);
    // Called at the end of every Draw.
    virtual void PostDraw();
    virtual void GetAttachOrientation(Matrix* outOrientation);
    virtual void GetAttachPosition(Vector* outPosition);
    // Sets or gets a property, or receives the notification of a child. msg decides what value and
    // extra are.
    virtual intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra);

    // Typed access to the properties. A control without the property ignores the call.
    void SetVisible(bool visible) { SetProperty(WIN_PROP_HIDE, visible ? 0 : 1, 0); }
    void Show() { SetVisible(true); }
    void Hide() { SetVisible(false); }
    void SetEnabled(bool enabled) { SetProperty(WIN_PROP_DISABLE, enabled ? 0 : 1, 0); }
    void Enable() { SetEnabled(true); }
    void Disable() { SetEnabled(false); }
    void SetToolTipIDs(int ids) { SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0); }
    // Does not move the children, unlike SetOffset.
    void SetOwnOffset(Vector const& offset)
    {
        SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    }

    // Buttons, wire boxes and texts. The colour is used while on is set.
    void SetLit(bool lit) { SetProperty(WIN_PROP_LIT, lit, 0); }
    void SetBlink(bool blink) { SetProperty(WIN_PROP_BLINK, blink, 0); }
    void SetColourOverride(ColorRGBA8 const& colour, bool on)
    {
        SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), on);
    }

    // Buttons and wire boxes. Highlighted is the look under the mouse.
    void SetHighlighted(bool highlighted)
    {
        SetProperty(highlighted ? WIN_NOTIFY_HIGHLIGHT : WIN_NOTIFY_UNHIGHLIGHT, 0, 0);
    }
    void SetDrawInactive(bool draw) { SetProperty(WIN_PROP_DRAW_INACTIVE, draw, 0); }

    // Buttons.
    void SetGlow(bool glow) { SetProperty(BUTTON_PROP_GLOW, glow, 0); }
    void SetSpin(bool spin) { SetProperty(BUTTON_PROP_SPIN, spin, 0); }

    // Toggle buttons. The second state shows the second mesh.
    void SetSecondState(bool second) { SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, second ? 0 : 1, 0); }
    bool IsInSecondState()
    {
        bool second = false;
        SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&second), 0);
        return second;
    }

    // Texts and edit controls.
    void SetText(wchar_t const* text)
    {
        SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
    }
    void SetTextIDs(unsigned ids) { SetProperty(TEXT_PROP_SET_IDS, ids, 0); }
    void SetClickable(bool clickable) { SetProperty(TEXT_PROP_CLICKABLE, clickable, 0); }

    // Edit controls. A maxLength of 0 keeps the old limit.
    void AllowEditing(int maxLength) { SetProperty(EDIT_PROP_EDITABLE, 1, (uintptr_t)maxLength); }
    void StopEditing() { SetProperty(EDIT_PROP_EDITABLE, 0, 0); }
    void SetDigitsOnly(bool digitsOnly) { SetProperty(EDIT_PROP_DIGITS_ONLY, digitsOnly, 0); }

    // Scroll bars.
    void SetScrollRange(int minimum, int maximum)
    {
        SetProperty(SCROLL_PROP_SET_RANGE, (uintptr_t)minimum, (uintptr_t)maximum);
    }
    void SetScrollValue(int value) { SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)value, 0); }

    // Static controls use NO_MESH_RENDER, NO_WIRE_RENDER, NO_Z_ENABLE and NO_COLORING, cargo bars
    // only NO_WIRE_RENDER, which hides their border.
    void SetRenderFlags(StaticControlFlags flags)
    {
        SetProperty(WIN_PROP_RENDER_FLAGS,
                    ((flags & STATIC_FLAG_NO_MESH_RENDER) != 0 ? RENDER_ARG_NO_MESH_RENDER : 0) |
                        ((flags & STATIC_FLAG_NO_WIRE_RENDER) != 0 ? RENDER_ARG_NO_WIRE_RENDER : 0),
                    ((flags & STATIC_FLAG_NO_Z_ENABLE) != 0 ? RENDER_ARG_NO_Z_ENABLE : 0) |
                        ((flags & STATIC_FLAG_NO_COLORING) != 0 ? RENDER_ARG_NO_COLORING : 0));
    }
    // Static controls.
    void SetMeshColours(ColorRGBA8 const& mesh, ColorRGBA8 const& wire)
    {
        SetProperty(STATIC_PROP_COLOURS, reinterpret_cast<uintptr_t>(&mesh),
                    reinterpret_cast<uintptr_t>(&wire));
    }
    // Static controls. Deletes the mesh.
    void ClearMesh() { SetProperty(STATIC_PROP_SET_INSTANCE, (uintptr_t)INVALID_INSTANCE_INDEX, 0); }

    // Cargo bars.
    void SetBarFill(int capacity, int used)
    {
        SetProperty(BAR_PROP_FILL, (uintptr_t)capacity, (uintptr_t)used);
    }
    void SetBarColour(ColorRGBA8 const& colour) { SetProperty(BAR_PROP_COLOUR, PackRGBA(colour), 0); }

    // The NeuroNet panels.
    void CloseFromOutside() { SetProperty(WIN_PROP_CLOSE_FROM_OUTSIDE, 0, 0); }

    // Moves the control and its children.
    void PlaceAtOffset(Vector const& offset);

    virtual void AddAttachOffset(Vector const* delta);
    virtual bool NameEquals(char const* otherName);

    // Draws the mesh in the colour of the HUD, when the option DRAW_STATIC_CONTROLS is on.
    void DrawStaticMesh();

    // The children too, but not theirs.
    void SetHiddenWithChildren(bool hide);

    // Functions that create a child of a class and set it up. They return null when the class
    // factory fails.
    CNNButtonControl* CreateButtonControl(char const* name, char const* meshPath, char const* mesh2,
                                         char const* soundName, char const* keyCommandName,
                                         Vector const* position, char const* hardpoint,
                                         Vector const* halfExtents, bool noMeshRender,
                                         bool actionButton, bool noColorChange,
                                         bool noZEnable, int toolTipIDs, int toolTip2IDs,
                                         int commandID);
    CNNButtonControl* CreateButtonControl(
        ButtonControlFlags flags, char const* name, char const* meshPath, char const* mesh2,
        char const* soundName, char const* keyCommandName, Vector const* position,
        char const* hardpoint, Vector const* halfExtents, int toolTipIDs, int toolTip2IDs,
        int commandID)
    {
        return CreateButtonControl(name, meshPath, mesh2, soundName, keyCommandName, position,
                                   hardpoint, halfExtents,
                                   (flags & BUTTON_FLAG_NO_MESH_RENDER) != 0,
                                   (flags & BUTTON_FLAG_ACTION) != 0,
                                   (flags & BUTTON_FLAG_NO_COLOR_CHANGE) != 0,
                                   (flags & BUTTON_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, toolTip2IDs,
                                   commandID);
    }
    CWireButtonControl* CreateWireButtonControl(char const* name, char const* soundName,
                                               Vector const* position, Vector const* halfExtents,
                                               bool alwaysWhite, bool noZEnable,
                                               int toolTipIDs, int commandID, int edgeMask);
    CWireButtonControl* CreateWireButtonControl(
        WireControlFlags flags, char const* name, char const* soundName, Vector const* position,
        Vector const* halfExtents, int toolTipIDs, int commandID, int edgeMask)
    {
        return CreateWireButtonControl(name, soundName, position, halfExtents,
                                       (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                                       (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs, commandID,
                                       edgeMask);
    }
    CWireStaticControl* CreateWireStaticControl(char const* name, Vector const* position,
                                               Vector const* halfExtents, bool alwaysWhite,
                                               bool noZEnable, int toolTipIDs, int edgeMask);
    CWireStaticControl* CreateWireStaticControl(
        WireControlFlags flags, char const* name, Vector const* position, Vector const* halfExtents,
        int toolTipIDs, int edgeMask)
    {
        return CreateWireStaticControl(name, position, halfExtents,
                                       (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                                       (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs,
                                       edgeMask);
    }
    CUIScroll* CreateUIScroll(char const* name, Vector const* position, float width, float height,
                             int minimum, int maximum, int page, bool horizontal);
    CUIScroll* CreateUICycle(char const* name, Vector const* position, float width, float height,
                            int minimum, int maximum, int page, bool horizontal);
    CRichTextWin* CreateRichTextWin(char const* name, float width, float height,
                                   Vector const* attachOffset, bool autoScrollbar);
    CRichTextEditWin* CreateUITextEdit(char const* name, Vector const* attachOffset, float width,
                                      float height, wchar_t* caption);
    CRichTextWireButtonControl* CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                               Vector const* position, Vector const* halfExtents,
                                                               bool alwaysWhite, bool noZEnable,
                                                               int toolTipIDs, unsigned captionIDs,
                                                               int commandID, int edgeMask);
    CRichTextWireButtonControl* CreateRichTextWireButtonControl(
        WireControlFlags flags, char const* name, char const* soundName, Vector const* position,
        Vector const* halfExtents, int toolTipIDs, unsigned captionIDs, int commandID, int edgeMask)
    {
        return CreateRichTextWireButtonControl(name, soundName, position, halfExtents,
                                               (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                                               (flags & WIRE_FLAG_NO_Z_ENABLE) != 0,
                                               toolTipIDs, captionIDs, commandID, edgeMask);
    }
    CNNStaticControl* CreateStaticControl(char const* name, char const* meshPath, Vector const* position,
                                         char const* hardpoint, Vector const* halfExtents,
                                         bool noZEnable, bool zClear,
                                         bool noMeshRender, bool noWireRender,
                                         bool noColoring, bool renderToWindow,
                                         bool noClearRender, int forceRadius,
                                         int rotationSpeed, bool enableRotation,
                                         Vector const* startYpr);
    // forceRadius 0 keeps the size of the mesh. rotationSpeed is in radians per second.
    CNNStaticControl* CreateStaticControl(
        StaticControlFlags flags, char const* name, char const* meshPath, Vector const* position,
        char const* hardpoint, Vector const* halfExtents, Vector const* startYpr,
        int forceRadius = 0, int rotationSpeed = 0)
    {
        return CreateStaticControl(name, meshPath, position, hardpoint, halfExtents,
                                   (flags & STATIC_FLAG_NO_Z_ENABLE) != 0,
                                   (flags & STATIC_FLAG_Z_CLEAR) != 0,
                                   (flags & STATIC_FLAG_NO_MESH_RENDER) != 0,
                                   (flags & STATIC_FLAG_NO_WIRE_RENDER) != 0,
                                   (flags & STATIC_FLAG_NO_COLORING) != 0,
                                   (flags & STATIC_FLAG_RENDER_TO_WINDOW) != 0,
                                   (flags & STATIC_FLAG_NO_CLEAR_RENDER) != 0, forceRadius,
                                   rotationSpeed, (flags & STATIC_FLAG_ENABLE_ROTATION) != 0,
                                   startYpr);
    }
    // fontScale is not used. With topLeftAnchor, position is the upper left corner of the text,
    // otherwise its middle.
    CNNTextControl* CreateTextControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs, bool topLeftAnchor);
    CCargoBarControl* CreateCargoBarControl(char const* name, char const* meshPath,
                                           Vector const* newOffset, char const* hardpoint,
                                           Vector const* newHalfExtents, bool horizontal,
                                           int toolTip2IDs, ColorRGBA8 const& color,
                                           ColorRGBA8 const& highlightColor);
    CShipViewControl* CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                           Vector const* newOffset, Vector const* ypr,
                                           Vector const* newViewSize, char const* hardpoint,
                                           bool showRect, bool showWire,
                                           ColorRGBA8 const& rectColor,
                                           ColorRGBA8 const& wireColor);
    // position is the middle of the text.
    CNNEditControl* CreateEditControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs);
    // altMeshPath is the mesh of the second state.
    CNNToggleButtonControl* CreateToggleButtonControl(char const* name, char const* meshPath,
                                                     char const* altMeshPath, char const* soundName,
                                                     char const* keyCommandName, Vector const* position,
                                                     char const* hardpoint, Vector const* halfExtents,
                                                     bool noMeshRender, bool actionButton,
                                                     bool noColorChange, bool noZEnable,
                                                     int toolTipIDs, int toolTip2IDs);
    CNNToggleButtonControl* CreateToggleButtonControl(
        ButtonControlFlags flags, char const* name, char const* meshPath, char const* altMeshPath,
        char const* soundName, char const* keyCommandName, Vector const* position,
        char const* hardpoint, Vector const* halfExtents, int toolTipIDs, int toolTip2IDs)
    {
        return CreateToggleButtonControl(name, meshPath, altMeshPath, soundName, keyCommandName,
                                         position, hardpoint, halfExtents,
                                         (flags & BUTTON_FLAG_NO_MESH_RENDER) != 0,
                                         (flags & BUTTON_FLAG_ACTION) != 0,
                                         (flags & BUTTON_FLAG_NO_COLOR_CHANGE) != 0,
                                         (flags & BUTTON_FLAG_NO_Z_ENABLE) != 0, toolTipIDs,
                                         toolTip2IDs);
    }
    CScrollControl* CreateScrollControl(
        char const* name, char const* backMesh, Vector const* backOffset, char const* backHP,
        Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
        Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
        bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
        char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
        char const* thumbMesh, Vector const* thumbOffset0, Vector const* thumbOffset1,
        char const* thumbHP0, char const* thumbHP1, Vector const* thumbMouse,
        bool thumbNoMeshRender, int minRange, int maxRange, int pageSize,
        bool sliderBehavior, bool noZEnableArg);

    // The position plus Offset: there the control is drawn and hit.
    Vector OffsetPosition() const { return Placement.translation + Offset; }
    CClientMeshHolder const& GetMeshHolder() const { return m_MeshHolder; }
    CClientMeshHolder& GetMeshHolder() { return m_MeshHolder; }
    void RestoreHomeOffset() { Offset = m_HomeOffset; }
    void HalfExtentsFromMesh() { WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder); }
    Vector const& GetHitOffset() const { return m_HitOffset; }
    int GetToolTipIDs() const { return m_ToolTipIDs; }
    // Does not load the mesh.
    void SetMeshPath(char const* path) { strcpy(m_MeshPath, path); }
    char const* GetMeshPath() const { return m_MeshPath; }
    bool IsCaptured() const { return m_Captured; }
    Vector const& GetHomeOffset() const { return m_HomeOffset; }
    void SetHomeOffset(Vector const& value) { m_HomeOffset = value; }
    int GetUserData() const { return m_UserData; }
    void SetUserData(int value) { m_UserData = value; }
    void* GetOwnerData() const { return m_OwnerData; }
    void SetOwnerData(void* value) { m_OwnerData = value; }
    // Also valid when the control is not attached.
    Vector const& GetStoredAttachPosition() const { return m_AttachXform.translation; }

protected:
    // className is UIScroll or UICycle.
    CUIScroll* CreateScrollOfClass(char const* className, char const* name, Vector const* position,
                                  float width, float height, int minimum, int maximum, int page,
                                  bool horizontal);
    // Calls SetProperty of the parent with this control and value. Returns 0 without a parent.
    intptr_t TellParent(int notification, uintptr_t value = 0);
    // Takes m_AttachXform from the hardpoint of the parent's mesh, or the identity without a parent
    // control. Returns whether the mesh has the hardpoint.
    bool AttachToHardpoint(char const* name);
    // Whether a control other than the parent holds the mouse.
    bool IsMouseHeldElsewhere() const;

    CClientMeshHolder m_MeshHolder;
public:
    Vector Offset;
    Vector HalfExtents;
protected:
    Vector m_HitOffset;
    int m_ToolTipIDs;
    char m_MeshPath[0x100];
    char m_HardpointName[0x100];
    bool m_Captured;
    bool m_NoZEnable;
    bool m_IdentityHitOrientation;
    // Offset at rest, set by the owner: HUD panels slide the control away and back. Not set by the
    // constructor.
    Vector m_HomeOffset;

    int m_UserData;                   // for the owner
    void* m_OwnerData;                 // for the owner
    // Of the hardpoint of the parent's mesh that the control is attached to.
    Transform m_AttachXform;
    bool m_Attached;

private:
    CWinControl(CWinControl const&) = delete;
    CWinControl& operator=(CWinControl const&) = delete;
};

