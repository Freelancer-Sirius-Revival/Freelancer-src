// CUITextMsgButton: creation, caption layout, mouse handling and drawing of the PAGE_*.page text
// button. Declared in UITextMsgButton.h.
//
// Retail: freelancer.exe, class UITextMsgButton.

#include "UITextMsgButton.h"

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

// Variables and constants local to this file.
namespace
{
    // The caption's font bits of TextRenderAttributes::Packed: font style index 1.
    constexpr unsigned long CAPTION_FONT_BITS = 1ul << 3;

    // The bytes of TextRenderAttributes::Packed that hold the caption colour.
    enum CaptionColorByte
    {
        CAPTION_COLOR_BYTE_RED = 1,
        CAPTION_COLOR_BYTE_GREEN = 2,
        CAPTION_COLOR_BYTE_BLUE = 3,
    };

    // The idle caption attributes (the hover colour is computed per frame): the caption font
    // and the colour above it ([Interface] menu_button_text_colour).
    TextRenderAttributes s_TextMsgButtonIdleAttrs = {0xe0c38700ul | CAPTION_FONT_BITS};

    // The caption of a non-interactive button ([Interface] menu_button_disabled_text_colour).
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

    // The "<default>" style mesh.
    char const UI_TEXT_MSG_BUTTON_DEFAULT_STYLE[] =
        "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";

} // namespace

CUITextMsgButton::CUITextMsgButton()
    : m_Interactive(0)
    , m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
    , m_MessageArg(0)
{
    // m_Interactive, m_LocalWidth, m_LocalHeight, m_MessageArg and m_CaptionAttrs start at zero.
    m_CaptionAttrs.Packed = 0;
}

// Retail: 0x0059ce50
CUITextMsgButton::~CUITextMsgButton()
{
}

// Retail: 0x00599eb0
void CUITextMsgButton::SetPosition(Vector const* newPosition)
{
    // The style mesh sits at the button's centre: half the payload size along the control's
    // axes, scaled onto the z = -1 plane and written straight into CWinControl's Offset.
    CI3DMathEngine* const math = UIWidgetMathEngine();
    Vector half;
    half.x = m_LocalWidth * 0.5f;
    half.y = m_LocalHeight * -0.5f;
    half.z = 0.0f;
    Vector centre;
    math->TransformMatrix(centre, Placement.rotation, half);
    double const sumX = (double)centre.x + newPosition->x;
    double const sumY = (double)centre.y + newPosition->y;
    double const scale = -1.0 / newPosition->z;
    Offset.x = (float)(sumX * scale - newPosition->x);
    Offset.y = (float)(sumY * scale - newPosition->y);
    Offset.z = -1.0f - newPosition->z;
    CBaseRichTextWin::SetPosition(newPosition);
}

// Retail: 0x00599e00
void CUITextMsgButton::SetOrientation(Matrix const* newOrientation)
{
    // With a style mesh bound, the instance is reset to the identity
    // orientation and updated.
    CWinControl::SetOrientation(newOrientation);
    if (!m_MeshHolder.HasInstance())
        return;
    Matrix identity;
    MatrixSetIdentity(identity);
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.EngineInstance, &identity);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.EngineInstance, 0, nullptr);
}

// Reference both text lists so the button can restyle the caption without copying its body.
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

// A caption resource overrides the literal page text. The style selects the optional mesh.
// Retail: 0x00599f60
bool CUITextMsgButton::Create(CWin3D* newParent, void* data)
{
    bool const result = CRichTextWin::Create(newParent, nullptr);
    m_Interactive = 1;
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
            // Appends, with no trailing-paragraph trim here.
            LoadIDsIntoRdl((unsigned)payload->CaptionID, m_TextBodyList);
        }
        else
        {
            CTextNode text(payload->CaptionUTF16, -1);
            RdlAppendNode(m_TextBodyList, text.Clone());
        }
        m_MessageArg = payload->Command;
    }

    SetAlignMode(RICH_ALIGN_MIDDLE);

    // The style name is read only with a payload; without one the button gets no mesh, as for
    // the style "<none>".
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

// Rebuild the caption when the hover pulse or interaction state changes its colour.
// Retail: 0x0059a260
void CUITextMsgButton::Draw()
{
    // The caption follows three states: hovered (the pulse around the amber), idle and
    // non-interactive. Only the three colour bytes of m_CaptionAttrs are compared; a change
    // rebuilds the content.
    bool const hovered = Win3DGetHover() == this;
    ColorRGBA8 pulse = {0, 0, 0, 0};
    NNUIPulseBlendFrom(&pulse, g_NNPaletteAmber);
    unsigned char* const attrs = reinterpret_cast<unsigned char*>(&m_CaptionAttrs.Packed);

    bool relayout = false;
    if (m_Interactive != 0)
    {
        if (hovered)
        {
            if (attrs[CAPTION_COLOR_BYTE_RED] != pulse.r ||
                attrs[CAPTION_COLOR_BYTE_GREEN] != pulse.g ||
                attrs[CAPTION_COLOR_BYTE_BLUE] != pulse.b)
            {
                attrs[CAPTION_COLOR_BYTE_RED] = pulse.r;
                attrs[CAPTION_COLOR_BYTE_GREEN] = pulse.g;
                attrs[CAPTION_COLOR_BYTE_BLUE] = pulse.b;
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

    // The layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // g_UIPageLayoutFrames is set.
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);

    CBaseRichTextWin::Draw();
}

// Retail: 0x0059a240
void CUITextMsgButton::MouseEnter(Vector const* /*ray*/)
{
    if (m_Interactive != 0)
        PlayUIRolloverSound();
}

// Retail: 0x0059a3d0
bool CUITextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    // A single left press on an interactive button tells the parent and
    // is consumed.
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (m_Interactive == 0)
        return false;
    if (m_Parent != nullptr)
        m_Parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_MessageArg, 0);
    return true;
}

CWinfactory<CUITextMsgButton> g_UITextMsgButtonFactory("UITextMsgButton");
