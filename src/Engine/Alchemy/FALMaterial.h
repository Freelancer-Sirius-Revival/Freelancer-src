// CFALMaterial, the material of all particles. There is one, made when the DLL is loaded.
//
// Retail: alchemy.dll, ALMaterial.

#pragma once

#include "AlchemyInternal.h"
#include "Render/IBatchedMaterial.h"
#include "DACOM/CountedComponent.h"

namespace AlchemyImpl
{
    class CFALMaterial;

    // Counts its references at the material.
    class CFALBatchedMaterialFacet final : public IBatchedMaterial
    {
    public:
        explicit CFALBatchedMaterialFacet(CFALMaterial* outer) : m_Outer(outer) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API CreateInnerMaterial(char const* name) override;
        Genresult DACOM_API SetBatchBin(unsigned long bin) override;
        Genresult DACOM_API GetBatchBin(unsigned long* out) override;
        Genresult DACOM_API Bind(MaterialSubmitContext const* context) override;
        Genresult DACOM_API Teardown(MaterialSubmitContext const* context) override;
        Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan, unsigned long flags) override;

    private:
        CFALMaterial* m_Outer;
    };

    // The "1.11_IMaterial" interface. It is shorter than the IMaterial of FLMaterials.
    struct IALMaterial : IDAComponent
    {
        virtual Genresult DACOM_API Initialize(IDAComponent* outer) = 0;
        virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) = 0;
        virtual Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) = 0;
        virtual Genresult DACOM_API ApplyVerify(void* context, float extra) = 0;
        virtual Genresult DACOM_API ResolveTextures(float delta) = 0;
        virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0;
        virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0;
        virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                           unsigned long start, unsigned long count, unsigned long ibStart,
                                           unsigned long indexSpan, unsigned long flags) = 0;
        virtual Genresult DACOM_API SetName(const char* name) = 0;
        virtual Genresult DACOM_API GetName(char* out, unsigned long size) const = 0;
        virtual Genresult DACOM_API CopyClassName(char* out, unsigned long size) = 0;
        virtual Genresult DACOM_API GetPassCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                                           ShadingPropertyRecord* outDesc) const = 0;
        virtual Genresult DACOM_API GetParameterValue(unsigned long index,
                                                      ShadingPropertyValue* outDesc) const = 0;
        virtual Genresult DACOM_API SetParameterValue(unsigned long index,
                                                      const ShadingPropertyValue* value) = 0;
        virtual const char* __thiscall GetClassName() = 0;
    };

    class CFALMaterial final : public CCountedComponent<CFALMaterial, IALMaterial>
    {
    public:
        CFALMaterial() : m_Facet(this) {}

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API Initialize(IDAComponent* outer) override;
        Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
        Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
        Genresult DACOM_API ApplyVerify(void* context, float extra) override;
        Genresult DACOM_API ResolveTextures(float delta) override;
        Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
        Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
        Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan, unsigned long flags) override;
        Genresult DACOM_API SetName(const char* name) override;
        Genresult DACOM_API GetName(char* out, unsigned long size) const override;
        Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
        Genresult DACOM_API GetPassCount(unsigned long* out) override;
        Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
        Genresult DACOM_API GetParameterCount(unsigned long* out) override;
        Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                                   ShadingPropertyRecord* outDesc) const override;
        Genresult DACOM_API GetParameterValue(unsigned long index, ShadingPropertyValue* outDesc) const override;
        Genresult DACOM_API SetParameterValue(unsigned long index, const ShadingPropertyValue* value) override;
        const char* __thiscall GetClassName() override;

        // Sets the render states that BeginDraw sets.
        static Genresult ApplyDefaultRenderPipelineState();

    private:
        CFALBatchedMaterialFacet m_Facet;
    };

    extern CFALMaterial g_DefaultALMaterial;

} // namespace AlchemyImpl
