// CUIScroll, a scroll bar, and CUICycle, two arrows that change a value.
//
// Retail: freelancer.exe, classes UIScroll and UICycle.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <vector>

struct TexShape;

// Coordinates of the control, y goes down from 0 to negative values.
struct ScrollHitRect
{
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    bool Hot = false;
};

// The value is the first visible position; it goes from RangeMin to RangeMax - Page. After each
// change the parent gets WIN_MSG_SCROLL and WIN_NOTIFY_SCROLL_VALUE.
class CUIScroll : public CWinControl
{
public:
    static constexpr char const* FACTORY_NAME = "UIScroll";

    CUIScroll();
    ~CUIScroll() override;

    // Also sends WIN_NOTIFY_HOVER to the parent.
    bool HitTest(Vector const* ray) override;
    // Adds Offset and m_ScrollOffset.
    void SetPosition(Vector const* newPosition) override;

    // payload is a UIPayloadScrollCycle*.
    bool Create(CWin3D* newParent, void* payload) override;

    void Update() override;
    void Draw() override;
    // Moves the thumb while it is dragged.
    void MouseOver(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // WIN_PROP_OFFSET, SCROLL_PROP_SET_RANGE, SCROLL_PROP_SET_VALUE and SCROLL_PROP_GET_VALUE.
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    // Places the arrows, the track and the thumb.
    void Relayout();
    void ClampValues();
    void SetRange(float minimum, float maximum);
    void GetRange(float* outMin, float* outMax) const;
    // The Set functions do not inform the parent.
    bool SetValue(float value);
    // Also the page that SCROLL_PROP_SET_RANGE restores.
    bool SetPage(float page);
    // Change per click on an arrow.
    bool SetStep(float step);
    // Negative lines scroll toward the minimum. The parent is informed as by a click on an arrow.
    void ScrollByWheel(int lines);
    // How far the left edge is to the right of the point under the ray.
    float GetOffsetFrom(Vector const* ray) const { return -RayToLocal(ray).x; }
    void SetSize(float width, float height);
    // Does not update m_InverseLayout.
    void SetScrollOffset(Vector const* offset);

    void SetStepMode(bool stepMode) { m_StepMode = stepMode; }
    // Has no effect on the thumb before the next Relayout.
    void SetPageField(float page) { m_Page = page; }
    void SetActiveField(bool active) { m_Active = active; }
    void SetCustomColorField(bool customColor) { m_Greyed = customColor; }

    float GetValue() const { return m_Value; }
    // Has no effect before the next Relayout.
    void SetHorizontal(bool horizontal) { m_Horizontal = horizontal; }
    bool IsHorizontal() const { return m_Horizontal; }

protected:
    // The arrow that is held down.
    enum ScrollPart
    {
        SCROLL_PART_NONE = -1,
        SCROLL_PART_UP = 0,      // or left
        SCROLL_PART_DOWN = 1     // or right
    };

    void DrawArrowVertical(ScrollHitRect const* rect, bool up);
    void DrawArrowHorizontal(ScrollHitRect const* rect, bool left);
    void BeginDraw();
    // Steps at a fixed rate, whatever the frame rate is, once m_RepeatTimer has run out.
    void RepeatHeldArrow();
    void PressArrowOrTrack(Vector const& local);
    void NotifyParent();
    // The point of the control's plane under the ray, in the control's coordinates.
    Vector RayToLocal(Vector const* ray) const;

    bool m_Active;                     // takes input
    bool m_Greyed;                     // drawn in grey, but it still takes input
    float m_Width;
    float m_Height;
    ScrollHitRect m_TopArrow;          // or left
    ScrollHitRect m_BottomArrow;       // or right
    ScrollHitRect m_TrackBefore;
    ScrollHitRect m_TrackAfter;
    ScrollHitRect m_Thumb;
    std::vector<ScrollHitRect*> m_HitRects;
    float m_ArrowSize;                  // space between the arrows and the track
    bool m_StepMode;                   // moves in whole steps, the thumb has a fixed length
    ScrollPart m_DragPart;
    // Seconds until the held arrow repeats.
    float m_RepeatTimer;
    float m_RangeMin;
    float m_RangeMax;
    float m_Value;
    float m_Page;                       // size of the visible part
    float m_Step;                       // change per click on an arrow
    bool m_Dragging;
    float m_DragOffset;
    Transform m_InverseLayout;          // inverse of Placement
    ColorRGBA8 m_Color;                 // what the mouse is on pulses from it
    Vector m_ScrollOffset;
    float m_DefaultPage;                // see SCROLL_PROP_SET_RANGE
    bool m_Horizontal;
};

// The draw function has only the arrows.
class CUICycle : public CUIScroll
{
public:
    static constexpr char const* FACTORY_NAME = "UICycle";

    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
};

// Unloads the textures of the scroll bars.
void UIScrollClearShapes();
