// CFALMaterial, the stub material that alchemy.dll builds at load, and its batched material
// facet. It answers "1.11_IMaterial" and "1.11_IBatchedMaterial" and is not one of the
// registered component names.
//
// Retail: alchemy.dll, ALMaterial.

#pragma once

#include "AlchemyInternal.h"
#include "Render/IBatchedMaterial.h"

// Alchemy creates one ALMaterial at DLL load. Its IMaterial interface is shorter
// than FLMaterials', but the batch facet implements the shared IBatchedMaterial.
namespace AlchemyImpl
{
    class CFALMaterial;

    // QueryInterface and reference counting delegate to the outer material.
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
        Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
        Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
        Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan, unsigned long flags) override;

    private:
        CFALMaterial* m_Outer;
    };

    // The "1.11_IMaterial" interface.
    struct IALMaterial : IDAComponent
    {
        virtual Genresult DACOM_API Initialize(void* outer) = 0;
        virtual Genresult DACOM_API LoadFromFileSystem(void* fileSystem) = 0;
        virtual Genresult DACOM_API SaveProperties(void* fileSystem) = 0;
        virtual Genresult DACOM_API ApplyVerify(void* context, void* extra) = 0;
        virtual Genresult DACOM_API ResolveTextures(void* delta) = 0;
        virtual Genresult DACOM_API Bind(void* context) = 0;
        virtual Genresult DACOM_API Teardown(void* context) = 0;
        virtual Genresult DACOM_API Submit(void* context, void* primType, void* start, void* count,
                                           void* ibStart, void* indexSpan, void* flags) = 0;
        virtual Genresult DACOM_API SetName(void* name) = 0;
        virtual Genresult DACOM_API GetName(void* out, void* size) = 0;
        virtual Genresult DACOM_API CopyClassName(void* out, void* size) = 0;
        virtual Genresult DACOM_API GetPassCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetParameterDescriptor(void* index, void* outDesc) = 0;
        virtual Genresult DACOM_API GetParameterValue(void* index, void* outDesc) = 0;
        virtual Genresult DACOM_API SetParameterValue(void* index, void* value) = 0;
        // Returns "ALMaterial". __thiscall, as the shared IMaterial::ClassName
        // (Render/IMaterial.h) declares the same method.
        virtual const char* __thiscall GetClassName() = 0;
    };

    class CFALMaterial final : public IALMaterial
    {
    public:
        CFALMaterial() : m_Facet(this), m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Initialize(void* outer) override;
        Genresult DACOM_API LoadFromFileSystem(void* fileSystem) override;
        Genresult DACOM_API SaveProperties(void* fileSystem) override;
        Genresult DACOM_API ApplyVerify(void* context, void* extra) override;
        Genresult DACOM_API ResolveTextures(void* delta) override;
        Genresult DACOM_API Bind(void* context) override;
        Genresult DACOM_API Teardown(void* context) override;
        Genresult DACOM_API Submit(void* context, void* primType, void* start, void* count,
                                   void* ibStart, void* indexSpan, void* flags) override;
        Genresult DACOM_API SetName(void* name) override;
        Genresult DACOM_API GetName(void* out, void* size) override;
        Genresult DACOM_API CopyClassName(void* out, void* size) override;
        Genresult DACOM_API GetPassCount(unsigned long* out) override;
        Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
        Genresult DACOM_API GetParameterCount(unsigned long* out) override;
        Genresult DACOM_API GetParameterDescriptor(void* index, void* outDesc) override;
        Genresult DACOM_API GetParameterValue(void* index, void* outDesc) override;
        Genresult DACOM_API SetParameterValue(void* index, void* value) override;
        const char* __thiscall GetClassName() override;

        // Both Bind methods apply the same render and texture-stage state block as
        // BeginDraw (ApplyParticleDrawRenderState), then return success.
        static Genresult ApplyDefaultRenderPipelineState();

    private:
        // Both interfaces share m_RefCount. The facet keeps an outer pointer instead of
        // relying on the object layout.
        CFALBatchedMaterialFacet m_Facet;
        unsigned long m_RefCount;
    };

    // The global instance built at DLL load.
    extern CFALMaterial g_DefaultALMaterial;

} // namespace AlchemyImpl
