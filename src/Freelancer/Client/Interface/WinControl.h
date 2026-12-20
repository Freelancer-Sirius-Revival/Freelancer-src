// CWinControl: the mesh-backed CWin3D every NeuroNet control, CUIScroll, CBaseRichTextWin /
// CRichTextWin and most HUD panels derive from.
//
// Retail: freelancer.exe, class WinControl.

#pragma once

#include "Common/Graphics/MeshHolder.h"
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

// The property ids CWinControl's own SetProperty handles. Subclasses add their own ids above 11
// and pass these down.
enum WinControlProperty
{
    WIN_PROP_HIDE = 1,            // param2 == 1 clears Flags bits 0..1, anything else sets them
    WIN_PROP_DISABLE = 2,         // Flags bit 0 = (param2 == 0)
    WIN_PROP_TOOL_TIP = 3,         // m_ToolTipIDs = param2
    WIN_PROP_MESH = 4,            // SetMesh(param2, param3)
    WIN_PROP_POSITION = 5,        // SetPosition(param2)
    WIN_PROP_OFFSET = 6,          // Offset = *param2, the instance re-placed
    WIN_PROP_GET_OFFSET = 7,       // *param2 = Offset
    WIN_PROP_ORIENTATION = 8,     // the instance's rotation from param2 (9 floats)
    WIN_PROP_FLAG2D2 = 9,         // param2 != 0: the original keeps it in a byte nothing reads
    WIN_PROP_GET_INSTANCE = 10,    // returns the mesh instance
    WIN_PROP_GET_MESH_PATH = 11,    // strncpy(param2, m_MeshPath, param3)
};

// The text property ids only CNNTextControl's SetProperty (NNTextControl.cpp) and
// CNNEditControl's handle; every other control passes them to CWinControl, which ignores them.
enum WinTextProperty
{
    TEXT_PROP_SET_TEXT = 0x1d,      // param2 = the wide text
    TEXT_PROP_SET_IDS = 0x1e,       // param2 = an IDS string id
    TEXT_PROP_GET_TEXT = 0x1f,      // returns the text pointer
    TEXT_PROP_GET_LENGTH = 0x20,    // returns wcslen of the text (0 without one)
    TEXT_PROP_GET_LINE_COUNT = 0x21,
    // param2, param3: the original keeps them in two members nothing reads.
    TEXT_PROP_UNKNOWN_22 = 0x22,
    TEXT_PROP_TRIM = 0x23,         // param2, param3 = the left and right trim, as float bits
    TEXT_PROP_CLICKABLE = 0x24,    // param2 != 0
    TEXT_PROP_TYPEWRITER = 0x50,   // param2 == 1: on, param3 milliseconds per character; else off
};

// CNNEditControl's own ids; both answer 1.
enum WinEditProperty
{
    // param2 != 0: editable, a non-zero param3 is the new maximum length; param2 == 0: read-only,
    // the cursor removed.
    EDIT_PROP_EDITABLE = 0x43,
    EDIT_PROP_DIGITS_ONLY = 0x44,   // param2 bit 0
};

// CNNStaticControl's own ids.
enum WinStaticProperty
{
    STATIC_PROP_SET_ROLL = 0x0d,        // param2 = the float's bits; also the start roll
    STATIC_PROP_GET_ROLL = 0x0e,
    STATIC_PROP_SET_PITCH = 0x0f,
    STATIC_PROP_GET_PITCH = 0x10,
    STATIC_PROP_SET_YAW = 0x11,
    STATIC_PROP_GET_YAW = 0x12,
    STATIC_PROP_SET_INSTANCE = 0x17,    // param2 = a new engine instance; the angles reset
    STATIC_PROP_COLOURS = 0x18,        // param2 -> the mesh colour, param3 -> the wire colour
    STATIC_PROP_ENABLE_ROTATION = 0x1c, // param2 == 1; anything else also resets the orientation
    STATIC_PROP_FORCE_RADIUS = 0x4d,    // param2, converted as unsigned
};

// The button ids: CNNButtonControl, CWireButtonControl and CNNToggleButtonControl.
enum WinButtonProperty
{
    BUTTON_PROP_GET_COMMAND = 0x2e,     // *param2 = the button's command id
    BUTTON_TOGGLE_PROP_GET_STATE = 0x2f,       // *param2 = the toggle state
    BUTTON_TOGGLE_PROP_SET_STATE = 0x30,       // state = (param2 == 0) ? 1 : 0
    // param2, param3 = the sound names of the two states (null keeps).
    BUTTON_TOGGLE_PROP_SOUNDS = 0x31,
    BUTTON_PROP_NO_MESH_RENDER = 0x32,   // param2 != 0 sets, 0 clears BUTTON_NO_MESH_RENDER
    BUTTON_PROP_GLOW = 0x35,           // param2 != 0
    BUTTON_PROP_SPIN = 0x36,           // param2 == 1
};

// CCargoBarControl's own ids.
enum WinCargoBarProperty
{
    BAR_PROP_COLOUR = 0x3f,            // param2 = the colour itself, PackRGBA's value
    BAR_PROP_FILL = 0x40,              // param2 = capacity, param3 = used
    BAR_PROP_SEGMENTS = 0x41,          // param2 = tail segment, param3 = head segment
};

// CShipViewControl's own id.
enum WinShipViewProperty
{
    SHIP_VIEW_PROP_MODE = 0x4c,         // param2 = the view mode
};

// The scroll bar property ids (CScrollControl and CUIScroll, the only handlers).
enum WinScrollProperty
{
    SCROLL_PROP_SET_RANGE = 0x37,   // param2 = minimum, param3 = maximum
    SCROLL_PROP_SET_VALUE = 0x38,   // param2
    SCROLL_PROP_GET_MAX = 0x39,     // CScrollControl only
    SCROLL_PROP_GET_MIN = 0x3a,     // CScrollControl only
    SCROLL_PROP_GET_VALUE = 0x3b,
    // param2 = page size, param3 = button step (0 = 1); CScrollControl only.
    SCROLL_PROP_SET_PAGE = 0x3c,
    SCROLL_PROP_GET_PAGE = 0x3d,    // CScrollControl only
};

// The words of the param2 / param3 arguments of WIN_PROP_RENDER_FLAGS: a flag is set by any
// non-zero value in its 16-bit word.
enum WinRenderFlagsArg
{
    RENDER_ARG_NO_MESH_RENDER = 0x1,       // param2, low word
    RENDER_ARG_NO_WIRE_RENDER = 0x10000,   // param2, high word
    RENDER_ARG_NO_Z_ENABLE = 0x1,          // param3, low word
    RENDER_ARG_NO_COLORING = 0x10000,     // param3, high word
};

// Property ids CNNTextControl, CNNButtonControl and CWireStaticControl handle alike.
enum WinSharedProperty
{
    // param2 != 0 shows the control in its lit (selected) state: CNNStaticControl's lit flag,
    // CNNButtonControl m_ButtonBits 0x40, CWireStaticControl WIRE_LIT, CNNTextControl
    // m_Highlighted.
    WIN_PROP_LIT = 0x0c,
    // Two flags per word, low word first: param2 = (no_mesh_render, no_wire_render), param3 =
    // (no_z_enable, no_coloring). CNNStaticControl takes all four; CCargoBarControl draws its
    // border unless param2's high word is set; CShipViewControl keeps param2's low word as
    // m_ViewFlags 8.
    WIN_PROP_RENDER_FLAGS = 0x19,
    // param2 -> the colour dword; param3 == 1 turns the colour override on.
    WIN_PROP_COLOUR = 0x33,
    // param2 != 0: CNNButtonControl m_ButtonOptionBits 0x10, CWireStaticControl WIRE_DRAW_INACTIVE.
    WIN_PROP_DRAW_INACTIVE = 0x34,
    // The NeuroNet panels (CNNNews, CNNRepair, CNNMissionVendor, CNNShipTrader): closed from
    // outside (CNavBar), so without their close callback.
    WIN_PROP_CLOSE_FROM_OUTSIDE = 0x4e,
    WIN_PROP_BLINK = 0x51,         // param2 != 0 blinks
    // The NeuroNet dialogs (CNNConfirm, CNNError, CNNExit, CNNLoadSave, CNNPause, CNNPrompt,
    // CNNNews, CNNRepair, ...): SetOffset(*param2) and SetPosition at their current position.
    WIN_PROP_PLACE_AT_OFFSET = 0x42,
};

// The ids a control sends to its parent's SetProperty about itself (param2 = the sending control).
enum WinControlNotify
{
    WIN_NOTIFY_SHIP_VIEW_PICK = 0x15,   // CShipViewControl: param2 = the engine instance picked
    // CShipViewControl: an item dropped on hardpoint param2 (its name).
    WIN_NOTIFY_SHIP_VIEW_DROP = 0x16,
    WIN_NOTIFY_STATIC_CLICK = 0x1a,     // CNNStaticControl: a left-button event other than a double click
    WIN_NOTIFY_STATIC_DOUBLE_CLICK = 0x1b, // CNNStaticControl: a left double click
    WIN_NOTIFY_HOVER = 0x25,          // CWinControl::HitTest / CUIScroll: a hit
    WIN_NOTIFY_CLICK = 0x26,          // a button's Activate, CNNTextControl's release on it
    // A double click (CWireButtonControl: a non-zero answer suppresses the WIN_NOTIFY_CLICK that
    // follows).
    WIN_NOTIFY_DOUBLE_CLICK = 0x27,
    WIN_NOTIFY_PRESS = 0x28,          // a left press on a button
    // A release that is no click (CNNButtonControl: off the button; CUIScroll: every release).
    WIN_NOTIFY_RELEASE = 0x29,
    WIN_NOTIFY_CAPTURED_LEAVE = 0x2a,  // a pressed button: the cursor moved off it
    WIN_NOTIFY_CAPTURED_ENTER = 0x2b,  // a pressed button: the cursor came back
    WIN_NOTIFY_HIGHLIGHT = 0x2c,      // MouseEnter, a press, the captured cursor back on
    WIN_NOTIFY_UNHIGHLIGHT = 0x2d,    // MouseLeave, the captured cursor off
    // CNNToggleButtonControl: param3 = its new state (the number is also the toggle's own
    // BUTTON_TOGGLE_PROP_SET_STATE).
    WIN_NOTIFY_TOGGLED = 0x30,
    WIN_NOTIFY_SCROLL_VALUE = 0x3e,    // CScrollControl / CUIScroll: param3 = the new value
    WIN_NOTIFY_EDIT_CHANGED = 0x45,    // CNNEditControl: param2 = the text (null when emptied)
    WIN_NOTIFY_TEXT_HOVER = 0x46,      // CNNTextControl's hit: handled like WIN_NOTIFY_HOVER
    // HitTest asks before the child's tooltip; non-zero suppresses it.
    WIN_NOTIFY_TOOL_TIP = 0x4f,
};

// Two pure virtuals; CWinControl and its subclasses fill them with no-ops, and nothing
// registers the interface, so their names are not known.
struct IDataViewOwner
{
    virtual void DataViewSlot0(unsigned param1, unsigned param2) = 0;
    virtual void DataViewSlot1(unsigned param1) = 0;
};

// The mesh's box (WinControlChildren.cpp); on success halfExtents = {box[0], box[2], 0}.
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder);

// The bits of CWinControl::m_PositionFlags.
enum WinPositionFlag
{
    WIN_POSITION_ADD_OFFSET = 0x1,   // the instance is placed at position + Offset (the ctor sets it)
};

// The switches of CreateStaticControl's short form, in the order of CNNStaticControl::Init's
// unsigned char arguments; each is the ini key of the same name.
enum StaticControlFlags
{
    STATIC_FLAGS_NONE = 0x00,
    // "no_z_enable": the mesh pass with the depth test on, the wire pass tinted.
    STATIC_FLAG_NO_Z_ENABLE = 0x01,
    // "zclear": with STATIC_FLAG_NO_Z_ENABLE the mesh is drawn with z-func always and z-write on.
    STATIC_FLAG_Z_CLEAR = 0x02,
    STATIC_FLAG_NO_MESH_RENDER = 0x04,     // "no_mesh_render": no mesh pass
    STATIC_FLAG_NO_WIRE_RENDER = 0x08,     // "no_wire_render": no wire pass
    STATIC_FLAG_NO_COLORING = 0x10,        // "no_coloring": the mesh drawn white
    STATIC_FLAG_RENDER_TO_WINDOW = 0x20,   // "render_to_window": drawn in a viewport of its box
    STATIC_FLAG_NO_CLEAR_RENDER = 0x40,    // "no_clear_render": stored; nothing reads it
    STATIC_FLAG_ENABLE_ROTATION = 0x80,    // "enable_rotation": the yaw turns at rotationSpeed
};

// The switches of the short forms of CreateButtonControl and CreateToggleButtonControl, in the
// order of CNNButtonControl::Init's unsigned char arguments; each is the ini key of the same name.
enum ButtonControlFlags
{
    BUTTON_FLAGS_NONE = 0x00,
    // "no_mesh_render": no body pass; the glow pass is drawn.
    BUTTON_FLAG_NO_MESH_RENDER = 0x01,
    // "action_button": selected, the body takes the action button colour.
    BUTTON_FLAG_ACTION = 0x02,
    BUTTON_FLAG_NO_COLOR_CHANGE = 0x04,    // "no_color_change": the body drawn white
    BUTTON_FLAG_NO_Z_ENABLE = 0x08,        // "no_z_enable": stored; only static controls read it
};

// The switches of the short forms of the wire factories, in the order of
// CWireStaticControl::Init's unsigned char arguments.
enum WireControlFlags
{
    WIRE_FLAGS_NONE = 0x00,
    WIRE_FLAG_ALWAYS_WHITE = 0x01,         // the box drawn white in every state
    WIRE_FLAG_NO_Z_ENABLE = 0x02,          // stored; only static controls read it
};

// Flags of one enumeration combine into a value of that enumeration.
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

// CreateTextControl's last argument: the point of the text rectangle that position gives.
enum TextAnchor
{
    TEXT_ANCHOR_CENTER = 0,
    TEXT_ANCHOR_TOP_LEFT = 1,
};

// The horizontal switch of CreateUIScroll, CreateUICycle and CreateCargoBarControl.
enum WinOrientation
{
    WIN_VERTICAL = 0,
    WIN_HORIZONTAL = 1,
};

// CreateRichTextWin's last argument: with auto, a vertical scroll bar exists exactly while the
// text is taller than the window.
constexpr bool RICH_TEXT_AUTO_SCROLLBAR = true;
constexpr bool RICH_TEXT_NO_AUTO_SCROLLBAR = false;

// The id arguments of the factories that take none.
constexpr unsigned NO_TEXT = 0;            // a string id: no text (an empty text, no caption)
constexpr int NO_TOOL_TIP = 0;             // a tool-tip string id: no tool tip
constexpr int NO_COMMAND = 0;              // a button command: a click tells the parent instead
constexpr int WIRE_EDGE_DEFAULT = 0;       // a wire edge mask: Init draws all four edges

class CWinControl : public CWin3D, public IDataViewOwner  // retail: WinControl
{
public:
    CWinControl();
    ~CWinControl() override;

    // --- CWin3D overrides ---
    // Returns this
    CWinControl* AsWinControl() override;
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    void Destroy() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // WIN_MSG_SHOW / WIN_MSG_HIDE
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;

    // --- IDataViewOwner ---
    // No-op
    void DataViewSlot0(unsigned param1, unsigned param2) override;
    // No-op
    void DataViewSlot1(unsigned param1) override;

    // --- CWinControl's own virtuals ---
    // Read the [BaseFrame] ini at path, then build every other section's class_name through
    // the factory with this as the parent.
    virtual void LoadINI(char const* path);
    // No-ops. SaveINI's argument is a FILE*: the one override seen, CNavBar's, fprintf's its
    // [NavBar] section into it (the counterpart of LoadINI). Slot30 is a no-op in every
    // CWinControl, and its purpose is not known.
    virtual void SaveINI(FILE* file);
    virtual void Slot30(unsigned param1);
    virtual void SetOffset(float x, float y, float z);
    virtual void CaptureMouse();
    virtual void ReleaseMouse();
    // Feed the tooltip with this control's tooltip id.
    virtual void ShowToolTip();
    virtual void RefreshAttachment();
    virtual bool GetHardpointTransform(char const* name, Transform* outXform);
    virtual CWinControl* FindChild(char const* name);
    // materialPath goes on to the mesh holder's load.
    virtual void SetMesh(char const* path, char const* materialPath);
    // No-op in every CWinControl; every Draw ends by calling it.
    virtual void PostDraw();
    virtual void GetAttachOrientation(Matrix* outOrientation);
    virtual void GetAttachPosition(Vector* outPosition);
    // Property switch 1..11 (see WinControl.cpp). param2 and param3 are an int, a flag or a pointer
    // depending on msg.
    virtual intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3);

    // WIN_PROP_HIDE / WIN_PROP_DISABLE with param2 = 1 or 0 and param3 = 0, through SetProperty;
    // the result is not used. A caller that passes a variable for param2 keeps SetProperty:
    // CWinControl's own case shows the control for any param2 other than 1, not only for 0.
    void Hide() { SetProperty(WIN_PROP_HIDE, 1, 0); }
    void Show() { SetProperty(WIN_PROP_HIDE, 0, 0); }
    void Disable() { SetProperty(WIN_PROP_DISABLE, 1, 0); }
    void Enable() { SetProperty(WIN_PROP_DISABLE, 0, 0); }

    virtual void AddAttachOffset(Vector const* delta);
    virtual bool NameEquals(char const* otherName);

    // With "DRAW STATIC CONTROLS" on and an instance bound, submit the mesh instance with depth
    // test off, tinted by the HUD chrome colour. The head of Draw; CBaseRichTextWin::Draw and
    // two HUD draws call it directly.
    void DrawStaticMesh();

    // Every child that answers AsWinControl gets SetProperty(WIN_PROP_HIDE, hide, 0); then this
    // control's own Flags: hide clears bits 0..1, otherwise sets them.
    void SetHiddenWithChildren(bool hide);

    // --- Child construction (WinControlChildren.cpp) ---
    // Each asks the factory for name with its class name and this as the parent, then -- when
    // the factory returned an object -- calls that control's Init with the remaining arguments
    // in order. The return value is the factory's result (null when the factory failed).
    // A factory with several unsigned char switches has a short form that takes them first, as
    // one value of its flags enum, and passes each on as 1 or 0 in the long form's order:
    // CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER, ...).
    //
    // "ButtonControl" + CNNButtonControl::Init.
    CNNButtonControl* CreateButtonControl(char const* name, char const* meshPath, char const* mesh2,
                                         char const* soundName, char const* keyCommandName,
                                         Vector const* position, char const* hardpoint,
                                         Vector const* halfExtents, unsigned char noMeshRender,
                                         unsigned char actionButton, unsigned char noColorChange,
                                         unsigned char noZEnable, int toolTipIDs, int toolTip2IDs,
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
    // "WireButtonControl" + CWireButtonControl::Init.
    CWireButtonControl* CreateWireButtonControl(char const* name, char const* soundName,
                                               Vector const* position, Vector const* halfExtents,
                                               unsigned char alwaysWhite, unsigned char noZEnable,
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
    // "WireStaticControl" + CWireStaticControl::Init.
    CWireStaticControl* CreateWireStaticControl(char const* name, Vector const* position,
                                               Vector const* halfExtents, unsigned char alwaysWhite,
                                               unsigned char noZEnable, int toolTipIDs, int edgeMask);
    CWireStaticControl* CreateWireStaticControl(
        WireControlFlags flags, char const* name, Vector const* position, Vector const* halfExtents,
        int toolTipIDs, int edgeMask)
    {
        return CreateWireStaticControl(name, position, halfExtents,
                                       (flags & WIRE_FLAG_ALWAYS_WHITE) != 0,
                                       (flags & WIRE_FLAG_NO_Z_ENABLE) != 0, toolTipIDs,
                                       edgeMask);
    }
    // "UIScroll" with the UIPayloadScrollCycle {width, height, float(minimum), float(maximum),
    // float(page), 1.0f, horizontal}; on a non-null result SetScrollOffset(position), SetValue(0)
    // and SetHorizontal.
    CUIScroll* CreateUIScroll(char const* name, Vector const* position, float width, float height,
                             int minimum, int maximum, int page, unsigned char horizontal);
    // CreateUIScroll with the class name "UICycle".
    CUIScroll* CreateUICycle(char const* name, Vector const* position, float width, float height,
                            int minimum, int maximum, int page, unsigned char horizontal);
    // "RichTextWin", then SetNormSize, SetAttachOffset and SetAutoScrollbar. Unlike the others it
    // does not test the factory's result before configuring it.
    CRichTextWin* CreateRichTextWin(char const* name, float width, float height,
                                   Vector const* attachOffset, bool autoScrollbar);
    // "UITextEdit" with the UIPayloadText {width, height, caption}; on a non-null result
    // SetAttachOffset.
    CRichTextEditWin* CreateUITextEdit(char const* name, Vector const* attachOffset, float width,
                                      float height, wchar_t* caption);
    // "RichTextWireButtonControl" + CRichTextWireButtonControl::Init.
    CRichTextWireButtonControl* CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                               Vector const* position, Vector const* halfExtents,
                                                               unsigned char alwaysWhite, unsigned char noZEnable,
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
    // "StaticControl" + CNNStaticControl::Init.
    CNNStaticControl* CreateStaticControl(char const* name, char const* meshPath, Vector const* position,
                                         char const* hardpoint, Vector const* halfExtents,
                                         unsigned char noZEnable, unsigned char zClear,
                                         unsigned char noMeshRender, unsigned char noWireRender,
                                         unsigned char noColoring, unsigned char renderToWindow,
                                         unsigned char noClearRender, int forceRadius,
                                         int rotationSpeed, unsigned char enableRotation,
                                         Vector const* startYpr);
    // forceRadius 0 draws the mesh at its own size; rotationSpeed is in radians per second.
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
    // "TextControl" + CNNTextControl::Init. The arguments follow the text control's ini keys
    // (font, offset, hardpoint, width, height, font_scale, stringID, justification, tooltip);
    // fontScale is never read. topLeftAnchor set: position is the text rectangle's upper-left
    // corner; clear: its centre.
    CNNTextControl* CreateTextControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs, unsigned char topLeftAnchor);
    // "CargoBarControl" + CCargoBarControl::Init (CargoBarControl.cpp).
    CCargoBarControl* CreateCargoBarControl(char const* name, char const* meshPath,
                                           Vector const* newOffset, char const* hardpoint,
                                           Vector const* newHalfExtents, unsigned char horizontal,
                                           int toolTip2IDs, ColorRGBA8 const& color,
                                           ColorRGBA8 const& highlightColor);
    // "ShipViewControl" + CShipViewControl::Init (ShipViewControl.cpp).
    CShipViewControl* CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                           Vector const* newOffset, Vector const* ypr,
                                           Vector const* newViewSize, char const* hardpoint,
                                           bool showRect, bool showWire,
                                           ColorRGBA8 const& rectColor,
                                           ColorRGBA8 const& wireColor);
    // "EditControl" + CNNTextControl::Init with the helper's arguments 2..10 and a trailing 0
    // for Init's last (topLeftAnchor) argument.
    CNNEditControl* CreateEditControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs);
    // "ToggleButtonControl" + CNNToggleButtonControl::Init with arguments 2..14. That Init marks
    // the button as a toggle, runs CNNButtonControl::Init(meshPath, altMeshPath, soundName,
    // keyCommandName, position, hardpoint, halfExtents, noMeshRender, actionButton,
    // noColorChange, noZEnable, toolTipIDs, toolTip2IDs, 0) and loads altMeshPath into a
    // second mesh holder.
    CNNToggleButtonControl* CreateToggleButtonControl(char const* name, char const* meshPath,
                                                     char const* altMeshPath, char const* soundName,
                                                     char const* keyCommandName, Vector const* position,
                                                     char const* hardpoint, Vector const* halfExtents,
                                                     unsigned char noMeshRender, unsigned char actionButton,
                                                     unsigned char noColorChange, unsigned char noZEnable,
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
    // "ScrollControl" + CScrollControl::Init (ScrollControl.cpp) with the other 27 arguments.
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

    CClientMeshHolder const& GetMeshHolder() const { return m_MeshHolder; }
    CClientMeshHolder& GetMeshHolder() { return m_MeshHolder; }
    // The offset back at the rest offset the HUD panels park in m_HomeOffset.
    void RestoreHomeOffset() { Offset = m_HomeOffset; }
    // The half extents taken from the mesh's box (WinControlHalfExtentsFromMesh).
    void HalfExtentsFromMesh() { WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder); }
    Vector const& GetHitOffset() const { return m_HitOffset; }
    int GetToolTipIDs() const { return m_ToolTipIDs; }
    void SetToolTipIDs(int value) { m_ToolTipIDs = value; }
    // Copies path into the mesh path without loading it.
    void SetMeshPath(char const* path) { strcpy(m_MeshPath, path); }
    bool IsCaptured() const { return m_Captured != 0; }
    Vector const& GetHomeOffset() const { return m_HomeOffset; }
    void SetHomeOffset(Vector const& value) { m_HomeOffset = value; }
    int GetUserData() const { return m_UserData; }
    void SetUserData(int value) { m_UserData = value; }
    void* GetOwnerData() const { return m_OwnerData; }
    void SetOwnerData(void* value) { m_OwnerData = value; }
    // The stored hardpoint position itself (the virtual GetAttachPosition answers zero when
    // not attached).
    Vector const& GetStoredAttachPosition() const { return m_AttachXform.translation; }

protected:
    // The decomp leaves out the unused members noted below.
    CClientMeshHolder m_MeshHolder;
public:
    Vector Offset;
    Vector HalfExtents;
protected:
    Vector m_HitOffset;
    int m_ToolTipIDs;
    char m_MeshPath[0x100];
    char m_HardpointName[0x100];
    unsigned char m_Captured;
    unsigned char m_NoZEnable;
    // A byte the constructor zeroed and WIN_PROP_FLAG2D2 and several subclasses set is left
    // out here; nothing reads it.
    unsigned char m_IdentityHitOrientation;
    // Not written by the ctor and never read by CWinControl itself: the HUD panels
    // park a child's rest Offset here (CHUDTarget, CHUD_ContactList) and hand it to
    // CButtonMover as the slide start.
    Vector m_HomeOffset;

    // Ctor {0, 0, 10000.0f}; the CNNButtonControl, CNNStaticControl, CNNTextControl
    // and CWireStaticControl SetPosition overrides store their newPosition here. Nothing reads
    // it.
    Vector m_RequestedPosition;
    int m_UserData;                   // ctor 0
    void* m_OwnerData;                 // ctor 0
    unsigned char m_PositionFlags;   // WinPositionFlag bits
    // The orientation and position of the hardpoint this control is attached to, as
    // GetHardpointTransform fills them.
    Transform m_AttachXform;
    unsigned char m_Attached;

private:
    CWinControl(CWinControl const&) = delete;
    CWinControl& operator=(CWinControl const&) = delete;
};

