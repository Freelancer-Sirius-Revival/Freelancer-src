// IMaterial and its companions: the material interface, the submit flags and the submit context
// that the material batcher and the render components use.
//
// Retail: flmaterials.dll, IMaterial.

#pragma once

#include "DACOM/DACOM.h"
#include "Decomp/BitCast.h"
#include "EngBase/IEngineInstance.h"
#include "Render/IRenderPipeline.h"

#include <cstddef>

struct RpVertexSrcDesc;
struct MaterialSubmitContext;
struct ShadingPropertyRecord;
struct ShadingPropertyValue;

// Flags argument of IMaterial::Submit and IMaterialBatcher2::Submit.
enum MaterialSubmitFlag
{
    MATERIAL_SUBMIT_KEEP_VERTICES = 0x4,   // SourceVertices outlives the call: the batcher queues the pointer, not a copy
    MATERIAL_SUBMIT_KEEP_INDICES = 0x8,    // Indices outlives the call: the batcher queues the pointer, not a copy
    MATERIAL_SUBMIT_SORT_DEPTH = 0x20,     // SortDepth supplies the depth instead of averaging vertex positions
    MATERIAL_SUBMIT_COMPUTE_DEPTH = 0x40,  // CBatchedMaterial derives SortDepth from the world translation, then sets 0x20
    MATERIAL_SUBMIT_USE_BUFFERS = 0x100,   // VertexListing / IndexScratch are valid: draw through the bound buffers (IRPDraw + IndexScratch->Bias)
    MATERIAL_SUBMIT_NO_ALPHA_TEST = 0x400,  // SinglePass skips its alpha-test scope
};

// The storage of one material parameter in its material, as IMaterial::GetParameterAddress gives
// it: a word, a float, a colour, an owned text or a held component, or none. The float types of
// MaterialParamType map to a float (MATERIAL_PARAM_FLOAT) or a colour (the vectors; VECTOR3 is
// r, g, b).
class MaterialParamTarget
{
public:
    MaterialParamTarget() = default;
    MaterialParamTarget(unsigned long* integer) : m_Kind(KIND_INTEGER), m_Address(integer) {}
    MaterialParamTarget(float* value) : m_Kind(KIND_FLOAT), m_Address(value) {}
    MaterialParamTarget(D3DCOLORVALUE* color) : m_Kind(KIND_COLOR), m_Address(color) {}
    MaterialParamTarget(char** text) : m_Kind(KIND_TEXT), m_Address(text) {}
    MaterialParamTarget(IDAComponent** component) : m_Kind(KIND_COMPONENT), m_Address(component) {}

    // No storage: the material has no such parameter, or the parameter has no storage of its own.
    bool IsEmpty() const { return m_Address == nullptr; }

    // The storage, or null when it is of another kind.
    unsigned long* Integer() const { return Get<unsigned long>(KIND_INTEGER); }
    char** Text() const { return Get<char*>(KIND_TEXT); }
    IDAComponent** Component() const { return Get<IDAComponent*>(KIND_COMPONENT); }

    // Copies count floats (MaterialParamFloatCount of the value's type) into the storage: a float
    // takes the first, a colour takes r, g and b and, with four, a. The floats are copied as bits,
    // so that a value read from a material file keeps them.
    void StoreFloats(const float* values, unsigned long count) const
    {
        if (float* value = Get<float>(KIND_FLOAT))
        {
            if (count != 0)
                BitCopy(*value, values[0]);
        }
        else if (D3DCOLORVALUE* color = Get<D3DCOLORVALUE>(KIND_COLOR))
        {
            if (count == 4)
                BitCopy(color->a, values[3]);
            if (count >= 3)
            {
                BitCopy(color->b, values[2]);
                BitCopy(color->g, values[1]);
            }
            if (count != 0)
                BitCopy(color->r, values[0]);
        }
    }

    // Copies count floats out of the storage, in the order StoreFloats takes them.
    void LoadFloats(float* values, unsigned long count) const
    {
        if (const float* value = Get<float>(KIND_FLOAT))
        {
            if (count != 0)
                BitCopy(values[0], *value);
        }
        else if (const D3DCOLORVALUE* color = Get<D3DCOLORVALUE>(KIND_COLOR))
        {
            if (count == 4)
                BitCopy(values[3], color->a);
            if (count >= 3)
            {
                BitCopy(values[2], color->b);
                BitCopy(values[1], color->g);
            }
            if (count != 0)
                BitCopy(values[0], color->r);
        }
    }

private:
    enum Kind
    {
        KIND_NONE,
        KIND_INTEGER,
        KIND_FLOAT,
        KIND_COLOR,
        KIND_TEXT,
        KIND_COMPONENT,
    };

    template <class Type>
    Type* Get(Kind kind) const
    {
        return m_Kind == kind ? static_cast<Type*>(m_Address) : nullptr;
    }

    Kind m_Kind = KIND_NONE;
    void* m_Address = nullptr;
};

// Shared material contract. Keep the declared calling conventions and slot order.
struct IMaterial : IDAComponent
{
    virtual Genresult DACOM_API Initialize(IDAComponent* outer) = 0;
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) = 0;
    // Bind for a pipeline check, then tear down. Only the verification result is returned.
    virtual Genresult DACOM_API ApplyVerify(void* context, float extra) = 0;
    // Refresh texture handles; animated materials also advance by delta.
    virtual Genresult DACOM_API ResolveTextures(float delta) = 0;
    virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                       unsigned long ibStart, unsigned long indexSpan,
                                       unsigned long flags) = 0;
    virtual Genresult DACOM_API SetName(const char* name) = 0;
    virtual Genresult DACOM_API GetName(char* out, unsigned long size) = 0;
    virtual Genresult DACOM_API CopyClassName(char* out, unsigned long size) = 0;
    virtual Genresult DACOM_API GetPassCount(int* out) = 0;
    virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0;
    virtual Genresult DACOM_API GetParameterCount(unsigned long* outCount) = 0;
    // Copy the descriptor and its default value and limits into the caller's record.
    virtual Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                                       ShadingPropertyRecord* outDesc) = 0;
    // Copy the live property into the caller's typed value.
    virtual Genresult DACOM_API GetParameterValue(unsigned long index,
                                                  ShadingPropertyValue* outValue) = 0;
    virtual Genresult DACOM_API SetParameterValue(unsigned long index,
                                                  const ShadingPropertyValue* value) = 0;
    virtual const char* __thiscall ClassName() = 0;
    virtual ~IMaterial() noexcept(false) {}
    virtual Genresult __thiscall InitializeFromDescriptor(void* desc) = 0;
    virtual Genresult __thiscall ApplyInitialRenderStates(void* param1) = 0;
    virtual Genresult __thiscall Setup() = 0;
    virtual bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                                     const ShadingPropertyRecord* entry,
                                                     const ShadingPropertyValue* value) = 0;
    virtual Genresult __thiscall StoreParameterValue(unsigned long index,
                                                     const ShadingPropertyRecord* entry,
                                                     const ShadingPropertyValue* value) = 0;
    // Return the count. If supplied, outBase receives the material's shared table.
    virtual unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) = 0;
    // The storage of the indexed property in this material; empty when it has none. The return
    // type is not the original's (a plain address); every implementation is in the decomp.
    virtual MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) = 0;
    virtual Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long DACOM_API InnerAddRef() = 0;
    virtual unsigned long DACOM_API InnerRelease() = 0;
};
// Tag of a typed material parameter cell: ShadingPropertyValue::Type and the matching cells of
// every material's parameter descriptor table.
enum MaterialParamType
{
    MATERIAL_PARAM_NONE = 0,        // an empty cell; a schema whose first cell has it is not built yet
    MATERIAL_PARAM_INTEGER = 1,     // raw dword read from the property file as is
    MATERIAL_PARAM_FLOAT = 2,       // one float (range-checked against Minimum / Maximum)
    MATERIAL_PARAM_VECTOR3 = 3,     // three floats, 12 bytes in the property file
    MATERIAL_PARAM_VECTOR4 = 4,     // four floats, 16 bytes in the property file
    MATERIAL_PARAM_STRING = 5,      // ProcessHeap copy of a string
    MATERIAL_PARAM_COMPONENT = 6,   // AddRef'd IDAComponent
    MATERIAL_PARAM_TEXTURE_NAME = 7, // string like 5; one texture block per entry ("Dt_name")
    MATERIAL_PARAM_WRAP_MODE = 8,    // texture wrap mode, bits 4..7 of the "Dt_flags" word
    MATERIAL_PARAM_ADDRESS_MODE = 9, // texture U or V address mode, a 2-bit field of "Dt_flags"
    MATERIAL_PARAM_UNKNOWN_10 = 10,  // copied like the other single-dword tags; no table declares it
};

// Wrap mode 4 selects coordinate set 0, mode 5 selects set 1, and so on.
constexpr unsigned long TEXTURE_WRAP_FIRST_COORD_SET = 4;

// The number of floats a value of the type holds: 1 for MATERIAL_PARAM_FLOAT, 3 or 4 for the
// vectors, 0 for the other types.
inline unsigned long MaterialParamFloatCount(unsigned long type)
{
    switch (type)
    {
    case MATERIAL_PARAM_FLOAT: return 1;
    case MATERIAL_PARAM_VECTOR3: return 3;
    case MATERIAL_PARAM_VECTOR4: return 4;
    default: return 0;
    }
}

// Flags dword of a material parameter descriptor (ShadingPropertyRecord::Flags).
enum MaterialParamFlag
{
    MATERIAL_PARAM_FLAG_NOT_SAVED = 0x1,      // skipped by LoadProperties / SaveProperties
    MATERIAL_PARAM_FLAG_REPORT_LOAD_FAILURE = 0x4, // flmaterials' loader reports the entry when it fails to load
    MATERIAL_PARAM_FLAG_ADDRESS_U = 0x20000,  // address-mode entry that reads the U field
    MATERIAL_PARAM_FLAG_ADDRESS_V = 0x40000,  // address-mode entry that reads the V field
};

// Bits of IMaterial::GetRenderFlags that are established. The other bits of the value are set by
// the individual materials and read by the render bucket sort in RendComp.
enum MaterialRenderFlag
{
    MATERIAL_RENDER_TRANSLUCENT = 0x2, // alpha-blended; the batcher puts it in bin 1
    MATERIAL_RENDER_BATCHED = 0x10,    // added by CBatchedMaterial around the inner material's flags
    MATERIAL_RENDER_REBIND = 0x20,     // bind for each draw even if the material hasn't changed
};

// The engine instance user data the HUDIcon and ExclusionZone materials draw with, set by the
// client (CMeshHolder's user floats, the nebula exclusion shells): the ambient colour (the
// ExclusionZone material reads r, g and b), then the diffuse alpha.
struct MaterialInstanceColor
{
    D3DCOLORVALUE Ambient;
    float DiffuseAlpha;
};

// Borrowed index-buffer handle and draw offset.
struct IBScratch
{
    void* IndexBuffer;          // IRPIndexBuffer handle
    unsigned long Bias;         // RendComp: VMeshData+0x1C + VMeshRef.IndexStart;
};

// Borrowed context for Bind, Teardown and Submit.
struct MaterialSubmitContext
{
    InstanceIndex Inst;
    const Transform* World;
    const Transform* View;
    const RpVertexSrcDesc* SourceVertices;
    unsigned short* Indices;    // deformable2 0
    VBListing* VertexListing;
    IBScratch* IndexScratch;
    IMaterial* ReplacedMaterial; // Original facegroup material while an override draws.
    void* MaterialContext; // Material-specific context; meaning remains unknown.
};
