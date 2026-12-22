// CTextWin.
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

namespace
{
    // Smaller depths count as 1.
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
    m_Text.ClearContents();
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    CWin3D::Unregister(this);
}

// Retail: 0x004b51d0
bool CTextWin::HitTest(Vector const* ray)
{
    double const t = (double)Placement.translation.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - Placement.translation.x;
    double const deltaY = (double)Placement.translation.y - pointY;
    return deltaX >= 0.0 && deltaX <= m_Width && deltaY >= 0.0 && deltaY <= m_Height;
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

// Retail: 0x005a1c10
void CTextWin::Destroy()
{
    m_Text.ClearContents();
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    CWin3D::Unregister(this);
}

// Retail: 0x005a1d40
void CTextWin::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (!HasFlag(WIN3D_VISIBLE))
        return;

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
    // 3 x 2 pixels larger than the text.
    float const padW = m_Width + 3.0f;
    float const padH = m_Height + 2.0f;
    float const x0 = floorf(screenX);
    float const y0 = floorf(screenY);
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
    m_Text.SetFont(FindMenuFontImp(fontName));
    m_TextScale = scale;
}

// Retail: 0x004176c0
void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight)
{
    CSpaceCamera const* const cam = Win3DGetCamera();
    double depth = fabs(z);
    if (depth < MIN_PROJECTION_DEPTH)
        depth = 1.0;
    double const nearOverDepth = cam->ZNear / depth;
    double const invNear = 1.0 / cam->ZNear;
    *outWidth = (float)(cam->XScale * invNear * nearOverDepth * width);
    *outHeight = (float)-(cam->YScale * invNear * nearOverDepth * height);
}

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
