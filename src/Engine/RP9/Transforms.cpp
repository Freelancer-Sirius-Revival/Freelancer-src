// The transforms, the viewport and the output window of the render pipeline.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp.

#include "RP9Internal.h"
#include "Decomp/BitCast.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

// Helpers local to this file.
namespace
{
    const Transform IDENTITY = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};

    // The product of a scale of -1 along Z with xform.
    Transform FlipZ(const Transform& xform)
    {
        Transform out = xform;
        for (float& element : out.rotation.e[2])
            element = -element;
        out.translation.z = -out.translation.z;
        return out;
    }
} // namespace

void CDirectX9::ApplyIdentityTransforms()
{
    const bool viewspaceLightsOff =
        m_PipelineStates[Render::PIPELINE_STATE_VIEWSPACE_LIGHTS].Value == 0;
    struct IdentityStep
    {
        Rp9TransformCache* Cache;
        bool Flip;
        D3DTRANSFORMSTATETYPE Type;
    };
    const IdentityStep steps[3] = {
        {&m_Transforms.View, viewspaceLightsOff, D3DTS_VIEW},
        {&m_Transforms.World, !viewspaceLightsOff, D3DTS_WORLD},
        {&m_Transforms.Projection, false, D3DTS_PROJECTION},
    };
    for (int index = 0; index < 3; ++index)
    {
        Rp9TransformCache& block = *steps[index].Cache;
        block.StoreAffine(steps[index].Flip ? FlipZ(IDENTITY) : IDENTITY);
        block.ClearCommitted();
        block.Commit(m_Device, steps[index].Type);
        block.MarkApplied();
    }
}

void CDirectX9::ApplyDeviceViewport()
{
    m_DepthRangeValid = false;
    m_ViewportRectValid = false;
    m_ViewportCache.X = 0;
    m_ViewportCache.Y = 0;
    m_ViewportCache.Width = (DWORD)m_Mode.Width;
    m_ViewportCache.Height = (DWORD)m_Mode.Height;
    m_ViewportCache.MinZ = 0.0f;
    m_ViewportCache.MaxZ = 1.0f;
    const HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (hr < 0)
        FdumpHr("set_viewport: %s", hr, __LINE__, __FILE__);
}

Genresult DACOM_API CDirectX9::SetViewportRect(int x, int y, int w, int h)
{
    const Genresult ready = NeedDeviceLifetime("set_viewport() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    HRESULT hr = D3D_OK;
    if (!m_ViewportRectValid || m_ViewportCache.X != (DWORD)x ||
        m_ViewportCache.Y != (DWORD)y || m_ViewportCache.Width != (DWORD)w ||
        m_ViewportCache.Height != (DWORD)h)
    {
        m_ViewportCache.X = (DWORD)x;
        m_ViewportCache.Y = (DWORD)y;
        m_ViewportCache.Width = (DWORD)w;
        m_ViewportCache.Height = (DWORD)h;
        hr = m_Device->SetViewport(&m_ViewportCache);
        if (!FAILED(hr))
            m_ViewportRectValid = true;
    }
    if (FAILED(hr))
        FdumpHr("set_viewport: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Reads the viewport from the device; all values are zero when that fails.
Genresult DACOM_API CDirectX9::GetViewportRect(int* outX, int* outY, int* outW, int* outH)
{
    const Genresult ready = NeedDeviceLifetime("get_viewport() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    if (!m_ViewportRectValid)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (FAILED(hr))
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
        else
        {
            m_DepthRangeValid = true;
            m_ViewportRectValid = true;
        }
    }
    *outX = (int)m_ViewportCache.X;
    *outY = (int)m_ViewportCache.Y;
    *outW = (int)m_ViewportCache.Width;
    *outH = (int)m_ViewportCache.Height;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetDepthRange(float minZ, float maxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_depth_range() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (m_DepthRangeValid && minZ == m_ViewportCache.MinZ && maxZ == m_ViewportCache.MaxZ)
        return GR_OK;

    m_ViewportCache.MinZ = minZ;
    m_ViewportCache.MaxZ = maxZ;
    const HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (SUCCEEDED(hr))
        m_DepthRangeValid = true;
    return GR_OK;
}

// Retail: 0x06d0aca6
Genresult DACOM_API CDirectX9::GetDepthRange(float* outMinZ, float* outMaxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "get_depth_range() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (!m_DepthRangeValid)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (hr >= 0)
            m_DepthRangeValid = true;
        else
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
    }
    *outMinZ = m_ViewportCache.MinZ;
    *outMaxZ = m_ViewportCache.MaxZ;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetWindow(HWND hwnd, int x, int y, int w, int h)
{
    const Genresult ready = NeedDeviceLifetime("set_window() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_WindowX = x;
    m_WindowY = y;
    m_WindowW = w;
    m_WindowH = h;
    m_WindowOverride = hwnd;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                        int* outH)
{
    const Genresult ready = NeedDeviceLifetime("get_window() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    RECT rect;
    if (m_WindowOverride == nullptr)
    {
        *outHwnd = m_Hwnd;
        SetRect(&rect, 0, 0, m_Mode.Width, m_Mode.Height);
    }
    else
    {
        *outHwnd = m_WindowOverride;
        SetRect(&rect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
    }
    *outLeft = rect.left;
    *outRight = rect.right;
    *outW = rect.right - rect.left;
    *outH = rect.bottom - rect.top;
    return GR_OK;
}

// The matrix setters only store the matrix. FlushDrawState sends it.
// Retail: 0x06d0b09d
Genresult DACOM_API CDirectX9::SetWorld(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_world() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.World.StoreAffine(*m12);
    return GR_OK;
}

// Retail: 0x06d0b3dd
Genresult DACOM_API CDirectX9::GetWorld(Transform* out12)
{
    const Genresult ready =
        NeedDeviceLifetime("get_world() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.World.LoadAffine(out12);
    return GR_OK;
}

// Retail: 0x06d0b607
Genresult DACOM_API CDirectX9::SetView(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_view() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.View.StoreAffine(FlipZ(*m12));
    return GR_OK;
}

// Retail: 0x06d0b939
Genresult DACOM_API CDirectX9::GetView(Transform* out12)
{
    // A second flip undoes the one of SetView.
    const Genresult ready =
        NeedDeviceLifetime("get_view() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    Transform stored;
    m_Transforms.View.LoadAffine(&stored);
    *out12 = FlipZ(stored);
    return GR_OK;
}

// With view-space lights the world matrix gets the Z flip, otherwise the view matrix.
// Retail: 0x06d0bb58
Genresult DACOM_API CDirectX9::SetModelview(const Transform* m12)
{
    const Genresult ready =
        NeedDeviceLifetime("set_modelview() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    const bool viewspaceLightsOff = PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;
    m_Transforms.World.StoreAffine(viewspaceLightsOff ? *m12 : FlipZ(*m12));

    if (m_Transforms.View.GetApplyMarker())
        return GR_OK;

    m_Transforms.View.StoreAffine(viewspaceLightsOff ? FlipZ(IDENTITY) : IDENTITY);
    m_Transforms.View.MarkApplied();
    return GR_OK;
}

Genresult DACOM_API CDirectX9::GetModelview(Transform* out12)
{
    // Both stored flips are undone before the product.
    const Genresult ready =
        NeedDeviceLifetime("get_modelview() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const bool viewspaceLightsOff = PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;

    Transform world;
    m_Transforms.World.LoadAffine(&world);
    if (!viewspaceLightsOff)
        world = FlipZ(world);

    Transform view;
    m_Transforms.View.LoadAffine(&view);
    if (viewspaceLightsOff)
        view = FlipZ(view);

    *out12 = MultiplyTransforms(view, world);
    return GR_OK;
}

// Retail: 0x06d0c29e
Genresult DACOM_API CDirectX9::SetProjection(const float* m16)
{
    const Genresult ready =
        NeedDeviceLifetime("set_projection() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.Projection.StoreTransposed(m16);
    return GR_OK;
}

// Retail: 0x06d0c438
Genresult DACOM_API CDirectX9::GetProjection(float* out16)
{
    const Genresult ready =
        NeedDeviceLifetime("get_projection() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    m_Transforms.Projection.LoadTransposed(out16);
    return GR_OK;
}

// With view-space lights the camera goes into the world matrix, otherwise into the view matrix.
// When the eye is at the target, or up is parallel to the view direction, rows of the matrix are zero.
// Retail: 0x06d0c57c
Genresult DACOM_API CDirectX9::SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                         float atZ, float upX, float upY, float upZ)
{
    const Genresult ready =
        NeedDeviceLifetime("set_lookat() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;

    const Vector eye = {eyeX, eyeY, eyeZ};
    const Vector axisZ = -Normalize({atX - eyeX, atY - eyeY, atZ - eyeZ});
    const Vector axisX = Normalize(Cross({upX, upY, upZ}, axisZ));
    const Vector axisY = Normalize(Cross(axisZ, axisX));
    Transform xform;
    xform.rotation = Matrix(axisX.x, axisX.y, axisX.z, axisY.x, axisY.y, axisY.z, axisZ.x, axisZ.y, axisZ.z);
    xform.translation = -RotateVector(xform.rotation, eye);

    if (PipelineStateValue(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS) != 0)
    {
        m_Transforms.World.StoreAffine(FlipZ(xform));
        if (!m_Transforms.View.GetApplyMarker())
        {
            m_Transforms.View.StoreAffine(IDENTITY);
            m_Transforms.View.MarkApplied();
        }
    }
    else
        m_Transforms.View.StoreAffine(FlipZ(xform));
    return GR_OK;
}

Genresult DACOM_API CDirectX9::SetOrtho(float left, float right, float bottom, float top,
                                        float nearPlane, float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_ortho() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    D3DMATRIX matrix = {};
    const double width = (double)right - (double)left;
    const double height = (double)top - (double)bottom;
    const double depth = (double)farPlane - (double)nearPlane;
    matrix._11 = (float)(2.0 / width);
    matrix._22 = (float)(2.0 / height);
    matrix._33 = (float)(2.0 / depth);
    matrix._41 = (float)(-((double)right + (double)left) / width);
    matrix._42 = (float)(-((double)bottom + (double)top) / height);
    matrix._43 = (float)(-(double)nearPlane / depth);
    matrix._44 = 1.0f;
    m_Transforms.Projection.SetMatrix(matrix);
    m_Transforms.Projection.ClearCommitted();
    return GR_OK;
}

// The angle is half the vertical field of view, in degrees. far can be less than near.
Genresult DACOM_API CDirectX9::SetPerspective(float halfFovYDeg, float aspect, float nearPlane,
                                              float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_perspective() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    if (nearPlane < 0.0f || nearPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane < 0.0f || farPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane == nearPlane)
        return GR_GENERIC;
    const float cot = (float)(1.0 / tan(DEGREES_TO_RADIANS_DOUBLE * (double)halfFovYDeg));
    const float invDepth =
        (float)(1.0 / ((double)farPlane - (double)nearPlane));
    D3DMATRIX matrix = {};
    matrix._11 = (float)((double)cot / (double)aspect);
    matrix._22 = cot;
    matrix._33 = (float)((double)farPlane * (double)invDepth);
    matrix._34 = 1.0f;
    matrix._43 = (float)(-(double)farPlane * (double)nearPlane *
                                    (double)invDepth);
    m_Transforms.Projection.SetMatrix(matrix);
    m_Transforms.Projection.ClearCommitted();
    return GR_OK;
}

// Retail: 0x06d0af55
Genresult DACOM_API CDirectX9::SetWorldN(int worldIndex, const Transform* m12)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_world_n() called outside of device lifetime", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    const D3DMATRIX matrix = AffineMatrix(*m12);
    const HRESULT hr = m_Device->SetTransform(
        (D3DTRANSFORMSTATETYPE)((unsigned long)worldIndex + D3DTS_WORLDMATRIX(0)), &matrix);
    return (Genresult)hr;
}
