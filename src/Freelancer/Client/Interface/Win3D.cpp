// CWin3D and the manager of all windows: mouse, focus, lookup, update and drawing.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#include "Win3D.h"

#include "Common/CliArch.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Graphics/EngineLight.h"
#include "ClientIMEFocus.h"
#include "EventHandler.h"
#include "KeyMap.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"
#include "Common/Mouse.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/ScrollControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Win3DRenderables.h"
#include "WinControl.h"

#include "Common/Csys.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Math/VectorX87.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include <list>
#include <vector>
#include <string.h>

namespace
{
    // All windows. An unregistered window leaves a null entry until DrainPendingRemove, so that
    // loops over the list stay valid. The list is not destroyed at exit, because static pages
    // unregister themselves there.
    std::list<CWin3D*>& s_Registry = *new std::list<CWin3D*>;
    std::vector<std::list<CWin3D*>::iterator>& s_PendingRemove =
        *new std::vector<std::list<CWin3D*>::iterator>;

    // Focus of the keyboard, first window with the mouse, window under the mouse.
    CWin3D* s_KeyFocus = nullptr;
    CWin3D* s_CaptureHead = nullptr;
    CWin3D* s_Hover = nullptr;

    // Updated by USER_MOVE.
    Vector s_MouseRay = {0.0f, 0.0f, -1.0f};

    // Win3DDrawAll draws nothing while it is positive. Nothing sets it.
    int s_DrawSuppressCount = 0;

    // [Hud] other_buttons_through_windows.
    bool s_OtherButtonsThroughWindows = false;

    const DecompExtended::Key WIN3D_KEYS[] = {
        DecompExtended::Bool("Hud", "other_buttons_through_windows", &s_OtherButtonsThroughWindows,
                           false, DecompExtended::SIDE_CLIENT,
                           "Mouse buttons other than the left one are not taken by the HUD or "
                           "menu window under the cursor and reach their key bindings, so the "
                           "fire button fires over the HUD. A window that holds the mouse (a "
                           "dragged slider, an open list) still gets them. "
                           "In multiplayer this gives the player fire while the mouse is over a "
                           "HUD window; servers that forbid it need their own check."),
    };

    DecompExtended::Registration s_Win3DKeysRegistration(WIN3D_KEYS);

    // For one notch of the wheel.
    constexpr int WHEEL_SCROLL_LINES = 2;

    // Scrolls the first visible scroll bar beside object or beside one of its parents. Returns
    // false when there is none.
    bool ScrollListUnderWheel(CWin3D* object, int wheel)
    {
        if (wheel == 0)
            return false;
        int const lines = (wheel > 0) ? -WHEEL_SCROLL_LINES : WHEEL_SCROLL_LINES;
        for (CWin3D* level = object; level != nullptr; level = level->GetParent())
        {
            for (CWin3D* child = level->GetChildHead(); child != nullptr;
                 child = child->GetNextSibling())
            {
                if (!child->HasFlag(WIN3D_VISIBLE) || child->ClassName == nullptr)
                    continue;
                if (strcmp(child->ClassName, "ScrollControl") == 0 &&
                    static_cast<CScrollControl*>(child)->ScrollByWheel(lines))
                    return true;
                if (strcmp(child->ClassName, "UIScroll") == 0)
                {
                    static_cast<CUIScroll*>(child)->ScrollByWheel(lines);
                    return true;
                }
            }
        }
        return false;
    }

    // Removes the null entries of s_Registry.
    void DrainPendingRemove()
    {
        for (std::list<CWin3D*>::iterator const element : s_PendingRemove)
            s_Registry.erase(element);
        s_PendingRemove.clear();
    }

    constexpr unsigned MAX_SORTED_WINDOWS = 1024;

    // Modifiers bits of a key record. The bits beside KEY_MOD_* have no name.
    constexpr unsigned RECORD_SHIFT_BITS = KEY_MOD_SHIFT | 0x02;
    constexpr unsigned RECORD_CONTROL_BITS = KEY_MOD_CONTROL | 0x08;
    constexpr unsigned RECORD_ALT_BITS = KEY_MOD_ALT | 0x20;

    // Inserts object by DrawLayer, then z; equal ones keep their order.
    void InsertSorted(CWin3D** sorted, unsigned* count, CWin3D* object)
    {
        unsigned const layer = object->DrawLayer;
        unsigned const size = *count;
        if (size == 0 || layer > sorted[size - 1]->DrawLayer)
        {
            if (size >= MAX_SORTED_WINDOWS)
                return;
            sorted[size] = object;
            *count = size + 1;
            return;
        }

        // Further windows are not drawn. The original writes behind the array.
        if (size >= MAX_SORTED_WINDOWS)
            return;
        unsigned insertAt = 0;
        while (insertAt < size)
        {
            CWin3D* const other = sorted[insertAt];
            if (layer < other->DrawLayer)
                break;
            if (layer == other->DrawLayer && object->Placement.translation.z < other->Placement.translation.z)
                break;
            ++insertAt;
        }
        if (size - insertAt != 0)
            memmove(&sorted[insertAt + 1], &sorted[insertAt], (size - insertAt) * sizeof(CWin3D*));
        sorted[insertAt] = object;
        *count = size + 1;
    }

    // Decomp-only (WidescreenHUDShiftScope.h): on a wide screen the windows in a corner of the HUD
    // are drawn, updated and tested with a shifted camera.
    void DrawWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), true);
        object->Draw();
    }

    void UpdateWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        if (object->HasFlag(WIN3D_ACTIVE))
            object->Update();
        else
            object->UpdateInactive();
    }

    // ray is not valid for the shifted camera.
    bool HitTestWidescreen(CWin3D* object, Vector const* ray)
    {
        float const shift = WidescreenHUDShiftPixelsFor(object);
        if (shift == WidescreenHUDCurrentShift())
            return object->HitTest(ray);
        WidescreenHUDShiftScope const scope(shift, false);
        Vector shifted;
        return object->HitTest(Win3DGetMouseRay(&shifted));
    }

    enum class MouseCall
    {
        ENTER,
        OVER,
        LEAVE
    };

    void MouseCallWidescreen(CWin3D* object, MouseCall call)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        Vector ray;
        Win3DGetMouseRay(&ray);
        if (call == MouseCall::ENTER)
            object->MouseEnter(&ray);
        else if (call == MouseCall::OVER)
            object->MouseOver(&ray);
        else
            object->MouseLeave(&ray);
    }

    bool MouseEventWidescreen(CWin3D* object, Win3DMouseEvent const* event)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        return object->MouseEvent(event);
    }

    bool WheelWidescreen(CWin3D* object, int wheel)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        return object->MouseWheelEvent(wheel);
    }

    void DrawChildrenSorted(CWin3D* parent)
    {
        CWin3D* sorted[MAX_SORTED_WINDOWS];
        unsigned count = 0;
        for (CWin3D* child = parent->GetChildHead(); child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
                continue;
            if (child->DrawLayer == 0)
            {
                DrawWidescreen(child);
                continue;
            }
            InsertSorted(sorted, &count, child);
        }
        for (unsigned index = 0; index < count; ++index)
            DrawWidescreen(sorted[index]);
    }

} // namespace

int g_Win3DLiveCount = 0;

int g_ModalCaptureCount = 0;

// Retail: 0x004b6790
CWin3D::CWin3D()
{
    m_ChildHead = nullptr;
    m_NextSibling = nullptr;
    m_Parent = nullptr;
    Name[0] = '\0';
    MatrixSetIdentity(Placement.rotation);
    Placement.translation.z = 0.0f;
    Placement.translation.y = 0.0f;
    Placement.translation.x = 0.0f;
    ClassName = nullptr;
    DrawLayer = 0;
    CaptureNext = nullptr;
    HitPriority = 0;
    DrawSubLayer = 0;
    Flags = (unsigned char)((Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE | WIN3D_UNREGISTERED)) | WIN3D_PICKABLE);
    ++g_Win3DLiveCount;
}

// Retail: 0x004b4fd0
CWin3D::~CWin3D()
{
    // The children are not deleted.
    --g_Win3DLiveCount;
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    Unregister(this);
}

// Retail: 0x004b5010
CWinControl* CWin3D::AsWinControl()
{
    return nullptr;
}

// Retail: 0x0043d8b0
bool CWin3D::IsDescendantOf(CWin3D* ancestor)
{
    CWin3D* const up = m_Parent;
    if (up == ancestor)
        return true;
    if (up != nullptr)
        return up->IsDescendantOf(ancestor);
    return false;
}

// Retail: 0x0053f330
bool CWin3D::HitTest(Vector const* /*Ray*/)
{
    return false;
}

// Retail: 0x004b5020
void CWin3D::SetPosition(Vector const* newPosition)
{
    Placement.translation = *newPosition;
}

// Retail: 0x0043d8e0
bool CWin3D::IsPositionInViewport(Vector const* /*position*/)
{
    return true;
}

// Retail: 0x004b5040
void CWin3D::SetOrientation(Matrix const* newOrientation)
{
    Placement.rotation = *newOrientation;
}

// Retail: 0x00595f70
void CWin3D::SetTransform(Transform const* newXform)
{
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
}

// Retail: 0x004b5060
bool CWin3D::Create(CWin3D* newParent, void* /*Data*/)
{
    Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

// Retail: 0x004b5090
void CWin3D::Destroy()
{
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    Unregister(this);
}

// Retail: 0x005a17b0
void CWin3D::Update()
{
    // A child can delete itself.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        UpdateWidescreen(child);
        child = next;
    }
}

// Retail: 0x004682f0
void CWin3D::UpdateInactive()
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (child->HasFlag(WIN3D_ACTIVE))
            continue;

        UpdateWidescreen(child);
    }
}

// Retail: 0x0059e5c0
void CWin3D::Draw()
{
    DrawChildren();
}

// Retail: 0x0053e4a0
void CWin3D::MouseOver(Vector const* /*Ray*/)
{
}

// Retail: 0x0053e4a0
void CWin3D::MouseEnter(Vector const* /*Ray*/)
{
}

// Retail: 0x0053e4a0
void CWin3D::MouseLeave(Vector const* /*Ray*/)
{
}

// Retail: 0x0053f330
bool CWin3D::MouseWheelEvent(int /*Value*/)
{
    return false;
}

// Retail: 0x004b50c0
bool CWin3D::MouseEvent(Win3DMouseEvent const* event)
{
    CWin3D* const up = m_Parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return false;
}

// Retail: 0x0043d8a0
bool CWin3D::KeyEvent(unsigned /*Key*/, unsigned char* /*Modifiers*/)
{
    return false;
}

// Retail: 0x0043d8a0
bool CWin3D::CharEvent(unsigned /*WParam*/, unsigned /*LParam*/)
{
    return false;
}

// Retail: 0x004b50e0
bool CWin3D::ProcessMessage(unsigned /*msg*/, unsigned /*param2*/, unsigned /*param3*/)
{
    return false;
}

// Retail: 0x0043d940
int CWin3D::GetHitPriority()
{
    return HitPriority;
}

void CWin3D::SetName(char const* newName)
{
    if (newName == nullptr)
    {
        Name[0] = '\0';
        return;
    }
    unsigned length = (unsigned)strlen(newName);
    if (length >= sizeof(Name))
        length = sizeof(Name) - 1;
    memcpy(Name, newName, length);
    Name[length] = '\0';
}

// Retail: 0x0059d8c0
void Win3DSetKeyFocus(CWin3D* focus)
{
    s_KeyFocus = focus;
}

// Retail: 0x0059d8d0
void CWin3D::PushCapture(CWin3D* object)
{
    // A window that is already in the list moves to its start. The last window is not recognized,
    // because its CaptureNext is null: pushing it again makes the list a ring, and a walk over the
    // ring ends only at a window in it.
    CWin3D* const oldNext = object->CaptureNext;
    if (oldNext == nullptr)
    {
        object->CaptureNext = s_CaptureHead;
        s_CaptureHead = object;
        return;
    }

    CWin3D* const head = s_CaptureHead;
    CWin3D* walk = head;
    CWin3D* prev = nullptr;
    while (walk != nullptr)
    {
        if (walk == object)
        {
            if (prev != nullptr)
            {
                prev->CaptureNext = oldNext;
                object->CaptureNext = s_CaptureHead;
                s_CaptureHead = object;
                return;
            }
            s_CaptureHead = oldNext;
            object->CaptureNext = s_CaptureHead;
            s_CaptureHead = object;
            return;
        }
        prev = walk;
        walk = walk->CaptureNext;
    }
    object->CaptureNext = head;
    s_CaptureHead = object;
}

// Retail: 0x0059d960
void CWin3D::RemoveCapture(CWin3D* object)
{
    CWin3D* walk = s_CaptureHead;
    CWin3D* prev = nullptr;
    while (walk != nullptr)
    {
        if (walk == object)
        {
            if (prev != nullptr)
            {
                prev->CaptureNext = object->CaptureNext;
                object->CaptureNext = nullptr;
                return;
            }
            s_CaptureHead = object->CaptureNext;
            object->CaptureNext = nullptr;
            return;
        }
        prev = walk;
        walk = walk->CaptureNext;
    }
}

// Retail: 0x0059d9b0
CWin3D* Win3DGetCapture()
{
    return s_CaptureHead;
}

// Retail: 0x0059d9c0
CWin3D* Win3DFindByClassName(char const* className)
{
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr || object->ClassName == nullptr)
            continue;
        if (_stricmp(object->ClassName, className) == 0)
            return object;
    }
    return nullptr;
}

// Retail: 0x0059da10
CWin3D* Win3DFindByName(char const* name)
{
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        if (_stricmp(object->GetName(), name) == 0)
            return object;
    }
    return nullptr;
}

// Retail: 0x0059da50
CWin3D* Win3DGetFirstRegistered()
{
    return s_Registry.empty() ? nullptr : s_Registry.front();
}

// Retail: 0x0059da70
Vector* Win3DGetMouseRay(Vector* out)
{
    // Decomp-only: the ray of the shifted camera.
    if (WidescreenHUDCurrentShift() != 0.0f)
    {
        WidescreenHUDCursorRay(out);
        return out;
    }
    *out = s_MouseRay;
    return out;
}

void Win3DCursorRay(Vector* ray)
{
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    local.x = (float)((cursorX - cam->ScreenCenterX) / cam->XScale * cam->ZNear);
    local.y = (float)((cursorY - cam->ScreenCenterY) / cam->YScale * cam->ZNear);
    local.z = -cam->ZNear;
    Matrix camOrientation = cam->WorldXform.rotation;
    Vector world = RotateVector(camOrientation, local);
    NormalizeX87(world);
    *ray = world;
}

void Win3DCursorRayFromNearPlane(Vector* ray)
{
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
    Matrix camOrientation = cam->WorldXform.rotation;
    Vector world = RotateVector(camOrientation, local);
    NormalizeX87(world);
    *ray = world;
}

// Retail: 0x0059da60
CSpaceCamera* Win3DGetCamera()
{
    return &g_Win3DSceneCamera;
}

// Retail: 0x0059dcc0
void Win3DSetViewportSize(int width, int height)
{
    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    Win3DGetCamera()->SetViewportEx(viewRect, 1);
}

// Retail: 0x0059daa0
CWin3D* Win3DGetHover()
{
    return s_Hover;
}

// Retail: 0x0059dbf0
void Win3DRegister(CWin3D* object)
{
    s_Registry.push_back(object);
}

// Retail: 0x0059dc00
bool CWin3D::Unregister(CWin3D* object)
{
    if (object->HasFlag(WIN3D_UNREGISTERED))
        return true;
    object->Flags |= WIN3D_UNREGISTERED;
    if (s_KeyFocus == object)
        s_KeyFocus = nullptr;
    // All windows lose the mouse.
    if (s_CaptureHead == object)
        s_CaptureHead = nullptr;
    if (s_Hover == object)
        s_Hover = nullptr;

    auto const element = std::find(s_Registry.begin(), s_Registry.end(), object);
    if (element == s_Registry.end())
        return false;

    CWin3D* const up = object->GetParent();
    if (up != nullptr)
    {
        up->RemoveChild(object);
        object->SetParent(nullptr);
    }
    s_PendingRemove.push_back(element);
    *element = nullptr;
    return true;
}

// Retail: 0x0059dd00
void CWin3D::Reparent(CWin3D* child, CWin3D* newParent)
{
    if (child == nullptr)
        return;
    CWin3D* const oldParent = child->GetParent();
    if (oldParent == newParent)
        return;
    if (oldParent != nullptr)
        oldParent->RemoveChild(child);
    child->SetParent(newParent);
    if (newParent == nullptr)
        return;
    newParent->AppendChild(child);
}

// Retail: 0x0059e7d0
template <class T>
void LinkTree<T>::RemoveChild(T* child)
{
    T* walk = m_ChildHead;
    T* prev = nullptr;
    if (walk == nullptr)
        return;
    while (walk != child)
    {
        prev = walk;
        walk = walk->m_NextSibling;
        if (walk == nullptr)
            return;
    }
    if (prev != nullptr)
        prev->m_NextSibling = walk->m_NextSibling;
    else
        m_ChildHead = walk->m_NextSibling;
}

template <class T>
void LinkTree<T>::AppendChild(T* child)
{
    T* tail = m_ChildHead;
    if (tail == nullptr)
    {
        child->m_NextSibling = nullptr;
        m_ChildHead = child;
        return;
    }
    while (tail->m_NextSibling != nullptr)
        tail = tail->m_NextSibling;
    tail->m_NextSibling = child;
    child->m_NextSibling = nullptr;
}

template struct LinkTree<CWin3D>;

// Retail: 0x0059dfd0
bool Win3DDispatchKey(HUDCmdRecord const* record)
{
    unsigned char modifiers = 0;
    bool const keyDown = record->KeyDown;
    modifiers = (unsigned char)(modifiers | (keyDown ? WIN3D_KEY_PRESSED : WIN3D_KEY_RELEASED));
    unsigned const modifierMask = record->Modifiers;
    if ((modifierMask & RECORD_SHIFT_BITS) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_SHIFT);
    if ((modifierMask & RECORD_CONTROL_BITS) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_CONTROL);
    if ((modifierMask & RECORD_ALT_BITS) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_ALT);
    unsigned const key = record->Key;

    if (s_KeyFocus != nullptr)
        return s_KeyFocus->KeyEvent(key, &modifiers);

    bool handled = false;
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        handled = object->KeyEvent(key, &modifiers);
        if (handled)
            break;
    }
    return handled;
}

// Retail: 0x0059dd80
CWin3D* Win3DPick(Vector const* ray)
{
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;

        bool visibleChain = true;
        for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
        {
            if (!walk->HasFlag(WIN3D_VISIBLE))
            {
                visibleChain = false;
                break;
            }
        }
        if (!visibleChain)
            continue;

        int depth = object->GetHitPriority();
        if (depth == 0)
        {
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
                ++depth;
        }
        if (depth > bestDepth)
        {
            if (HitTestWidescreen(object, ray))
            {
                best = object;
                bestDepth = depth;
            }
            continue;
        }
        if (depth != bestDepth)
            continue;
        if (!(object->Placement.translation.z > best->Placement.translation.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

// Retail: 0x0059de50
CWin3D* Win3DPickWithin(CWin3D* capture, Vector const* ray)
{
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;
        if (!object->IsDescendantOf(capture) && object != capture)
            continue;

        int depth = object->GetHitPriority();
        if (depth == 0)
        {
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
                ++depth;
        }
        if (depth > bestDepth)
        {
            bool visibleChain = true;
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
            {
                if (!walk->HasFlag(WIN3D_VISIBLE))
                {
                    visibleChain = false;
                    break;
                }
            }
            if (!visibleChain)
                continue;
            if (HitTestWidescreen(object, ray))
            {
                best = object;
                bestDepth = depth;
            }
            continue;
        }
        if (depth != bestDepth)
            continue;
        if (!(object->Placement.translation.z > best->Placement.translation.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

// Retail: 0x0059df40
bool Win3DBroadcast(unsigned msg, unsigned param2, unsigned param3)
{
    bool handled = false;
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        handled = object->ProcessMessage(msg, param2, param3);
        if (handled)
            break;
    }
    return handled;
}

// Retail: 0x0059df80
void Win3DSetHover(CWin3D* object)
{
    if (s_Hover != object)
    {
        if (s_Hover != nullptr)
            MouseCallWidescreen(s_Hover, MouseCall::LEAVE);
        s_Hover = object;
        if (object != nullptr)
            MouseCallWidescreen(object, MouseCall::ENTER);
    }
    if (object != nullptr)
        MouseCallWidescreen(object, MouseCall::OVER);
}

// Retail: 0x0059e080
void Win3DUpdateAll(double deltaSeconds)
{
    // Decomp-only: a modal dialog can run a frame from within a shifted MouseEvent.
    WidescreenHUDShiftScope const baseScope(0.0f, false);
    NNUIPulseAdvance(deltaSeconds);
    NNToolTipTickGlobal(deltaSeconds);
    NNRolloverTickGlobal(deltaSeconds);

    CWin3D* picked = nullptr;
    if (GetClientMouseCursorDrawFlag())
    {
        if (s_CaptureHead == nullptr)
        {
            picked = Win3DPick(&s_MouseRay);
        }
        else
        {
            picked = Win3DPickWithin(s_CaptureHead, &s_MouseRay);
            if (picked == nullptr)
                picked = s_CaptureHead;
        }
    }

    // Win3DSetHover would call MouseOver in each frame.
    if (s_Hover != picked)
    {
        if (s_Hover != nullptr)
            MouseCallWidescreen(s_Hover, MouseCall::LEAVE);
        s_Hover = picked;
        if (picked != nullptr)
        {
            MouseCallWidescreen(picked, MouseCall::ENTER);
            MouseCallWidescreen(picked, MouseCall::OVER);
        }
    }

    if (g_ModalCaptureCount != 0)
    {
        for (CWin3D* const object : s_Registry)
        {
            if (object == nullptr)
                continue;
            CWinControl* const control = object->AsWinControl();
            if (control == nullptr || !control->IsCaptured())
                continue;
            UpdateWidescreen(object);
            DrainPendingRemove();
            return;
        }
    }

    for (CWin3D* const object : s_Registry)
    {
        if (object != nullptr && object->GetParent() == nullptr)
        {
            UpdateWidescreen(object);
        }
    }
    DrainPendingRemove();
}

// Retail: 0x0059e500
void Win3DBeginDraw()
{
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const camera = AsCamera(Win3DGetCamera());
    Win3DSetViewport(camera, __FILE__, __LINE__);
    Win3DApplyCamera(camera);
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    CEngineLight::ClearRegisteredList();
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_AMBIENT, (int)D3DCOLOR_ARGB(0xff, 0xff, 0xff, 0xff));
    pipe->SetRenderState(D3DRS_DITHERENABLE, FALSE);
}

// Retail: 0x0059e5a0
void Win3DEndDraw()
{
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

// Retail: 0x0059e300
void Win3DDrawAll()
{
    if (s_DrawSuppressCount > 0)
        return;

    // Decomp-only: see Win3DUpdateAll.
    WidescreenHUDShiftScope const baseScope(0.0f, false);

    Win3DBeginDraw();
    Win3DImmedBatchReset();
    ButtonMontageEnsure();

    CWin3D* sorted[MAX_SORTED_WINDOWS];
    unsigned count = 0;
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr || object->GetParent() != nullptr)
            continue;
        if (!object->HasFlag(WIN3D_VISIBLE))
            continue;
        if (object->DrawLayer == 0)
        {
            DrawWidescreen(object);
            continue;
        }
        InsertSorted(sorted, &count, object);
    }

    for (int subLayer = 0; subLayer < CWin3D::DRAW_SUB_LAYER_COUNT; ++subLayer)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (sorted[index]->DrawSubLayer == subLayer)
                DrawWidescreen(sorted[index]);
        }
    }

    NNMontageFlushButtons();
    Win3DImmedBatchFlushAll();
    UIOverlayPrepPipeline();
    IMEFocusDrawPass();
    MouseFrameUpdate();
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

void CWin3D::DrawChildren()
{
    DrawChildrenSorted(this);
}

// Retail: 0x0059e6e0
void Win3DDrawChildrenOf(CWin3D* parent)
{
    DrawChildrenSorted(parent);
}

// Retail: 0x0043d2a0
void CWin3D::DeleteTree(CWin3D* root)
{
    if (root == nullptr)
        return;
    CWin3D* child = root->GetChildHead();
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        DeleteTree(child);
        child = next;
    }
    root->Destroy();
    delete root;
}

// Retail: 0x0059e6a0
bool Win3DAnyCaptured()
{
    for (CWin3D* const object : s_Registry)
    {
        if (object == nullptr)
            continue;
        CWinControl* const control = object->AsWinControl();
        if (control != nullptr && control->IsCaptured())
            return true;
    }
    return false;
}

Archetype::CliMaterialEntry* g_InterfaceGenericMaterial = nullptr;

// Retail: 0x0059d5a0
void Win3DStartupManager(int width, int height)
{
    CSpaceCamera* const winCamera = Win3DGetCamera();

    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    winCamera->SetViewport(viewRect);
    winCamera->SetNearFar(0.1f, 1000.0f);
    winCamera->SetHalfFovX(27.216f);
    MouseInitCursors();
    Win3DImmedBatchCreateAll();

    FileSystemDesc desc;
    desc.Init("interface\\interface.generic.vms", "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)->CreateInstance(&desc,
                                                               reinterpret_cast<void**>(&fsOut)) >= 0)
    {
        g_InterfaceGenericMaterial = Archetype::ResolveMaterialEntryFromFs(
            fsOut, desc.Path, true, DEFAULT_TEXTURE_SIZE_LIMIT);
    }
    if (fsOut != nullptr)
        fsOut->Release();
}

// Retail: 0x0059d6d0
void CWin3D::ShutdownManager()
{
    s_KeyFocus = nullptr;
    s_CaptureHead = nullptr;

    DrainPendingRemove();

    for (CWin3D* const object : s_Registry)
    {
        if (object != nullptr)
            Unregister(object);
    }
    DrainPendingRemove();
    s_Registry.clear();

    Win3DModelCacheClear();

    Archetype::ReleaseMaterialEntrySlot(&g_InterfaceGenericMaterial);
    MouseShutdown();
    Win3DImmedBatchDestroyAll();
}

namespace
{
    // Sends mouse and keyboard commands to the windows.
    class CWin3DInputHandler : public CEventHandler
    {
    public:
        CWin3DInputHandler();
        ~CWin3DInputHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x0059d080
    CWin3DInputHandler::CWin3DInputHandler()
    {
        static unsigned const IDS[] = {USER_MOVE,    USER_WHEEL,   USER_BUTTON0, USER_BUTTON1,
                                        USER_BUTTON2, USER_BUTTON3, USER_BUTTON4, USER_BUTTON5,
                                        USER_BUTTON6, USER_BUTTON7, USER_KEY,     USER_CHAR};
        for (unsigned index = 0; index < _countof(IDS); ++index)
            RegisterEvent(IDS[index]);
    }

    // Retail: 0x0059d410
    CWin3DInputHandler::~CWin3DInputHandler()
    {
        UnregisterAllEvents();
    }

    bool RouteCharacter()
    {
        unsigned const lParam = HUDCommandRecord()->LParam;
        unsigned const wParam = HUDCommandRecord()->WParam;
        if (s_KeyFocus != nullptr)
            return s_KeyFocus->CharEvent(wParam, lParam);
        bool handled = false;
        for (CWin3D* const object : s_Registry)
        {
            if (object == nullptr)
                continue;
            handled = object->CharEvent(wParam, lParam);
            if (handled)
                break;
        }
        return handled;
    }

    // Returns true when a window is under the mouse.
    bool RouteMouseMove()
    {
        int cursorX = 0;
        int cursorY = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
        CSpaceCamera* const cam = Win3DGetCamera();
        Vector local;
        cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
        Matrix orientation = cam->WorldXform.rotation;
        Vector world = RotateVector(orientation, local);
        NormalizeX87(world);
        s_MouseRay = world;

        CWin3D* picked = nullptr;
        if (s_CaptureHead == nullptr)
        {
            picked = Win3DPick(&s_MouseRay);
        }
        else
        {
            picked = Win3DPickWithin(s_CaptureHead, &s_MouseRay);
            if (picked == nullptr)
                picked = s_CaptureHead;
        }
        Win3DSetHover(picked);
        return picked != nullptr;
    }

    // The windows that hold the mouse get the event first, then the window under it.
    bool RouteMouseButton(unsigned msgID)
    {
        Win3DMouseEvent event;
        unsigned const buttonIndex = msgID - USER_BUTTON0;
        if (buttonIndex <= USER_BUTTON7 - USER_BUTTON0)
            event.Button = WIN3D_MOUSE_LEFT - (int)buttonIndex;
        else
            event.Button = 0;
        bool const doubleClick = HUDCommandRecord()->DoubleClick;
        if (HUDCommandRecord()->KeyDown)
            event.Action = doubleClick ? WIN3D_MOUSE_DOUBLE_CLICK : WIN3D_MOUSE_PRESS;
        else
            event.Action = WIN3D_MOUSE_RELEASE;

        // The window under the mouse within capture gets the event before capture itself.
        CWin3D* capture = s_CaptureHead;
        while (capture != nullptr)
        {
            CWin3D* const next = capture->CaptureNext;
            CWin3D* const hit = Win3DPickWithin(capture, &s_MouseRay);
            bool handled = false;
            if (hit != nullptr)
                handled = MouseEventWidescreen(hit, &event);
            if (!handled && hit != capture)
                handled = MouseEventWidescreen(capture, &event);
            if (handled)
                return true;
            capture = next;
        }

        if (s_OtherButtonsThroughWindows && event.Button != WIN3D_MOUSE_LEFT)
            return false;
        CWin3D* const picked = Win3DPick(&s_MouseRay);
        if (picked == nullptr)
            return false;
        return MouseEventWidescreen(picked, &event);
    }

    // Retail: 0x0059d140
    bool CWin3DInputHandler::OnEvent(unsigned msgID)
    {
        if (msgID - USER_KEY > USER_BUTTON7 - USER_KEY || msgID == USER_BUTTON)
            return false;

        // Decomp-only: see Win3DUpdateAll.
        WidescreenHUDShiftScope const baseScope(0.0f, false);

        if (msgID == USER_KEY)
        {
            return Win3DDispatchKey(HUDCommandRecord());
        }

        if (msgID == USER_CHAR)
            return RouteCharacter();

        if (msgID == USER_WHEEL)
        {
            if (s_CaptureHead != nullptr)
                return WheelWidescreen(s_CaptureHead, GetClientMouseWheel()) ||
                       ScrollListUnderWheel(s_CaptureHead, GetClientMouseWheel());
            CWin3D* const picked = Win3DPick(&s_MouseRay);
            if (picked == nullptr)
                return false;
            return WheelWidescreen(picked, GetClientMouseWheel()) ||
                   ScrollListUnderWheel(picked, GetClientMouseWheel());
        }

        if (msgID == USER_MOVE)
            return RouteMouseMove();

        return RouteMouseButton(msgID);
    }

    CWin3DInputHandler s_Win3DInputHandler;
} // namespace
