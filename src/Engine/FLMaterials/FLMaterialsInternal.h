// Declarations of the Freelancer game materials: CMaterialImpl, the base every flmaterials
// material shares, the fifteen material classes derived from it (nomad, HUD icon and animation,
// glass, cloak, wire, shadow, backdrop, env map, planet water and others), and the aggregation
// wrapper CFlmMaterialObject.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp and libs\include\IMaterialImpl.h.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"
#include "Render/IFLAppearance.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

struct IEngine;

// Registration uses this opaque token; callers remove const explicitly.
static const void* REGISTER_PRIORITY = (void*)0x80000000;

static const char* const NAME_GLASS_MATERIAL = "GlassMaterial";
static const char* const NAME_HIGH_GLASS_MATERIAL = "HighGlassMaterial";
static const char* const NAME_GF_GLASS_MATERIAL = "GFGlassMaterial";
static const char* const NAME_NOMAD_MATERIAL = "NomadMaterial";
static const char* const NAME_NOMAD_NO_BENDY = "NomadMaterialNoBendy";
static const char* const NAME_BACKDROP_MATERIAL = "BackdropMaterial";
static const char* const NAME_STARSPHERE_MATERIAL = "StarsphereMaterial";
static const char* const NAME_HUD_ICON_MATERIAL = "HUDIconMaterial";
static const char* const NAME_HUD_ANIM_MATERIAL = "HUDAnimMaterial";
static const char* const NAME_COLORIZE_MATERIAL = "ColorizeMaterial";
static const char* const NAME_CLOAK_MATERIAL = "CloakMaterial";
static const char* const NAME_WIRE_MATERIAL = "WireMaterial";
static const char* const NAME_WIRE_MATERIAL2 = "WireMaterial2";
static const char* const NAME_EXCLUSION_ZONE_MATERIAL = "ExclusionZoneMaterial";
static const char* const NAME_ENV_MAP_MATERIAL = "EnvMapMaterial";
static const char* const NAME_SHADOW_MATERIAL = "ShadowMaterial";
static const char* const NAME_ENGINE_GLOW_MATERIAL = "EngineGlowMaterial";
static const char* const NAME_VISIBLE_COUNTER_MATERIAL = "VisibleCounterMaterial";
static const char* const NAME_PLANET_WATER_MATERIAL = "PlanetWaterMaterial";
static const char* const NAME_FL_APPEARANCE = "FLAppearance";

void FlmFdump(int flags, const char* file, int line, const char* kind, const char* message);

Genresult FlmCreateAppearanceInstance(EngineComponentDesc* desc, void** instance);

// The visible geometry counters: CVisibleCounterMaterial::Submit adds to them,
// CountVisibleGeometry resets and reads them.
extern unsigned long g_VisibleSubmissionCount;
extern unsigned long g_VisibleIndexCount;
extern unsigned long g_VisibleVertexCount;
void FlmVisibleCounterReset();
// The result of IFLAppearance::CountVisibleGeometry: the three counters in this order.
struct VisibleGeometryCounts
{
    unsigned long Submissions;
    unsigned long Indices;
    unsigned long Vertices;
};
void FlmVisibleCounterCopy(VisibleGeometryCounts* out);

// Borrowed engine outer component cached by g_FLAppearance initialization.
extern IEngine* g_FlmEngineOuter;

// Look up the root instance's fade value or environment texture name; leave out untouched on a miss.
bool FlmLookupInstanceValue(int id, void** out);

// FlmTextureRecord::Wrap values from this one up select texture coordinate set
// Wrap - TEXTURE_WRAP_FIRST_COORD_SET.
const unsigned long TEXTURE_WRAP_FIRST_COORD_SET = 4;
// FlmTextureRecord::PlaybackGroupID of a record without a playback group.
const int NO_PLAYBACK_GROUP = -1;

// One texture of a material: CMaterialImpl::Initialize allocates one per texture-name
// parameter, GetParameterAddress hands out its parameter fields, Setup resolves the name
// through the texture library.
struct FlmTextureRecord
{
    char* Name;                  // the texture-name parameter, malloc'ed; freed on release
    int PlaybackGroupID;         // the texture library playback group, or NO_PLAYBACK_GROUP
    // The current frame from ITextureLibrary2::GetFrame; Handle is 0 when there is none.
    // Nothing reads the UV rectangle. new[] leaves it uninitialised.
    TextureFrame Frame;
    // The wrap parameter (see TEXTURE_WRAP_FIRST_COORD_SET); initially coordinate set 0.
    unsigned long Wrap;
    unsigned long AddressU;      // D3DTSS_ADDRESSU minus 1; initially 0
    unsigned long AddressV;      // D3DTSS_ADDRESSV minus 1; initially 0
    // The texture has one frame: Setup fetches its handle once and ResolveTextures leaves it.
    unsigned char SingleFrame;
};


// The part every flmaterials material shares, laid out like Shading's material base. The
// fifteen material classes derive from it and CFlmMaterialObject<> appends the aggregation tail.
class CMaterialImpl : public IMaterial
{
public:
    // The nondelegating controller at the end of every material object.
    class CInner final : public IDAComponent
    {
    public:
        explicit CInner(CMaterialImpl* owner) : m_RefCount(1), m_Owner(owner) {}
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

    private:
        unsigned long m_RefCount;
        CMaterialImpl* m_Owner;
    };

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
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
    Genresult __thiscall ApplyInitialRenderStates(void* param1) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    // One declared parameter loaded from / saved to the file system.
    bool LoadDeclaredParameter(IFileSystem* fileSystem, const ShadingPropertyRecord* entry,
                               unsigned long index);
    bool SaveParameterToFileSystem(IFileSystem* fileSystem, const ShadingPropertyRecord* entry,
                                   unsigned long index);
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CMaterialImpl();
    ~CMaterialImpl() noexcept(false);

    void ReleaseMaterialResources();
    void SeedWhiteMaterial();
    void RecomputeOpacityFlags();
    Genresult TeardownReplacedMaterial(MaterialSubmitContext* context);
    Genresult SubmitReplacedMaterial(MaterialSubmitContext* context, unsigned long primType,
                                     unsigned long start, unsigned long count, unsigned long ibStart,
                                     unsigned long indexSpan, unsigned long flags);
    // Copies a value into the storage GetParameterAddress gives for index, by the value's type.
    void StoreIntoParameter(unsigned long index, const ShadingPropertyValue* value);
    void ApplyTssFromTextureBlock(unsigned long stage, const FlmTextureRecord* record);
    unsigned long TextureHandleAt(const FlmTextureRecord* record) const;
    bool ContextWantsColorVertex(MaterialSubmitContext* context) const;
    float GetDiffuseAlpha() const;

    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLibrary;           // borrowed from the outer component
    IVertexBufferManager* m_VertexBufferManager;
    IRPDraw* m_RpDraw;
    char* m_InstanceName;                         // owned, lowercase, at most 64 bytes
    FlmTextureRecord* m_TextureBlock;             // owned array of m_TextureVerifyCount records
    unsigned long m_TextureVerifyCount;           // number of texture records
    D3DMATERIAL8 m_Material;
    // Alpha-blended draw (diffuse alpha below the threshold, or a texture with more than one
    // alpha bit); selects the blend render-state tables and render flag 2.
    unsigned char m_AlphaBlend;
    // The texture's format has a 1-bit alpha.
    unsigned char m_OneBitAlpha;
};

// CGenericPropertyMaterial parameter ids (the rows of its property schema).
enum GenericPropertyParam
{
    GENERIC_PROPERTY_AMBIENT = 0,
    GENERIC_PROPERTY_DIFFUSE = 1,
    GENERIC_PROPERTY_EMISSIVE = 2,
    GENERIC_PROPERTY_SPECULAR = 3,
    GENERIC_PROPERTY_SPECULAR_POWER = 4,
    GENERIC_PROPERTY_OPACITY = 5,
    GENERIC_PROPERTY_TEXTURE_NAME = 6,
    GENERIC_PROPERTY_TEXTURE_WRAP = 7,
    GENERIC_PROPERTY_TEXTURE_ADDRESS_U = 8,
    GENERIC_PROPERTY_TEXTURE_ADDRESS_V = 9,
    GENERIC_PROPERTY_COUNT = 10,
};

// The base of the seven classes that share one GetParameterAddress over the generic rows.
class CGenericPropertyMaterial : public CMaterialImpl
{
public:
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;
};

// "BackdropMaterial" / "StarsphereMaterial".
class CBackdropMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;

protected:
    CBackdropMaterial();
    Genresult DrawBackdrop(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                           unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned char m_Backdrop;              // 1 for "BackdropMaterial", 0 for "StarsphereMaterial"
    // The original stores the same predicate a second time here; nothing reads it, so it is left out.
};

// "CloakMaterial".
class CCloakMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
};

// CColorizeMaterial parameter ids: the generic rows, then the "flcopt" options dword.
enum ColorizeParam
{
    COLORIZE_AMBIENT = 0,
    COLORIZE_DIFFUSE = 1,
    COLORIZE_EMISSIVE = 2,
    COLORIZE_SPECULAR = 3,
    COLORIZE_SPECULAR_POWER = 4,
    COLORIZE_OPACITY = 5,
    COLORIZE_TEXTURE_NAME = 6,
    COLORIZE_TEXTURE_WRAP = 7,
    COLORIZE_TEXTURE_ADDRESS_U = 8,
    COLORIZE_TEXTURE_ADDRESS_V = 9,
    COLORIZE_OPTIONS = 10,
    COLORIZE_PARAM_COUNT = 11,
};

// "ColorizeMaterial".
class CColorizeMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CColorizeMaterial();

    float m_ColorizeAmbientAlpha;               // alpha component: render flags and base opacity
    unsigned long m_ColorizeOptionsFlags; // raw "Options" flags word
};

// "EngineGlowMaterial".
class CEngineGlowMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;

protected:
    CEngineGlowMaterial();

    // The original has two dwords here, one zeroed by InitializeFromDescriptor; nothing reads
    // them, so they are left out.
};

// "EnvMapMaterial".
class CEnvMapMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;

protected:
    CEnvMapMaterial();
    ~CEnvMapMaterial() noexcept(false);

private:
    void ReleaseEnvMapTexture();
    void ResolveEnvMapTexture(const char* name);

    void* m_EnvMapTextureRecord;  // Retained until the texture name changes or the material is destroyed.
    unsigned long m_EnvMapGlass;
    unsigned long m_EnvMapResolvedHandle;  // Frame zero of the retained record for this draw.
    unsigned long m_EnvMapTexNameCRC;
};

// "ExclusionZoneMaterial".
class CExclusionZoneMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;

protected:
    CExclusionZoneMaterial();

    // The original has a dword here that InitializeFromDescriptor zeroes and nothing reads; it is
    // left out.
};

// "GlassMaterial" / "HighGlassMaterial" / "GFGlassMaterial".
class CGlassMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
};

// "HUDIconMaterial".
class CHUDIconMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
};

// CNomadMaterial parameter ids: diffuse colour, diffuse texture, then the "nt" texture.
enum NomadParam
{
    NOMAD_DIFFUSE = 0,
    NOMAD_DIFFUSE_TEXTURE_NAME = 1,
    NOMAD_DIFFUSE_TEXTURE_WRAP = 2,
    NOMAD_DIFFUSE_TEXTURE_ADDRESS_U = 3,
    NOMAD_DIFFUSE_TEXTURE_ADDRESS_V = 4,
    NOMAD_NOMAD_TEXTURE_NAME = 5,
    NOMAD_NOMAD_TEXTURE_WRAP = 6,
    NOMAD_NOMAD_TEXTURE_ADDRESS_U = 7,
    NOMAD_NOMAD_TEXTURE_ADDRESS_V = 8,
    NOMAD_PARAM_COUNT = 9,
};

// "NomadMaterial" / "NomadMaterialNoBendy".
class CNomadMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CNomadMaterial();

    // The original has the seconds accumulated for the bendy variant here; nothing reads them, so
    // they are left out.
    // Seconds accumulated by ResolveTextures; drives the second texture's phase in Submit.
    float m_NomadElapsed;
    // The original has the "not NomadMaterialNoBendy" byte here, which only selected the
    // accumulation above; it is left out.
    // The second texture is used (set by InitializeFromDescriptor and ApplyVerify, read by Bind
    // and Submit).
    unsigned char m_SecondTexture;
    D3DCOLORVALUE m_NomadDiffuseColor; // property 0, "Diffuse Color" (r, g, b)
    // The original has a dword here that nothing reads or writes; it is left out.
    unsigned long m_StageCounter;
};

// "PlanetWaterMaterial".
class CPlanetWaterMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;

protected:
    CPlanetWaterMaterial();
    ~CPlanetWaterMaterial() noexcept(false);

    IImaInstance* m_MatAnim;
};

// "ShadowMaterial".
class CShadowMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;

protected:
    CShadowMaterial();
    ~CShadowMaterial() noexcept(false);
    Genresult DrawShadow(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                         unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned long m_ShadowLayerCount;         // candidate layer count
    ITextureLibrary2* m_ShadowTextureLibrary; // borrowed
    unsigned long m_ShadowResolvedHandle;     // pipeline texture
    void* m_ShadowTextureRecord;              // retained
    bool m_ShadowTextureInitialized;         // one-shot lookup
};

// "VisibleCounterMaterial".
class CVisibleCounterMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

// CWireMaterial and CWire2Material parameter ids: the one RGBA colour.
enum WireParam
{
    WIRE_COLOR = 0,
    WIRE_PARAM_COUNT = 1,
};

// "WireMaterial".
class CWireMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CWireMaterial();

    D3DCOLORVALUE m_WireColor;      // initially white
    unsigned long m_WireColorARGB;
    unsigned long m_WireGroupIndex; // cached facegroup cursor; group zero is retried once
};

// "WireMaterial2".
class CWire2Material : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* desc) override;
    Genresult __thiscall ApplyInitialRenderStates(void* param1) override;
    Genresult __thiscall StoreParameterValue(unsigned long index,
                                             const ShadingPropertyRecord* entry,
                                             const ShadingPropertyValue* value) override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;
    MaterialParamTarget __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CWire2Material();

    D3DCOLORVALUE m_WireColor;        // initially white
    unsigned long m_WireColorARGB;
    unsigned long m_WireColorRGB555;  // reduced RGB for the shifted duplicate points
    unsigned long m_WireGroupIndex;   // cached facegroup cursor; group zero is retried once
};

// "HUDAnimMaterial".
class CHUDAnimMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(const ShadingPropertyRecord** outBase) override;

protected:
    CHUDAnimMaterial();
    ~CHUDAnimMaterial() noexcept(false);

    IImaInstance* m_MatAnim;
    unsigned long m_HUDAnimEnabled;
    IMaterialLibrary* m_MaterialLibrary; // borrowed from the outer container
};

// The complete material object: the material class, then the aggregation tail
// {controlling outer, inner controller}.
template <class ImplType>
class CFlmMaterialObject final : public ImplType
{
public:
    CFlmMaterialObject() : m_ControllingOuter(&m_Inner), m_Inner(this) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        // The public face always delegates to its controlling outer.
        return m_ControllingOuter->QueryInterface(iid, out);
    }
    unsigned long DACOM_API AddRef() override { return m_ControllingOuter->AddRef(); }
    unsigned long DACOM_API Release() override { return m_ControllingOuter->Release(); }
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return m_Inner.QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return m_Inner.AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return m_Inner.Release(); }

    // Installs the controlling outer before InitializeFromDescriptor runs.
    void ConfigureAggregation(AggregatedComponentDesc* desc)
    {
        m_ControllingOuter = desc->Outer;
        if (m_ControllingOuter == nullptr)
            m_ControllingOuter = &m_Inner;
        else
            *desc->InnerOut = &m_Inner;
    }

private:
    IDAComponent* m_ControllingOuter;
    CMaterialImpl::CInner m_Inner;
};

// Helpers of the material sources (MaterialImpl.cpp, FLMaterialClasses.cpp, Wire2Material.cpp)
// that more than one of them uses.

// A diffuse alpha below this one draws alpha-blended.
const double OPAQUE_ALPHA = 1.0;

// D3DCOLOR values: opaque white, white without alpha, and the shift of the alpha byte.
const unsigned long COLOR_OPAQUE_WHITE = 0xFFFFFFFF;
const unsigned long COLOR_RGB_WHITE = 0x00FFFFFF;
const unsigned long COLOR_ALPHA_SHIFT = 24;

// The low byte of component * 255, without clamp (FLM_WIRE_COLOR_SCALE in FLMaterialClasses.cpp).
unsigned char FlmWireColorByte(float component);

// The default and the bounds of one row of a material's parameter table, by the row's type:
// Current, Minimum and Maximum for MATERIAL_PARAM_FLOAT, VECTOR3 and VECTOR4; Integer, the
// default of the integer and mode types, whose bounds are 0; Text, the default of
// MATERIAL_PARAM_TEXTURE_NAME, whose bounds are null.
struct FlmParameterSeed
{
    unsigned long Flags;     // MaterialParamFlag: the U / V flag of the address-mode rows
    const char* Name;
    const char* Description;
    const char* Metadata;    // "", or "flcopt" for ColorizeMaterial's options word
    unsigned long Type;
    float Current[4];
    float Minimum[4];
    float Maximum[4];
    unsigned long Integer;
    const char* Text;
};

// The constructor of a table row: clears the metadata, the three tags and their first payload
// words.
void FlmConstructParameter(ShadingPropertyRecord* record);
// Fills a row from its seed: the metadata, then the default, minimum and maximum in that order.
void FlmSetParameter(ShadingPropertyRecord* record, const FlmParameterSeed& seed);
// The destructor of a table row: clears the metadata, then releases the maximum, minimum and
// default values; the earlier values are still released when a later release throws.
void FlmResetParameter(ShadingPropertyRecord* record);

// Releases a value's string or component when it leaves scope, also when an exception unwinds.
struct FlmScopedValue
{
    ShadingPropertyValue Value = {};
    ~FlmScopedValue() noexcept(false) { Value.ReleaseOwnedPayload(); }
};

// The one-entry colour table of CWireMaterial, or of CWire2Material when wire2 is set. The
// entry is constructed once; its defaults are filled on every call while its type is none.
ShadingPropertyRecord* FlmWireColorDescBase(bool wire2);

// A text parameter's storage in a material: a malloc'ed copy of the value's text, or null.
void FlmStoreText(char** slot, const ShadingPropertyValue* value);

// A component parameter's storage in a material: the new component is AddRef'd before the old
// one is released.
void FlmStoreComponent(IDAComponent** slot, IDAComponent* component);

// Holds a queried interface and releases it at scope exit, also when an exception unwinds.
// Pass Object as the output of the query so that it is owned from the start.
struct ScopedComponentReference
{
    void* Object = nullptr;
    ~ScopedComponentReference() noexcept(false)
    {
        if (Object != nullptr)
        {
            (static_cast<IDAComponent*>(Object))->Release();
            Object = nullptr;
        }
    }
};

// Try the direct draw and existing vertex listing before copying vertices.
Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

// Both listings: select current group, retry zero on any nonzero result.
// The caller owns the QI pointer before the call, including negative QI outputs.
bool MeshSelectAndAdvanceCursor(IMeshRead* mesh, unsigned long* cursor);

// OpenFaceGroupChannels returns a status; only GR_NOT_FOUND has its own branch. The index count comes
// from the edge-index channel. Each accepted edge writes two vertices for Wire, twelve for
// Wire2.
Genresult WireDrawEdges(IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                       IMeshRead* mesh, const unsigned long& color0, const unsigned long& color1, bool wire2);
