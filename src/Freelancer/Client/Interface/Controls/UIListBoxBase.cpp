// CUIListBoxBase.
//
// Retail: freelancer.exe, class ListBox.

#include "UIListBoxBase.h"

#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "UIPulse.h"
#include "TextWin.h"
#include "Common/Graphics/OpenGL.h"

#include "DACOM/DACOM.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

ColorRGBA8 g_ListBoxShadeRGBA = {0x37, 0x49, 0x5a, 0xff};
ColorRGBA8 g_ListBoxLightRGBA = {0x9b, 0xcd, 0xff, 0xff};

namespace
{
    constexpr int DEFAULT_VISIBLE_ROWS = 0x10;

    // Dark at the top and left, light at the right and bottom.
    void DrawFrameLines(float left, float top, float right, float bottom)
    {
        Win3DBegin(WIN3D_LINES);
        Win3DColor3Ub(g_ListBoxShadeRGBA.r, g_ListBoxShadeRGBA.g, g_ListBoxShadeRGBA.b);
        Win3DVertex3f(left, top, 0.0f);
        Win3DVertex3f(right, top, 0.0f);
        Win3DVertex3f(left, top, 0.0f);
        Win3DVertex3f(left, bottom, 0.0f);
        Win3DColor3Ub(g_ListBoxLightRGBA.r, g_ListBoxLightRGBA.g, g_ListBoxLightRGBA.b);
        Win3DVertex3f(right, top, 0.0f);
        Win3DVertex3f(right, bottom, 0.0f);
        Win3DVertex3f(left, bottom, 0.0f);
        Win3DVertex3f(right, bottom, 0.0f);
        Win3DEnd();
    }
} // namespace

// Retail: 0x005a2100
CUIListBoxBase::CUIListBoxBase()
{
    for (unsigned index = 0; index < (unsigned)ROW_CAPACITY; ++index)
        Items[index] = nullptr;
    SelectedIndex = NO_ITEM;
    HoverIndex = NO_ITEM;
    HighlightIndex = NO_ITEM;
    ItemCount = 0;
    VisibleRows = DEFAULT_VISIBLE_ROWS;
    FirstVisible = 0;
    DrawFrame = true;
    DrawRowRules = false;
    Selectable = true;
    Font = FindMenuFontImp("ListText");
    if (Font == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: fonts.ini has no font ListText, which every list needs\n",
                __FILE__, __LINE__);
    }
}

// Retail: 0x005a1fe0
CUIListBoxBase::~CUIListBoxBase()
{
    for (unsigned index = ROW_CAPACITY; index != 0; --index)
    {
        CFontStringChild*& row = Items[index - 1];
        if (row != nullptr)
        {
            row->Release();
            row = nullptr;
        }
    }
}

// Retail: 0x005a26a0
bool CUIListBoxBase::HitTest(Vector const* ray)
{
    double const t = (double)Placement.translation.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - Placement.translation.x;
    double const deltaY = (double)Placement.translation.y - pointY;
    return deltaX >= 0.0 && deltaX <= Width && deltaY >= 0.0 && deltaY <= Height;
}

// Keeps the text objects for reuse.
// Retail: 0x005a2070
bool CUIListBoxBase::Create(CWin3D* newParent, void* /*Data*/)
{
    SelectedIndex = NO_ITEM;
    HoverIndex = NO_ITEM;
    HighlightIndex = NO_ITEM;
    ItemCount = 0;
    FirstVisible = 0;
    DrawRowRules = false;
    VisibleRows = DEFAULT_VISIBLE_ROWS;
    DrawFrame = true;
    Selectable = true;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

// Retail: 0x005a2230
void CUIListBoxBase::Update()
{
    CWin3D::Update();

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&Placement.translation, &screenX, &screenY);
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(Width, Height, Placement.translation.z, &screenWidth, &screenHeight);

    HoverIndex = NO_ITEM;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    if (cursorX < screenX || cursorX > screenWidth + screenX || cursorY < screenY ||
        cursorY > screenHeight + screenY)
        return;

    int const lineHeight = Font->GetLineHeight();
    int const row = (int)((cursorY - screenY) / lineHeight);
    if (row < 0)
        return;
    if (FirstVisible + row >= ItemCount)
        return;
    HoverIndex = FirstVisible + row;
}

void CUIListBoxBase::DrawRow(int index, float* origin, int boxWidth)
{
    ColorRGBA8 color = {0, 0, 0, 0};
    if (SelectedIndex == index)
    {
        color = g_NNPaletteAmber;
    }
    else if (HighlightIndex == index)
    {
        NNUIPulseBlend(&color);
    }
    else
    {
        color = g_HUDChromeColorRGBA;
    }
    FontAtlasSetDrawColor((unsigned)PackRGBA(color));

    CFontStringChild* const row = Items[index];
    if (row == nullptr)
        return;
    int textExtent[2] = {0, 0};
    Font->MeasureString(textExtent, row->GetText(), -1);
    int overflow = 0;
    if (textExtent[0] > boxWidth)
        overflow = textExtent[0] - boxWidth;
    float const overflowF = (float)overflow;
    row->Paint(origin, 0.0f, overflowF);
}

// Retail: 0x005a2360
void CUIListBoxBase::Draw()
{
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_TEXTURE2D);

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&Placement.translation, &screenX, &screenY);
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(Width, Height, Placement.translation.z, &screenWidth, &screenHeight);
    int const boxWidth = (int)floorf(screenWidth);

    // The first two are the place of the row, the last two keep the corner of the list.
    float origin[4] = {screenX, screenY, screenX, screenY};

    int index = FirstVisible;
    int end = FirstVisible + VisibleRows;
    if (end > ItemCount)
        end = ItemCount;
    for (; index < end; ++index)
    {
        DrawRow(index, origin, boxWidth);

        origin[1] += Font->GetLineHeight();
    }
    origin[0] = origin[2];
    origin[1] = origin[3];

    Win3DPushProjection();
    Win3DSetOrtho2D();

    float frameWidth = 0.0f;
    float frameHeight = 0.0f;
    TextWinProjectExtent(Width, Height, Placement.translation.z, &frameWidth, &frameHeight);
    float const left = origin[0];
    float const top = origin[1];
    float const right = frameWidth + left;
    float bottom = frameHeight + top;

    if (DrawFrame)
        DrawFrameLines(left, top, right, bottom);

    if (DrawRowRules)
    {
        int const lineHeight = Font->GetLineHeight();
        Win3DColor3Ub(g_ListBoxLightRGBA.r, g_ListBoxLightRGBA.g, g_ListBoxLightRGBA.b);
        Win3DBegin(WIN3D_LINES);
        if (VisibleRows >= 0)
        {
            int offset = 0;
            int rule = 0;
            do
            {
                bottom = offset + top;
                Win3DVertex3f(left, bottom, 0.0f);
                Win3DVertex3f(right, bottom, 0.0f);
                ++rule;
                offset += lineHeight;
            } while (rule <= VisibleRows);
        }
        Win3DEnd();
    }

    Win3DPopProjection();
    DrawChildren();
}

// Retail: 0x0059c8b0
void CUIListBoxBase::MouseOver(Vector const* /*Ray*/)
{
}

// A click beside the rows clears the selection. The parent is told in both cases.
// Retail: 0x005a2710
bool CUIListBoxBase::MouseEvent(Win3DMouseEvent const* event)
{
    if (!Selectable)
        return false;
    if (event->Action == WIN3D_MOUSE_RELEASE)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;

    SelectedIndex = HoverIndex;
    if (HoverIndex >= ItemCount)
        SelectedIndex = NO_ITEM;
    if (m_Parent == nullptr)
        return false;

    wchar_t const* text = nullptr;
    int const selected = SelectedIndex;
    if (selected >= 0 && selected < ItemCount && selected < ROW_CAPACITY && Items[selected] != nullptr)
        text = Items[selected]->GetText();

    unsigned const textArg = (unsigned)reinterpret_cast<uintptr_t>(text);
    if (event->Action == WIN3D_MOUSE_PRESS)
    {
        m_Parent->ProcessMessage(WIN_MSG_PRESS, textArg, (unsigned)SelectedIndex);
        return true;
    }
    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        m_Parent->ProcessMessage(WIN_MSG_DOUBLE_CLICK, textArg, (unsigned)SelectedIndex);
        return true;
    }
    return false;
}

void CUIListBoxBase::SetRowText(int index, wchar_t const* text)
{
    if (Items[index] == nullptr)
        Items[index] = new CFontStringChild();
    CFontStringChild* const row = Items[index];
    if (row == nullptr)
        return;
    row->BindFont(Font);
    row->SetText(text);
}

// Retail: 0x005a1eb0
bool CUIListBoxBase::SetItemText(int index, wchar_t const* text)
{
    if (index >= ItemCount)
        return false;
    if (index >= ROW_CAPACITY)
        return false;
    SetRowText(index, text);
    return true;
}

// Retail: 0x005a1f20
int CUIListBoxBase::GetItemData(int index)
{
    if (index == NO_ITEM)
        return 0;
    if (index >= ItemCount)
        return 0;
    if (index >= ROW_CAPACITY)
        return 0;
    return ItemData[index];
}

// Retail: 0x005a1f50
int CUIListBoxBase::AddItem(wchar_t const* text, int data)
{
    int const index = ItemCount;
    if (index >= ROW_CAPACITY)
        return NO_ITEM;
    ItemCount = index + 1;
    SetRowText(index, text);
    ItemData[index] = data;
    return index;
}
