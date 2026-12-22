// CUIStaticText.
//
// Retail: freelancer.exe, class UIStaticText.

#include "UIStaticText.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIStaticText::CUIStaticText()
    : m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
{
}

// Retail: 0x0059cda0
CUIStaticText::~CUIStaticText()
{
}

// Retail: 0x00599ac0
bool CUIStaticText::Create(CWin3D* newParent, void* payload)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    InitTextDefaults();

    Flags &= ~WIN3D_ACTIVE;
    m_Width = 0.1f;
    m_Height = 0.1f;
    m_DrawBackground = false;
    SetText(L"StaticText");

    if (payload == nullptr)
        return true;

    UIPayloadText const* textPayload = static_cast<UIPayloadText const*>(payload);
    m_LocalWidth = textPayload->Right;
    m_Width = textPayload->Right;
    m_LocalHeight = textPayload->Bottom;
    m_Height = textPayload->Bottom;
    SetText(textPayload->CaptionUTF16);
    m_BackgroundColor = {0, 0, 0, 0xff};
    return true;
}

// Retail: 0x00599b70
void CUIStaticText::SetTransform(Transform const* newXform)
{
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    UIWidgetProjectExtent(&newXform->rotation, newXform->translation.z, m_LocalWidth, m_LocalHeight,
                          &m_Width, &m_Height);
}

// Retail: 0x00599ce0
void CUIStaticText::Draw()
{
    if (g_UIPageLayoutFrames)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);
    CTextWin::Draw();
}

CWinfactory<CUIStaticText> g_UIStaticTextFactory("UIStaticText");
