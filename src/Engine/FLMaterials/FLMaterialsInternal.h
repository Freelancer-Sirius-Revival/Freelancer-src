// Declarations of the Freelancer game materials: CMaterialImpl, the base of every material of
// flmaterials.dll, and the fifteen material classes derived from it (nomad, HUD icon and
// animation, glass, cloak, wire, shadow, backdrop, environment map, planet water and others).
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp and libs\include\IMaterialImpl.h.

#pragma once

#include "DACOM/AggregatedComponent.h"
#include "DACOM/DACOM.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"
#include "Render/IFLAppearance.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

struct IEngine;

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

// Registers the FLAppearance component (FLAppearance.cpp).
void FlmRegisterAppearance();

// The visible geometry counters: CVisibleCounterMaterial::Submit adds to them.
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

// The engine that g_FLAppearance was created in; borrowed.
extern IEngine* g_FlmEngineOuter;

// The fade value or environment texture name set for a root instance. False when it has none;
// out is then not changed.
bool FlmLookupInstanceValue(int id, void** out);

// One texture of a material. Setup looks the name up in the texture library.
struct FlmTextureRecord
{
    char* Name;                  // the texture-name parameter; owned, allocated with malloc
    int PlaybackGroupID;         // the texture library playback group, or NO_PLAYBACK_GROUP
    // The current frame; Handle is null when there is none.
    TextureFrame Frame;
    // The wrap parameter (see TEXTURE_WRAP_FIRST_COORD_SET); initially coordinate set 0.
    unsigned long Wrap;
    unsigned long AddressU;      // D3DTSS_ADDRESSU minus 1
    unsigned long AddressV;      // D3DTSS_ADDRESSV minus 1
    // The texture has only one frame, so ResolveTextures does not fetch it again.
    bool SingleFrame;
};


// The part every flmaterials material shares, laid out like Shading's material base. The
// fifteen material classes derive from it and CFlmMaterialObject<> makes each a component.
class CMaterialImpl : public IMaterial
{
public:
    // IMaterial only.
    IDAComponent* FindInterface(const char* iid);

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
    void StoreIntoParameter(unsigned long index, const ShadingPropertyValue* value);
    void ApplyTssFromTextureBlock(unsigned long stage, const FlmTextureRecord* record);
    RpTextureHandle* TextureHandleAt(const FlmTextureRecord* record) const;
    bool ContextWantsColorVertex(MaterialSubmitContext* context) const;
    float GetDiffuseAlpha() const;

    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLibrary;           // borrowed from the outer component
    IVertexBufferManager* m_VertexBufferManager;
    IRPDraw* m_RpDraw;
    char* m_InstanceName;                         // owned, lowercase, at most 64 bytes
    FlmTextureRecord* m_TextureBlock;             // owned array of m_TextureVerifyCount records
    unsigned long m_TextureVerifyCount;
    D3DMATERIAL8 m_Material;
    // Draw alpha-blended: the diffuse alpha is below 1, or the texture has more than one alpha bit.
    bool m_AlphaBlend;
    // The texture has a 1-bit alpha.
    bool m_OneBitAlpha;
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

// The base of the seven classes whose parameters are the generic ones.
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

    bool m_Backdrop;                       // false for "StarsphereMaterial"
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

    float m_ColorizeAmbientAlpha;               // the alpha of "Ac": the base opacity
    unsigned long m_ColorizeOptionsFlags; // the "flcopt" parameter: COLORIZE_OPTION_ bits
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

    void* m_EnvMapTextureRecord;  // the texture record for the name; owned
    bool m_EnvMapGlass;
    RpTextureHandle* m_EnvMapResolvedHandle;  // frame 0 of the record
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

    // Seconds accumulated by ResolveTextures; moves the second texture.
    float m_NomadElapsed;
    // The second texture is drawn; off when the device cannot bind it.
    bool m_SecondTexture;
    D3DCOLORVALUE m_NomadDiffuseColor; // the "Dc" parameter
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

    unsigned long m_ShadowLayerCount;         // pass count of the replaced material
    ITextureLibrary2* m_ShadowTextureLibrary; // borrowed
    RpTextureHandle* m_ShadowResolvedHandle;
    void* m_ShadowTextureRecord;              // owned
    bool m_ShadowTextureInitialized;         // the texture was looked up, found or not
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

    D3DCOLORVALUE m_WireColor;
    unsigned long m_WireColorARGB;
    unsigned long m_WireGroupIndex; // the face group to draw next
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

    D3DCOLORVALUE m_WireColor;
    unsigned long m_WireColorARGB;
    unsigned long m_WireColorRGB555;  // 5 bits per channel, for the shifted copies
    unsigned long m_WireGroupIndex;   // the face group to draw next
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
    bool m_HUDAnimEnabled;
    IMaterialLibrary* m_MaterialLibrary; // borrowed from the outer container
};

// The complete material object: the material class as a component that can be aggregated.
template <class ImplType>
class CFlmMaterialObject final : public CAggregatedComponent<CFlmMaterialObject<ImplType>, ImplType>
{
public:
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return this->GetInnerUnknown()->QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return this->GetInnerUnknown()->AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return this->GetInnerUnknown()->Release(); }
};

// Helpers that more than one of the material sources uses.

// A diffuse alpha below this one draws alpha-blended.
const double OPAQUE_ALPHA = 1.0;

// D3DCOLOR values: opaque white, white without alpha, and the shift of the alpha byte.
const unsigned long COLOR_OPAQUE_WHITE = 0xFFFFFFFF;
const unsigned long COLOR_RGB_WHITE = 0x00FFFFFF;
const unsigned long COLOR_ALPHA_SHIFT = 24;

// The low byte of component * 255; values outside 0..1 are not clamped.
unsigned char FlmWireColorByte(float component);

// Releases the metadata and the owned values of a record that GetParameterDescriptor filled.
void FlmResetParameter(ShadingPropertyRecord* record);

// Releases the string or component of a value at the end of the scope.
struct FlmScopedValue
{
    ShadingPropertyValue Value = {};
    ~FlmScopedValue() noexcept(false) { Value.ReleaseOwnedPayload(); }
};

// Replaces the text in slot with a malloc'ed copy of the value's text, or null.
void FlmStoreText(char** slot, const ShadingPropertyValue* value);

// Replaces the component in slot and adds a reference to the new one.
void FlmStoreComponent(IDAComponent** slot, IDAComponent* component);

// Releases an interface at the end of the scope. Pass Object as the output of QueryInterface.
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

// Draws from the buffers in RPDraw or from the existing vertex listing; copies the vertices only
// when neither works.
Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

// Selects the face group at *cursor and moves the cursor to the next; starts again at group 0 when
// there is no such group. False when group 0 cannot be selected either.
bool MeshSelectAndAdvanceCursor(IMeshRead* mesh, unsigned long* cursor);

// Draws the edges of the selected face group: as lines, or with wire2 as four triangles each.
Genresult WireDrawEdges(IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                       IMeshRead* mesh, const unsigned long& color0, const unsigned long& color1, bool wire2);
