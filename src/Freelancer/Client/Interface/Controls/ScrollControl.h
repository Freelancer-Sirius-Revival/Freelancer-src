// CScrollControl: the NeuroNet mesh scroll bar. A back plate, "next" and "prev" buttons and a
// thumb that slides between two hardpoints, each a mesh of its own, over an integer range.
//
// Retail: freelancer.exe, class ScrollControl.

#pragma once

// Built by the "ScrollControl" window factory, and directly by CWinControl::CreateScrollControl,
// which the trade lists use. MouseOver and MouseLeave both forward to MouseEnter.
//
// Each of the three buttons is one ScrollControlPart; the thumb has two hardpoint transforms
// (its ends of travel) and a current transform interpolated between them by the value.
//
// The value is reported to the parent CWinControl as SetProperty(WIN_NOTIFY_SCROLL_VALUE, this,
// m_Value) whenever the user changes it (NotifyValue and its inlined copies).

#include "Interface/WinControl.h"

#include "Common/Graphics/MeshHolder.h"
#include "X86Math/X86Math.h"

#include <stddef.h>
#include <stdint.h>

// One button of the bar (back plate, next, prev).
struct ScrollControlPart
{
    CClientMeshHolder Holder;    // "<part>_mesh"
    Vector Offset;              // "<part>_offset"
    Transform Xform;            // the instance transform: HP moved by Offset + position
    Vector MouseSize;           // "<part>_mouse" -- the half extents the ray is tested on
    bool NoMeshRender;          // "<part>_no_mesh_render" -- skip the untinted pass
    Transform HP;               // "<part>_hp" -- the parent's hardpoint (identity if none)
};

class CScrollControl : public CWinControl  // retail: ScrollControl
{
public:
    CScrollControl();
    ~CScrollControl() override;

    // The argument list of CreateScrollControl after the name. A null mesh leaves that holder
    // alone; a null hardpoint name leaves that transform alone. A null prevMesh skips the whole
    // prev block (offset, hardpoint, mouse, no-mesh-render).
    void Init(char const* backMesh, Vector const* backOffset, char const* backHP,
              Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
              Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
              bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
              char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
              char const* thumbMesh, Vector const* newThumbOffset0, Vector const* newThumbOffset1,
              char const* newThumbHP0, char const* newThumbHP1, Vector const* newThumbMouse,
              bool newThumbNoMeshRender, int newMinRange, int newMaxRange, int newPageSize,
              bool newSliderBehavior, bool newNoZEnable);

    // --- CWin3D / CWinControl overrides ---
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseOver(Vector const* ray) override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void RefreshAttachment() override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;
    void AddAttachOffset(Vector const* delta) override;

    // The thumb transform for the current value (valid only for
    // MinRange < MaxRange and MinRange <= m_Value <= MaxRange; otherwise m_ThumbValid is
    // cleared and nothing moves).
    void UpdateThumb();
    // Rebuild every part transform from its hardpoint, offset and the control's
    // position, push them to the engine, then UpdateThumb.
    void UpdateLayout();
    // Which way a click on the back plate pages: m_PageTowardMin.
    void ChoosePageDirection(unsigned screenX, unsigned screenY);
    // One page towards the cursor, while the thumb has not reached it.
    void PageStep();
    // The value under the cursor projected on the thumb's track.
    void DragThumb(unsigned screenX, unsigned screenY);
    // m_Parent->SetProperty(WIN_NOTIFY_SCROLL_VALUE, this, m_Value).
    void NotifyValue();

    // The back, next and prev parts' and the thumb's mouse boxes taken from their meshes
    // (WinControlHalfExtentsFromMesh), in that order.
    void PartHalfExtentsFromMeshes()
    {
        WinControlHalfExtentsFromMesh(&m_Back.MouseSize, &m_Back.Holder);
        WinControlHalfExtentsFromMesh(&m_Next.MouseSize, &m_Next.Holder);
        WinControlHalfExtentsFromMesh(&m_Prev.MouseSize, &m_Prev.Holder);
        WinControlHalfExtentsFromMesh(&m_ThumbMouse, &m_ThumbHolder);
    }
    int GetValue() const { return m_Value; }
    // Mouse wheel scrolling: the value moved by lines button steps (negative toward the
    // minimum) and reported as a button press reports it. False for a slider, which the wheel
    // leaves alone.
    bool ScrollByWheel(int lines);

private:
    // The value moved by one button step within the range, and reported when it moved.
    void StepTowardMax();
    void StepTowardMin();
    // The mouse capture ends and held, the flag of the part it was for, is cleared.
    void ReleasePart(bool& held);

    ScrollControlPart m_Back;         // "back_*"
    ScrollControlPart m_Next;         // "nextb_*"
    ScrollControlPart m_Prev;         // "prevb_*"
    CClientMeshHolder m_ThumbHolder;   // "thumb_mesh"
    Transform m_ThumbStart;           // m_ThumbHP0 moved by m_ThumbOffset0 + position
    Transform m_ThumbEnd;             // m_ThumbHP1 moved by m_ThumbOffset1 + position
    Vector m_ThumbOffset0;            // "thumb_offset0"
    Vector m_ThumbOffset1;            // "thumb_offset1"
    Transform m_ThumbXform;           // the thumb now
    Vector m_ThumbMouse;              // "thumb_mouse"
    bool m_ThumbNoMeshRender; // "thumb_no_mesh_render"
    Transform m_ThumbHP0;             // "thumb_hp0"
    Transform m_ThumbHP1;             // "thumb_hp1"
public:
    int MinRange;                    // "min_range"
    int MaxRange;                    // "max_range"
private:
    int m_PageSize;                    // "page_size" (ctor 1)
    int m_Value;
    int m_Step;                        // the button step (ctor 1; SCROLL_PROP_SET_PAGE)
    bool m_SliderBehavior;   // "slider_behavior": a back click drags the thumb
    bool m_ThumbValid;       // set by UpdateThumb
    float m_RepeatTime;                // the last auto-repeat; not set by the ctor
    bool m_Dragging;         // the thumb follows the cursor
    bool m_Paging;           // the back plate is held: page every 0.3 s
    bool m_NextPressed;      // the next button is held: step every 0.3 s
    bool m_PrevPressed;      // the prev button is held
    bool m_ThumbHover;
    bool m_NextHover;
    bool m_PrevHover;
    bool m_PageTowardMin;    // ChoosePageDirection; not set by the ctor

    CScrollControl(CScrollControl const&) = delete;
    CScrollControl& operator=(CScrollControl const&) = delete;
};

// The original has a global byte here that a CScrollControl sets while it drags its thumb;
// nothing reads it.
