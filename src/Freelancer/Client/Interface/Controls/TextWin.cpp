// CTextWin: creation, hit test, drawing and text setting of a single FontString window.
// Declared in TextWin.h.
//
// Retail: freelancer.exe, class TextWin.

#include "TextWin.h"

#include "Common/CmnMisc.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Graphics/OpenGL.h"
#include "Core/GameOptions.h"
#include "UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"

#include <math.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // TextWinProjectExtent projects a box nearer than this at a depth of one.
    constexpr double MIN_PROJECTION_DEPTH = 0.001;
} // namespace

CTextWin::CTextWin()
{
    m_ColorIdle = {0, 0, 0, 0};
    m_ColorPulse = {0, 0, 0, 0};
    m_BackgroundColor = {0, 0, 0, 0};
    m_ColorInactive = {0, 0, 0, 0};
}

// Retail: 0x005a1af0
CTextWin::~CTextWin()
{
    // The text cleared and the CWin3D Destroy body inlined.
    m_Text.ClearContents();
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    CWin3D::Unregister(this);
}

// Retail: 0x004b51d0
bool CTextWin::HitTest(Vector const* ray)
{
    // The ray's point at this object's depth must sit inside [x, x + width] and
    // [y - height, y]. The y product is rounded to float; the x difference stays double.
    double const t = (double)Placement.translation.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - Placement.translation.x;
    if (deltaX < 0.0)
        return false;
    if (!(deltaX <= m_Width))
        return false;
    double const deltaY = (double)Placement.translation.y - pointY;
    if (deltaY < 0.0)
        return false;
    if (!(deltaY <= m_Height))
        return false;
    return true;
}

// Retail: 0x004b5180
bool CTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    return true;
}

// Release the text before destroying children and unregistering the window.
// Retail: 0x005a1c10
void CTextWin::Destroy()
{
    m_Text.ClearContents();
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    CWin3D::Unregister(this);
}

// Project the text box into screen pixels. Only an enabled window under the mouse uses the pulse
// colour.
// Retail: 0x005a1d40
void CTextWin::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;

    // Under the mouse the pulse built around m_ColorPulse; otherwise the idle colour, or the
    // inactive colour when m_Enabled is clear. The pulse is computed either way.
    bool const hover = Win3DGetHover() == this;
    ColorRGBA8 pulsed = {0, 0, 0, 0};
    NNUIPulseBlendFrom(&pulsed, m_ColorPulse);
    ColorRGBA8 color = m_ColorInactive;
    if (m_Enabled)
        color = hover ? pulsed : m_ColorIdle;
    FontAtlasSetDrawColor((unsigned)PackRGBA(color));

    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, Placement.translation.z, &screenWidth, &screenHeight);
    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&Placement.translation, &screenX, &screenY);

    FontStringDrawOrigin origin;
    origin.x = screenX;
    origin.y = screenY;
    origin.Scale = screenWidth;
    origin.Height = screenHeight;
    origin.HorizontalAlign = m_HorizontalAlign;
    origin.VerticalAlign = FONT_ALIGN_START;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);
}

void CTextWin::DrawTextBackground(float screenX, float screenY) const
{
    // The corner is floored to whole pixels; the box is 3 by 2 pixels larger than the text.
    float const padW = m_Width + 3.0f;
    float const padH = m_Height + 2.0f;
    float const x0 = (float)floor((double)screenX);
    float const y0 = (float)floor((double)screenY);
    float const x1 = x0 + padW;
    float const y1 = y0 + padH;

    Win3DPushProjection();
    Win3DSetOrtho2D();

    Win3DColor4Ubv(m_BackgroundColor);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f(x0, y0, 0.0f);
    Win3DVertex3f(x1, y0, 0.0f);
    Win3DVertex3f(x1, y1, 0.0f);
    Win3DVertex3f(x0, y1, 0.0f);
    Win3DEnd();

    Win3DColor4Ubv(g_HUDChromeColorRGBA);
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(x0, y0, 0.0f);
    Win3DVertex3f(x1, y0, 0.0f);
    Win3DVertex3f(x1, y1, 0.0f);
    Win3DVertex3f(x0, y1, 0.0f);
    Win3DEnd();

    Win3DPopProjection();
}

// Retail: 0x005a1cb0
void CTextWin::SetText(wchar_t const* newText)
{
    m_Text.SetText(newText);
}

// Retail: 0x005a1c50
void CTextWin::InitTextDefaults()
{
    m_DrawBackground = false;
    m_Enabled = true;
    m_HorizontalAlign = FONT_ALIGN_START;
    m_TextScale = 0.002f;
    m_ColorIdle = g_NNPaletteCyan;
    m_ColorPulse = g_NNPaletteAmber;
    m_ColorInactive = g_NNPaletteGrey;
}

// Retail: 0x005a1cc0
void CTextWin::SetFont(char const* fontName, float scale)
{
    // The call does not look at the child slot's kind byte: a FontString child binds the font,
    // a NumberString child takes it as its face key; both go through the same virtual.
    m_Text.SetFont(FindMenuFontImp(fontName));
    m_TextScale = scale;
}

// Project the box at the absolute depth, substituting a depth of one below 0.001.
// Retail: 0x004176c0
void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight)
{
    CSpaceCamera const* const cam = Win3DGetCamera();
    double depth = fabs((double)z);
    if (depth < MIN_PROJECTION_DEPTH)
        depth = 1.0;
    double const nearOverDepth = (double)cam->ZNear / depth;
    double const invNear = 1.0 / (double)cam->ZNear;
    *outWidth = static_cast<float>((double)cam->XScale * invNear * nearOverDepth * width);
    *outHeight = static_cast<float>(-(invNear * cam->YScale * nearOverDepth * height));
}

// Return the screen origin if the camera cannot project the point.
// Retail: 0x00417730
void TextWinProjectPoint(Vector const* world, float* outX, float* outY)
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    if (!AsCamera(Win3DGetCamera())->Project(&x, &y, &z, world))
    {
        x = 0.0f;
        y = 0.0f;
    }
    *outX = x;
    *outY = y;
}
