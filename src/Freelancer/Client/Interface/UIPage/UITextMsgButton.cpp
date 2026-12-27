// CUITextMsgButton.
//
// Retail: freelancer.exe, class UITextMsgButton.

#include "UITextMsgButton.h"

#include "Common/ColorRGBA8.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Fonts/IDsRdl.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/UIPulse.h"
#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"
#include "NeuroNet/Chat/ChatInit.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "Common/DecompExtended.h"

#include <string.h>

namespace
{
    // Font 1 in TextRenderAttributes::Packed.
    constexpr unsigned long CAPTION_FONT_BITS = 1ul << 3;

    // [Interface] menu_button_text_colour.
    TextRenderAttributes s_TextMsgButtonIdleAttrs = {0xe0c38700ul | CAPTION_FONT_BITS};

    // [Interface] menu_button_disabled_text_colour.
    TextRenderAttributes s_TextMsgButtonInactiveAttrs = {0x80808000ul | CAPTION_FONT_BITS};

    const DecompExtended::Key TEXT_MSG_BUTTON_KEYS[] = {
        DecompExtended::Colour("Interface", "menu_button_text_colour",
                             &s_TextMsgButtonIdleAttrs.Packed, DecompExtended::Rgb(135, 195, 224),
                             DecompExtended::COLOUR_XRGB, DecompExtended::SIDE_CLIENT,
                             "Start menu button text colour "
                             "when the pointer is elsewhere."),
        DecompExtended::Colour("Interface", "menu_button_disabled_text_colour",
                             &s_TextMsgButtonInactiveAttrs.Packed,
                             DecompExtended::Rgb(128, 128, 128), DecompExtended::COLOUR_XRGB,
                             DecompExtended::SIDE_CLIENT,
                             "Text colour for disabled "
                             "start menu buttons."),
    };

    DecompExtended::Registration s_TextMsgButtonKeysRegistration(TEXT_MSG_BUTTON_KEYS);

    char const UI_TEXT_MSG_BUTTON_DEFAULT_STYLE[] =
        "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";

} // namespace

CUITextMsgButton::CUITextMsgButton()
    : m_Interactive(false)
    , m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
    , m_MessageArg(0)
{
    m_CaptionAttrs.Packed = 0;
}

// Retail: 0x0059ce50
CUITextMsgButton::~CUITextMsgButton()
{
}

// Retail: 0x00599eb0
void CUITextMsgButton::SetPosition(Vector const* newPosition)
{
    // The mesh is at the centre of the button, on the plane z = -1.
    Vector const half = {m_LocalWidth * 0.5f, m_LocalHeight * -0.5f, 0.0f};
    Vector const centre = RotateVector(Placement.rotation, half) + *newPosition;
    Offset = centre * (-1.0f / newPosition->z) - *newPosition;
    Offset.z = -1.0f - newPosition->z;
    CBaseRichTextWin::SetPosition(newPosition);
}

// Retail: 0x00599e00
void CUITextMsgButton::SetOrientation(Matrix const* newOrientation)
{
    CWinControl::SetOrientation(newOrientation);
    if (!m_MeshHolder.HasInstance())
        return;
    Matrix identity;
    MatrixSetIdentity(identity);
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &identity);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, 0.0f);
}

// Retail: 0x0059a110
void CUITextMsgButton::ApplyCaptionLayout()
{
    ClearContent();

    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    AppendNode(justify);

    CRDLRefNode captionRef(m_CaptionBodyList);
    AppendNode(captionRef);

    CStyleNode style(TEXT_STYLE_BUTTON);
    AppendNode(style);

    CTRANode tra(m_CaptionAttrs, TEXT_ATTR_COLOR_MASK, 0);
    AppendNode(tra);

    CRDLRefNode textRef(m_TextBodyList);
    AppendNode(textRef);
}

// Retail: 0x00599f60
bool CUITextMsgButton::Create(CWin3D* newParent, void* data)
{
    bool const result = CRichTextWin::Create(newParent, nullptr);
    m_Interactive = true;
    m_CaptionAttrs = s_TextMsgButtonIdleAttrs;

    UIPayloadTextMsgButton const* const payload =
        static_cast<UIPayloadTextMsgButton const*>(data);
    if (payload != nullptr)
    {
        m_LocalWidth = payload->Right;
        m_NormWidth = payload->Right;
        m_LocalHeight = payload->Bottom;
        m_NormHeight = payload->Bottom;

        if (payload->CaptionID != 0)
        {
            LoadIDsIntoRdl((unsigned)payload->CaptionID, m_TextBodyList);
        }
        else
        {
            CTextNode text(payload->CaptionUTF16, -1);
            m_TextBodyList.Append(text);
        }
        m_MessageArg = payload->Command;
    }

    SetAlignMode(RICH_ALIGN_MIDDLE);

    char const* const styleName = (payload != nullptr) ? payload->StyleName : nullptr;
    if (styleName != nullptr && strcmp(styleName, "<none>") != 0)
    {
        if (strcmp(styleName, "<default>") == 0)
            SetMesh(UI_TEXT_MSG_BUTTON_DEFAULT_STYLE, nullptr);
        else
            SetMesh(styleName, nullptr);
    }

    ApplyCaptionLayout();
    return result;
}

// Retail: 0x0059a260
void CUITextMsgButton::Draw()
{
    bool const hovered = Win3DGetHover() == this;
    ColorRGBA8 pulse = {0, 0, 0, 0};
    NNUIPulseBlendFrom(&pulse, g_NNPaletteAmber);

    bool relayout = false;
    if (m_Interactive)
    {
        if (hovered)
        {
            unsigned long const color = PackRGBA(pulse) << 8;
            if ((m_CaptionAttrs.Packed & TEXT_ATTR_COLOR_MASK) != color)
            {
                m_CaptionAttrs.Packed = (m_CaptionAttrs.Packed & ~TEXT_ATTR_COLOR_MASK) | color;
                relayout = true;
            }
        }
        else if (((m_CaptionAttrs.Packed ^ s_TextMsgButtonIdleAttrs.Packed) &
                  TEXT_ATTR_COLOR_MASK) != 0)
        {
            m_CaptionAttrs = s_TextMsgButtonIdleAttrs;
            relayout = true;
        }
    }
    else if (((m_CaptionAttrs.Packed ^ s_TextMsgButtonInactiveAttrs.Packed) &
              TEXT_ATTR_COLOR_MASK) != 0)
    {
        m_CaptionAttrs = s_TextMsgButtonInactiveAttrs;
        relayout = true;
    }
    if (relayout)
        ApplyCaptionLayout();

    if (g_UIPageLayoutFrames)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);

    CBaseRichTextWin::Draw();
}

// Retail: 0x0059a240
void CUITextMsgButton::MouseEnter(Vector const* /*ray*/)
{
    if (m_Interactive)
        PlayUIRolloverSound();
}

// Retail: 0x0059a3d0
bool CUITextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (!m_Interactive)
        return false;
    if (m_Parent != nullptr)
        m_Parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_MessageArg, 0);
    return true;
}

namespace
{
    CWinfactory<CUITextMsgButton> s_UITextMsgButtonFactory("UITextMsgButton");
} // namespace
