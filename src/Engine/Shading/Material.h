// The material classes. The names in quotes are those that a material file uses.
//
// Retail: Shading.dll, Src\Shading\Materials and include\IMaterialImpl.h.

#pragma once

#include "ShadingInternal.h"
#include "DACOM/AggregatedComponent.h"

// TexBlock::AddressU and AddressV are a D3DTEXTUREADDRESS value less 1.
constexpr unsigned long ADDRESS_MODE_CLAMP = D3DTADDRESS_CLAMP - D3DTADDRESS_WRAP;

// Selects the texture of the block with its coordinate set and address modes.
void BindDetailTexture(IRenderPipeline* pipeline, const TexBlock& block, unsigned long stage);
// Switches the vertex colours on when the vertices of the context have them. context can be null.
void BindMaterialAndContext(IRenderPipeline* pipeline, const D3DMATERIAL8* material,
                            MaterialSubmitContext const* context);

// The part every Shading material shares. The sixteen material classes derive
// from it and add their own members after it; CMaterialObject<> makes each a component.
class CMaterial : public IMaterial
{
public:
    // IMaterial only.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API SetName(const char* name) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                               ShadingPropertyRecord* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index,
                                          ShadingPropertyValue* outValue) override;
    Genresult DACOM_API SetParameterValue(unsigned long index,
                                          const ShadingPropertyValue* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    Genresult __thiscall ApplyInitialRenderStates(void* unused) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;

    ~CMaterial() noexcept(false);

protected:
    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TexLib;    // borrowed
    IVertexBufferManager* m_VBMgr;

private:
    IRPDraw* m_RPDraw;

protected:
    const char* m_InstanceName;
    TexBlock* m_TexBlocks;
    unsigned long m_TexCount;
    D3DMATERIAL8 m_Material;       // Diffuse.a is the opacity
    bool m_AlphaBlend;   // "Oc"
    bool m_AlphaTest;

    CMaterial();

    Genresult InitializeOwnedSchema();
    Genresult LoadDeclaredSchema(IFileSystem* fileSystem);
    void ApplyOcFlag();
    Genresult VerifyWithDetailTexture(bool& outVerified);
    Genresult SubmitIndexedListing(MaterialSubmitContext const* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan);
    Genresult SubmitCopiedVertices(MaterialSubmitContext const* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan);
    Genresult SubmitKernel(MaterialSubmitContext const* context, unsigned long primType, unsigned long start, unsigned long count,
                           unsigned long ibStart, unsigned long indexSpan, unsigned long flags);
    // Draws the back faces of the "Two" materials, with the normals turned round. Returns
    // firstPass without drawing when that is an error or the vertices are not available.
    Genresult SubmitBackFacePass(Genresult firstPass, MaterialSubmitContext const* context, unsigned long primType,
                                 unsigned long start, unsigned long count, unsigned long ibStart,
                                 unsigned long indexSpan);
};

enum SinglePassParam
{
    SINGLE_PASS_AMBIENT = 0,
    SINGLE_PASS_DIFFUSE = 1,
    SINGLE_PASS_EMISSIVE = 2,
    SINGLE_PASS_SPECULAR = 3,
    SINGLE_PASS_SPECULAR_POWER = 4,
    SINGLE_PASS_OPACITY = 5,
    SINGLE_PASS_TEXTURE_NAME = 6,
    SINGLE_PASS_TEXTURE_WRAP = 7,
    SINGLE_PASS_TEXTURE_ADDRESS_U = 8,
    SINGLE_PASS_TEXTURE_ADDRESS_V = 9,
};

// "DcDt", "DcDtEc", "DcDtOcOt" and "DcDtEcOcOt".
class CSinglePassMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    IImaInstance* m_MatAnim;

protected:
    CSinglePassMaterial();
    ~CSinglePassMaterial() noexcept(false);
};

// "DcDtTwo", "DcDtEcTwo", "DcDtOcOtTwo" and "DcDtEcOcOtTwo".
class CSinglePassTwoMaterial : public CSinglePassMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

enum DcDtEtParam
{
    DC_DT_ET_DIFFUSE = 0,
    DC_DT_ET_DIFFUSE_TEXTURE_NAME = 1,
    DC_DT_ET_DIFFUSE_TEXTURE_WRAP = 2,
    DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U = 3,
    DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V = 4,
    DC_DT_ET_EMISSIVE_TEXTURE_NAME = 5,
    DC_DT_ET_EMISSIVE_TEXTURE_WRAP = 6,
    DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U = 7,
    DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V = 8,
};

class CDcDtEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    bool m_SecondaryTextureEnabled;

protected:
    CDcDtEtMaterial();
};

enum EcEtParam
{
    EC_ET_EMISSIVE = 0,
    EC_ET_EMISSIVE_TEXTURE_NAME = 1,
    EC_ET_EMISSIVE_TEXTURE_WRAP = 2,
    EC_ET_EMISSIVE_TEXTURE_ADDRESS_U = 3,
    EC_ET_EMISSIVE_TEXTURE_ADDRESS_V = 4,
};

class CEcEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
};

class CEcEtTwoMaterial : public CEcEtMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

enum AtmosphereParam
{
    ATMOSPHERE_AMBIENT = 0,
    ATMOSPHERE_DIFFUSE = 1,
    ATMOSPHERE_FADE_TEXTURE_NAME = 2,
    ATMOSPHERE_FADE_TEXTURE_WRAP = 3,
    ATMOSPHERE_FADE_TEXTURE_ADDRESS_U = 4,
    ATMOSPHERE_FADE_TEXTURE_ADDRESS_V = 5,
    ATMOSPHERE_FADE_OFF = 6,
    ATMOSPHERE_ALPHA = 7,
    ATMOSPHERE_SCALE = 8,
};

class CAtmosphereMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    float m_FadeOff;                  // default 1
    float m_Alpha;                    // default 0.75
    float m_Scale;                    // default about 1.025
    bool m_AtmosphereEnabled;         // MATERIAL_RECORD_ATMOSPHERE

    void SetShellTransform(const MaterialSubmitContext* context);

protected:
    CAtmosphereMaterial();
};

enum BtDetailParam
{
    BT_DETAIL_AMBIENT = 0,
    BT_DETAIL_DIFFUSE = 1,
    BT_DETAIL_EMISSIVE = 2,
    BT_DETAIL_SPECULAR = 3,
    BT_DETAIL_SPECULAR_POWER = 4,
    BT_DETAIL_OPACITY = 5,
    BT_DETAIL_TEXTURE_NAME = 6,
    BT_DETAIL_TEXTURE_WRAP = 7,
    BT_DETAIL_TEXTURE_ADDRESS_U = 8,
    BT_DETAIL_TEXTURE_ADDRESS_V = 9,
    BT_DETAIL_DETAIL_TEXTURE_NAME = 10,
    BT_DETAIL_DETAIL_TEXTURE_WRAP = 11,
    BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U = 12,
    BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V = 13,
};

class CBtDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    bool m_SecondaryTextureVerified;

protected:
    CBtDetailMapMaterial();
};

class CBtDetailMapTwoMaterial : public CBtDetailMapMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

enum DetailMapParam
{
    DETAIL_MAP_AMBIENT = 0,
    DETAIL_MAP_DIFFUSE = 1,
    DETAIL_MAP_DIFFUSE_TEXTURE_NAME = 2,
    DETAIL_MAP_DIFFUSE_TEXTURE_WRAP = 3,
    DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U = 4,
    DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V = 5,
    DETAIL_MAP_FLIP_U = 6,
    DETAIL_MAP_FLIP_V = 7,
    DETAIL_MAP_DETAIL_TEXTURE_NAME = 8,
    DETAIL_MAP_DETAIL_TEXTURE_WRAP = 9,
    DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U = 10,
    DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V = 11,
    DETAIL_MAP_TILE_RATE = 12,
};

// The number of repetitions of a detail texture between the coordinates 0 and 1.
constexpr float DEFAULT_TILE_RATE = 4.0f;

// In the second of two passes a pixel is drawn when its alpha is above this.
constexpr unsigned long MASK_SECOND_PASS_ALPHA_REFERENCE = 1;

// The texture stages of the materials with a repeated detail texture: the base texture is in stage
// 0, the detail texture in stage 1. Teardown calls ResetDetailStages.
void SetDetailTileTransform(IRenderPipeline* pipeline, float tileRate);
void BindTiledDetail(IRenderPipeline* pipeline, const TexBlock& detail, float tileRate);
// detail can be null.
void BindBaseAndDetail(IRenderPipeline* pipeline, const TexBlock& base, const TexBlock* detail,
                       float tileRate);
void ResetDetailStages(IRenderPipeline* pipeline);

// The base class of the detail materials that draw twice. The second pass is blended over the first
// with the alpha of the base texture. Without detail textures there is only one pass.
class CDetailPassMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;

protected:
    float m_DetailTileRate0;
    unsigned long m_DetailPassCount;
    bool m_DetailMultiPassEnabled;     // MATERIAL_RECORD_DETAIL_TEXTURES
    bool m_DetailSecondStageVerified;

    CDetailPassMaterial();
    // pass is 0 or 1.
    virtual void ApplyPassState(unsigned long pass) = 0;
};

class CDetailMap2PassMaterial : public CDetailPassMaterial
{
public:
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;

protected:
    CDetailMap2PassMaterial();
    void ApplyPassState(unsigned long pass) override;
};

class CDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;
    float m_DetailTileRate0;
    bool m_DetailSecondStageVerified;

protected:
    CDetailMapMaterial();
};

enum TwoDetailMapParam
{
    TWO_DETAIL_MAP_AMBIENT = 0,
    TWO_DETAIL_MAP_DIFFUSE = 1,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME = 2,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP = 3,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U = 4,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V = 5,
    TWO_DETAIL_MAP_FLIP_U = 6,
    TWO_DETAIL_MAP_FLIP_V = 7,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME = 8,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP = 9,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U = 10,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V = 11,
    TWO_DETAIL_MAP_TILE_RATE0 = 12,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME = 13,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP = 14,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U = 15,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V = 16,
    TWO_DETAIL_MAP_TILE_RATE1 = 17,
};

class CTwoDetailMapMaterial : public CDetailPassMaterial
{
public:
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;

protected:
    float m_DetailTileRate1;

    CTwoDetailMapMaterial();
};

class CIllumDetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;

protected:
    void ApplyPassState(unsigned long pass) override;
};

class CMasked2DetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;

protected:
    void ApplyPassState(unsigned long pass) override;
};

enum NebulaParam
{
    NEBULA_TEXTURE_NAME = 0,
    NEBULA_TEXTURE_WRAP = 1,
    NEBULA_TEXTURE_ADDRESS_U = 2,
    NEBULA_TEXTURE_ADDRESS_V = 3,
};

// The parameters of Nebula and LightMap, in the order of NebulaParam.
constexpr unsigned long TEXTURE_PARAMETER_COUNT = 4;
extern const ShadingPropertyRecord TEXTURE_PARAMETERS[TEXTURE_PARAMETER_COUNT];

// "LightMap".
class CFLightMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
};

class CNebulaMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
};

class CNebulaTwoMaterial : public CNebulaMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

class CNullMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
};

// The complete material object: the material class as a component that can be aggregated.
template <class ImplType>
class CMaterialObject final : public CAggregatedComponent<CMaterialObject<ImplType>, ImplType>
{
public:
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return this->GetInnerUnknown()->QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return this->GetInnerUnknown()->AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return this->GetInnerUnknown()->Release(); }
};

class CBatchedFace final : public IBatchedMaterial
{
public:
    explicit CBatchedFace(class CBatchedMaterial* owner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API CreateInnerMaterial(char const* name) override;
    Genresult DACOM_API SetBatchBin(unsigned long bin) override;
    Genresult DACOM_API GetBatchBin(unsigned long* out) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start, unsigned long count,
                              unsigned long ibStart, unsigned long indexSpan, unsigned long flags) override;

private:
    class CBatchedMaterial* m_Owner;
};

class CBatchedMaterial final : public CAggregatedComponent<CBatchedMaterial, IMaterial>
{
public:
    CBatchedMaterial();
    ~CBatchedMaterial() noexcept(false);

    // IMaterial and IBatchedMaterial.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API SetName(const char* name) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                               ShadingPropertyRecord* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index,
                                          ShadingPropertyValue* outValue) override;
    Genresult DACOM_API SetParameterValue(unsigned long index,
                                          const ShadingPropertyValue* value) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    Genresult __thiscall ApplyInitialRenderStates(void* unused) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;

private:
    // The batched face works on the material's own state.
    friend class CBatchedFace;

    CBatchedFace m_Batched; // the IBatchedMaterial face
    unsigned long m_BatchBin; // -1 until set or cached by ApplyVerify
    IDAComponent* m_InnerController; // inner unknown of the wrapped material, holds a reference
    IMaterial* m_Inner;
    IMaterialBatcher2* m_Batcher; // queried in Initialize, borrowed

public:
    IMaterial* InnerMaterial() const;
};
