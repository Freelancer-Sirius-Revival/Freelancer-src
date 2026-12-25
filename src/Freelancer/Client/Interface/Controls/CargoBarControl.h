// CCargoBarControl: a bar filled to used / capacity, with highlighted segments at both ends, a
// border and a "used/capacity" tool tip. Used for the cargo hold and for the health of equipment.
//
// Retail: freelancer.exe, class CargoBarControl.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>

class CCargoBarControl : public CWinControl  // retail: CargoBarControl
{
public:
    CCargoBarControl();

    // Lowest percentages of the green and the yellow colour.
    static constexpr int HEALTH_GREEN_PERCENT = 70;
    static constexpr int HEALTH_YELLOW_PERCENT = 30;

    // Colour for a remaining health in percent.
    static ColorRGBA8 HealthColour(int percent)
    {
        if (percent >= HEALTH_GREEN_PERCENT)
            return {0x4b, 0xc2, 0x30, 0xff};
        if (percent >= HEALTH_YELLOW_PERCENT)
            return {0xf5, 0xea, 0x26, 0xff};
        return {0xff, 0x26, 0x26, 0xff};
    }

    void Init(char const* meshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, bool newHorizontal, int newToolTip2IDs,
              ColorRGBA8 const& newColor, ColorRGBA8 const& newHighlightColor);

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    int GetHitPriority() const override;
    void RefreshAttachment() override;
    void GetAttachOrientation(Matrix* outOrientation) override;
    void GetAttachPosition(Vector* outPosition) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;

    void SetCapacity(float value) { m_Capacity = value; }
    void SetUsed(float value) { m_Used = value; }
    void SetHorizontal(bool value) { m_Horizontal = value; }
    void SetColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_Color = {r, g, b, a};
    }

private:
    int m_ToolTip2IDs;                  // "tooltip2", the text in front of "used/capacity"
    float m_Capacity;
    float m_Used;
    float m_TailSegment;
    float m_HeadSegment;
    ColorRGBA8 m_Color;
    ColorRGBA8 m_HighlightColor;
    bool m_Horizontal;
    bool m_Hovered;
    bool m_ToolTip;
    bool m_Border;
    bool m_Show;

private:
    CCargoBarControl(CCargoBarControl const&) = delete;
    CCargoBarControl& operator=(CCargoBarControl const&) = delete;
};

// Start values and text of a tool tip record (ToolTipHoverInfo.h).
struct ToolTipHoverInfo;
void ToolTipHoverInit(ToolTipHoverInfo* info);
void ToolTipHoverSetCaption(ToolTipHoverInfo* info, wchar_t const* text);
