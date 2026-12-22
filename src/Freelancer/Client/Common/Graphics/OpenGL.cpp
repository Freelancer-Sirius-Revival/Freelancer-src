// The OpenGL immediate-mode emulator (glBegin / glVertex / glEnd on the IRenderPipeline) with the
// glClear translation, the camera apply and the modelview bind, and at the end of the file the
// fuzzy-line drawers with their vector helpers and the clear to a byte colour. Declared in
// OpenGL.h.
//
// Retail: freelancer.exe, Client\cmn\OpenGL.cpp.

#include "OpenGL.h"

#include "Core/GameOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"    // WidescreenHUDShearModelview
#include "Common/ClientMath.h"
#include "Interface/Win3D.h"

#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"      // Render::PipelineState
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    constexpr D3DRENDERSTATETYPE RS_Z_ENABLE = D3DRS_ZENABLE;
    constexpr D3DRENDERSTATETYPE RS_Z_WRITE_ENABLE = D3DRS_ZWRITEENABLE;
    constexpr D3DRENDERSTATETYPE RS_SRC_BLEND = D3DRS_SRCBLEND;
    constexpr D3DRENDERSTATETYPE RS_DEST_BLEND = D3DRS_DESTBLEND;
    constexpr D3DRENDERSTATETYPE RS_Z_FUNC = D3DRS_ZFUNC;
    constexpr D3DRENDERSTATETYPE RS_CULL_MODE = D3DRS_CULLMODE;
    constexpr D3DRENDERSTATETYPE RS_ALPHA_BLEND_ENABLE = D3DRS_ALPHABLENDENABLE;
    constexpr D3DRENDERSTATETYPE RS_CLIPPING = D3DRS_CLIPPING;
    constexpr D3DRENDERSTATETYPE RS_LIGHTING = D3DRS_LIGHTING;
    constexpr D3DRENDERSTATETYPE RS_COLOR_VERTEX = D3DRS_COLORVERTEX;
    constexpr D3DRENDERSTATETYPE RS_DIFFUSE_MATERIAL_SOURCE = D3DRS_DIFFUSEMATERIALSOURCE;

    // D3DTSS_*, the six the two tables below drive.
    enum Win3DStageState
    {
        TSS_COLOR_OP   = 1,
        TSS_COLOR_ARG1 = 2,
        TSS_COLOR_ARG2 = 3,
        TSS_ALPHA_OP   = 4,
        TSS_ALPHA_ARG1 = 5,
        TSS_ALPHA_ARG2 = 6
    };

    // One entry per Win3DStageState.
    const int STAGE_TABLE_SIZE = TSS_ALPHA_ARG2 - TSS_COLOR_OP + 1;

    // What a textured stage is set to: MODULATE of the texture against the vertex diffuse, on
    // both colour and alpha.
    const int STAGE_TEXTURED[STAGE_TABLE_SIZE] = {D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE,
                                                  D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE};

    // What an untextured stage is set to: DISABLE.
    const int STAGE_DISABLED[STAGE_TABLE_SIZE] = {D3DTOP_DISABLE, D3DTA_TEXTURE, D3DTA_CURRENT,
                                                  D3DTOP_DISABLE, D3DTA_TEXTURE, D3DTA_CURRENT};

    // XYZ | DIFFUSE | TEX1.
    const unsigned WIN3D_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

    const int MAX_VERTICES = 0x3000;
    const int MAX_INDICES = 0x3000;

    // The quad path caps the index count it will triangulate.
    const unsigned MAX_QUAD_INDICES = 0xaaa;

    // Accumulate vertices and 16-bit indices in paired buffers.
    struct Win3DVertex
    {
        float         x;
        float         y;
        float         z;
        unsigned long Diffuse;
        float         u;
        float         v;
    };
    static_assert(sizeof(Win3DVertex) == 0x18, "the FVF 0x142 vertex is 24 bytes");

    Win3DVertex   s_Vertices[MAX_VERTICES];
    unsigned short s_Indices[MAX_INDICES];

    // s_PrimitiveMode outside a Win3DBegin / Win3DEnd pair.
    const int NO_PRIMITIVE_MODE = -1;

    int           s_PrimitiveMode = NO_PRIMITIVE_MODE;
    int           s_VertexCount = 0;
    int           s_IndexCount = 0;
    bool          s_BufferLocked = false;

    // The current vertex attributes. Only the colour setters write the colour.
    unsigned long s_CurrentColour = 0;
    float         s_CurrentU = 0.0f;
    float         s_CurrentV = 0.0f;

    // Whether a texture is bound, and which.
    unsigned char    s_TextureBound = 0;
    RpTextureHandle* s_BoundTexture = nullptr;

    // The lighting flag Win3DEnd installs while it draws.
    unsigned char s_Lighting = 0;

    // The cached render state the setters below re-apply alongside the one they change. The
    // initial values are the same ones Win3DResetState restores.
    int           s_AlphaBlendEnable = 0;
    int           s_SrcBlend = WIN3D_BLEND_ONE;
    int           s_DestBlend = WIN3D_BLEND_ONE;
    unsigned char s_DepthTest = 1;
    bool          s_DepthWrite = true;
    int           s_DepthFunc = D3DCMP_LESSEQUAL;

    // The pipeline-state id the projection setter asks about. Non-zero means the pipeline wants
    // one combined modelview rather than a separate world and view.
    const int PIPELINE_STATE_VIEWSPACE = Render::PIPELINE_STATE_VIEWSPACE_LIGHTS;

    // No projection cached (and, for the saved kind, nothing saved).
    const int PROJECTION_KIND_NONE = 0;

    // The only kind the ortho setter stores, so it doubles as "an ortho projection is
    // installed".
    const int PROJECTION_KIND_ORTHO = 2;

    const int PROJECTION_PARAM_COUNT = 6;

    // The depth range of the 2D ortho projections.
    const float ORTHO_2D_NEAR = -1.0f;
    const float ORTHO_2D_FAR = 1.0f;

    // Starts true, so the cache is on from the start.
    bool          s_ProjectionCacheEnabled = true;

    int   s_ProjectionKind = PROJECTION_KIND_NONE;
    float s_ProjectionParams[PROJECTION_PARAM_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    // The perspective setter's own cache kind, sharing the ortho cache but only ever comparing /
    // storing the first four slots.
    const int PROJECTION_KIND_PERSPECTIVE = 1;

    // Win3DPushProjection's shadow copy: the saved cache kind (PROJECTION_KIND_NONE = "nothing
    // saved" / "matrix path"), the saved cache params, and the raw projection matrix saved when
    // the cache is off.
    int   s_SavedProjectionKind = PROJECTION_KIND_NONE;
    float s_SavedProjectionParams[PROJECTION_PARAM_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float s_SavedProjectionMatrix[16] = {};

    // The last viewport Win3DSetViewport installed, kept only for Win3DGetViewport. The stored
    // Y is the flipped origin.
    int s_ViewportLeft = 0;
    int s_ViewportFlippedTop = 0;
    int s_ViewportWidth = 0;
    int s_ViewportHeight = 0;

    // No function in OpenGL.cpp tests the pipeline for null before calling through it.
    IRenderPipeline* GetPipeline()
    {
        return DALib::g_Pipeline;
    }

    void ApplyStageTable(IRenderPipeline* pipe, int stage, const int* table)
    {
        // The entries are the Win3DStageState values in order.
        for (int i = 0; i < STAGE_TABLE_SIZE; ++i)
            pipe->SetTextureStageState(stage, TSS_COLOR_OP + i, table[i]);
    }

    // Decides what the two texture stages should be doing, given whether a texture
    // is bound and whether the pipeline still recognises it.
    // Retail: 0x00421290
    void ApplyTextureStages()
    {
        IRenderPipeline* const pipe = GetPipeline();

        if (s_TextureBound == 0)
        {
            pipe->SetTextureStageTexture(0, nullptr);
            ApplyStageTable(pipe, 0, STAGE_DISABLED);
            return;
        }

        // A handle the pipeline no longer knows leaves the stage disabled, which is what stops a
        // freed texture from being drawn with.
        const Genresult known = pipe->IsTexture(s_BoundTexture);
        if (known != GR_OK)
        {
            pipe->SetTextureStageTexture(0, nullptr);
            ApplyStageTable(pipe, 0, STAGE_DISABLED);
            // The stale handle is dropped; the bound flag stays set.
            s_BoundTexture = nullptr;
            return;
        }

        pipe->SetTextureStageTexture(0, s_BoundTexture);

        // D3DTSS_TEXCOORDINDEX is set to 0 before the table runs.
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        ApplyStageTable(pipe, 0, STAGE_TEXTURED);

        // A valid stage 0 texture ends the chain at stage 1.
        ApplyStageTable(pipe, 1, STAGE_DISABLED);
    }

    const float COLOUR_BYTE_SCALE = 255.0f;

    // Alpha 0xff in a packed A8R8G8B8 colour.
    const unsigned long OPAQUE_ALPHA = 0xff000000ul;

    int ScaleClampToByte(float component)
    {
        // The clamp comes after the conversion to int.
        return std::clamp((int)(component * COLOUR_BYTE_SCALE), 0, 0xff);
    }

    // Draw the collected WIN3D_QUADS as triangles: each quad becomes (0,1,2) and (0,2,3); the run
    // is capped.
    void DrawQuads(IRenderPipeline* pipe, unsigned vertexCount)
    {
        unsigned usable = (unsigned)s_IndexCount;
        if (usable > MAX_QUAD_INDICES)
            usable = MAX_QUAD_INDICES;

        static unsigned short quadIndices[(MAX_QUAD_INDICES / 4) * 6];
        unsigned out = 0;
        for (unsigned i = 3; i < usable; i += 4)
        {
            const unsigned short a = s_Indices[i - 3];
            const unsigned short b = s_Indices[i - 2];
            const unsigned short c = s_Indices[i - 1];
            const unsigned short d = s_Indices[i];

            quadIndices[out + 0] = a;
            quadIndices[out + 1] = b;
            quadIndices[out + 2] = c;
            quadIndices[out + 3] = a;
            quadIndices[out + 4] = c;
            quadIndices[out + 5] = d;
            out += 6;
        }

        pipe->DrawIndexedPrimitiveUp(D3DPT_TRIANGLELIST, WIN3D_FVF, s_Vertices, vertexCount, quadIndices, out, 0);
    }
} // namespace

Transform g_Win3DModelview = {Matrix(1.0f, 0.0f, 0.0f,
                                     0.0f, 1.0f, 0.0f,
                                     0.0f, 0.0f, 1.0f),
                              {0.0f, 0.0f, 0.0f}};

// Retail: 0x004213d0
void Win3DResetState()
{
    // The same stores as the static initializer.
    s_SrcBlend = WIN3D_BLEND_ONE;
    s_DestBlend = WIN3D_BLEND_ONE;
    s_PrimitiveMode = NO_PRIMITIVE_MODE;
    s_VertexCount = 0;
    s_BufferLocked = false;
    s_IndexCount = 0;
    TransformSetIdentity(g_Win3DModelview);
    s_AlphaBlendEnable = 0;
    s_DepthTest = 1;
    s_DepthWrite = true;
    s_DepthFunc = D3DCMP_LESSEQUAL;
    s_TextureBound = 0;
    s_BoundTexture = nullptr;
    s_Lighting = 0;
    s_ProjectionKind = PROJECTION_KIND_NONE;
    s_SavedProjectionKind = PROJECTION_KIND_NONE;
}


// Retail: 0x004215b0
void Win3DIdentityRotation3X3(Matrix* out)
{
    if (out == nullptr)
        return;
    MatrixSetIdentity(*out);
}

// Retail: 0x004215e0
void ClearWin3DBuffers(unsigned int bits)
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    unsigned long clearFlags = (bits & WIN3D_CLEAR_COLOUR) != 0 ? D3DCLEAR_TARGET : 0u;
    if ((bits & WIN3D_CLEAR_DEPTH) != 0)
        clearFlags |= D3DCLEAR_ZBUFFER;

    // The depth range is reset to [0, 1] on every clear, before the clear itself.
    pipe->SetDepthRange(0.0f, 1.0f);
    // The pipeline is re-read for the second call.
    DALib::g_Pipeline->ClearBuffers(clearFlags, nullptr);
}

// Retail: 0x00421670
void Win3DBegin(int primitiveMode)
{
    s_PrimitiveMode = primitiveMode;
    s_IndexCount = 0;

    // The vertex counter survives a begin while the buffer is locked, so a caller can build one
    // vertex pool and issue several index runs against it.
    if (!s_BufferLocked)
        s_VertexCount = 0;
}

// Retail: 0x00421cc0
void Win3DVertex3f(float x, float y, float z)
{
    if (s_IndexCount >= MAX_INDICES || s_VertexCount >= MAX_VERTICES)
    {
        // The vertex is dropped; a function-static rate limiter warns at most once per second
        // of client time.
        static float lastWarnTime = 0.0f;
        static float warnInterval = 1.0f;
        const double now = GetClientElapsedTime();
        if (now - lastWarnTime > warnInterval)
        {
            lastWarnTime = (float)now;
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
                  __FILE__, __LINE__, "glVertex overflow");
        }
        return;
    }

    // The index is written first and points at the vertex about to be appended.
    s_Indices[s_IndexCount] = (unsigned short)s_VertexCount;
    ++s_IndexCount;

    Win3DVertex& vertex = s_Vertices[s_VertexCount];
    ++s_VertexCount;

    vertex.x = x;
    vertex.y = y;
    vertex.z = z;
    vertex.Diffuse = s_CurrentColour;
    vertex.u = s_CurrentU;
    vertex.v = s_CurrentV;
}

// Retail: 0x00421bd0
void Win3DColor4f(float r, float g, float b, float a)
{
    // Scales by 255 and packs ARGB.
    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);
    const int alpha = ScaleClampToByte(a);

    s_CurrentColour = ((unsigned long)alpha << 24) |
                      ((unsigned long)red << 16) |
                      ((unsigned long)green << 8) |
                      (unsigned long)blue;
}

// Retail: 0x00421ad0
void Win3DColor3f(float r, float g, float b)
{
    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);

    s_CurrentColour = 0xff000000ul |
                      ((unsigned long)red << 16) |
                      ((unsigned long)green << 8) |
                      (unsigned long)blue;
}

// Retail: 0x004214d0
void Win3DSetPipelineClearColor(float r, float g, float b, float a)
{
    IRenderPipeline* const pipe = GetPipeline();

    const int red = ScaleClampToByte(r);
    const int green = ScaleClampToByte(g);
    const int blue = ScaleClampToByte(b);
    const int alpha = ScaleClampToByte(a);

    const unsigned long packed = ((unsigned long)alpha << 24) |
                                  ((unsigned long)red << 16) |
                                  ((unsigned long)green << 8) |
                                  (unsigned long)blue;

    pipe->SetPipelineState(Render::PIPELINE_STATE_CLEAR_COLOR, (int)packed);
}

// Retail: 0x00421a70
void Win3DColor3Ub(unsigned char r, unsigned char g, unsigned char b)
{
    s_CurrentColour = OPAQUE_ALPHA |
                      ((unsigned long)r << 16) |
                      ((unsigned long)g << 8) |
                      (unsigned long)b;
}

// Retail: 0x00421aa0
void Win3DColor3Ubv(const unsigned char* rgb)
{
    s_CurrentColour = OPAQUE_ALPHA |
                      ((unsigned long)rgb[0] << 16) |
                      ((unsigned long)rgb[1] << 8) |
                      (unsigned long)rgb[2];
}

// Retail: 0x00421b70
void Win3DColor4Ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    s_CurrentColour = ((unsigned long)a << 24) |
                      ((unsigned long)r << 16) |
                      ((unsigned long)g << 8) |
                      (unsigned long)b;
}

// Retail: 0x00421ba0
void Win3DColor4Ubv(ColorRGBA8 const& colour)
{
    s_CurrentColour = ((unsigned long)colour.a << 24) |
                      ((unsigned long)colour.r << 16) |
                      ((unsigned long)colour.g << 8) |
                      (unsigned long)colour.b;
}

// Retail: 0x00421ca0
void Win3DTexCoord2f(float u, float v)
{
    s_CurrentU = u;
    s_CurrentV = v;
}

// Retail: 0x004220a0
void Win3DBindTexture(RpTextureHandle* textureHandle)
{
    s_BoundTexture = textureHandle;
    s_TextureBound = 1;
}

// Retail: 0x00421dd0
void Win3DEnable(int capability)
{
    IRenderPipeline* const pipe = GetPipeline();

    switch (capability)
    {
    case WIN3D_DEPTH_TEST:
        // All three depth states are written, the other two from the cache.
        s_DepthTest = 1;
        pipe->SetRenderState(RS_Z_FUNC, s_DepthFunc);
        pipe->SetRenderState(RS_Z_ENABLE, D3DZB_TRUE);
        pipe->SetRenderState(RS_Z_WRITE_ENABLE, s_DepthWrite ? 1u : 0u);
        return;

    case WIN3D_CULL_FACE:
        // D3DCULL_CW. Win3DDisable writes D3DCULL_NONE into the same state.
        pipe->SetRenderState(RS_CULL_MODE, D3DCULL_CW);
        return;

    case WIN3D_LIGHTING_CAP:
        // No pipeline call -- the flag is only read by Win3DEnd.
        s_Lighting = 1;
        return;

    case WIN3D_BLEND:
        s_AlphaBlendEnable = 1;
        pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, 1);
        return;

    case WIN3D_TEXTURE2D:
        // A flag only; the stage apply in Win3DEnd acts on it.
        s_TextureBound = 1;
        return;

    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
              __FILE__, __LINE__, "glEnable - invalid");
        return;
    }
}

// Retail: 0x00421ed0
void Win3DDisable(int capability)
{
    // The mirror image of Win3DEnable.
    IRenderPipeline* const pipe = GetPipeline();

    switch (capability)
    {
    case WIN3D_DEPTH_TEST:
        s_DepthTest = 0;
        // The ZFUNC and ZWRITE writes still happen, from the cache -- disabling the test
        // does not disable the write.
        pipe->SetRenderState(RS_Z_FUNC, s_DepthFunc);
        pipe->SetRenderState(RS_Z_ENABLE, D3DZB_FALSE);
        pipe->SetRenderState(RS_Z_WRITE_ENABLE, s_DepthWrite ? 1u : 0u);
        return;

    case WIN3D_CULL_FACE:
        pipe->SetRenderState(RS_CULL_MODE, D3DCULL_NONE);
        return;

    case WIN3D_LIGHTING_CAP:
        s_Lighting = 0;
        return;

    case WIN3D_FOG:
        // Seven fog states zeroed in this order. Win3DEnable has no fog case.
        pipe->SetRenderState(D3DRS_FOGENABLE, 0);
        pipe->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        pipe->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
        pipe->SetRenderState(D3DRS_FOGCOLOR, 0);
        pipe->SetRenderState(D3DRS_FOGSTART, 0);
        pipe->SetRenderState(D3DRS_FOGEND, 0);
        pipe->SetRenderState(D3DRS_FOGDENSITY, 0);
        return;

    case WIN3D_BLEND:
        s_AlphaBlendEnable = 0;
        pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, 0);
        return;

    case WIN3D_TEXTURE2D:
        s_TextureBound = 0;
        pipe->SetTextureStageTexture(0, nullptr);
        return;

    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GL: %s\n",
              __FILE__, __LINE__, "glDisable");
        return;
    }
}

// Retail: 0x004223d0
void* Win3DClampTextureCoordinates(void* passThrough)
{
    IRenderPipeline* const pipe = GetPipeline();
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    return passThrough;
}

// Retail: 0x00422410
void Win3DWrapTextureCoordinates()
{
    IRenderPipeline* const pipe = GetPipeline();
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
}

// Retail: 0x00422120
void Win3DSetDepthFunc(int compareFunc)
{
    s_DepthFunc = compareFunc;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_Z_FUNC, compareFunc);
    pipe->SetRenderState(RS_Z_ENABLE, s_DepthTest != 0 ? D3DZB_TRUE : D3DZB_FALSE);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, s_DepthWrite ? 1u : 0u);
}

// Retail: 0x004220c0
void Win3DSetBlendFunc(int sourceFactor, int destFactor)
{
    // Also re-applies the alpha-blend enable from the cache.
    s_SrcBlend = sourceFactor;
    s_DestBlend = destFactor;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_SRC_BLEND, sourceFactor);
    pipe->SetRenderState(RS_DEST_BLEND, s_DestBlend);
    pipe->SetRenderState(RS_ALPHA_BLEND_ENABLE, s_AlphaBlendEnable);
}

// Retail: 0x00422190
void Win3DSetDepthWrite(bool enabled)
{
    s_DepthWrite = enabled;

    IRenderPipeline* const pipe = GetPipeline();

    pipe->SetRenderState(RS_Z_FUNC, s_DepthFunc);
    pipe->SetRenderState(RS_Z_ENABLE, s_DepthTest != 0 ? D3DZB_TRUE : D3DZB_FALSE);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, s_DepthWrite ? 1u : 0u);
}

// Retail: 0x00422610
void Win3DSetViewport(ICamera* cam, const char*, int)
{
    // Nothing reads the file and line.

    IRenderPipeline* const pipe = GetPipeline();

    // No camera: the whole surface (the size ApplyGameWindowLayout recorded, not the requested
    // display mode).
    int left = 0;
    int top = 0;
    int width = (int)g_RenderSurfaceWidth;
    int height = (int)g_RenderSurfaceHeight;

    if (cam != nullptr)
    {
        // Inclusive edges: the extents are the difference plus one, as CSpaceCamera::SetViewport.
        const int* const rect = cam->GetViewport();
        left = rect[0];
        top = rect[1];
        width = rect[2] - rect[0] + 1;
        height = rect[3] - rect[1] + 1;
    }

    // The pipeline gets Top directly. The flipped origin is stored for Win3DGetViewport.
    s_ViewportLeft = left;
    s_ViewportWidth = width;
    s_ViewportHeight = height;
    s_ViewportFlippedTop = (int)g_RenderSurfaceHeight - height - top;

    pipe->SetViewportRect(left, top, width, height);
}

// Retail: 0x00422390
void Win3DGetViewport(int query, int* out4)
{
    if (query != WIN3D_QUERY_VIEWPORT)
        return;

    out4[0] = s_ViewportLeft;
    out4[1] = s_ViewportFlippedTop;
    out4[2] = s_ViewportWidth;
    out4[3] = s_ViewportHeight;
}

// Retail: 0x00421620
void Win3DSetViewportRect(int x, int y, int width, int height, const char*,
                          int)
{
    // The stores come first, then the pipeline with the flipped Y.
    s_ViewportLeft = x;
    s_ViewportFlippedTop = y;
    s_ViewportWidth = width;
    s_ViewportHeight = height;
    GetPipeline()->SetViewportRect(x, (int)g_RenderSurfaceHeight - y - height, width,
                                   height);
}

// Retail: 0x004227d0
void Win3DSetOrtho2DForCamera(CSpaceCamera* cam)
{
    const int* const rect = AsCamera(cam)->GetViewport();
    const float width = (float)(rect[2] - rect[0] + 1);
    const float height = (float)(rect[3] - rect[1] + 1);
    Win3DSetProjection(0.0f, width, height, 0.0f, ORTHO_2D_NEAR, ORTHO_2D_FAR);
}

// Reset the modelview even when the orthographic projection is already cached.
// Retail: 0x004221f0
void Win3DSetProjection(float left, float right, float bottom, float top, float nearPlane,
                        float farPlane)
{
    // The modelview reset comes FIRST, before any cache test.
    TransformSetIdentity(g_Win3DModelview);

    IRenderPipeline* const pipe = GetPipeline();
    // The out-parameter is seeded with 1, so a pipeline that does not answer takes the
    // combined-modelview path.
    int pipelineState = 1;
    pipe->GetPipelineState(PIPELINE_STATE_VIEWSPACE, &pipelineState);

    if (pipelineState != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
    }
    else
    {
        pipe->SetWorld(&g_Win3DModelview);
        pipe->SetView(&g_Win3DModelview);
    }

    if (s_ProjectionCacheEnabled)
    {
        const float args[PROJECTION_PARAM_COUNT] = {left, right, bottom, top, nearPlane, farPlane};

        // A different projection KIND always counts as a change.
        bool changed = (s_ProjectionKind != PROJECTION_KIND_ORTHO);

        // The compare and the store share one loop, and the store is unconditional.
        for (int i = 0; i < PROJECTION_PARAM_COUNT; ++i)
        {
            if (!changed && s_ProjectionParams[i] != args[i])
                changed = true;
            s_ProjectionParams[i] = args[i];
        }

        if (!changed)
            return;

        s_ProjectionKind = PROJECTION_KIND_ORTHO;
    }

    pipe->SetOrtho(left, right, bottom, top, nearPlane, farPlane);
}

// Retail: 0x004225e0
void Win3DSetOrtho2D()
{
    // The recorded surface size, y down.
    Win3DSetProjection(0.0f, (float)(int)g_RenderSurfaceWidth,
                       (float)(int)g_RenderSurfaceHeight, 0.0f, ORTHO_2D_NEAR,
                       ORTHO_2D_FAR);
}


// Combine the camera view and object transform when the pipeline uses view-space lighting.
// Retail: 0x00422690
void Win3DBindModelview(ICamera* camera, Transform const* xform)
{
    Transform local;
    Transform const* src = xform;
    // Without a camera the matrix is the modelview as it stands (the Win3D camera is the
    // identity), so a shifted HUD window's shear goes onto it here.
    Transform sheared;
    if (camera == nullptr &&
        WidescreenHUDShearModelview(xform, &sheared))
        src = &sheared;
    if (camera != nullptr)
    {
        // local = MultiplyTransforms(view, xform).
        Transform const* const view =
            camera->GetViewTransform();
        local = MultiplyTransforms(*view, *xform);
        src = &local;
    }

    g_Win3DModelview = *src;

    // The pipeline-state query, its out value seeded with 1.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;
    pipe->GetPipelineState(PIPELINE_STATE_VIEWSPACE, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    if (camera != nullptr)
    {
        // SetView with a second view-transform call.
        Transform const* const view =
            camera->GetViewTransform();
        pipe->SetView(view);
    }
    else
    {
        // Identity rotation, zero translation.
        Transform ident;
        TransformSetIdentity(ident);
        pipe->SetView(&ident);
    }
    // SetWorld with the caller's xform, not the product.
    pipe->SetWorld(camera == nullptr ? src : xform);
}

// Retail: 0x00422820
void Win3DSetPerspective(float fovDeg, float aspect, float nearPlane, float farPlane)
{
    // No modelview reset here, unlike the ortho setter.
    IRenderPipeline* const pipe = GetPipeline();

    if (s_ProjectionCacheEnabled)
    {
        const float args[4] = {fovDeg, aspect, nearPlane, farPlane};

        bool changed = (s_ProjectionKind != PROJECTION_KIND_PERSPECTIVE);
        for (int i = 0; i < 4; ++i)
        {
            if (!changed && s_ProjectionParams[i] != args[i])
                changed = true;
            s_ProjectionParams[i] = args[i];
        }

        if (!changed)
            return;

        s_ProjectionKind = PROJECTION_KIND_PERSPECTIVE;
    }

    pipe->SetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

// Retail: 0x00422910
void Win3DApplyCameraPerspective(ICamera* camera)
{
    const float farPlane = camera->GetZFar();
    const float nearPlane = camera->GetZNear();
    const float aspect = camera->GetAspect();
    const float fovDeg = camera->GetFovYDeg();
    Win3DSetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

// Retail: 0x00422950
void Win3DApplyCamera(ICamera* camera)
{
    // SetWorld gets the camera's own view pointer.
    float const zFar = camera->GetZFar();
    float const zNear = camera->GetZNear();
    float const aspect = camera->GetAspect();
    float const fovY = camera->GetFovYDeg();
    Win3DSetPerspective(fovY, aspect, zNear, zFar);

    const Transform* const view = camera->GetViewTransform();
    g_Win3DModelview = *view;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;                           // the out value is seeded with 1
    pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    Transform identity;
    TransformSetIdentity(identity);
    pipe->SetView(&identity);
    pipe->SetWorld(view);
}

// There is only one saved projection. A second push replaces it.
// Retail: 0x00422a70
void Win3DPushProjection()
{
    // With the cache on, the cache's kind and params; with it off, the pipeline's
    // 4x4 projection matrix.
    if (s_ProjectionCacheEnabled)
    {
        s_SavedProjectionKind = s_ProjectionKind;
        for (int i = 0; i < PROJECTION_PARAM_COUNT; ++i)
            s_SavedProjectionParams[i] = s_ProjectionParams[i];
        return;
    }

    GetPipeline()->GetProjection(s_SavedProjectionMatrix);
}

// Retail: 0x00422ab0
void Win3DPopProjection()
{
    if (!s_ProjectionCacheEnabled)
    {
        GetPipeline()->SetProjection(s_SavedProjectionMatrix);
        return;
    }

    if (s_SavedProjectionKind == PROJECTION_KIND_PERSPECTIVE)
    {
        Win3DSetPerspective(s_SavedProjectionParams[0], s_SavedProjectionParams[1],
                            s_SavedProjectionParams[2], s_SavedProjectionParams[3]);
    }
    else if (s_SavedProjectionKind == PROJECTION_KIND_ORTHO)
    {
        Win3DSetProjection(s_SavedProjectionParams[0], s_SavedProjectionParams[1],
                           s_SavedProjectionParams[2], s_SavedProjectionParams[3],
                           s_SavedProjectionParams[4], s_SavedProjectionParams[5]);
    }

    s_SavedProjectionKind = PROJECTION_KIND_NONE;
}

// Retail: 0x004214a0
void Win3DOnPresentFrame()
{
    s_ProjectionCacheEnabled = (GetGameOption(GAME_OPT_LIKE_PETAL) == 0);
}

// Submit the accumulated primitive and clear the vertex, index and texture bindings.
// Retail: 0x00421690
void Win3DEnd()
{
    IRenderPipeline* const pipe = GetPipeline();

    // Clipping goes on first and stays on.
    pipe->SetRenderState(RS_CLIPPING, 1);

    ApplyTextureStages();

    if (s_VertexCount > 0)
    {
        // The vertex colour drives the diffuse material.
        pipe->SetRenderState(RS_COLOR_VERTEX, 1);
        pipe->SetRenderState(RS_DIFFUSE_MATERIAL_SOURCE, D3DMCS_COLOR1);

        int savedLighting = 0;
        pipe->GetRenderState(RS_LIGHTING, &savedLighting);
        pipe->SetRenderState(RS_LIGHTING, s_Lighting);

        pipe->SetModelview(&g_Win3DModelview);

        const unsigned vertexCount = (unsigned)s_VertexCount;

        switch (s_PrimitiveMode)
        {
        case WIN3D_POINTS:
            pipe->DrawPrimitive(D3DPT_POINTLIST, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_LINES:
            // The locked path draws through the index buffer, since a locked pool's vertices
            // are not in draw order.
            if (!s_BufferLocked)
                pipe->DrawPrimitive(D3DPT_LINELIST, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            else
                pipe->DrawIndexedPrimitiveUp(D3DPT_LINELIST, WIN3D_FVF, s_Vertices, vertexCount, s_Indices,
                                             (unsigned)s_IndexCount, 0);
            break;

        case WIN3D_LINE_STRIP:
            pipe->DrawPrimitive(D3DPT_LINESTRIP, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_TRIANGLES:
            if (!s_BufferLocked)
                pipe->DrawPrimitive(D3DPT_TRIANGLELIST, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            else
                pipe->DrawIndexedPrimitiveUp(D3DPT_TRIANGLELIST, WIN3D_FVF, s_Vertices, vertexCount, s_Indices,
                                             (unsigned)s_IndexCount, 0);
            break;

        case WIN3D_TRIANGLE_STRIP:
            pipe->DrawPrimitive(D3DPT_TRIANGLESTRIP, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_TRIANGLE_FAN:
        case WIN3D_POLYGON:
            // A polygon and a fan are the same draw.
            pipe->DrawPrimitive(D3DPT_TRIANGLEFAN, WIN3D_FVF, s_Vertices, vertexCount, nullptr);
            break;

        case WIN3D_LINE_LOOP:
        {
            // A strip over everything, then one indexed line from the last vertex to the first.
            pipe->DrawPrimitive(D3DPT_LINESTRIP, WIN3D_FVF, s_Vertices, vertexCount, nullptr);

            const unsigned short closing[2] = {
                (unsigned short)(s_VertexCount - 1), 0};
            pipe->DrawIndexedPrimitiveUp(D3DPT_LINELIST, WIN3D_FVF, s_Vertices, vertexCount, closing, 2, 0);
            break;
        }

        case WIN3D_QUADS:
            DrawQuads(pipe, vertexCount);
            break;

        default:
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: glEnd invalid vertex mode (0x%X)\n",
                  __FILE__, __LINE__, s_PrimitiveMode);
            break;
        }

        pipe->SetRenderState(RS_COLOR_VERTEX, 0);
        pipe->SetRenderState(RS_LIGHTING, savedLighting);
    }

    // Everything is reset whether or not anything was drawn.
    s_PrimitiveMode = NO_PRIMITIVE_MODE;
    s_VertexCount = 0;
    s_IndexCount = 0;
    s_BufferLocked = false;
    s_TextureBound = 0;
    s_BoundTexture = nullptr;

    pipe->SetTextureStageTexture(0, nullptr);
}

// Constants local to this file.
// Constants local to this file.
namespace
{
    // Win3DDrawWireSphere's point buffer: cols * rows points of three floats.
    const int WIRE_SPHERE_MAX_POINTS = 0x400;
} // namespace

// Retail: 0x00422fe0
void Win3DBuildSpherePoints(float* outPoints, float radius, int cols, int rows)
{
    // One ring of cols points per row, from the pole at +y to the pole at -y.
    float* out = outPoints;
    for (int row = 0; row < rows; ++row)
    {
        float const phi = row * PI_FLOAT / (rows - 1);
        float const ringRadius = std::sin(phi) * radius;
        for (int col = 0; col < cols; ++col)
        {
            float const theta = col * TWO_PI_FLOAT / cols;
            out[0] = std::cos(theta) * ringRadius;
            out[1] = std::cos(phi) * radius;
            out[2] = std::sin(theta) * ringRadius;
            out += 3;
        }
    }
}

// Retail: 0x004230c0
void Win3DDrawSphereGrid(const float* points, int cols, int rows)
{
    // Untextured.
    Win3DDisable(WIN3D_TEXTURE2D);

    // Skip the first ring (the pole row) and draw every ring up to but not including the last as
    // a closed loop.
    const float* row = points + (size_t)cols * 3;
    if (rows - 1 > 1)
    {
        int ringsLeft = rows - 2;
        do
        {
            Win3DBegin(WIN3D_LINE_LOOP);
            for (int col = 0; col < cols; ++col)
            {
                Win3DVertex3f(row[0], row[1], row[2]);
                row += 3;
            }
            Win3DEnd();
            --ringsLeft;
        } while (ringsLeft != 0);
    }

    // Every longitude line: the points of one column in every row, as a line strip.
    if (cols <= 0)
        return;

    const float* colStart = points;
    int colsLeft = cols;
    do
    {
        Win3DBegin(WIN3D_LINE_STRIP);
        const float* v = colStart;
        for (int rowIndex = 0; rowIndex < rows; ++rowIndex)
        {
            Win3DVertex3f(v[0], v[1], v[2]);
            v += (size_t)cols * 3;
        }
        Win3DEnd();
        colStart += 3;
        --colsLeft;
    } while (colsLeft != 0);
}

// Retail: 0x00423180
void Win3DDrawWireSphere(ICamera* camera, Transform const* xform, float radius, int cols, int rows)
{
    static float points[WIRE_SPHERE_MAX_POINTS * 3];
    Win3DBuildSpherePoints(points, radius, cols, rows);
    Win3DBindModelview(camera, xform);
    Win3DDrawSphereGrid(points, cols, rows);
}

// Retail: 0x00423b30
void Win3DVec3Add(Vector* out, Vector const* a, Vector const* b)
{
    out->x = a->x + b->x;
    out->y = a->y + b->y;
    out->z = a->z + b->z;
}

// Retail: 0x00423b60
void Win3DVec3Sub(Vector* out, Vector const* a, Vector const* b)
{
    out->x = a->x - b->x;
    out->y = a->y - b->y;
    out->z = a->z - b->z;
}

// Helpers local to this file.
namespace
{
    // How far past the segment's half-length the straight and the curved drawer stretch each
    // quad ([Tractor] beam_quad_scale and spark_quad_scale of decomp_extended.ini).
    float s_FuzzyLineQuadScale = 1.25f;
    float s_FuzzyArcQuadScale = 1.2f;

    // The shortest radius, at the start or the end, Win3DDrawFuzzyArc draws.
    const float FUZZY_ARC_MIN_RADIUS = 0.001f;

    const DecompExtended::Key FUZZY_LINE_KEYS[] = {
        DecompExtended::Float("Tractor", "beam_quad_scale", &s_FuzzyLineQuadScale, 1.25f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "Length and width of each quad of the straight tractor beam, as a "
                            "multiple of half its segment (the width also times the beam's "
                            "width); above 1 the quads overlap.")
            .AtLeast(0.0),
        DecompExtended::Float("Tractor", "spark_quad_scale", &s_FuzzyArcQuadScale, 1.2f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "Length and width of each quad of the curved spark arcs the tractor "
                            "beam draws round the loot it pulls, as a multiple of half its "
                            "segment.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_FuzzyLineKeysRegistration(FUZZY_LINE_KEYS);

    void FuzzyVertex(Vector const& position)
    {
        Win3DVertex3f(position.x, position.y, position.z);
    }

    // v turned about the unit vector axis by angle.
    Vector FuzzyRotate(Vector const& v, Vector const& axis, float angle)
    {
        Vector const imaginary = axis * std::sin(angle * 0.5f);
        Quaternion const rotation = {std::cos(angle * 0.5f), imaginary.x, imaginary.y, imaginary.z};
        return RotateVector(QuaternionToMatrix(rotation), v);
    }

    // The quad of the segment from start to end, turned about it towards the eye: along the
    // segment it reaches lengthScale half segments from the middle, across it halfWidth.
    void FuzzyEmitQuad(RpTextureHandle* handle, Vector const& start, Vector const& end, Vector const& eye,
                       float lengthScale, float halfWidth)
    {
        Vector const segment = end - start;
        Vector const mid = start + segment * 0.5f;
        Vector const along = segment * (-0.5f * lengthScale);
        Vector const side = Normalize(Cross(segment, eye - start)) * halfWidth;
        Win3DBindTexture(handle);
        Win3DBegin(WIN3D_QUADS);
        Win3DTexCoord2f(0.0f, 0.0f);
        FuzzyVertex(mid + along);
        Win3DTexCoord2f(1.0f, 0.0f);
        FuzzyVertex(mid + side);
        Win3DTexCoord2f(1.0f, 1.0f);
        FuzzyVertex(mid - along);
        Win3DTexCoord2f(0.0f, 1.0f);
        FuzzyVertex(mid - side);
        Win3DEnd();
    }
} // namespace

// Jitter the interior points and draw a strip or a row of camera-facing quads.
// Retail: 0x00423be0
void Win3DDrawFuzzyLine(Win3DFuzzyLine const* line)
{
    if (line->Curved)
    {
        Win3DDrawFuzzyArc(line);
        return;
    }

    float const length = Length(line->End - line->Start);
    int const count = (int)std::floor(length / line->Width) + 1;
    Vector const step = (line->End - line->Start) * (1.0f / count);

    // The colour, on both paths.
    Win3DColor3f(line->Color.r, line->Color.g, line->Color.b);

    float const jitter = line->JitterScale * line->Width;
    if (line->Texture == nullptr)
    {
        // Start, the count - 1 jittered interior points and End as one line strip.
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DDisable(WIN3D_BLEND);
        Win3DBegin(WIN3D_LINE_STRIP);
        FuzzyVertex(line->Start);
        for (int index = 1; index < count; ++index)
            FuzzyVertex(line->Start + step * (float)index + RandomVector(jitter));
        FuzzyVertex(line->End);
        Win3DEnd();
        return;
    }

    // Frame 0 of the texture, additive blend.
    TextureFrame frame;
    DALib::g_TextureLib->GetTextureFrame(line->Texture, 0, &frame);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    Vector cur = line->Start;
    for (int index = 1; index <= count; ++index)
    {
        // The last point is End itself, the others are jittered.
        Vector next = line->End;
        if (index < count)
            next = line->Start + step * (float)index + RandomVector(jitter);

        float const halfWidth = Length(next - cur) * 0.25f * s_FuzzyLineQuadScale * line->SideScale;
        FuzzyEmitQuad(frame.Handle, cur, next, line->EyePos, s_FuzzyLineQuadScale, halfWidth);
        cur = next;
    }
}

// Use the start radius for the entire arc. Textured arcs inherit the current colour.
// Retail: 0x004231f0
void Win3DDrawFuzzyArc(Win3DFuzzyLine const* line)
{
    Vector const fromCentre = line->Start - line->Control;
    Vector toEnd = line->End - line->Control;

    // Either radius below the minimum draws nothing.
    float const radius = Length(fromCentre);
    float const endRadius = Length(toEnd);
    if (radius < FUZZY_ARC_MIN_RADIUS || endRadius < FUZZY_ARC_MIN_RADIUS)
        return;
    toEnd *= radius / endRadius;

    // The swept angle, and the angle one chord of Width subtends.
    float const radiusSq = radius * radius;
    float const angle = std::acos(std::clamp(Dot(toEnd, fromCentre) / radiusSq, -1.0f, 1.0f));
    float const chordCosine = 1.0f - line->Width * line->Width / (2.0f * radiusSq);
    float const chordAngle = std::acos(std::clamp(chordCosine, -1.0f, 1.0f));

    int const count = (int)std::floor(angle / chordAngle) + 1;
    float const step = angle / count;
    float const jitter = line->JitterScale * line->Width;
    Vector const axis = Normalize(Cross(fromCentre, toEnd));

    if (line->Texture == nullptr)
    {
        // Start, the count - 1 rotated and jittered interior points, and Control + toEnd as a
        // line strip.
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DDisable(WIN3D_BLEND);
        Win3DColor3f(line->Color.r, line->Color.g, line->Color.b);
        Win3DBegin(WIN3D_LINE_STRIP);
        FuzzyVertex(line->Start);
        for (int index = 1; index < count; ++index)
            FuzzyVertex(line->Control + FuzzyRotate(fromCentre, axis, index * step) + RandomVector(jitter));
        FuzzyVertex(line->Control + toEnd);
        Win3DEnd();
        return;
    }

    // Frame 0 of the texture, additive blend. No colour is set on this path.
    TextureFrame frame;
    DALib::g_TextureLib->GetTextureFrame(line->Texture, 0, &frame);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    Vector cur = line->Start;
    for (int index = 1; index <= count; ++index)
    {
        Vector next = line->Control + toEnd;
        if (index < count)
            next = line->Control + FuzzyRotate(fromCentre, axis, index * step) + RandomVector(jitter);

        // Twice as wide for its length as a quad of the straight line (no SideScale).
        float const halfWidth = Length(next - cur) * 0.5f * s_FuzzyArcQuadScale;
        FuzzyEmitQuad(frame.Handle, cur, next, line->EyePos, s_FuzzyArcQuadScale, halfWidth);
        cur = next;
    }
}

// Retail: 0x00564f90
void ClearWin3DBuffersToColor(unsigned char const* rgba)
{
    Win3DSetPipelineClearColor(rgba[0] / 255.0f, rgba[1] / 255.0f, rgba[2] / 255.0f, rgba[3] / 255.0f);
    ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
}
