// CCargoBarControl: the hold bar of the NeuroNet inventory and dealer windows and the HUD cargo
// gauge. A quad strip filled to m_Used / m_Capacity with highlighted head and tail segments, a
// border and a "used/capacity" tooltip.
//
// Retail: freelancer.exe, class CargoBarControl.

#pragma once

// Built by the "CargoBarControl" WinFactory and directly by CWinControl::CreateCargoBarControl.
//
// "color" and "color_highlight" are RGBA bytes; the constructor sets the highlight to
// 0xff,0xff,0,0xff.

#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>

class CCargoBarControl : public CWinControl  // retail: CargoBarControl
{
public:
    CCargoBarControl();

    // The lowest health percentages HealthColour draws green and yellow.
    static constexpr int HEALTH_GREEN_PERCENT = 70;
    static constexpr int HEALTH_YELLOW_PERCENT = 30;

    // Inventory and repair both show remaining health as a percentage.
    static ColorRGBA8 HealthColour(int percent)
    {
        if (percent >= HEALTH_GREEN_PERCENT)
            return {0x4b, 0xc2, 0x30, 0xff}; // green
        if (percent >= HEALTH_YELLOW_PERCENT)
            return {0xf5, 0xea, 0x26, 0xff}; // yellow
        return {0xff, 0x26, 0x26, 0xff}; // red
    }

    // The argument list of CWinControl::CreateCargoBarControl after the name.
    void Init(char const* meshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char newHorizontal, int newToolTip2IDs,
              ColorRGBA8 const& newColor, ColorRGBA8 const& newHighlightColor);

    // --- Win3D / WinControl overrides ---
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    int GetHitPriority() override;
    void RefreshAttachment() override;
    void GetAttachOrientation(Matrix* outOrientation) override;
    void GetAttachPosition(Vector* outPosition) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    void SetCapacity(float value) { m_Capacity = value; }
    void SetUsed(float value) { m_Used = value; }
    void SetHorizontal(unsigned char value) { m_Horizontal = value; }
    // The bar colour bytes, RGBA in order.
    void SetColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_Color = {r, g, b, a};
    }

private:
    int m_ToolTip2IDs;                  // "tooltip2", the "%s %d/%d" caption prefix
    float m_Capacity;
    float m_Used;
    float m_TailSegment;
    float m_HeadSegment;
    ColorRGBA8 m_Color;
    ColorRGBA8 m_HighlightColor;
    unsigned char m_Horizontal;
    unsigned char m_Hovered;
    unsigned char m_ToolTip;
    // The original has a byte here that WIN_NOTIFY_HIGHLIGHT sets and WIN_NOTIFY_UNHIGHLIGHT
    // clears; nothing reads it.
    unsigned char m_Border;
    unsigned char m_Show;

private:
    CCargoBarControl(CCargoBarControl const&) = delete;
    CCargoBarControl& operator=(CCargoBarControl const&) = delete;
};

// Set-up of the tooltip hover record (ToolTipHoverInfo.h) at each hover site: the per-site start
// values after construction and the caption copy. Construction and teardown are the record's own
// ctor / dtor. CNNInventory's SetProperty uses these too.
struct ToolTipHoverInfo;
void ToolTipHoverInit(ToolTipHoverInfo* info);
void ToolTipHoverSetCaption(ToolTipHoverInfo* info, wchar_t const* text);
