// "EyeMaterial": the material of an eye, whose texture follows the eye bone. Materials with a name
// that matches "^eye*" get this class.
//
// Retail: Deformable2.dll, EyeMaterial (shared material base in imaterialimpl.h).

#pragma once

#include "Deformable2Internal.h"

// A texture parameter of the material.
struct MaterialTextureRow
{
    char* Name;                 // owned
    int Handle;                 // playback id, or -1
    TextureFrame Frame;
    unsigned long WrapMode;
    unsigned long AddressU;
    unsigned long AddressV;
    bool SingleFrame; // not animated

    MaterialTextureRow();
    ~MaterialTextureRow();
    MaterialTextureRow(const MaterialTextureRow&) = delete;
    MaterialTextureRow& operator=(const MaterialTextureRow&) = delete;
};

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

// The part of a material that does not depend on the eye.
class CEyeMaterialImpl : public IMaterial
{
public:
    CEyeMaterialImpl();
    virtual ~CEyeMaterialImpl();

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void const* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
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

protected:
    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLib;
    IVertexBufferManager* m_VertexBufferMgr;
    IRPDraw* m_Draw;
    char* m_Name;
    MaterialTextureRow* m_TextureRows;     // owned
    unsigned long m_TextureRowCount;
    D3DMATERIAL8 m_Material;
    bool m_Translucent;

    // Chooses the blending again after a change of the opacity or the texture.
    Genresult UpdateTranslucency();
};

// The EyeMaterial component: the material base with its parameter table, the bone-driven eye UV
// offset.
class CEyeMaterial final : public CAggregatedComponent<CEyeMaterial, CEyeMaterialImpl>
{
public:
    // IMaterial only.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;
};

// Registers the EyeMaterial component, then maps "^eye*" materials to it.
void BindEyeMaterials(IMaterialLibrary* materialLib);
