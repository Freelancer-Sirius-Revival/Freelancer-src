// CUIListBoxBase, a list of up to 0x100 lines of text with a frame.
//
// Retail: freelancer.exe, class ListBox.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CUIListBoxBase : public CWin3D  // retail: ListBox
{
public:
    CUIListBoxBase();
    ~CUIListBoxBase() override;

    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseOver(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // False when the row does not exist. index must not be negative.
    bool SetItemText(int index, wchar_t const* text);
    // 0 for NO_ITEM and past the last row.
    int GetItemData(int index) const;
    // Returns the index, or NO_ITEM when the list is full.
    int AddItem(wchar_t const* text, int data);

    static int const NO_ITEM = -1;

    int HoverIndex;                         // row under the mouse
    // Drawn in the pulse colour. Set by the owner.
    int HighlightIndex;

    IFont* Font;                            // "ListText"
    static int const ROW_CAPACITY = 0x100;
    int ItemData[ROW_CAPACITY];
    CFontStringChild* Items[ROW_CAPACITY];   // created on first use

    int FirstVisible;

    float Width;                            // in world units
    float Height;
    bool DrawFrame;
    bool DrawRowRules;
    bool Selectable;
    int ItemCount;
    int VisibleRows;
    int SelectedIndex;

private:
    void SetRowText(int index, wchar_t const* text);
    // Cuts the text at boxWidth pixels.
    void DrawRow(int index, float const* origin, int boxWidth);

    CUIListBoxBase(CUIListBoxBase const&) = delete;
    CUIListBoxBase& operator=(CUIListBoxBase const&) = delete;
};

// Colours of the frame.
extern ColorRGBA8 g_ListBoxShadeRGBA;
extern ColorRGBA8 g_ListBoxLightRGBA;
