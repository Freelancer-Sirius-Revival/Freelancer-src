// CWire2Material, the second wireframe material of flmaterials.dll: it draws each edge as four
// triangles, wider than the one-pixel lines of CWireMaterial.
//
// Retail: flmaterials.dll, FLMaterials\WireMaterial2.cpp.

#include "FLMaterialsInternal.h"
#include "EngBase/EngBase.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

CWire2Material::CWire2Material() : m_WireColorRGB555(0) {}

// Retail: 0x066fc0d0
Genresult DACOM_API CWire2Material::ApplyVerify(const void* /*Context*/, float /*Extra*/)
{
    ApplyInitialRenderStates(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    if (verify != GR_OK)
    {
        char message[0x2000];
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
            FormatFdumpText(message, "failed to verify material %s", m_InstanceName));
    }
    return verify;
}

// Retail: 0x066fc150
Genresult DACOM_API CWire2Material::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    if (context->SourceVertices == nullptr || count == 0 || indexSpan == 0 || g_FlmEngineOuter == nullptr)
        return GR_GENERIC;
    ComPtr<IMeshRead> mesh;
    if (g_FlmEngineOuter->QueryInstance(context->Inst, IID_IMeshRead, (void**)mesh.GetAddressOf()) < 0)
        return GR_GENERIC;
    if (!MeshSelectAndAdvanceCursor(mesh.Get(), &m_WireGroupIndex))
        return GR_OK;
    // The lines have the full colour, their shifted copies the reduced one.
    return WireDrawEdges(m_Pipeline, m_VertexBufferManager, mesh.Get(), m_WireColorARGB, m_WireColorRGB555, true);
}

const char* __thiscall CWire2Material::ClassName() { return NAME_WIRE_MATERIAL2; }

// Retail: 0x066fbe60
Genresult __thiscall CWire2Material::InitializeFromDescriptor(void* desc)
{
    m_WireColorRGB555 = COLOR_OPAQUE_WHITE;
    return CWireMaterialBase::InitializeFromDescriptor(desc);
}

// Retail: 0x066fc060
Genresult __thiscall CWire2Material::ApplyInitialRenderStates(void* /*unused*/)
{
    PipelineApplyRsTable(m_Pipeline, RS_UNLIT_BLEND);
    PipelineSetTextureStageTexture(m_Pipeline, 0, nullptr);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_DISABLE);
    return GR_OK;
}

// Retail: 0x066fbe90
Genresult __thiscall CWire2Material::StoreParameterValue(unsigned long index,
                                                         const ShadingPropertyRecord* entry,
                                                         const ShadingPropertyValue* value)
{
    CMaterialImpl::StoreParameterValue(index, entry, value);

    if (index != WIRE_COLOR)
        return GR_OK;

    const float* components = value->Floats;
    // The reduced colour keeps the top 5 bits of each channel. The colour fields do not change.
    const unsigned long red = FlmWireColorByte(components[0]);
    const unsigned long green = FlmWireColorByte(components[1]);
    const unsigned long blue = FlmWireColorByte(components[2]);
    const unsigned long alpha = FlmWireColorByte(components[3]);
    m_WireColorARGB = D3DCOLOR_ARGB(alpha, red, green, blue);
    m_WireColorRGB555 = ((red & 0xf8) << 13) | ((green & 0xf8) << 5) | (blue >> 3);
    m_WireGroupIndex = 0;
    return GR_OK;
}

// Retail: 0x066f32e0
Genresult DACOM_API CWire2Material::Bind(const MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}
