// The material classes of Shading.dll: parameter tables, bind, submit and teardown of every
// material type through the fixed-function pipeline. Declared in Material.h; BatchedMaterial is in
// BatchedMaterial.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\AtmosphereMaterial.cpp.

#include "Material.h"
#include "Decomp/BitCast.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/Slots.h"
#include "Render/FvfSize.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

// Constants local to this file.
namespace
{
    // A texture block's wrap mode (TexBlock::Flags): this mode and every higher one select
    // texture coordinate set (mode - WRAP_MODE_COORD_SET_0); lower modes use set 0.
    constexpr unsigned long WRAP_MODE_COORD_SET_0 = 4;
    // A texture block's address mode (TexBlock::AddressU, AddressV) is the D3DTEXTUREADDRESS
    // value less D3DTADDRESS_WRAP.
    constexpr unsigned long ADDRESS_MODE_CLAMP = D3DTADDRESS_CLAMP - D3DTADDRESS_WRAP;

    // The "Dt_flags" word: the U address mode in bits 0..1, the V address mode in bits 2..3,
    // the wrap mode in bits 4..7.
    constexpr unsigned long DT_FLAGS_ADDRESS_U_SHIFT = 0;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_SHIFT = 2;
    constexpr unsigned long DT_FLAGS_WRAP_SHIFT = 4;
    constexpr unsigned long DT_FLAGS_ADDRESS_FIELD = 0x3; // an address mode, shifted down
    constexpr unsigned long DT_FLAGS_WRAP_FIELD = 0xF;    // the wrap mode, shifted down
    constexpr unsigned long DT_FLAGS_ADDRESS_U_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_U_SHIFT;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_V_SHIFT;
    constexpr unsigned long DT_FLAGS_WRAP_MASK = DT_FLAGS_WRAP_FIELD << DT_FLAGS_WRAP_SHIFT;

    // The texture name of a texture block without a texture.
    const char NO_TEXTURE_NAME[] = "(None)";

    // How often a detail texture repeats across the coordinate range from 0 to 1.
    const float DEFAULT_TILE_RATE = 4.0f;

    // Alpha test references. The single pass material draws texels with alpha above half. The
    // first of two detail passes draws texels with alpha below MASK_FIRST_PASS_ALPHA_REFERENCE,
    // the second pass texels with alpha above MASK_SECOND_PASS_ALPHA_REFERENCE.
    constexpr unsigned long SINGLE_PASS_ALPHA_REFERENCE = 0x80;
    constexpr unsigned long MASK_FIRST_PASS_ALPHA_REFERENCE = 0xFE;
    constexpr unsigned long MASK_SECOND_PASS_ALPHA_REFERENCE = 1;
} // namespace

// Helpers local to this file.
namespace
{
    // One texture block, four calls.
    // Retail: 0x06eb7120
    void BindDetailTexture(IRenderPipeline* pipeline, const TexBlock& block,
                           unsigned long stage)
    {
        pipeline->SetTextureStageTexture((int)stage, block.Frame.Handle);
        pipeline->SetTextureStageState((int)stage, D3DTSS_TEXCOORDINDEX,
                                      block.Flags >= WRAP_MODE_COORD_SET_0
                                          ? block.Flags - WRAP_MODE_COORD_SET_0 : 0);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSU, block.AddressU + D3DTADDRESS_WRAP);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSV, block.AddressV + D3DTADDRESS_WRAP);
    }

    void BindMaterialAndContext(IRenderPipeline* pipeline, const D3DMATERIAL8* material,
                                MaterialSubmitContext* context)
    {
        pipeline->SetMaterial(material);
        if (context != nullptr)
        {
            const RpVertexSrcDesc* source = (context)->SourceVertices;
            if (source != nullptr && source->Diffuse.Base != nullptr)
                pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
        }
    }

    // Stage 1 repeats its texture tileRate times.
    void SetDetailTileTransform(IRenderPipeline* pipeline, float tileRate)
    {
        // Only the two scale elements are written after the zero fill.
        float matrix[UV_MATRIX_ELEMENTS] = {};
        matrix[UV_MATRIX_U_SCALE] = tileRate;
        matrix[UV_MATRIX_V_SCALE] = tileRate;
        pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        pipeline->SetTextureStageTransform(1, matrix);
    }

    // Stage 1 multiplies by a tiled detail texture on the first coordinate set.
    void BindTiledDetail(IRenderPipeline* pipeline, const TexBlock& detail, float tileRate)
    {
        BindDetailTexture(pipeline, detail, 1);
        PipelineApplyTssTable(pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
        pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        SetDetailTileTransform(pipeline, tileRate);
    }

    // The lit base texture, multiplied by a tiled detail texture unless detail is null.
    void BindBaseAndDetail(IRenderPipeline* pipeline, const TexBlock& base, const TexBlock* detail,
                           float tileRate)
    {
        BindDetailTexture(pipeline, base, 0);
        PipelineApplyTssTable(pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
        if (detail != nullptr)
            BindTiledDetail(pipeline, *detail, tileRate);
        PipelineApplyTssTable(pipeline, detail != nullptr ? 2 : 1, TSS_DISABLE);
        PipelineApplyRsTable(pipeline, RS_LIT_OPAQUE);
    }

    // Undoes what the detail materials set on the texture stages.
    void ResetDetailStages(IRenderPipeline* pipeline)
    {
        PipelineApplyTssTable(pipeline, 1, TSS_DISABLE);
        pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    }
} // namespace

// The second pass blends the base texture alone over the first.
// Retail: 0x06eb71f0
void CDetailMap2PassMaterial::ApplyPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1 || pass == 0)
    {
        const bool bindDetail = m_DetailPassCount != 1 && m_DetailSecondStageVerified;
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], bindDetail ? &m_TexBlocks[1] : nullptr,
                          m_DetailTileRate0);
    }
    else if (m_DetailSecondStageVerified)
    {
        PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_LIT_BLEND);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
}

// The pass count is not read. The second pass blends the base texture times the third block over
// the first, unlit; the third block keeps its own coordinate set.
// Retail: 0x06eb9b10
void CIllumDetailMapMaterial::ApplyPassState(unsigned long pass)
{
    if (pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0],
                          m_DetailSecondStageVerified ? &m_TexBlocks[1] : nullptr, m_DetailTileRate0);
    }
    else
    {
        PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_ONLY);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
        PipelineApplyTssTable(m_Pipeline, 2, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_UNLIT_BLEND);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
}

// The second pass blends the base texture times the second detail texture over the first.
// Retail: 0x06ebb890
void CMasked2DetailMapMaterial::ApplyPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1 || pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], m_DetailPassCount != 1 ? &m_TexBlocks[1] : nullptr,
                          m_DetailTileRate0);
    }
    else
    {
        BindTiledDetail(m_Pipeline, m_TexBlocks[2], m_DetailTileRate1);
        PipelineApplyTssTable(m_Pipeline, 2, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_LIT_BLEND);
    }
}

// The parameter tables, each in the order of its class's parameter ids.
namespace
{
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

    const ShadingPropertyRecord SINGLE_PASS_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        ColorParameter("Ec", "Emissive Color", 0.0f),
        ColorParameter("Sc", "Specular Color", 0.0f),
        FloatParameter("Sp", "Specular Power", 0.0f, 0.0f, 1.0f),
        FloatParameter("Oc", "Opacity ", 1.0f, 0.0f, 1.0f),
        TextureNameParameter("Dt_name", "Texture Name"),
        WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Texture V Address Mode"),
    };

    // IllumDetailMapMaterial and Masked2DetailMapMaterial.
    const ShadingPropertyRecord TWO_DETAIL_MAP_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm0_name", "Detail Texture Alpha0 Name"),
        WrapModeParameter("Dm0_flags", "Detail Texture Alpha0 Wrap Mode"),
        AddressUParameter("Dm0_flags", "Detail Texture Alpha0 U Address Mode"),
        AddressVParameter("Dm0_flags", "Detail Texture Alpha0 V Address Mode"),
        FloatParameter("TileRate0", "Tile Rate Alpha0", DEFAULT_TILE_RATE),
        TextureNameParameter("Dm1_name", "Detail Texture Alpha1 Name"),
        WrapModeParameter("Dm1_flags", "Detail Texture Alpha1 Wrap Mode"),
        AddressUParameter("Dm1_flags", "Detail Texture Alpha1 U Address Mode"),
        AddressVParameter("Dm1_flags", "Detail Texture Alpha1 V Address Mode"),
        FloatParameter("TileRate1", "Tile Rate Alpha1", DEFAULT_TILE_RATE),
    };

    const ShadingPropertyRecord DETAIL_2PASS_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f, 10.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm1_name", "Detail Texture Name"),
        WrapModeParameter("Dm1_flags", "Detail Texture Wrap Mode"),
        AddressUParameter("Dm1_flags", "Detail Texture U Address Mode"),
        AddressVParameter("Dm1_flags", "Detail Texture V Address Mode"),
        FloatParameter("TileRate", "Tile Rate ", DEFAULT_TILE_RATE),
    };

    // The rows of DETAIL_2PASS_PARAMETERS with another name for the detail texture.
    const ShadingPropertyRecord DETAIL_MAP_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f, 10.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm_name", "Detail Texture Name"),
        WrapModeParameter("Dm_flags", "Detail Texture Wrap Mode"),
        AddressUParameter("Dm_flags", "Detail Texture U Address Mode"),
        AddressVParameter("Dm_flags", "Detail Texture V Address Mode"),
        FloatParameter("TileRate", "Tile Rate ", DEFAULT_TILE_RATE),
    };

    // No row for BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V: a material file cannot set it.
    const ShadingPropertyRecord BT_DETAIL_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        ColorParameter("Ec", "Emissive Color", 0.0f),
        ColorParameter("Sc", "Specular Color", 0.0f),
        FloatParameter("Sp", "Specular Power", 0.0f, 0.0f, 1.0f),
        FloatParameter("Oc", "Opacity ", 1.0f, 0.0f, 1.0f),
        TextureNameParameter("Dt_name", "Texture Name"),
        WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Texture V Address Mode"),
        TextureNameParameter("Bt_name", "DetailTexture Name"),
        WrapModeParameter("Bt_flags", "DetailTexture Wrap Mode"),
        AddressUParameter("Bt_flags", "DetailTexture U Address Mode"),
    };

    // NebulaMaterial and FLightMapMaterial.
    const ShadingPropertyRecord TEXTURE_PARAMETERS[] = {
        TextureNameParameter("Dt_name", "Texture Name"),
        WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Texture V Address Mode"),
    };

    const ShadingPropertyRecord EC_ET_PARAMETERS[] = {
        ColorParameter("Ec", "Emissive Color", 1.0f, 1.0f, MATERIAL_PARAM_FLAG_REPORT_LOAD_FAILURE),
        TextureNameParameter("Et_name", "Emissive Texture Name"),
        WrapModeParameter("Et_flags", "Emissive Texture Wrap Mode"),
        AddressUParameter("Et_flags", "Emissive Texture U Address Mode"),
        AddressVParameter("Et_flags", "Emissive Texture V Address Mode"),
    };

    const ShadingPropertyRecord DC_DT_ET_PARAMETERS[] = {
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode"),
        TextureNameParameter("Et_name", "Emissive Texture Name"),
        WrapModeParameter("Et_flags", "Emissive Texture Wrap Mode"),
        AddressUParameter("Et_flags", "Emissive Texture U Address Mode"),
        AddressVParameter("Et_flags", "Emissive Texture V Address Mode"),
    };
} // namespace

CMaterialInner::CMaterialInner(CMaterial* owner) : m_RefCount(1), m_Owner(owner) {}

// Answers IMaterial only.
// Retail: 0x06ebe3a0
Genresult DACOM_API CMaterialInner::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, IID_IMaterial) == 0)
    {
        m_Owner->AddRef();
        *out = static_cast<IMaterial*>(m_Owner);
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialInner::AddRef()
{
    return ++m_RefCount;
}

// Retail: 0x06eb65f0
unsigned long DACOM_API CMaterialInner::Release()
{
    // The inner count never delegates to the aggregate outer.
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete m_Owner;
    }
    return remaining;
}

CMaterial::CMaterial()
    : m_Pipeline(nullptr),
      m_TexLib(nullptr),
      m_VBMgr(nullptr),
      m_RPDraw(nullptr),
      m_InstanceName(nullptr),
      m_TexBlocks(nullptr),
      m_TexCount(0),
      // Diffuse and ambient white and opaque; specular, emissive and power zero.
      m_Material{{1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {}, {}, 0.0f},
      m_AlphaBlend(false),
      m_AlphaTest(false)
{
}

CSinglePassMaterial::CSinglePassMaterial() : m_MatAnim(nullptr) {}

// Retail: 0x06ebe490
CSinglePassMaterial::~CSinglePassMaterial() noexcept(false)
{
    // The held animation is released before any texture group.
    if (m_MatAnim != nullptr)
        m_MatAnim->Release();
}

CDcDtEtMaterial::CDcDtEtMaterial() : m_SecondaryTextureEnabled(true) {}

CAtmosphereMaterial::CAtmosphereMaterial() : m_FadeOff(1.0f), m_Alpha(0.75f), m_AtmosphereReady(false)
{
    m_Scale = 1.025f;
}

CBtDetailMapMaterial::CBtDetailMapMaterial()
    : m_SecondaryTextureEnabled(true), m_SecondaryTextureVerified(true)
{
}

CDetailPassMaterial::CDetailPassMaterial()
    : m_DetailTileRate0(DEFAULT_TILE_RATE),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CDetailMap2PassMaterial::CDetailMap2PassMaterial() : m_DetailFlipU(0), m_DetailFlipV(0) {}

CDetailMapMaterial::CDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(DEFAULT_TILE_RATE),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CTwoDetailMapMaterial::CTwoDetailMapMaterial()
    : m_DetailFlipU(0), m_DetailFlipV(0), m_DetailTileRate1(DEFAULT_TILE_RATE)
{
}

// Retail: 0x06ebc150
CMaterial::~CMaterial() noexcept(false)
{
    // The forward group release uses the live count.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        if (m_TexBlocks[index].TextureID != NO_TEXTURE_PLAYBACK)
            m_TexLib->DecRefByID(m_TexBlocks[index].TextureID);
    }
    // The vector delete destroys the names in reverse over the allocation's count, not m_TexCount.
    delete[] m_TexBlocks;
    delete[] m_InstanceName;
}

// Helpers local to this file.
namespace
{
    CI3DMathEngine* s_MathEngine = nullptr;

    // Replaces a camera distance or shell thickness that is not above zero.
    const float ATMOSPHERE_EPSILON = 1e-7f;
} // namespace

// Retail: 0x06eb1200
Genresult DACOM_API CMaterial::Initialize(IDAComponent* component)
{
    // The interfaces are borrowed: each is released right after its query.
    if (component == nullptr)
        return GR_GENERIC;
    if (component->QueryInterface(IID_ITextureLibraryA, (void**)&m_TexLib) < 0)
        return GR_GENERIC;
    m_TexLib->Release();
    if (component->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (component->QueryInterface(IID_IRPDraw, (void**)&m_RPDraw) < 0)
        return GR_GENERIC;
    m_RPDraw->Release();
    if (component->QueryInterface(IID_IVertexBufferManager, (void**)&m_VBMgr) < 0)
        return GR_GENERIC;
    m_VBMgr->Release();

    return InitializeOwnedSchema();
}

// Allocate one texture block per name before storing the schema defaults.
Genresult CMaterial::InitializeOwnedSchema()
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    m_TexCount = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (records[index].Current.Type == MATERIAL_PARAM_TEXTURE_NAME)
            ++m_TexCount;
    }
    if (m_TexCount != 0)
    {
        m_TexBlocks = new (std::nothrow) TexBlock[m_TexCount];
        if (m_TexBlocks != nullptr)
        {
            for (unsigned long index = 0; index < m_TexCount; ++index)
            {
                m_TexBlocks[index].Name = nullptr;
                m_TexBlocks[index].TextureID = NO_TEXTURE_PLAYBACK;
                m_TexBlocks[index].Frame.Handle = nullptr;
                m_TexBlocks[index].Flags = WRAP_MODE_COORD_SET_0;
                m_TexBlocks[index].AddressU = 0;
                m_TexBlocks[index].AddressV = 0;
                m_TexBlocks[index].SkipResolve = false;
            }
        }
    }
    for (unsigned long index = 0; index < count; ++index)
        StoreParameterValue(index, &records[index], &records[index].Current);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Copies the storage of a parameter into value, by the value's type: strings are copied,
    // components AddRef'd; the integer, mode and unknown types copy the word.
    void LoadPropertyValue(const MaterialParamTarget& target, ShadingPropertyValue* value)
    {
        switch (value->Type)
        {
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            target.LoadFloats(value->Floats, MaterialParamFloatCount(value->Type));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            if (char** text = target.Text())
                value->AssignText(value->Type, *text);
            break;
        case MATERIAL_PARAM_COMPONENT:
            if (IDAComponent** component = target.Component())
                value->AssignComponent(*component);
            break;
        default:
            if (unsigned long* integer = target.Integer())
                value->Integer = *integer;
            break;
        }
    }

    // Reads one word; the output is written only when the whole read succeeds.
    // Retail: 0x06eb3450
    Genresult ReadSinglePassWord(IFileSystem* fileSystem, const char* name, unsigned long* output)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        unsigned long readValue;
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, &readValue, sizeof(readValue), &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == sizeof(readValue);
        if (success)
            *output = readValue;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Vector reads write directly; optional count is in float elements.
    // Retail: 0x06eb35d0
    Genresult ReadSinglePassVector(IFileSystem* fileSystem, const char* name,
                                   unsigned long count, void* out, unsigned long* outCount)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        if (outCount != nullptr)
        {
            const unsigned long available = fileSystem->GetSize(handle, 0) / sizeof(float);
            if (available < count)
                count = available;
            *outCount = count;
        }
        const unsigned long size = count * sizeof(float);
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, out, size, &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Hands out the allocation before the read, also when the read fails.
    // Retail: 0x06eb36b0
    Genresult ReadSinglePassString(IFileSystem* fileSystem, const char* name,
                                   unsigned long size, char** out)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        if (size == 0)
            size = fileSystem->GetSize(handle, 0);
        char* storage = new (std::nothrow) char[size];
        bool success = false;
        if (storage != nullptr)
        {
            *out = storage;
            unsigned long bytesRead;
            const int readResult = fileSystem->Read(handle, storage, size, &bytesRead, 0);
            success = readResult != 0 && bytesRead == size;
        }
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Walks the actual schema in order; no aliases and no early texture resolve.
// Retail: 0x06eb1370
Genresult CMaterial::LoadDeclaredSchema(IFileSystem* fileSystem)
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    for (unsigned long index = 0; index < count; ++index)
    {
        const ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        Genresult result = GR_OK;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            result = ReadSinglePassWord(fileSystem, record.Name, &value.Integer);
            break;
        case MATERIAL_PARAM_FLOAT:
        {
            unsigned long bits;
            result = ReadSinglePassWord(fileSystem, record.Name, &bits);
            if (result >= 0)
                value.Floats[0] = BitCast<float>(bits);
            break;
        }
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            result = ReadSinglePassVector(fileSystem, record.Name, MaterialParamFloatCount(value.Type),
                                          value.Floats, nullptr);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char* rawString;
            result = ReadSinglePassString(fileSystem, record.Name, 0, &rawString);
            if (result >= 0)
            {
                value.AssignText(value.Type, rawString);
                delete[] rawString;
            }
            // A failed read does not move rawString into value.
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed;
            result = ReadSinglePassWord(fileSystem, record.Name, &packed);
            if (result < 0)
                break;

            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                value.Integer = (packed >> DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_FIELD;
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                value.Integer = (packed >> (v ? DT_FLAGS_ADDRESS_V_SHIFT : DT_FLAGS_ADDRESS_U_SHIFT)) &
                                DT_FLAGS_ADDRESS_FIELD;
            }
            break;
        }
        default:
            // Type 6 and unknown types go to the property store unchanged.
            break;
        }
        if (result >= 0)
            StoreParameterValue(index, &record, &value);
        value.ReleaseOwnedPayload();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    // Every material walks its actual table, including the null material's empty one.
    return LoadDeclaredSchema(fileSystem);
}

// Helpers local to this file.
namespace
{
    // Writes one property file; serves the word, float-element and byte writers alike.
    // Retail: 0x06eb3900
    Genresult WriteMaterialPropertyBytes(IFileSystem* fileSystem, const char* name,
                                         const void* buffer, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        desc.Implementation = "UTF";
        desc.Access = GENERIC_READ | GENERIC_WRITE;
        desc.Creation = CREATE_ALWAYS;
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return E_FAIL;
        unsigned long bytesWritten;
        const int writeResult = fileSystem->Write(
            (unsigned long)handle, buffer, size, &bytesWritten, nullptr);
        const bool success = writeResult != 0 && bytesWritten == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : E_FAIL;
    }
} // namespace

// Keep writing after failures. Wrap and both address modes share a word.
// Retail: 0x06eb1720
Genresult DACOM_API CMaterial::SaveProperties(IFileSystem* fileSystem)
{
    const ShadingPropertyRecord* records;
    const unsigned long count = GetParameterTable(&records);
    IFileSystem* files = fileSystem;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        const ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        const MaterialParamTarget target = GetParameterAddress(index);
        if (target.IsEmpty())
        {
            value.ReleaseOwnedPayload();
            result = GR_GENERIC;
            continue;
        }
        LoadPropertyValue(target, &value);
        Genresult writeResult = GR_OK;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &value.Integer, sizeof(value.Integer));
            break;
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, value.Floats,
                                                     MaterialParamFloatCount(value.Type) * sizeof(float));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, value.Text,
                (unsigned long)(std::strlen(value.Text) + 1));
            break;
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed = 0;
            ReadSinglePassWord(files, record.Name, &packed); // Read failure is ignored.
            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                packed = (packed & ~DT_FLAGS_WRAP_MASK) | ((value.Integer << DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_MASK);
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                if (!v)
                    packed = (packed & ~DT_FLAGS_ADDRESS_U_MASK) | (value.Integer & DT_FLAGS_ADDRESS_U_MASK);
                // U also writes the V bits.
                packed = (packed & ~DT_FLAGS_ADDRESS_V_MASK) |
                         ((value.Integer << DT_FLAGS_ADDRESS_V_SHIFT) & DT_FLAGS_ADDRESS_V_MASK);
            }
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &packed, sizeof(packed));
            break;
        }
        default:
            // Component values, types 0 and 10 and unknown types are copied and cleaned up
            // but not written.
            break;
        }
        if (writeResult < 0)
            result = GR_GENERIC;
        value.ReleaseOwnedPayload();
    }
    return result;
}

// The animation library stays held across the whole verification.
// Retail: 0x06ebd810
Genresult DACOM_API CSinglePassMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    IMatAnimLibrary* animationLibrary = nullptr;
    const Genresult queryResult = m_Pipeline->QueryInterface(IID_IMatAnimLibrary, (void**)&animationLibrary);
    if (queryResult >= 0)
    {
        NameKey query;
        query.Name = m_InstanceName;
        query.CRC = DACOM_CRC::GetCRC32(m_InstanceName);
        if (m_MatAnim != nullptr)
        {
            m_MatAnim->Release();
            m_MatAnim = nullptr;
        }
        animationLibrary->CreateAnimationInstance(-1, &query, &m_MatAnim);
    }
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    if (animationLibrary != nullptr)
        animationLibrary->Release();
    return result;
}


// Test both passes even when global record 0 forces the single-pass fallback.
// Retail: 0x06eb6ef0 (CDetailMap2PassMaterial), 0x06ebb680 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyPassState(1);
    Genresult result = m_Pipeline->VerifyState();
    const bool secondVerified = result >= 0;
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        if (m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(m_TexBlocks[1].TextureID);
            m_TexBlocks[1].TextureID = NO_TEXTURE_PLAYBACK;
        }
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        m_DetailPassCount = 1;
        ApplyPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Returns zero for an accepted pass setup, not the verify result.
// Retail: 0x06eb9920
Genresult DACOM_API CIllumDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    bool firstVerified = false;
    bool secondVerified = false;
    m_DetailSecondStageVerified = true;
    if (m_DetailMultiPassEnabled)
    {
        ApplyPassState(0);
        firstVerified = m_Pipeline->VerifyState() >= 0;
        ApplyPassState(1);
        secondVerified = m_Pipeline->VerifyState() >= 0;
    }
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    Genresult result = GR_OK;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        m_DetailPassCount = 1;
        m_DetailSecondStageVerified = firstVerified;
        if (!firstVerified || !m_DetailMultiPassEnabled)
        {
            if (m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
            {
                m_TexLib->DecRefByID(m_TexBlocks[1].TextureID);
                m_TexBlocks[1].TextureID = NO_TEXTURE_PLAYBACK;
            }
            m_DetailSecondStageVerified = false;
            m_DetailMultiPassEnabled = false;
            ApplyPassState(0);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06ebcf70
Genresult DACOM_API CNullMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    return GR_OK;
}

// Global record 0 enables the secondary texture.
// Retail: 0x06eb52b0
Genresult DACOM_API CBtDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_SecondaryTextureVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_SecondaryTextureVerified = result >= 0;
    if (!m_SecondaryTextureVerified || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(secondary.TextureID);
            secondary.TextureID = NO_TEXTURE_PLAYBACK;
        }
        // Rebinds before clearing both readiness flags.
        Bind(nullptr);
        m_SecondaryTextureVerified = false;
        m_SecondaryTextureEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Global record 2 enables the secondary texture.
// Retail: 0x06eb63b0
Genresult DACOM_API CDcDtEtMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES) >= 1;
    Setup();
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    if (result < 0 || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(secondary.TextureID);
            secondary.TextureID = NO_TEXTURE_PLAYBACK;
        }
        if (m_SecondaryTextureEnabled)
        {
            Bind(nullptr);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

// On fallback, bind again before clearing the second-stage flags.
// Retail: 0x06eb80d0
Genresult DACOM_API CDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_DetailSecondStageVerified = result >= 0;
    if (!m_DetailSecondStageVerified || !m_DetailMultiPassEnabled)
    {
        TexBlock& detail = m_TexBlocks[1];
        if (detail.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(detail.TextureID);
            detail.TextureID = NO_TEXTURE_PLAYBACK;
        }
        Bind(nullptr);
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Force the atmosphere on for Bind only, then restore its previous state.
// Retail: 0x06eb2cb0
Genresult DACOM_API CAtmosphereMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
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
        std::sprintf(message, "failed to verify %s", m_InstanceName);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            __FILE__, __LINE__, message);
    }
    Teardown(nullptr);
    return result;
}

// The plain shared sequence: setup, bind, verify, teardown.
// Retail: 0x06eb3aa0
Genresult DACOM_API CMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

// Unsigned count; the blocks and the texture library must exist for the lookup.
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
    // The readiness comes from global record 1's value, not its active flag.
    m_AtmosphereReady = GetMaterialGlobalRecordValue(MATERIAL_RECORD_ATMOSPHERE) >= 1;
    return GR_OK;
}

// Fetches the current frame handle of every texture block.
// Retail: 0x06eb3ae0
Genresult DACOM_API CMaterial::ResolveTextures(float /*delta*/)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* entry = &m_TexBlocks[index];
        if (entry->TextureID == NO_TEXTURE_PLAYBACK)
        {
            entry->Frame.Handle = nullptr;
            continue;
        }
        if (entry->SkipResolve)
            continue;
        m_TexLib->GetFrame(entry->TextureID, TEXTURE_FRAME_CURRENT, &entry->Frame);
    }
    return GR_OK;
}

// The shared walk, then the secondary-texture gate from global record 2.
// Retail: 0x06eb6170
Genresult DACOM_API CDcDtEtMaterial::ResolveTextures(float delta)
{
    CMaterial::ResolveTextures(delta);
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES) >= 1;
    return GR_OK;
}

// An active animation transforms the first texture's UVs after its stage is bound.
// Retail: 0x06ebd8b0
Genresult DACOM_API CSinglePassMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, m_AlphaBlend ? RS_LIT_BLEND : RS_LIT_OPAQUE);
    if (m_MatAnim == nullptr)
        return GR_OK;

    float matrix[UV_MATRIX_ELEMENTS];
    IImaInstance* instance = m_MatAnim;
    if (instance->FillUVMatrix(matrix))
    {
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        m_Pipeline->SetTextureStageTransform(0, matrix);
    }
    return GR_OK;
}

// The light map multiplies the destination colour and overrides any vertex colours.
// Retail: 0x06eba720
Genresult DACOM_API CFLightMapMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_NO_VERTEX_COLOR);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_ONLY);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_UNLIT_MULTIPLY);
    return GR_OK;
}

// The material first, then the COLORVERTEX write for meshes with vertex colours.
// Retail: 0x06ebc600
Genresult DACOM_API CNebulaMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_UNLIT_ADD_ALPHA);
    return GR_OK;
}

// Verification can force this bind even when global record 1 disables the atmosphere.
// Retail: 0x06eb2b40
Genresult DACOM_API CAtmosphereMaterial::Bind(MaterialSubmitContext* /*context*/)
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

// The enabled flag and the second block's id control stage 1.
// Retail: 0x06eb61e0
Genresult DACOM_API CDcDtEtMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_OPAQUE);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureEnabled && m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
    {
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_PLUS_CURRENT);
        disabledStage = 2;
    }
    PipelineApplyTssTable(m_Pipeline, disabledStage, TSS_DISABLE);
    return GR_OK;
}

// The material, the optional vertex-colour state, block 0, then the fixed tables.
// Retail: 0x06eb8a40
Genresult DACOM_API CEcEtMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_ADD);
    return GR_OK;
}

// The material first, then the optional vertex-colour state.
// Retail: 0x06eb81e0
Genresult DACOM_API CDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], m_DetailSecondStageVerified ? &m_TexBlocks[1] : nullptr,
                      m_DetailTileRate0);
    return GR_OK;
}

// m_SecondaryTextureVerified alone selects the optional second stage.
// Retail: 0x06eb5100
Genresult DACOM_API CBtDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_OPAQUE);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
        disabledStage = 2;
    }
    PipelineApplyTssTable(m_Pipeline, disabledStage, TSS_DISABLE);
    return GR_OK;
}

// The null material and the two-pass detail classes bind nothing here.
// Retail: 0x06ec9560
Genresult DACOM_API CMaterial::Bind(MaterialSubmitContext* /*context*/)
{
    return GR_OK;
}

// Only the conditional COLORVERTEX reset.
// Retail: 0x06eb1a10
Genresult DACOM_API CMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    }
    return GR_OK;
}

// Retail: 0x06ec9560
Genresult DACOM_API CNullMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    return GR_OK;
}

// The animated texture-stage reset comes before context is read.
// Retail: 0x06ebda30
Genresult DACOM_API CSinglePassMaterial::Teardown(MaterialSubmitContext* context)
{
    if (m_MatAnim != nullptr)
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterial::Teardown(context);
}

// All six stage-1 states are reset before context is inspected.
// Retail: 0x06eb50a0
Genresult DACOM_API CBtDetailMapMaterial::Teardown(MaterialSubmitContext* context)
{
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    return CMaterial::Teardown(context);
}

// Retail: 0x06eb6e80 (CDetailMap2PassMaterial), 0x06eb98b0 (CIllumDetailMapMaterial),
// 0x06ebb610 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ResetDetailStages(m_Pipeline);
    return GR_OK;
}

// Retail: 0x06eb8170
Genresult DACOM_API CDetailMapMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ResetDetailStages(m_Pipeline);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    void NegateTwoPassNormals(const RpVertexSrcDesc* source, unsigned long start,
                              unsigned long count, void* vertices, unsigned long destStride,
                              unsigned long destPosSize)
    {
        // Reads the source normals, not the copied destination.
        uintptr_t destination = (uintptr_t)vertices + destPosSize;
        if ((source->Flags & RP_VERTEX_SRC_INDEXED) != 0)
        {
            const unsigned long* indices = source->Normal.IndexArray + start;
            for (unsigned long index = 0; index < count; ++index)
            {
                const float* normal = (const float*)(
                    (uintptr_t)source->Normal.Base + indices[index] * source->Normal.Stride);
                float* out = (float*)destination;
                out[0] = -normal[0];
                out[1] = -normal[1];
                out[2] = -normal[2];
                destination += destStride;
            }
            return;
        }
        const unsigned long sourceStride = FvfPositionSize(source->SrcFvf) + FvfNormalSize(source->SrcFvf) +
                                           FvfColorSize(source->SrcFvf) + FvfTexSize(source->SrcFvf);
        uintptr_t normalAddress = (uintptr_t)source->Normal.Base + sourceStride * start;
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* normal = (const float*)normalAddress;
            float* out = (float*)destination;
            out[0] = -normal[0];
            out[1] = -normal[1];
            out[2] = -normal[2];
            normalAddress += sourceStride;
            destination += destStride;
        }
    }
} // namespace

// The second pass of the "Two" materials.
Genresult CMaterial::SubmitBackFacePass(Genresult firstPass, MaterialSubmitContext* submitContext,
                                       unsigned long primType, unsigned long start, unsigned long count,
                                       unsigned long ibStart, unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    if (firstPass < 0 || source == nullptr)
        return firstPass;
    VertexMemoryLock lock;
    const Genresult locked = m_VBMgr->LockVertexMemory(
        source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const bool hasNormals = (source->SrcFvf & D3DFVF_NORMAL) != 0;
    const unsigned long destPosSize = FvfPositionSize(lock.Listing.Fvf);
    const unsigned long destStride = destPosSize + FvfNormalSize(lock.Listing.Fvf) +
                                     FvfColorSize(lock.Listing.Fvf) + FvfTexSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    m_VBMgr->CopyVertexData(
        destination, lock.Listing.Fvf,
        submitContext->SourceVertices, start,
        count);
    if (hasNormals)
        NegateTwoPassNormals(source, start, count, lock.Vertices, destStride, destPosSize);
    m_VBMgr->UnlockVertexMemory(&lock);
    int savedCull;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &savedCull);
    // CULL_FLIP swaps the clockwise and counter-clockwise cull modes.
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, CULL_FLIP[savedCull]);
    const Genresult result = m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer,
        lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart, indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, savedCull);
    return result;
}

// Sets the world matrix scaled to the shell, or its product with the view for view-space lights.
void CAtmosphereMaterial::SetShellTransform(const MaterialSubmitContext* context)
{
    Transform scaleTransform;
    std::memset(&scaleTransform, 0, sizeof(scaleTransform));
    scaleTransform.rotation.e[0][0] = m_Scale;
    scaleTransform.rotation.e[1][1] = m_Scale;
    scaleTransform.rotation.e[2][2] = m_Scale;
    Transform temporary;
    const Transform& world = *context->World;
    const Transform& view = *context->View;
    MathEngineCached(s_MathEngine)->MulTransform(temporary, world, scaleTransform);
    const Transform scaledWorld = temporary;
    int viewSpaceLights = 1;
    m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        MathEngineCached(s_MathEngine)->MulTransform(temporary, view, scaledWorld);
        const Transform modelview = temporary;
        m_Pipeline->SetModelview(&modelview);
    }
    else
        m_Pipeline->SetWorld(&scaledWorld);
}

// Scale the shell and generate fade UVs from the camera direction for non-indexed sources.
Genresult CAtmosphereMaterial::SubmitAtmosphereLock(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan)
{
    if (!m_AtmosphereReady)
        return GR_OK;
    MaterialSubmitContext* submitContext = context;
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destStride = FvfTexSize(lock.Listing.Fvf) + FvfColorSize(lock.Listing.Fvf) +
                                     FvfNormalSize(lock.Listing.Fvf) + FvfPositionSize(lock.Listing.Fvf);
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
    Transform temporary;
    MathEngineCached(s_MathEngine)->MulTransform(temporary, *submitContext->View, *submitContext->World);
    const Transform viewWorld = temporary;
    const Vector origin = {};
    Vector camera;
    MathEngineCached(s_MathEngine)->InverseTransform(camera, viewWorld, origin);

    // (X*X + Y*Y) + Z*Z; the double sqrt is compared before rounding to float.
    const double squaredXY = (double)camera.x * camera.x + (double)camera.y * camera.y;
    const double lengthWide = std::sqrt(squaredXY + (double)camera.z * camera.z);
    float length = (float)lengthWide;
    // Only an ordered <= 0 clamps; NaN is kept.
    if (lengthWide <= 0.0)
        length = ATMOSPHERE_EPSILON;
    const double inverseLength = 1.0 / length;
    const Vector direction = {
        (float)((double)camera.x * inverseLength),
        (float)((double)camera.y * inverseLength),
        (float)((double)camera.z * inverseLength)};
    const float threshold = (float)(inverseLength * radius);
    double shell = ((double)m_Scale - 1.0) * radiusOverScale;
    // Same ordered <= 0 clamp; shell stays double.
    if (shell <= 0.0)
        shell = ATMOSPHERE_EPSILON;
    const double distance = (double)length - radius;
    const double factor = distance / (shell + distance);
    const float factorCubed = (float)((factor * factor) * factor);
    double fade = 1.0 - (double)m_Alpha;
    // Unordered skips the scale.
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
            // Sums Z, then Y, then X, in double precision.
            const double dotZY = (double)direction.z * normal[2] + (double)direction.y * normal[1];
            const double dot = dotZY + (double)direction.x * normal[0];
            // Unordered takes the formula branch.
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
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    int savedZWrite;
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart,
        indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    // COLORVERTEX is reset whether or not the mesh has diffuse colours.
    m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Only the listing pointer is optional.
// Retail: 0x06eb59a0
Genresult CMaterial::SubmitIndexedListing(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    if (context->VertexListing == nullptr)
        return GR_GENERIC;
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, context->VertexListing->VertexBuffer,
        context->VertexListing->BaseVertex + start, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// All dependencies must exist; only a failed lock exits early.
// Retail: 0x06eb59f0
Genresult CMaterial::SubmitCopiedVertices(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = context->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult result = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (result < 0)
        return result;
    const unsigned long stride = FvfPositionSize(lock.Listing.Fvf) + FvfNormalSize(lock.Listing.Fvf) +
                                 FvfColorSize(lock.Listing.Fvf) + FvfTexSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - stride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           context->SourceVertices, start,
                           count);
    manager->UnlockVertexMemory(&lock);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// Direct draw, then the indexed listing, then the vertex-copy fallback.
Genresult CMaterial::SubmitKernel(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                  unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                  unsigned long flags)
{
    MaterialSubmitContext* submitContext = context;
    Genresult result = GR_GENERIC;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        result = m_RPDraw->DrawIndexedPrimitive(primType, start, count,
            submitContext->IndexScratch->Bias + ibStart, indexSpan);
        if (result >= 0)
            return result;
    }
    result = SubmitIndexedListing(submitContext, primType, start, count, ibStart, indexSpan);
    if (result < 0 && submitContext->SourceVertices != nullptr && count > 0 && indexSpan > 0)
        result = SubmitCopiedVertices(submitContext, primType, start, count, ibStart, indexSpan);
    return result;
}

// The alpha-test scope surrounds the whole SubmitKernel draw.
// Retail: 0x06ebda80
Genresult DACOM_API CSinglePassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    const bool setAlphaTest = m_AlphaTest && (flags & MATERIAL_SUBMIT_NO_ALPHA_TEST) == 0;
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedAlphaTest;
    if (setAlphaTest)
    {
        m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, SINGLE_PASS_ALPHA_REFERENCE);
        m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
        m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    }
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (setAlphaTest)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    }
    return result;
}

// Retail: 0x06eb3b90
Genresult DACOM_API CMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags)
{
    return SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
}

// Retail: 0x06ebcf80
Genresult DACOM_API CNullMaterial::Submit(MaterialSubmitContext* /*context*/, unsigned long /*primType*/, unsigned long /*start*/,
                                          unsigned long /*count*/, unsigned long /*ibStart*/, unsigned long /*indexSpan*/,
                                          unsigned long /*flags*/)
{
    return GR_OK;
}

// Retail: 0x06eb2d40
Genresult DACOM_API CAtmosphereMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long /*flags*/)
{
    return SubmitAtmosphereLock(context, primType, start, count, ibStart, indexSpan);
}

// ZFUNC is LESSEQUAL for the draw; all draw and lock results are discarded.
// Retail: 0x06eba860
Genresult DACOM_API CFLightMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    return GR_OK;
}

// The second pass tests alpha and disables depth writes for its draw.
// Retail: 0x06eb9e40
Genresult DACOM_API CIllumDetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    int savedAlphaTest;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    ApplyPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (m_DetailPassCount == 1)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
        Teardown(nullptr);
        return GR_OK;
    }
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedZFunc;
    int savedZWrite;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    ApplyPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    Teardown(nullptr);
    return GR_OK;
}

// The mask passes overlap for alpha values from 2 through 253. The second pass is drawn even if
// the first draw fails.
// Retail: 0x06eb7560 (CDetailMap2PassMaterial), 0x06ebbc40 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    int savedAlphaTest;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, m_DetailPassCount == 1 ? FALSE : TRUE);
    if (m_DetailPassCount == 1)
    {
        ApplyPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
        Teardown(nullptr);
        return GR_OK;
    }
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_FIRST_PASS_ALPHA_REFERENCE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
    ApplyPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    ApplyPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    Teardown(nullptr);
    return GR_OK;
}

// Retail: 0x06eb55b0
Genresult DACOM_API CBtDetailMapTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06eb8d90
Genresult DACOM_API CEcEtTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06ebc970
Genresult DACOM_API CNebulaTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                               unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// The first pass restores the alpha test before the back faces are drawn.
// Retail: 0x06ebdfc0
Genresult DACOM_API CSinglePassTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    const Genresult result =
        CSinglePassMaterial::Submit(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Releases first, then copies at most MATERIAL_NAME_SIZE bytes including the terminator.
// Retail: 0x06eb1a50
Genresult DACOM_API CMaterial::SetName(const char* name)
{
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;
    size_t length = std::strlen(name) + 1;
    if (length > MATERIAL_NAME_SIZE)
        length = MATERIAL_NAME_SIZE;
    char* copy = new char[length];
    m_InstanceName = copy;
    std::strncpy(copy, name, length);
    copy[length - 1] = '\0';
    _strlwr(copy);
    return GR_OK;
}

// Retail: 0x06eb1ac0
Genresult DACOM_API CMaterial::GetName(char* out, unsigned long size)
{
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterial::CopyClassName(char* out, unsigned long size)
{
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x06eb1b40
Genresult DACOM_API CMaterial::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

// Retail: 0x06eb6e60 (CDetailMap2PassMaterial), 0x06ec9a50 (CTwoDetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::GetPassCount(int* out)
{
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

// Retail: 0x06eb80b0
Genresult DACOM_API CMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0); // SinglePass, EcEt and DetailMap
    return GR_OK;
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CSinglePassTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CEcEtTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb6150
Genresult DACOM_API CDcDtEtMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb6150
Genresult DACOM_API CBtDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb5590
Genresult DACOM_API CBtDetailMapTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x41 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb2b30
Genresult DACOM_API CAtmosphereMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x80 | MATERIAL_RENDER_REBIND | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

// Retail: 0x06ebb3e0
Genresult DACOM_API CDetailPassMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CFLightMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | MATERIAL_RENDER_TRANSLUCENT; // the alpha flag is ignored
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CNebulaMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | MATERIAL_RENDER_TRANSLUCENT; // the alpha flag is ignored
    return GR_OK;
}

// Retail: 0x06ebc950
Genresult DACOM_API CNebulaTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

// Retail: 0x06ebcf60
Genresult DACOM_API CNullMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 8;
    return GR_OK;
}

// Retail: 0x06eb1b50
Genresult DACOM_API CMaterial::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

// Copy the schema defaults and limits. GetParameterValue reads the live value.
// Retail: 0x06eb1b70
Genresult DACOM_API CMaterial::GetParameterDescriptor(unsigned long index,
                                                      ShadingPropertyRecord* outDesc)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* source = &base[index];
    outDesc->Flags = source->Flags;
    outDesc->Name = source->Name;
    outDesc->Description = source->Description;
    outDesc->Metadata = source->Metadata;
    outDesc->Current.CopyFrom(&source->Current);
    outDesc->Minimum.CopyFrom(&source->Minimum);
    outDesc->Maximum.CopyFrom(&source->Maximum);
    return GR_OK;
}

// The caller owns any copied string or retained component in the returned value.
Genresult DACOM_API CMaterial::GetParameterValue(unsigned long index, ShadingPropertyValue* outValue)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* entryRecord = &base[index];
    const unsigned long type = entryRecord->Current.Type;
    if (outValue->Type != type)
        outValue->ReleaseOwnedPayload();
    outValue->Type = type;

    const MaterialParamTarget target = GetParameterAddress(index);
    if (target.IsEmpty())
        return GR_GENERIC;
    LoadPropertyValue(target, outValue);
    return GR_OK;
}

// Once validation succeeds, ignore the result of the virtual store.
Genresult DACOM_API CMaterial::SetParameterValue(unsigned long index,
                                                 const ShadingPropertyValue* value)
{
    const ShadingPropertyRecord* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* entryRecord = &base[index];
    if (!ValueWithinDeclaredRange(index, entryRecord, value))
        return GR_GENERIC;

    StoreParameterValue(index, entryRecord, value);
    return GR_OK;
}

// Each class answers with its own name.
const char* __thiscall CSinglePassMaterial::ClassName() { return "SinglePassMaterial"; }
const char* __thiscall CSinglePassTwoMaterial::ClassName() { return "SinglePassTwoMaterial"; }
const char* __thiscall CDcDtEtMaterial::ClassName() { return "DcDtEt"; }
const char* __thiscall CEcEtMaterial::ClassName() { return "EcEt"; }
const char* __thiscall CEcEtTwoMaterial::ClassName() { return "EcEtTwo"; }
const char* __thiscall CAtmosphereMaterial::ClassName() { return "AtmosphereMaterial"; }
const char* __thiscall CBtDetailMapMaterial::ClassName() { return "BtDetailMapMaterial"; }
const char* __thiscall CBtDetailMapTwoMaterial::ClassName() { return "BtDetailMapTwoMaterial"; }
const char* __thiscall CDetailMap2PassMaterial::ClassName() { return "DetailMap2Dm1Msk2PassMaterial"; }
const char* __thiscall CDetailMapMaterial::ClassName() { return "DetailMapMaterial"; }
const char* __thiscall CIllumDetailMapMaterial::ClassName() { return "IllumDetailMapMaterial"; }
const char* __thiscall CMasked2DetailMapMaterial::ClassName() { return "Masked2DetailMapMaterial"; }
const char* __thiscall CFLightMapMaterial::ClassName() { return "LightMap"; }
const char* __thiscall CNebulaMaterial::ClassName() { return "Nebula"; }
const char* __thiscall CNebulaTwoMaterial::ClassName() { return "NebulaTwo"; }
const char* __thiscall CNullMaterial::ClassName() { return "NullMaterial"; }

// Retail: 0x06eb1a00
Genresult __thiscall CMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    return GR_OK;
}

// Retail: 0x06eb2b10
Genresult __thiscall CAtmosphereMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    m_AtmosphereReady = true;
    return GR_OK;
}

Genresult __thiscall CMaterial::ApplyInitialRenderStates(void* param1)
{
    return GR_OK;
}

// Acquire each new playback group before releasing its predecessor, then choose the alpha mode.
// Retail: 0x06eb2090
Genresult __thiscall CMaterial::Setup()
{
    void* record; // not cleared before the lookup
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* block = &m_TexBlocks[index];
        ITextureLibrary2* library = m_TexLib;
        const int previousID = block->TextureID;
        block->Frame.Handle = nullptr;
        block->TextureID = NO_TEXTURE_PLAYBACK;
        block->SkipResolve = true;
        bool suppressNotice = true;
        if (block->Name != nullptr)
        {
            NameKey query;
            query.Name = block->Name;
            query.CRC = DACOM_CRC::GetCRC32(block->Name);
            if (library->FindTextureByCRC(&query, &record) >= 0)
            {
                int frameCount;
                library->GetFrameCount(record, &frameCount);
                block->SkipResolve = frameCount == 1;
                if (library->CreatePlaybackGroup(record, &block->TextureID) >= 0 &&
                    block->SkipResolve)
                {
                    library->GetFrame(block->TextureID, 0, &block->Frame);
                }
                library->ReleaseTextureRecord(record);
            }
            else
            {
                // Compares exactly seven bytes, including the terminator.
                suppressNotice = std::strncmp(block->Name, NO_TEXTURE_NAME, sizeof(NO_TEXTURE_NAME)) == 0;
            }
        }
        if (previousID != NO_TEXTURE_PLAYBACK)
            library->DecRefByID(previousID);
        if (!suppressNotice)
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:texture verify failed: %s: %s",
                  __FILE__, __LINE__, m_InstanceName, m_TexBlocks[index].Name);
    }
    // Only an ordered Opacity < 1 blends; NaN does not.
    m_AlphaBlend = m_Material.Diffuse.a < 1.0f;
    m_AlphaTest = false;
    if (m_AlphaBlend)
        return GR_OK;
    int formatIndex = 0; // the first entry of the format table
    RpTextureHandle* const handle = m_TexBlocks[0].Frame.Handle;
    if (handle == nullptr)
        return GR_OK;
    if (m_Pipeline->GetTextureFormat(handle, &formatIndex) < 0)
        return GR_OK;
    m_AlphaTest = PixelFormatAlphaBits(formatIndex) == 1;
    const bool hasAlpha = (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5) ||
                           PixelFormatHasAlpha(formatIndex);
    m_AlphaBlend = hasAlpha && !m_AlphaTest;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    bool IsShadingPropertyValueWithinRange(float value, float minimum, float maximum)
    {
        // Compare widened bounds against the stored float without rounding the bounds.
        const double wideValue = value;
        const double epsilon = FLT_EPSILON;
        const double upper = (double)maximum + epsilon;
        if (upper <= wideValue)
            return false;
        const double lower = (double)minimum - epsilon;
        return !(lower >= wideValue);
    }
} // namespace

bool __thiscall CMaterial::ValueWithinDeclaredRange(unsigned long index,
                                                    const ShadingPropertyRecord* entry,
                                                    const ShadingPropertyValue* value)
{
    // Require matching value types before checking the declared range; only the float types
    // have one.
    if (value->Type != entry->Current.Type)
        return false;

    const unsigned long componentCount = MaterialParamFloatCount(value->Type);
    for (unsigned long componentIndex = 0; componentIndex < componentCount; ++componentIndex)
    {
        if (!IsShadingPropertyValueWithinRange(value->Floats[componentIndex],
                                               entry->Minimum.Floats[componentIndex],
                                               entry->Maximum.Floats[componentIndex]))
        {
            return false;
        }
    }
    return true;
}

// The diffuse and opacity side effects also run when the parameter has no storage.
// Retail: 0x06eb23c0
Genresult __thiscall CMaterial::StoreParameterValue(unsigned long index,
                                                    const ShadingPropertyRecord* entry,
                                                    const ShadingPropertyValue* value)
{
    const MaterialParamTarget target = GetParameterAddress(index);
    switch (value->Type)
    {
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_VECTOR3:
    case MATERIAL_PARAM_VECTOR4:
        target.StoreFloats(value->Floats, MaterialParamFloatCount(value->Type));
        break;
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        if (unsigned long* integer = target.Integer())
            *integer = value->Integer;
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        if (char** textTarget = target.Text())
        {
            delete[] *textTarget;
            *textTarget = nullptr;
            if (value->Text != nullptr)
            {
                const size_t size = std::strlen(value->Text) + 1;
                char* copy = new char[size];
                *textTarget = copy;
                // The source is read again after the allocation is stored.
                std::strcpy(copy, value->Text);
            }
        }
        break;
    case MATERIAL_PARAM_COMPONENT:
        if (IDAComponent** componentTarget = target.Component())
        {
            IDAComponent* previous = *componentTarget;
            IDAComponent* component = value->Component;
            *componentTarget = component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
        }
        break;
    default:
        break;
    }
    if (std::strcmp(entry->Name, "Dc") == 0)
    {
        // Copied as stored: the colour may come straight from a material file.
        m_Material.Ambient = m_Material.Diffuse;
    }
    else if (std::strcmp(entry->Name, "Oc") == 0)
        ApplyOcFlag();
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMap2PassMaterial::StoreParameterValue(unsigned long index,
                                                                  const ShadingPropertyRecord* entry,
                                                                  const ShadingPropertyValue* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMapMaterial::StoreParameterValue(unsigned long index,
                                                             const ShadingPropertyRecord* entry,
                                                             const ShadingPropertyValue* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06ebb3f0
Genresult __thiscall CTwoDetailMapMaterial::StoreParameterValue(unsigned long index,
                                                                const ShadingPropertyRecord* entry,
                                                                const ShadingPropertyValue* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == TWO_DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == TWO_DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// Retail: 0x06ebc3f0
unsigned long __thiscall CNebulaMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(TEXTURE_PARAMETERS, outBase);
}

// Retail: 0x06eba540
unsigned long __thiscall CFLightMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(TEXTURE_PARAMETERS, outBase);
}

// Retail: 0x06eb25c0
unsigned long __thiscall CAtmosphereMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(ATMOSPHERE_PARAMETERS, outBase);
}

// Retail: 0x06ebd410
unsigned long __thiscall CSinglePassMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(SINGLE_PASS_PARAMETERS, outBase);
}

// Retail: 0x06eb8770
unsigned long __thiscall CEcEtMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(EC_ET_PARAMETERS, outBase);
}

// Retail: 0x06eb5db0
unsigned long __thiscall CDcDtEtMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(DC_DT_ET_PARAMETERS, outBase);
}

// Retail: 0x06eb4990
unsigned long __thiscall CBtDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(BT_DETAIL_PARAMETERS, outBase);
}

// Retail: 0x06eb7ce0
unsigned long __thiscall CDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(DETAIL_MAP_PARAMETERS, outBase);
}

// Retail: 0x06eb67c0
unsigned long __thiscall CDetailMap2PassMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(DETAIL_2PASS_PARAMETERS, outBase);
}

// Retail: 0x06eb93c0
unsigned long __thiscall CIllumDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(TWO_DETAIL_MAP_PARAMETERS, outBase);
}

// Retail: 0x06ebae00
unsigned long __thiscall CMasked2DetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    return ReturnParameterTable(TWO_DETAIL_MAP_PARAMETERS, outBase);
}

// Retail: 0x06eb3da0
unsigned long __thiscall CNullMaterial::GetParameterTable(const ShadingPropertyRecord** outBase)
{
    // The null material has no properties.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x06eb1a00
MaterialParamTarget __thiscall CNullMaterial::GetParameterAddress(unsigned long /*index*/)
{
    return {};
}

// Retail: 0x06ebc5a0
MaterialParamTarget __thiscall CNebulaMaterial::GetParameterAddress(unsigned long index)
{
    // The fields of the texture block, not of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    default: return {};
    }
}

// Retail: 0x06ebc5a0
MaterialParamTarget __thiscall CFLightMapMaterial::GetParameterAddress(unsigned long index)
{
    // The fields of the texture block, not of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    default: return {};
    }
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

// Retail: 0x06eb89e0
MaterialParamTarget __thiscall CEcEtMaterial::GetParameterAddress(unsigned long index)
{
    // The five records address the emissive colour and the single Et texture block.
    switch (index)
    {
    case EC_ET_EMISSIVE:
        return &m_Material.Emissive;
    case EC_ET_EMISSIVE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case EC_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return {};
    }
}

// Retail: 0x06eb60b0
MaterialParamTarget __thiscall CDcDtEtMaterial::GetParameterAddress(unsigned long index)
{
    // Dc, then the diffuse and emissive texture blocks.
    switch (index)
    {
    case DC_DT_ET_DIFFUSE:
        return &m_Material.Diffuse;
    case DC_DT_ET_DIFFUSE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case DC_DT_ET_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case DC_DT_ET_EMISSIVE_TEXTURE_NAME:
        return &m_TexBlocks[1].Name;
    case DC_DT_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[1].Flags;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].AddressU;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].AddressV;
    default:
        return {};
    }
}

// Retail: 0x06eb4fd0
MaterialParamTarget __thiscall CBtDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case BT_DETAIL_AMBIENT: return &m_Material.Ambient;
    case BT_DETAIL_DIFFUSE: return &m_Material.Diffuse;
    case BT_DETAIL_EMISSIVE: return &m_Material.Emissive;
    case BT_DETAIL_SPECULAR: return &m_Material.Specular;
    case BT_DETAIL_SPECULAR_POWER: return &m_Material.Power;
    case BT_DETAIL_OPACITY: return &m_Material.Diffuse.a;
    case BT_DETAIL_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case BT_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case BT_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case BT_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    case BT_DETAIL_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].Name;
    case BT_DETAIL_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].Flags;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].AddressU;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].AddressV;
    default: return {};
    }
}

// Retail: 0x06eb6b80
MaterialParamTarget __thiscall CDetailMap2PassMaterial::GetParameterAddress(unsigned long index)
{
    // The same body as CDetailMapMaterial's.
    switch (index)
    {
    case DETAIL_MAP_AMBIENT: return &m_Material.Ambient;
    case DETAIL_MAP_DIFFUSE: return &m_Material.Diffuse;
    case DETAIL_MAP_DIFFUSE_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case DETAIL_MAP_DIFFUSE_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    case DETAIL_MAP_FLIP_U: return &m_DetailFlipU;
    case DETAIL_MAP_FLIP_V: return &m_DetailFlipV;
    case DETAIL_MAP_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].Name;
    case DETAIL_MAP_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].Flags;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].AddressU;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].AddressV;
    case DETAIL_MAP_TILE_RATE: return &m_DetailTileRate0;
    default: return {};
    }
}

// Retail: 0x06eb6b80
MaterialParamTarget __thiscall CDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // The same body as CDetailMap2PassMaterial's.
    switch (index)
    {
    case DETAIL_MAP_AMBIENT: return &m_Material.Ambient;
    case DETAIL_MAP_DIFFUSE: return &m_Material.Diffuse;
    case DETAIL_MAP_DIFFUSE_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case DETAIL_MAP_DIFFUSE_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    case DETAIL_MAP_FLIP_U: return &m_DetailFlipU;
    case DETAIL_MAP_FLIP_V: return &m_DetailFlipV;
    case DETAIL_MAP_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].Name;
    case DETAIL_MAP_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].Flags;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].AddressU;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].AddressV;
    case DETAIL_MAP_TILE_RATE: return &m_DetailTileRate0;
    default: return {};
    }
}

// Retail: 0x06ebb2e0
MaterialParamTarget __thiscall CTwoDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // All 18 targets, including the distinct third texture block.
    switch (index)
    {
    case TWO_DETAIL_MAP_AMBIENT:
        return &m_Material.Ambient;
    case TWO_DETAIL_MAP_DIFFUSE:
        return &m_Material.Diffuse;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case TWO_DETAIL_MAP_FLIP_U:
        return &m_DetailFlipU;
    case TWO_DETAIL_MAP_FLIP_V:
        return &m_DetailFlipV;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME:
        return &m_TexBlocks[1].Name;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP:
        return &m_TexBlocks[1].Flags;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].AddressU;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].AddressV;
    case TWO_DETAIL_MAP_TILE_RATE0:
        return &m_DetailTileRate0;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME:
        return &m_TexBlocks[2].Name;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP:
        return &m_TexBlocks[2].Flags;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[2].AddressU;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[2].AddressV;
    case TWO_DETAIL_MAP_TILE_RATE1:
        return &m_DetailTileRate1;
    default:
        return {};
    }
}

// Retail: 0x06ebd770
MaterialParamTarget __thiscall CSinglePassMaterial::GetParameterAddress(unsigned long index)
{
    // Ten SinglePass targets; an out-of-range index returns null.
    switch (index)
    {
    case SINGLE_PASS_AMBIENT:
        return &m_Material.Ambient;
    case SINGLE_PASS_DIFFUSE:
        return &m_Material.Diffuse;
    case SINGLE_PASS_EMISSIVE:
        return &m_Material.Emissive;
    case SINGLE_PASS_SPECULAR:
        return &m_Material.Specular;
    case SINGLE_PASS_SPECULAR_POWER:
        return &m_Material.Power;
    case SINGLE_PASS_OPACITY:
        return &m_Material.Diffuse.a;
    case SINGLE_PASS_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case SINGLE_PASS_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case SINGLE_PASS_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case SINGLE_PASS_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return {};
    }
}

// Run by StoreParameterValue after a store to "Oc".
void CMaterial::ApplyOcFlag()
{
    const bool opacityBlend = (m_Material.Diffuse.a < 1.0f);
    m_AlphaBlend = opacityBlend;
    m_AlphaTest = false;
    if (opacityBlend)
        return;
    RpTextureHandle* const handle = m_TexBlocks[0].Frame.Handle;
    if (handle == nullptr)
        return;
    // Starts at the first format table entry; GetTextureFormat overwrites it.
    int formatIndex = 0;
    const Genresult result = m_Pipeline->GetTextureFormat(handle, &formatIndex);
    if (result < 0)
        return;
    m_AlphaTest = PixelFormatAlphaBits(formatIndex) == 1;
    const bool dxtRange =
        (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5);
    const bool hasAlpha = dxtRange || PixelFormatHasAlpha(formatIndex);
    m_AlphaBlend = hasAlpha && !m_AlphaTest;
}
