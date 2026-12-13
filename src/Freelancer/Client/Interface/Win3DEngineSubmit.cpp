// Submitting an engine instance for a UI widget (plain, tinted, material, outlined), the
// cursor unproject through the Win3D scene camera, and the ray-versus-box hit test. Declared in
// Win3DEngineSubmit.h.
//
// Retail: freelancer.exe, Win3D engine submit helpers.

#include "Win3DEngineSubmit.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Render/IFLAppearance.h"
#include "Render/IMaterial.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Decomp/BitCast.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <windows.h>

CSpaceCamera g_Win3DSceneCamera;

CI3DMathEngine* g_Win3DObjectMath = nullptr;

// Types and helpers local to this file.
namespace
{
    // FLAppearance's override table and ColorizeMaterial's parameter indices.
    constexpr unsigned long COLORIZE_MATERIAL = 0;
    constexpr unsigned char WIRE_MATERIAL = 1;
    constexpr unsigned long COLORIZE_AMBIENT = 0;
    constexpr unsigned long COLORIZE_OPTIONS = 10;

    // The original's exit-time destructor undoes nothing that CSpaceCamera needs undone, so
    // there is none here.
    struct Win3DSceneCameraStaticInit
    {
        Win3DSceneCameraStaticInit()
        {
            g_Win3DSceneCamera.Construct();
        }
    };
    Win3DSceneCameraStaticInit s_Win3DSceneCameraStaticInit;

    // The ray-box test's lazily acquired 3DMathEngine.
    CI3DMathEngine* s_RayBoxMathEngine = nullptr;

    IRenderPipeline* GetPipe()
    {
        return DALib::g_Pipeline;
    }

    // The material and tinted submits' lazily acquired 3DMathEngine; nothing
    // releases it.
    CI3DMathEngine* s_Win3DSubmitMath = nullptr;

    // The scaled-identity block the three submits each inline: Scale on the local identity's
    // rotation, in place.
    void ScaleIdentityRotation(CI3DMathEngine*& cache, Matrix& rotation, float scale)
    {
        MathEngineCached(cache)->Scale(rotation, rotation, scale);
    }

    void ApplyDepthStates(IRenderPipeline* pipe, unsigned char depthTested)
    {
        // Non-zero: D3DCMP_LESSEQUAL, no z write; else D3DCMP_ALWAYS, z write on.
        if (depthTested != 0)
        {
            pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        }
        else
        {
            pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        }
    }

    // Cross the centre plane of axis A in front of the origin. Both remaining coordinates
    // must fall strictly inside the rectangle.
    bool SlabHitStrict(float originA, float originB, float originC, float dirA, float dirB,
                       float dirC, float halfB, float halfC)
    {
        // t is rounded to float.
        if (dirA == 0.0f)
            return false;
        float const t = -(originA / dirA);
        if (!(t > 0.0f))
            return false;
        if (!(std::fabs(originB + dirB * t) < halfB))
            return false;
        if (!(std::fabs(originC + dirC * t) < halfC))
            return false;
        return true;
    }
} // namespace

// The plain draw leaves both depth states in effect for the next submission.
// Retail: 0x0059efa0
void CClientMeshHolder::SubmitWin3DEngineInstance(void* archAnchor, unsigned char depthTested,
                                                  float scale, unsigned long flags)
{
    // As in the original, nothing tests the holder, its instance, the renderer or the pipeline;
    // the depth states are not restored.
    ApplyDepthStates(GetPipe(), depthTested);

    // A scale other than 1 passes a scaled identity with DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    // else no matrix.
    Transform const* xform = nullptr;
    unsigned long slotFlags = flags;
    Transform scaleMtx;
    if (scale != 1.0f)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(g_Win3DObjectMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }

    DALib::g_Renderer->RenderInstance(archAnchor, EngineInstance, 1.0f, slotFlags, xform, nullptr);
}

// Tint a borrowed override material for the wire pass, then restore both depth states.
// Retail: 0x00434310
void SubmitWin3DTintedEngineInstance(void* archAnchor, InstanceIndex engineInstance,
                                     unsigned char materialSelector, unsigned long flags,
                                     unsigned char const colorRGBA[4],
                                     unsigned char depthTested, float scale)
{
    if (GetGameOption(GAME_OPT_SHIP_WIRES) == 0)
        return;
    if (engineInstance == INVALID_INSTANCE_INDEX)
        return;

    // The two depth states saved, then set; restored at the end.
    IRenderPipeline* const pipe = GetPipe();
    int savedDepthFunc = 0;
    int savedZWrite = 0;
    pipe->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
    pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    ApplyDepthStates(pipe, depthTested);

    // Neither GetOverrideMaterial's result nor the material is tested, as in the original.
    IMaterial* material = nullptr;
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
    {
        void* outMat = nullptr;
        ifl->GetOverrideMaterial((unsigned long)materialSelector, &outMat);
        material = static_cast<IMaterial*>(outMat);
        ifl->Release();
    }
    else if (ifl != nullptr)
    {
        ifl->Release();
    }

    ShadingPropertyValue colour;
    colour.Type = MATERIAL_PARAM_VECTOR4;
    double const byteToUnit = 0.00392156862745098;
    BitCopy(colour.Payload0, (float)((double)colorRGBA[0] * byteToUnit));
    BitCopy(colour.Payload1, (float)((double)colorRGBA[1] * byteToUnit));
    BitCopy(colour.Payload2, (float)((double)colorRGBA[2] * byteToUnit));
    BitCopy(colour.Payload3, (float)((double)colorRGBA[3] * byteToUnit));
    material->SetParameterValue(0, &colour);

    Transform const* xform = nullptr;
    unsigned long slotFlags = flags;
    Transform scaleMtx;
    if (scale != 1.0f)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(s_Win3DSubmitMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }

    DALib::g_Renderer->RenderInstance(archAnchor, engineInstance, 1.0f, slotFlags, xform, material);
    pipe->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
}

// Retail: 0x00434630
void SubmitWin3DTintedEngineInstanceWrapped(void* archAnchor, InstanceIndex engineInstance,
                                            unsigned char drawChildren,
                                            unsigned char const colorRGBA[4],
                                            unsigned char depthTested, float scale,
                                            unsigned long flags)
{
    // 0x200 has no reader in RendComp.
    unsigned long orFlags = flags | DRAW_NO_VERTEX_COPY | 0x200;
    if (drawChildren == 0)
        orFlags |= DRAW_NO_CHILDREN;
    // The material selector is the constant 1.
    SubmitWin3DTintedEngineInstance(archAnchor, engineInstance, WIRE_MATERIAL, orFlags, colorRGBA,
                                    depthTested, scale);
}

// Colorize the instance and optionally its children. The options bit selects the override's
// own texture instead of binding the replaced material.
// Retail: 0x00433f40
int SubmitWin3DMaterialEngineInstance(void* camera, InstanceIndex engineInstance, unsigned char drawChildren,
                                      unsigned char const colorRGBA[4],
                                      unsigned char depthTested, float scale,
                                      unsigned char useColorizeTexture, unsigned long flags)
{
    if (engineInstance == INVALID_INSTANCE_INDEX)
        return 1;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int savedDepthFunc = 0;
    int savedZWrite = 0;
    pipe->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
    pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    ApplyDepthStates(pipe, depthTested);

    // As in the original, the material is not tested before use.
    IMaterial* material = nullptr;
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
    {
        void* outMat = nullptr;
        ifl->GetOverrideMaterial(COLORIZE_MATERIAL, &outMat);
        material = static_cast<IMaterial*>(outMat);
        ifl->Release();
    }
    else if (ifl != nullptr)
    {
        ifl->Release();
    }

    ShadingPropertyValue colour;
    colour.Type = MATERIAL_PARAM_VECTOR4;
    double const byteToUnit = 0.00392156862745098;
    BitCopy(colour.Payload0, (float)((double)colorRGBA[0] * byteToUnit));
    BitCopy(colour.Payload1, (float)((double)colorRGBA[1] * byteToUnit));
    BitCopy(colour.Payload2, (float)((double)colorRGBA[2] * byteToUnit));
    BitCopy(colour.Payload3, (float)((double)colorRGBA[3] * byteToUnit));
    material->SetParameterValue(COLORIZE_AMBIENT, &colour);
    ShadingPropertyValue options = {};
    options.Type = MATERIAL_PARAM_INTEGER;
    options.Payload0 = (useColorizeTexture != 0) ? 1u : 0u;
    material->SetParameterValue(COLORIZE_OPTIONS, &options);

    unsigned long slotFlags = flags | DRAW_NO_CULL;
    if (drawChildren == 0)
        slotFlags |= DRAW_NO_CHILDREN;
    Transform const* xform = nullptr;
    Transform scaleMtx;
    if (scale != 1.0f)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(s_Win3DSubmitMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }
    int const result =
        DALib::g_Renderer->RenderInstance(camera, engineInstance, 1.0f, slotFlags, xform, material);

    pipe->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    return result;
}

// Write depth with the black pass before drawing the depth-tested wire outline.
// Retail: 0x00434670
void SubmitWin3DOutlinedEngineInstance(void* camera, InstanceIndex engineInstance,
                                       unsigned char drawChildren, unsigned char const colorRGBA[4],
                                       float scale, unsigned long flags)
{
    unsigned char const black[4] = {0, 0, 0, 0};
    SubmitWin3DMaterialEngineInstance(camera, engineInstance, drawChildren, black, 0, scale, 0,
                                      flags);
    unsigned long orFlags = flags | DRAW_NO_VERTEX_COPY | DRAW_NO_CULL;
    if (drawChildren == 0)
        orFlags |= DRAW_NO_CHILDREN;
    SubmitWin3DTintedEngineInstance(camera, engineInstance, WIRE_MATERIAL, orFlags, colorRGBA, 1, scale);
}

// A hit on any of the three centre planes counts. The rectangle edges are excluded.
// Retail: 0x005a1130
bool Win3DRayHitsAABBHalfExtents(Vector const* halfExtents, Transform const* xform,
                                 Vector const* rayDir)
{
    // The ray direction is inverse-transformed as a point: localDir = out + translation,
    // localOrigin = -translation. Then the plane
    // crossing on each axis whose direction is non-zero: t > 0 and both other coordinates
    // strictly inside their halves.
    if (halfExtents->x == 0.0f && halfExtents->y == 0.0f && halfExtents->z == 0.0f)
        return false;


    Vector out;
    MathEngineCached(s_RayBoxMathEngine)->InverseTransform(out, *xform, *rayDir);

    float const localDir[3] = {out.x + xform->translation.x, out.y + xform->translation.y,
                               out.z + xform->translation.z};
    float const localOrigin[3] = {-xform->translation.x, -xform->translation.y,
                                  -xform->translation.z};

    if (SlabHitStrict(localOrigin[0], localOrigin[1], localOrigin[2], localDir[0], localDir[1],
                      localDir[2], halfExtents->y, halfExtents->z))
        return true;
    if (SlabHitStrict(localOrigin[1], localOrigin[0], localOrigin[2], localDir[1], localDir[0],
                      localDir[2], halfExtents->x, halfExtents->z))
        return true;
    if (SlabHitStrict(localOrigin[2], localOrigin[0], localOrigin[1], localDir[2], localDir[0],
                      localDir[1], halfExtents->x, halfExtents->y))
        return true;
    return false;
}
