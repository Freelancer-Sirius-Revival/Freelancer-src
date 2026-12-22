// CUIListBoxBase: a CWin3D drawing up to 0x100 single-line FontString rows with a bevelled frame
// and optional row rules. Base of CUIListBox; also embedded twice in CNNLoadSave.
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

    // Replace the text of an existing row. index must not be negative.
    bool SetItemText(int index, wchar_t const* text);
    // Return zero for the no-selection index (NO_ITEM) and indices past the last item.
    int GetItemData(int index);
    // Append a row; its index, or NO_ITEM when full.
    int AddItem(wchar_t const* text, int data);

    // The row index of no row: no selection, no hover, AddItem on a full list.
    static int const NO_ITEM = -1;

    int HoverIndex;                         // NO_ITEM = none, rebuilt by Update from the cursor
    // Drawn with the pulse colour; this class never sets it (CNNLoadSave copies the hovered row
    // into it).
    int HighlightIndex;

    IFont* Font;                            // "ListText"
    float TextScale;
    static int const ROW_CAPACITY = 0x100;
    int ItemData[ROW_CAPACITY];             // never initialised by the constructor
    CFontStringChild* Items[ROW_CAPACITY];   // created on demand

    int FirstVisible;

    // The original has two floats here that the constructor zeroes, Update() advances by the
    // frame time and MouseOver() sets to 10.0f; nothing else reads them.

    float Width;                            // world units
    float Height;
    bool DrawFrame;
    bool DrawRowRules;
    bool Selectable;
    int ItemCount;
    int VisibleRows;
    int SelectedIndex;

private:
    // The shared body of SetItemText / AddItem.
    void SetRowText(int index, wchar_t const* text);
    // One row's text at origin (x, y in pixels), at most boxWidth pixels wide.
    void DrawRow(int index, float* origin, int boxWidth);

    CUIListBoxBase(CUIListBoxBase const&) = delete;
    CUIListBoxBase& operator=(CUIListBoxBase const&) = delete;
};

// The frame's dark and light RGB bytes.
extern ColorRGBA8 g_ListBoxShadeRGBA;
extern ColorRGBA8 g_ListBoxLightRGBA;
