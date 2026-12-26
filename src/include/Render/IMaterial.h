// The material interface, the submit flags and context, and the parameter types.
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

enum MaterialSubmitFlag
{
    MATERIAL_SUBMIT_KEEP_VERTICES = 0x4,   // the batcher keeps SourceVertices without a copy
    MATERIAL_SUBMIT_KEEP_INDICES = 0x8,    // the batcher keeps Indices without a copy
    MATERIAL_SUBMIT_SORT_DEPTH = 0x20,     // SortDepth is set; without it: average of the vertices
    MATERIAL_SUBMIT_COMPUTE_DEPTH = 0x40,  // depth from the world position
    MATERIAL_SUBMIT_USE_BUFFERS = 0x100,   // draw from VertexListing and IndexScratch
    MATERIAL_SUBMIT_NO_ALPHA_TEST = 0x400,  // SinglePass leaves the alpha test as it is
};

// Where a material stores one parameter: a number, a float, a colour, an owned text or a component.
class MaterialParamTarget
{
public:
    MaterialParamTarget() = default;
    MaterialParamTarget(unsigned long* integer) : m_Kind(KIND_INTEGER), m_Address(integer) {}
    MaterialParamTarget(float* value) : m_Kind(KIND_FLOAT), m_Address(value) {}
    MaterialParamTarget(D3DCOLORVALUE* color) : m_Kind(KIND_COLOR), m_Address(color) {}
    MaterialParamTarget(char** text) : m_Kind(KIND_TEXT), m_Address(text) {}
    MaterialParamTarget(IDAComponent** component) : m_Kind(KIND_COMPONENT), m_Address(component) {}

    // True for a parameter that the material does not store.
    bool IsEmpty() const { return m_Address == nullptr; }

    // Null when the storage is of another kind.
    unsigned long* Integer() const { return Get<unsigned long>(KIND_INTEGER); }
    char** Text() const { return Get<char*>(KIND_TEXT); }
    IDAComponent** Component() const { return Get<IDAComponent*>(KIND_COMPONENT); }

    // A float takes the first value, a colour three or four. The values are copied as bits,
    // because the material file can hold any bits.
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

struct IMaterial : IDAComponent
{
    virtual Genresult DACOM_API Initialize(IDAComponent* outer) = 0;
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) = 0;
    // Binds the material and asks the device whether it can draw it.
    virtual Genresult DACOM_API ApplyVerify(const void* context, float extra) = 0;
    // Animated materials also advance by delta.
    virtual Genresult DACOM_API ResolveTextures(float delta) = 0;
    virtual Genresult DACOM_API Bind(const MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(const MaterialSubmitContext* context) = 0;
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
    virtual Genresult DACOM_API GetParameterDescriptor(unsigned long index,
                                                       ShadingPropertyRecord* outDesc) = 0;
    virtual Genresult DACOM_API GetParameterValue(unsigned long index,
                                                  ShadingPropertyValue* outValue) = 0;
    virtual Genresult DACOM_API SetParameterValue(unsigned long index,
                                                  const ShadingPropertyValue* value) = 0;
    virtual const char* __thiscall ClassName() = 0;
    virtual ~IMaterial() noexcept(false) {}
    virtual Genresult __thiscall InitializeFromDescriptor(void* desc) = 0;
    virtual Genresult __thiscall ApplyInitialRenderStates(void* unused) = 0;
    virtual Genresult __thiscall Setup() = 0;
    virtual bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                                     const ShadingPropertyRecord* entry,
                                                     const ShadingPropertyValue* value) = 0;
    virtual Genresult __thiscall StoreParameterValue(unsigned long index,
                                                     const ShadingPropertyRecord* entry,
                                                     const ShadingPropertyValue* value) = 0;
    // Returns the number of entries. The table belongs to the class of the material.
    virtual unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) const = 0;
    // Empty when the material does not store the parameter.
    virtual MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) = 0;
    virtual Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long DACOM_API InnerAddRef() = 0;
    virtual unsigned long DACOM_API InnerRelease() = 0;
};
// The type of a material parameter.
enum MaterialParamType
{
    MATERIAL_PARAM_NONE = 0,        // also the state of a table that is not built yet
    MATERIAL_PARAM_INTEGER = 1,
    MATERIAL_PARAM_FLOAT = 2,       // limited by Minimum and Maximum
    MATERIAL_PARAM_VECTOR3 = 3,
    MATERIAL_PARAM_VECTOR4 = 4,
    MATERIAL_PARAM_STRING = 5,      // owned copy on the process heap
    MATERIAL_PARAM_COMPONENT = 6,   // holds a reference
    MATERIAL_PARAM_TEXTURE_NAME = 7, // one texture for each entry ("Dt_name")
    MATERIAL_PARAM_WRAP_MODE = 8,    // bits 4 to 7 of "Dt_flags"
    MATERIAL_PARAM_ADDRESS_MODE = 9, // two bits of "Dt_flags"
    MATERIAL_PARAM_UNKNOWN_10 = 10,  // not used by any material
};

// Wrap mode 4 selects the texture coordinate set 0, 5 the set 1, and so on.
constexpr unsigned long TEXTURE_WRAP_FIRST_COORD_SET = 4;

// 0 for a type that is not made of floats.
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

enum MaterialParamFlag
{
    MATERIAL_PARAM_FLAG_NOT_SAVED = 0x1,      // not in the material file
    MATERIAL_PARAM_FLAG_REPORT_LOAD_FAILURE = 0x4, // a load failure is logged
    MATERIAL_PARAM_FLAG_ADDRESS_U = 0x20000,
    MATERIAL_PARAM_FLAG_ADDRESS_V = 0x40000,
};

// The known bits of IMaterial::GetRenderFlags.
enum MaterialRenderFlag
{
    // A TriMesh copies the vertices for each draw.
    MATERIAL_RENDER_NO_LISTING_REUSE = 0x1,
    MATERIAL_RENDER_TRANSLUCENT = 0x2, // drawn in bin 1 of the batcher
    // A TriMesh can use the vertices in the buffer again for the next draw.
    MATERIAL_RENDER_LISTING_REUSE = 0x8,
    MATERIAL_RENDER_BATCHED = 0x10,
    MATERIAL_RENDER_REBIND = 0x20,     // bind for each draw, also when the material is the same
};

// The instance data of the materials HUDIcon and ExclusionZone; the client sets it.
struct MaterialInstanceColor
{
    D3DCOLORVALUE Ambient;
    float DiffuseAlpha;
};

struct IBScratch
{
    void* IndexBuffer;
    unsigned long Bias;
};

// Everything in it is borrowed.
struct MaterialSubmitContext
{
    InstanceIndex Inst;
    const Transform* World;
    const Transform* View;
    const RpVertexSrcDesc* SourceVertices;
    unsigned short* Indices;
    VBListing* VertexListing;
    IBScratch* IndexScratch;
    IMaterial* ReplacedMaterial; // the original material while an override draws
    void* MaterialContext; // the meaning depends on the material
};
