// CAtmosphereMaterial: draws a mesh scaled up as a translucent shell.
//
// Retail: Shading.dll, Src\Shading\Materials\AtmosphereMaterial.cpp.

#include "Material.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/FvfSize.h"
#include "Render/RenderPipeline.h"
#include "Render/Slots.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"
#include "X86Math/X86Math.h"
#include "Decomp/TextBuffer.h"

#include <cmath>
#include <cstdio>
#include <cstring>

// Constants local to this file.
namespace
{
    // Used instead of a distance or thickness that is not above zero.
    const float ATMOSPHERE_EPSILON = 1e-7f;

    // In the order of AtmosphereParam.
    const ShadingPropertyRecord ATMOSPHERE_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f, 10.0f),
        TextureNameParameter("Dt_name", "Fade 1D Texture Name"),
        WrapModeParameter("Dt_flags", "Fade 1D Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Fade 1D Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Fade 1D Texture V Address Mode", ADDRESS_MODE_CLAMP),
        FloatParameter("Fade", "Fade Off", 1.0f),
        FloatParameter("Alpha", "Alpha", 0.75f),
        FloatParameter("Scale", "Scale", 1.025f),
    };
} // namespace

CAtmosphereMaterial::CAtmosphereMaterial() : m_FadeOff(1.0f), m_Alpha(0.75f), m_AtmosphereReady(false)
{
    m_Scale = 1.025f;
}

// Retail: 0x06eb2cb0
Genresult DACOM_API CAtmosphereMaterial::ApplyVerify(void const* /*context*/, float /*extra*/)
{
    Setup();
    const bool savedReady = m_AtmosphereReady;
    m_AtmosphereReady = true;
    Bind(nullptr);
    m_AtmosphereReady = savedReady;
    const Genresult result = m_Pipeline->VerifyState();
    if (result != GR_OK)
    {
        char message[0x2000];
        FormatToBuffer(message, "failed to verify %s", m_InstanceName);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            __FILE__, __LINE__, message);
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb2c40
Genresult DACOM_API CAtmosphereMaterial::ResolveTextures(float /*delta*/)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock& entry = m_TexBlocks[index];
        if (entry.TextureID == NO_TEXTURE_PLAYBACK)
            entry.Frame.Handle = nullptr;
        else if (!entry.SkipResolve)
            m_TexLib->GetFrame(entry.TextureID, TEXTURE_FRAME_CURRENT, &entry.Frame);
    }
    m_AtmosphereReady = GetMaterialGlobalRecordValue(MATERIAL_RECORD_ATMOSPHERE) >= 1;
    return GR_OK;
}

// Retail: 0x06eb2b40
Genresult DACOM_API CAtmosphereMaterial::Bind(MaterialSubmitContext const* /*context*/)
{
    if (!m_AtmosphereReady)
        return GR_OK;
    m_Pipeline->SetMaterial(&m_Material);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_BLEND);
    return GR_OK;
}

// Sets the world matrix with the scale of the atmosphere.
void CAtmosphereMaterial::SetShellTransform(const MaterialSubmitContext* context)
{
    Transform scaleTransform;
    std::memset(&scaleTransform, 0, sizeof(scaleTransform));
    scaleTransform.rotation.e[0][0] = m_Scale;
    scaleTransform.rotation.e[1][1] = m_Scale;
    scaleTransform.rotation.e[2][2] = m_Scale;
    const Transform& world = *context->World;
    const Transform& view = *context->View;
    Transform temporary = MultiplyTransforms(world, scaleTransform);
    const Transform scaledWorld = temporary;
    int viewSpaceLights = 1;
    m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        temporary = MultiplyTransforms(view, scaledWorld);
        const Transform modelview = temporary;
        m_Pipeline->SetModelview(&modelview);
    }
    else
        m_Pipeline->SetWorld(&scaledWorld);
}

// The first texture coordinate depends on the angle between the surface and the camera, the
// second on the distance of the camera.
// Retail: 0x06eb2d40
Genresult DACOM_API CAtmosphereMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long /*flags*/)
{
    if (!m_AtmosphereReady)
        return GR_OK;
    MaterialSubmitContext const* submitContext = context;
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destStride = FvfStride(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           submitContext->SourceVertices, start,
                           count);
    const unsigned long texOffset = FvfColorSize(lock.Listing.Fvf) + FvfNormalSize(lock.Listing.Fvf) +
                                    FvfPositionSize(lock.Listing.Fvf);
    uintptr_t destUV = (uintptr_t)lock.Vertices + texOffset;

    SetShellTransform(submitContext);

    Vector center = {};
    float radius = 1.0f;
    if (submitContext->MaterialContext != nullptr)
        (static_cast<IEngine*>(submitContext->MaterialContext))->GetInstanceExtent(
            submitContext->Inst, INSTANCE_EXTENT_SUBTREE, &radius, &center);
    const float radiusOverScale = (float)((double)radius / m_Scale);
    const Transform viewWorld = MultiplyTransforms(*submitContext->View, *submitContext->World);
    const Vector origin = {};
    Vector const camera = InverseTransformPoint(viewWorld, origin);

    const double squaredXY = (double)camera.x * camera.x + (double)camera.y * camera.y;
    const double lengthWide = std::sqrt(squaredXY + (double)camera.z * camera.z);
    float length = (float)lengthWide;
    if (lengthWide <= 0.0)
        length = ATMOSPHERE_EPSILON;
    const double inverseLength = 1.0 / length;
    const Vector direction = {
        (float)((double)camera.x * inverseLength),
        (float)((double)camera.y * inverseLength),
        (float)((double)camera.z * inverseLength)};
    const float threshold = (float)(inverseLength * radius);
    double shell = ((double)m_Scale - 1.0) * radiusOverScale;
    if (shell <= 0.0)
        shell = ATMOSPHERE_EPSILON;
    const double distance = (double)length - radius;
    const double factor = distance / (shell + distance);
    const float factorCubed = (float)((factor * factor) * factor);
    double fade = 1.0 - (double)m_Alpha;
    if ((double)factorCubed < 0.5)
    {
        fade *= factorCubed;
        fade += fade;
    }
    uintptr_t normalAddress = (uintptr_t)source->Normal.Base + start * sizeof(Vector);
    if ((source->Flags & RP_VERTEX_SRC_INDEXED) == 0)
    {
        for (unsigned long index = 0; index < count; ++index)
        {
            float* out = (float*)destUV;
            out[1] = (float)fade;
            const float* normal = (const float*)normalAddress;
            const double dotZY = (double)direction.z * normal[2] + (double)direction.y * normal[1];
            const double dot = dotZY + (double)direction.x * normal[0];
            if (dot < (double)threshold)
                out[0] = 0.0f;
            else
                out[0] = (float)(((dot - threshold) / (1.0 - threshold)) *
                                             m_FadeOff * factorCubed);
            destUV += destStride;
            normalAddress += sizeof(Vector);
        }
    }
    manager->UnlockVertexMemory(&lock);
    const SavedRenderState depthFunc(m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    const SavedRenderState depthWrite(m_Pipeline, D3DRS_ZWRITEENABLE, FALSE);
    m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart, indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Retail: 0x06eb2b30
Genresult DACOM_API CAtmosphereMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x80 | MATERIAL_RENDER_REBIND | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

const char* __thiscall CAtmosphereMaterial::ClassName() { return "AtmosphereMaterial"; }

// Retail: 0x06eb2b10
Genresult __thiscall CAtmosphereMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    m_AtmosphereReady = true;
    return GR_OK;
}

// Retail: 0x06eb25c0
unsigned long __thiscall CAtmosphereMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(ATMOSPHERE_PARAMETERS, outBase);
}

// Retail: 0x06eb2a90
MaterialParamTarget __thiscall CAtmosphereMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case ATMOSPHERE_AMBIENT:
        return &m_Material.Ambient;
    case ATMOSPHERE_DIFFUSE:
        return &m_Material.Diffuse;
    case ATMOSPHERE_FADE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case ATMOSPHERE_FADE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case ATMOSPHERE_FADE_OFF:
        return &m_FadeOff;
    case ATMOSPHERE_ALPHA:
        return &m_Alpha;
    case ATMOSPHERE_SCALE:
        return &m_Scale;
    default:
        return {};
    }
}
