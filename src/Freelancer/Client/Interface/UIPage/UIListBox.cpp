// CUIListBox.
//
// Retail: freelancer.exe, class UIListBox.

#include "UIListBox.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIListBox::CUIListBox()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
}

// Retail: 0x0059ce00
CUIListBox::~CUIListBox()
{
}

// Retail: 0x0059a490
bool CUIListBox::Create(CWin3D* newParent, void* payload)
{
    SelectedIndex = -1;
    HoverIndex = -1;
    HighlightIndex = -1;
    ItemCount = 0;
    VisibleRows = 16;
    FirstVisible = 0;
    DrawFrame = true;
    DrawRowRules = false;
    Selectable = true;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    if (payload == nullptr)
        return true;

    UIPayloadBounds const* desc = static_cast<UIPayloadBounds const*>(payload);
    m_LocalWidth = desc->Right;
    Width = desc->Right;
    m_LocalHeight = desc->Bottom;
    Height = desc->Bottom;
    return true;
}

// Retail: 0x0059a530
void CUIListBox::SetTransform(Transform const* newXform)
{
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&Placement.rotation, newXform->translation.z, m_LocalWidth, m_LocalHeight, &Width,
                          &Height);
}

// Retail: 0x0059a6a0
void CUIListBox::Draw()
{
    if (g_UIPageLayoutFrames)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CUIListBoxBase::Draw();
}

CWinfactory<CUIListBox> g_UIListBoxFactory("UIListBox");
