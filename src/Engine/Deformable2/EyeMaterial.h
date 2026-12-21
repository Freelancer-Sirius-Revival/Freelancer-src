// Declarations of the EyeMaterial class: an IMaterial implementation with a parameter table,
// built on a shared material base and an aggregated inner unknown.
//
// Materials named by the pattern "^eye*" are bound to this class (BindEyeMaterials).
//
// Retail: Deformable2.dll, EyeMaterial (shared material base in imaterialimpl.h).

#pragma once

#include "Deformable2Internal.h"

// One texture row, one per MATERIAL_PARAM_TEXTURE_NAME parameter (Initialize counts them).
struct MaterialTextureRow
{
    char* Name;                 // owned char[] from StoreParameterValue
    int Handle;                 // ITextureLibrary2 playback group id, -1 = none
    TextureFrame Frame;         // current stage handle and UV rectangle
    unsigned long WrapMode;    // "Texture Wrap Mode", default 4
    unsigned long AddressU;     // "Texture U Address Mode"
    unsigned long AddressV;     // "Texture V Address Mode"
    unsigned char SingleFrame; // Setup: GetFrameCount == 1

    MaterialTextureRow();
    // Rows release their owned name buffers in reverse array order.
    ~MaterialTextureRow();
    MaterialTextureRow(const MaterialTextureRow&) = delete;
    MaterialTextureRow& operator=(const MaterialTextureRow&) = delete;
};

// CEyeMaterial parameter ids (the rows of its property table).
enum EyeMaterialParam
{
    EYE_MATERIAL_AMBIENT = 0,
    EYE_MATERIAL_DIFFUSE = 1,
    EYE_MATERIAL_EMISSIVE = 2,
    EYE_MATERIAL_SPECULAR = 3,
    EYE_MATERIAL_SPECULAR_POWER = 4,
    EYE_MATERIAL_OPACITY = 5,
    EYE_MATERIAL_TEXTURE_NAME = 6,
    EYE_MATERIAL_TEXTURE_WRAP = 7,
    EYE_MATERIAL_TEXTURE_ADDRESS_U = 8,
    EYE_MATERIAL_TEXTURE_ADDRESS_V = 9,
    EYE_MATERIAL_PARAM_COUNT,
};

// The shared material base: pipeline interfaces, name, texture rows and the D3D material.
class CEyeMaterialImpl : public IMaterial
{
public:
    CEyeMaterialImpl();
    virtual ~CEyeMaterialImpl();

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart,
                               unsigned long indexSpan, unsigned long flags) override;
    Genresult DACOM_API SetName(const char* name) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                               ShadingPropertyRecord* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index,
                                          ShadingPropertyValue* outValue) override;
    Genresult DACOM_API SetParameterValue(unsigned long index,
                                          const ShadingPropertyValue* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    Genresult __thiscall ApplyInitialRenderStates(void* param1) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLib;
    IVertexBufferManager* m_VertexBufferMgr;
    IRPDraw* m_Draw;
    char* m_Name;
    MaterialTextureRow* m_TextureRows;     // new[] block
    unsigned long m_TextureRowCount;
    D3DMATERIAL8 m_Material;
    unsigned char m_Translucent;           // GetRenderFlags: 0xA : 8
    // The original also stored the one-bit alpha test here. Only UpdateTranslucency uses it.

    // Setup and opacity changes return the result of this alpha test.
    Genresult UpdateTranslucency();
};

// The inner (non-delegating) unknown of CEyeMaterial.
class CEyeMaterial;

struct CEyeMaterialInner : IDAComponent
{
private:
    unsigned long m_RefCount;  // 1 at construction
    CEyeMaterial* m_Owner;

public:
    // The live inner unknown: one reference, pointing at its object.
    void Init(CEyeMaterial* owner)
    {
        m_RefCount = 1;
        m_Owner = owner;
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// The EyeMaterial component: the material base with its parameter table, the bone-driven eye UV
// offset and aggregation.
class CEyeMaterial : public CEyeMaterialImpl
{
public:
    CEyeMaterial();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;

private:
    IDAComponent* m_Controlling;  // the descriptor's outer, or &m_Inner when that is null
    CEyeMaterialInner m_Inner;

public:
    // The aggregate wiring: an outer controls the object and receives the inner unknown;
    // without one the inner unknown controls it.
    void AttachController(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Controlling = outer != nullptr ? outer : &m_Inner;
        if (outer != nullptr)
            *innerOut = &m_Inner;
    }
};

bool RegisterEyeMaterialFactory();
// Registers the factory, then maps "^eye*" materials to it.
void BindEyeMaterials(IMaterialLibrary* materialLib);
