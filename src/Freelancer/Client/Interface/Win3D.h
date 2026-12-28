// CWin3D, the base of all windows and controls of the client, and the functions that update and
// draw their tree.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#pragma once

// Derived classes: CWinControl (WinControl.h), the text and list classes in Controls, and the
// widgets and pages in UIPage. WinFactory.h creates windows by class name.

#include <stddef.h>

#include "Math/Math3D.h"

struct CWin3D;
class CWinControl;
struct CSpaceCamera;

// Parent, next sibling and first child of a window.
template <class T>
struct LinkTree
{
public:
    T* GetParent() const { return m_Parent; }
    T* GetNextSibling() const { return m_NextSibling; }
    T* GetChildHead() const { return m_ChildHead; }

protected:
    // Only the tree functions of CWin3D change the links.
    void SetParent(T* value) { m_Parent = value; }
    // Does nothing when child is not a child.
    void RemoveChild(T* child);
    // As the last child.
    void AppendChild(T* child);

    T* m_Parent;
    T* m_NextSibling;
    T* m_ChildHead;
};

// Button is WIN3D_MOUSE_LEFT for the first button and one less for each following one.
enum Win3DMouseButton : int
{
    WIN3D_MOUSE_LEFT = -1,
    WIN3D_MOUSE_RIGHT = -2
};

enum Win3DMouseAction : int
{
    WIN3D_MOUSE_RELEASE = 1,
    WIN3D_MOUSE_PRESS = 2,
    WIN3D_MOUSE_DOUBLE_CLICK = 3
};

// Bits of the modifiers argument of KeyEvent.
enum Win3DKeyState : unsigned char
{
    WIN3D_KEY_RELEASED = 0x01,
    WIN3D_KEY_PRESSED = 0x02,
    WIN3D_KEY_SHIFT = 0x04,
    WIN3D_KEY_CONTROL = 0x08,
    WIN3D_KEY_ALT = 0x10
};

struct Win3DMouseEvent
{
    int Button;
    Win3DMouseAction Action;
};

// Messages between windows.
enum Win3DMessage : unsigned
{
    // A button was clicked; value is its command.
    WIN_MSG_COMMAND = 0x3004,
    // A dialog was closed; value is 1 for yes.
    WIN_MSG_CONFIRM_ANSWER = 0x3006,
    // Another row of a table was selected; value is the table, extra the row.
    WIN_MSG_SELECTION_CHANGED = 0x300d,
    WIN_MSG_PRESS = 0xf001,            // on a row or cell
    WIN_MSG_DOUBLE_CLICK = 0xf002,      // on a row
    WIN_MSG_ESCAPE = 0xf003,           // in an edit box
    WIN_MSG_ENTER = 0xf004,            // in an edit box
    WIN_MSG_SCROLL = 0xf005,           // value is the scroll bar
    WIN_MSG_SHOW = 0xef01,             // show at the position of the parent
    WIN_MSG_HIDE = 0xef02,             // hide; the NeuroNet panels close
};

// Values of DrawLayer for the NeuroNet panels and dialogs.
enum NNDrawLayer : unsigned
{
    NN_LAYER_BACKGROUND = 99,
    NN_LAYER_PANEL = 100,
    NN_LAYER_HOVERED_ROW = 101,
    NN_LAYER_CLICKED_ROW = 102,
    NN_LAYER_DETAIL_TEXT = 103,
    NN_LAYER_DIALOG = 110,
};

enum Win3DFlags : unsigned char
{
    WIN3D_ACTIVE = 0x01,
    WIN3D_VISIBLE = 0x02,
    WIN3D_UNREGISTERED = 0x04,
    WIN3D_PICKABLE = 0x08
};

struct CWin3D : public LinkTree<CWin3D>  // retail: Win3D
{
    CWin3D();
    virtual ~CWin3D();

    // Null when this is not a CWinControl.
    virtual CWinControl* AsWinControl();
    virtual bool IsDescendantOf(CWin3D const* ancestor) const;
    // Whether ray, from the camera, hits the window.
    virtual bool HitTest(Vector const* ray);
    virtual void SetPosition(Vector const* newPosition);
    virtual bool IsPositionInViewport(Vector const* position);
    virtual void SetOrientation(Matrix const* newOrientation);
    virtual void SetTransform(Transform const* newXform);
    // Puts the window into the tree and makes it visible and active.
    virtual bool Create(CWin3D* newParent, void* data);
    // Hides the window and its children and takes them out of the tree. DeleteTree also deletes
    // them.
    virtual void Destroy();
    // Calls Update of the active children and UpdateInactive of the others.
    virtual void Update();
    // Only for the children that are not active.
    virtual void UpdateInactive();
    virtual void Draw();
    // MouseOver is called when the window comes under the mouse and for each move over it.
    virtual void MouseOver(Vector const* ray);
    virtual void MouseEnter(Vector const* ray);
    virtual void MouseLeave(Vector const* ray);
    // value is that of GetClientMouseWheel. Returns true when it uses the event.
    virtual bool MouseWheelEvent(int value);
    // Passes the event to the parent. Returns true when a window uses it.
    virtual bool MouseEvent(Win3DMouseEvent const* event);
    // Returns true when it uses the key. modifiers has Win3DKeyState bits.
    virtual bool KeyEvent(unsigned key, unsigned char const* modifiers);
    // wParam and lParam of a WM_CHAR.
    virtual bool CharEvent(unsigned wParam, unsigned lParam);
    // Returns true when it handles the message.
    virtual bool ProcessMessage(unsigned msg, unsigned value, unsigned extra);
    virtual int GetHitPriority() const;

    // In the order of DrawLayer, then z.
    void DrawChildren();

    // object gets the mouse before the others until RemoveCapture. One RemoveCapture is enough,
    // also after several calls of PushCapture.
    static void PushCapture(CWin3D* object);
    static void RemoveCapture(CWin3D* object);
    // Takes object out of the tree and of the lists of the manager. Returns false when it is not
    // registered.
    static bool Unregister(CWin3D* object);
    // As the last child of newParent.
    static void Reparent(CWin3D* child, CWin3D* newParent);
    // Deletes root and everything below it. root can be null.
    static void DeleteTree(CWin3D* root);
    // Unregisters all windows and frees the shared resources.
    static void ShutdownManager();

private:
    CWin3D(CWin3D const&) = delete;
    CWin3D& operator=(CWin3D const&) = delete;

public:
    // Keeps at most 31 characters.
    void SetName(char const* newName);
    char const* GetName() const { return Name; }
    bool HasFlag(Win3DFlags flag) const { return (Flags & flag) != 0; }
    // CWinControl::Show and Hide go through SetProperty instead.
    void ShowAndActivate() { Flags = (unsigned char)(Flags | WIN3D_ACTIVE | WIN3D_VISIBLE); }
    void HideAndDeactivate() { Flags = (unsigned char)(Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE)); }
    void SetShown(bool shown)
    {
        if (shown)
            ShowAndActivate();
        else
            HideAndDeactivate();
    }
    void AssignFlag(Win3DFlags flag, bool on) { Flags = (unsigned char)((Flags & ~flag) | (on ? flag : 0)); }

    char const* ClassName;      // of the factory that created the window

    char Name[32];
    CWin3D* CaptureNext;        // next window with the mouse

    Transform Placement;
    unsigned char Flags = WIN3D_PICKABLE; // Win3DFlags
    unsigned DrawLayer;         // 0 = drawn first, without sorting

    int HitPriority;

    static constexpr int DRAW_SUB_LAYER_COUNT = 8;
    int DrawSubLayer;           // only for windows without a parent; 0 is drawn first
};

// Only this window gets keys and characters. Null for all windows.
void Win3DSetKeyFocus(CWin3D* focus);
// The window that gets the mouse first, or null.
CWin3D* Win3DGetCapture();
// Ignores case. Null when there is none.
CWin3D* Win3DFindByClassName(char const* className);
// Ignores case. Null when there is none.
CWin3D* Win3DFindByName(char const* name);
// Null when there is none.
CWin3D* Win3DGetFirstRegistered();
// The lines that a list scrolls for wheel: negative upwards, 0 for 0.
int Win3DWheelLines(int wheel);
// The ray from the camera through the mouse. Returns out.
Vector* Win3DGetMouseRay(Vector* out);
// The same ray, computed from the present position of the cursor.
void Win3DCursorRay(Vector* ray);
// The same as Win3DCursorRay, with other rounding.
void Win3DCursorRayFromNearPlane(Vector* ray);
// The camera of the interface.
CSpaceCamera* Win3DGetCamera();
void Win3DSetViewportSize(int width, int height);
// The window under the mouse, or null.
CWin3D* Win3DGetHover();
void Win3DRegister(CWin3D* object);
// Sends the key to the focus window, or to all windows until one uses it.
struct HUDCmdRecord;
bool Win3DDispatchKey(HUDCmdRecord const* record);
// The visible window that ray hits. The highest HitPriority wins, or the depth in the tree for
// priority 0, then the larger z.
CWin3D* Win3DPick(Vector const* ray);
// Only capture and the windows below it.
CWin3D* Win3DPickWithin(CWin3D const* capture, Vector const* ray);
// Gives the wheel movement of this frame to the window under the mouse, or to the control that has
// captured the mouse. Returns false when nothing uses it.
bool Win3DWheelUnderMouse();
// Sends the message to all windows until one handles it.
bool Win3DBroadcast(unsigned msg, unsigned value, unsigned extra);
void Win3DSetHover(CWin3D* object);
// Updates all windows; once per frame.
void Win3DUpdateAll(double deltaSeconds);
// Windows without a DrawLayer first, the others by DrawSubLayer, DrawLayer and z.
void Win3DDrawAll();
// Sets the camera and the render states for drawing the interface.
void Win3DBeginDraw();
void Win3DEndDraw();
void Win3DDrawChildrenOf(CWin3D const* parent);

// A member of each modal dialog. While one exists, Win3DUpdateAll updates only the control that has
// the mouse.
class Win3DModalScope
{
public:
    Win3DModalScope();
    ~Win3DModalScope();

    Win3DModalScope(Win3DModalScope const&) = delete;
    Win3DModalScope& operator=(Win3DModalScope const&) = delete;
};

// Whether a control has the mouse.
bool Win3DAnyCaptured();
// Sets up the camera, cursors, line batches and the material of interface\interface.generic.vms.
void Win3DStartupManager(int width, int height);

