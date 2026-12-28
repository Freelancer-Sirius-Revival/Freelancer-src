// CClientIMEFocus: drawing, creation and release.
//
// Retail: freelancer.exe, the client's IMEFocus.

#include "ClientIMEFocus.h"
#include "FLIMEInputBox.h"

#include "Common/ColorRGBA8.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontString.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/RenderPipeline.h"

#include <cstring>
#include <new>

namespace
{
    IFont* s_ConfirmPlayerFont = nullptr;
    CClientIMEFocus* s_ClientIMEFocus = nullptr;
    unsigned long s_IMEBackgroundKey = DACOM_CRC::GetCRC32("IMEbkground");
    unsigned long s_IMETextKey = DACOM_CRC::GetCRC32("IMEtext");

    void SwapFontAtlasMaterialKey(unsigned* outPrev, unsigned newKey)
    {
        unsigned const prev = FontAtlasMaterialKey();
        FontAtlasSetMaterialKey(newKey);
        *outPrev = prev;
    }

    // color is 0xAARRGGBB.
    ColorRGBA8 ToolbarColor(unsigned color)
    {
        return {(unsigned char)(color >> 16), (unsigned char)(color >> 8),
                (unsigned char)color, (unsigned char)(color >> 24)};
    }
} // namespace

IFont* ClientConfirmPlayerFont()
{
    if (s_ConfirmPlayerFont == nullptr)
        s_ConfirmPlayerFont = FindMenuFontImp("ConfirmPlayerText");
    return s_ConfirmPlayerFont;
}

unsigned long ClientIMEBackgroundKey()
{
    return s_IMEBackgroundKey;
}

unsigned long ClientIMETextKey()
{
    return s_IMETextKey;
}

// Retail: 0x00417790
void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey)
{
    SwapFontAtlasMaterialKey(outPrev, newKey);
}

// The background must be flushed before the text.
// Retail: 0x00563af0
void IMEFocusDrawPass()
{
    IMEFocus* const focus = IMEFocus::GetSingleton();
    if (focus == nullptr)
        return;
    if (focus->NumInputBoxes() == 0)
        return;

    Win3DPushProjection();
    Win3DSetOrtho2D();

    int savedMagFilter = 0;
    int savedMinFilter = 0;
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedMagFilter);
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MINFILTER, &savedMinFilter);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);

    SavedRenderState const depthFunc(DALib::g_Pipeline, D3DRS_ZFUNC, D3DCMP_ALWAYS);
    SavedRenderState const depthWrite(DALib::g_Pipeline, D3DRS_ZWRITEENABLE, FALSE);

    Win3DDisable(WIN3D_CULL_FACE);

    focus->Draw(nullptr);

    ScreenQuadFlush(DALib::g_Pipeline, s_IMEBackgroundKey);
    ScreenQuadFlush(DALib::g_Pipeline, s_IMETextKey);

    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedMagFilter);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedMinFilter);

    Win3DEnable(WIN3D_CULL_FACE);

    Win3DPopProjection();
}

CClientIMEFocus::CClientIMEFocus(HWND hwnd)
    : IMEFocus(hwnd)
    , m_ConfirmText(nullptr)
{
    m_ConfirmText = new CFontStringChild();
    m_ConfirmText->BindFont(ClientConfirmPlayerFont());
    m_ConfirmText->SetShadow(false);
}

// Retail: 0x00564170
CClientIMEFocus::~CClientIMEFocus()
{
    if (m_ConfirmText != nullptr)
    {
        m_ConfirmText->Release();
        m_ConfirmText = nullptr;
    }
}

// Retail: 0x00563e70
void CClientIMEFocus::DrawRect(int x1, int y1, int x2, int y2, DWORD color)
{
    // The rectangle moves left by the width of the text in composition.
    IMEInputBox* box = GetFocus();
    CFontStringChild* sizeProbe = static_cast<CFLIMEInputBox*>(box)->GetCompositionString();
    int sizeWH[2];
    sizeProbe->GetSize(sizeWH);
    int const left = x1 - sizeWH[0];
    int const right = x2 - sizeWH[0];

    ScreenQuadSetMaterialKey(s_IMEBackgroundKey);

    ScreenQuadRecord record;
    record.x0 = (float)left;
    record.y0 = (float)y1;
    record.x1 = (float)right;
    record.y1 = (float)y2;
    record.z = 1.0f;
    record.rhw = 1.0f;
    record.u0 = 0.0f;
    record.v0 = 0.0f;
    record.u1 = 1.0f;
    record.v1 = 1.0f;
    record.ColorBits = color;
    if (!ClipQuadX(record, 0.0f, (float)((int)g_RenderSurfaceWidth - 1), (float)(right - left + 1)) ||
        !ClipQuadY(record, 0.0f, (float)((int)g_RenderSurfaceHeight - 1), (float)(y2 - y1 + 1)))
        return;

    ScreenQuadBeginBatchFrame(&SCREEN_QUAD_DEFAULT_FRAME, SCREEN_QUAD_BLEND_OPAQUE, true);
    ScreenQuadAppendRecord(record);
}

// Retail: 0x00563cf0
void CClientIMEFocus::DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex const* layout,
                               unsigned count)
{
    // The background as a triangle fan, then the text in its middle.
    Win3DBegin(WIN3D_TRIANGLE_FAN);
    Win3DVertex3f(layout[0].x, layout[0].y, 0.0f);

    for (unsigned index = 1; index < count; ++index)
    {
        const IMEToolbarVertex* const entry = &layout[index];
        ColorRGBA8 const tint = ToolbarColor(entry->Color);
        Win3DColor3Ub(tint.r, tint.g, tint.b);

        Win3DVertex3f(entry->x, entry->y, 0.0f);

        unsigned nextIdx = (index == count - 1) ? 1u : (index + 1);
        const IMEToolbarVertex* const next = &layout[nextIdx];
        Win3DVertex3f(next->x, next->y, 0.0f);
    }

    Win3DEnd();

    unsigned prevMat = 0;
    SwapFontAtlasMaterialKey(&prevMat, (unsigned)s_IMETextKey);

    int posX = (int)layout[0].x;
    int posY = (int)layout[0].y;
    FontAtlasSetDrawColor(PackRGBA(ToolbarColor(color)));

    m_ConfirmText->SetText(text);
    int sizeWH[2];
    m_ConfirmText->GetSize(sizeWH);

    unsigned const originXBits =
        (unsigned)posX - ((unsigned)sizeWH[0] >> 1);
    unsigned const originYBits =
        (unsigned)posY - ((unsigned)sizeWH[1] >> 1);
    FontStringDrawOrigin origin;
    origin.x = (float)originXBits;
    origin.y = (float)originYBits;
    origin.Scale = 0.0f;
    m_ConfirmText->Paint(&origin, 0.0f, 0.0f);

    unsigned discard = 0;
    SwapFontAtlasMaterialKey(&discard, prevMat);
}

// Retail: 0x00564060
IMEFocus* EnsureClientIMEFocus()
{
    // The library stays loaded.
    if (LoadLibraryA("ImeUi.dll") == nullptr)
        return s_ClientIMEFocus;

    CClientIMEFocus* focus = new CClientIMEFocus(g_ClientGlobals.Window);
    s_ClientIMEFocus = focus;

    if (!focus->IsIMEAvailable())
    {
        delete focus;
        s_ClientIMEFocus = nullptr;
        return nullptr;
    }
    return focus;
}

// Retail: 0x005641d0
void ReleaseClientIMEFocus()
{
    delete s_ClientIMEFocus;
    s_ClientIMEFocus = nullptr;
}
