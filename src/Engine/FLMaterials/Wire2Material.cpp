// CWire2Material, the second wireframe material of flmaterials.dll: it draws each edge as four
// triangles, wider than the one-pixel lines of CWireMaterial.
//
// Retail: flmaterials.dll, FLMaterials\WireMaterial2.cpp.

#include "FLMaterialsInternal.h"
#include "EngBase/EngBase.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

// Helpers local to this file.
namespace
{
    const ShadingPropertyRecord WIRE2_PARAMETERS[WIRE_PARAM_COUNT] = {
        ColorAlphaParameter("Dc", "Color"),
    };
} // namespace

CWire2Material::CWire2Material()
    : m_WireColor{0.0f, 0.0f, 0.0f, 0.0f}, m_WireColorARGB(0),
      m_WireColorRGB555(0), m_WireGroupIndex(0)
{
    SeedWhiteMaterial();
}

// Retail: 0x066fc0d0
Genresult DACOM_API CWire2Material::ApplyVerify(void const* /*Context*/, float /*Extra*/)
{
    ApplyInitialRenderStates(nullptr);
    PipelineVerifyState(m_Pipeline);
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
    ScopedComponentReference meshReference;
    if (g_FlmEngineOuter->QueryInstance(context->Inst, IID_IMeshRead, &meshReference.Object) < 0)
        return GR_GENERIC;
    IMeshRead* mesh = static_cast<IMeshRead*>(meshReference.Object);
    if (!MeshSelectAndAdvanceCursor(mesh, &m_WireGroupIndex))
        return GR_OK;
    // The lines have the full colour, their shifted copies the reduced one.
    return WireDrawEdges(m_Pipeline, m_VertexBufferManager, mesh, m_WireColorARGB, m_WireColorRGB555, true);
}

// Retail: 0x066fb1e0
Genresult DACOM_API CWire2Material::GetRenderFlags(unsigned long* out)
{
    *out = 0x80 | MATERIAL_RENDER_REBIND;
    return GR_OK;
}

const char* __thiscall CWire2Material::ClassName() { return NAME_WIRE_MATERIAL2; }

// Retail: 0x066fbe60
Genresult __thiscall CWire2Material::InitializeFromDescriptor(void* /*desc*/)
{
    m_WireColor.r = 1.0f;
    m_WireColor.g = 1.0f;
    m_WireColor.b = 1.0f;
    m_WireColor.a = 1.0f;
    m_WireColorARGB = COLOR_OPAQUE_WHITE;
    m_WireColorRGB555 = COLOR_OPAQUE_WHITE;
    return GR_OK;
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
    unsigned long red;
    unsigned long green;
    unsigned long blue;
    unsigned long alpha;
    // The reduced colour keeps the top 5 bits of each channel. The colour fields do not change.
    red = FlmWireColorByte(components[0]);
    green = FlmWireColorByte(components[1]);
    blue = FlmWireColorByte(components[2]);
    alpha = FlmWireColorByte(components[3]);
    m_WireColorARGB = D3DCOLOR_ARGB(alpha, red, green, blue);
    m_WireColorRGB555 = ((red & 0xf8) << 13) | ((green & 0xf8) << 5) | (blue >> 3);
    m_WireGroupIndex = 0;
    return GR_OK;
}

// Retail: 0x066fbd20
unsigned long __thiscall CWire2Material::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(WIRE2_PARAMETERS, outBase);
}

// Retail: 0x066fbe40
MaterialParamTarget __thiscall CWire2Material::GetParameterAddress(unsigned long index)
{
    if (index != WIRE_COLOR)
        return {};
    return &m_WireColor;
}

// Retail: 0x066f32e0
Genresult DACOM_API CWire2Material::Bind(MaterialSubmitContext const* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}
