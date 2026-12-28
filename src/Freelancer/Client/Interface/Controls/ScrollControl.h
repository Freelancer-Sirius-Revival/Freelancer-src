// CScrollControl: the scroll bar of the NeuroNet, with a back plate, two buttons and a thumb
// between two hardpoints, each with its own mesh.
//
// Retail: freelancer.exe, class ScrollControl.

#pragma once

// When the player changes the value, the parent gets WIN_NOTIFY_SCROLL_VALUE with it.

#include "Interface/WinControl.h"

#include "Common/Graphics/MeshHolder.h"
#include "X86Math/X86Math.h"

#include <stddef.h>
#include <stdint.h>

// Back plate or button. <part> is back, nextb or prevb.
struct ScrollControlPart
{
    CClientMeshHolder Holder;    // "<part>_mesh"
    Vector Offset = {0.0f, 0.0f, 0.0f}; // "<part>_offset"
    Transform Xform;            // place of the mesh
    Vector MouseSize = {0.0f, 0.0f, 0.0f}; // "<part>_mouse": half extents for the hit test
    bool NoMeshRender = false;  // "<part>_no_mesh_render": only the glow is drawn
    Transform HP;               // "<part>_hp": hardpoint of the parent
};

class CScrollControl : public CWinControl  // retail: ScrollControl
{
public:
    CScrollControl();
    ~CScrollControl() override;

    // A null mesh or hardpoint name leaves that part as it is. Without prevMesh the previous button
    // is not set up at all.
    void Init(char const* backMesh, Vector const* backOffset, char const* backHP,
              Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
              Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
              bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
              char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
              char const* thumbMesh, Vector const* newThumbOffset0, Vector const* newThumbOffset1,
              char const* newThumbHP0, char const* newThumbHP1, Vector const* newThumbMouse,
              bool newThumbNoMeshRender, int newMinRange, int newMaxRange, int newPageSize,
              bool newSliderBehavior, bool newNoZEnable);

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
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;
    void AddAttachOffset(Vector const* delta) override;

    // Moves the thumb to the current value. With an empty range or a value outside it the thumb
    // becomes invalid, and the bar is not drawn and takes no input.
    void UpdateThumb();
    // Moves all parts to the position of the control.
    void UpdateLayout();
    // Sets m_PageTowardMin from the side of the thumb that the mouse is on.
    void ChoosePageDirection(unsigned screenX, unsigned screenY);
    // One page towards the mouse, as long as the thumb has not reached it.
    void PageStep();
    // Moves the thumb to the point of its track that is nearest to the mouse.
    void DragThumb(unsigned screenX, unsigned screenY);
    // Sends WIN_NOTIFY_SCROLL_VALUE to the parent.
    void NotifyValue();

    // Sets the mouse areas to the size of the meshes.
    void PartHalfExtentsFromMeshes()
    {
        WinControlHalfExtentsFromMesh(&m_Back.MouseSize, &m_Back.Holder);
        WinControlHalfExtentsFromMesh(&m_Next.MouseSize, &m_Next.Holder);
        WinControlHalfExtentsFromMesh(&m_Prev.MouseSize, &m_Prev.Holder);
        WinControlHalfExtentsFromMesh(&m_ThumbMouse, &m_ThumbHolder);
    }
    int GetValue() const { return m_Value; }
    // Moves by lines button steps, negative towards the minimum. False for a slider, which ignores
    // the wheel.
    bool ScrollByWheel(int lines);

private:
    // One button step.
    void StepTowardMax();
    void StepTowardMin();
    // The part that the player holds with the mouse button. HELD_BACK pages towards the mouse.
    enum HeldPart
    {
        HELD_NONE,
        HELD_THUMB,
        HELD_BACK,
        HELD_NEXT,
        HELD_PREV
    };

    // Releases the mouse.
    void ReleasePart();

    ScrollControlPart m_Back;
    ScrollControlPart m_Next;         // "nextb_*"
    ScrollControlPart m_Prev;         // "prevb_*"
    CClientMeshHolder m_ThumbHolder;   // "thumb_mesh"
    Transform m_ThumbStart;           // place of the thumb at MinRange
    Transform m_ThumbEnd;             // place of the thumb at MaxRange
    Vector m_ThumbOffset0;            // "thumb_offset0"
    Vector m_ThumbOffset1;            // "thumb_offset1"
    Transform m_ThumbXform;           // place of the thumb now
    Vector m_ThumbMouse;              // "thumb_mouse"
    bool m_ThumbNoMeshRender; // "thumb_no_mesh_render"
    Transform m_ThumbHP0;             // "thumb_hp0"
    Transform m_ThumbHP1;             // "thumb_hp1"
public:
    int MinRange;                    // "min_range"
    int MaxRange;                    // "max_range"
private:
    int m_PageSize;                    // "page_size"
    int m_Value;
    int m_Step;                        // of the buttons
    bool m_SliderBehavior;   // "slider_behavior": a click on the back plate drags the thumb
    bool m_ThumbValid;
    float m_RepeatTime = 0.0f;         // time of the last step of a held part
    HeldPart m_Held;
    bool m_ThumbHover;
    bool m_NextHover;
    bool m_PrevHover;
    bool m_PageTowardMin = false;

    CScrollControl(CScrollControl const&) = delete;
    CScrollControl& operator=(CScrollControl const&) = delete;
};
