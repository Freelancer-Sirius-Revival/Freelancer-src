// The client asteroid field object, one per [Asteroids] entry of the system, kept in the
// CliAsteroid.cpp field registry.
//
// Distinct from Archetype::CliAsteroid (the ICliObj companion) and from
// CmnAsteroid::AsteroidField (the Common.dll field simulation, m_CmnField).
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Common/AsteroidSystem.h"
#include "Common/Fuse.h" // extern template of std::vector<unsigned short>, which Common.dll exports
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ShapeDB.h"
#include "CliAsteroidMed.h"
#include "Common/ColorRGB.h"

#include <cstddef>
#include <memory>
#include <vector>

struct IMaterial;
struct CSpaceCamera;
struct CNebulaEffect;
struct CliDynamicAsteroid; // below

// One billboard rock: an element of the array EnsureRocks allocates and Draw / EmitRock walk.
struct AsteroidBillboardRock
{
    Vector Pos;                     // zeroed by EnsureRocks, placed by Draw
    float HalfSize;                   // (rand * (m_SizeMax - m_SizeMin) / 32768 + m_SizeMin) / 2
    float Alpha;                      // 1.0 at creation, recomputed every draw
    bool Visible;
    bool FlipU;                      // corner-UV / corner-colour index, bit 0
    bool FlipV;                      // corner-UV / corner-colour index, bit 1
    bool SwapAxes;                   // EmitRock: which of right/up spans the base
    bool NegateApex;                 // EmitRock: apex offset negated
    float Phase;                      // index / rock count, the density-cull threshold
};

// The field's billboard rocks (CliAsteroid::m_Billboard): a sphere of sprite rocks ahead of the
// camera, drawn beyond the real asteroid cubes.
struct AsteroidBillboardBlock
{
private:
    // The field sets up the block in its constructor and loader.
    friend struct CliAsteroid;

    float m_SphereRadius;              // ctor 2500; EnsureRocks: the rock sphere's
                                      // R = Q*start_dist*tan(35deg) / (1 - tan(35deg))
    float m_SphereAhead;                // ctor 4000; EnsureRocks: R + Q*start_dist,
                                      // the distance of the rock sphere's centre ahead
    float m_StartDist;                  // ctor 1500 / start_dist
    std::vector<AsteroidBillboardRock> m_Rocks; // built by EnsureRocks
    int m_Count;                        // count
    Universe::IZone* m_ZoneRef;
    float m_DensityScale;               // rocks with Phase above it are culled
    TexShape const* m_Shape;           // shape
    float m_SizeMin;
    float m_SizeMax;
    float m_SphereFadeWidth;            // ctor 700; EnsureRocks: R * fade pct, the
                                      // shell of the sphere the rocks fade out in
    float m_FadeDistPercent;            // fade_dist_percent (def 0.3)
    float m_Up[3];                      // ctor (0, 1, 0); Draw rewrites it
                                      // every draw as normalise(right x forward)
    float m_NearFadeEnd;                // SetFadePlanes max(fade planes): fully drawn
                                      // from this depth on
    float m_NearFadeStart;              // SetFadePlanes min(fade planes): hidden
                                      // below this depth
    int m_MaxLights;                    // ctor 4, ComputeLighting's light cap
    float m_TintedDiffuse0;             // ApplyTints out
    float m_TintedDiffuse1;
    float m_TintedDiffuse2;
    float m_TintedAmbient0;
    float m_TintedAmbient1;
    float m_TintedAmbient2;
    ColorRGB m_ColorShift;              // color_shift
    float m_AmbientIntensity;
    float m_CountScale;
    float m_StartDistScale;
    bool m_Parsed;                     // ParseINI; EnsureRocks builds no rocks
                                      // while it is clear

public:
    // The ambient colour (D3DRS_AMBIENT * ambient_intensity / 255 * tinted ambient *
    // color_shift) into all five outputs, then for up to m_MaxLights directional lights within
    // 100 of pos, each light's ambient share and its tinted diffuse colour weighted by how far
    // the light faces each of the five directions forward + right, forward - right,
    // forward + up, forward - up and forward; each output clamped to 1.0 per component.
    void ComputeLighting(Vector const* pos, Vector const* forward, float const* up,
                         Vector const* right, float* outCenter, float* outCorner0, float* outCorner1,
                         float* outCorner2, float* outCorner3);

    // The field tick passes the field's m_ExclusionMgr and Exclusion::EOT_BILLBOARD.
    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType);
    // Draw's phases.
    Vector UpdateBasis(Vector const& forward);
    bool PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, bool scatterAll,
                   double radiusSq, Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType,
                   double& distSq);
    bool FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward, double distSq,
                  double radiusSq, double innerSq, double invFadeSq);

    // The [AsteroidBillboards] values; `shape` is found in Shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // Rebuild the rock array.
    void EnsureRocks();
    // Zone-proximity gate of the billboard draw.
    bool NearCamera(Vector const& camPos);
    // One rock as a single triangle into g_AsteroidBillboardBatch; the
    // block itself is not read (AsteroidBillboardBatch.cpp).
    void EmitRock(AsteroidBillboardRock* rock, Vector const* right, float const* up,
                  ColorRGB const* cornerColor, float const* centerColor);
    // m_NearFadeEnd = max(a, b), m_NearFadeStart = min(a, b).
    void SetFadePlanes(float a, float b);
    // The tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // The two quality scalars, then EnsureRocks.
    void SetQuality(float detail);
};

// One band particle: an element of the ring AsteroidBand::BuildExclusionRings builds.
struct AsteroidBandParticle
{
    Vector Pos = {0.0f, 0.0f, 0.0f};             // on the ring, in world space
    float HalfHeight = 1000.0f;                  // the band's halved height
    Vector Normal = {0.0f, 0.0f, 0.0f};          // from the two neighbours
    float ColorFront[3] = {1.0f, 1.0f, 1.0f};    // BakeLighting: drawn when facing
    float ColorBack[3] = {0.2f, 0.2f, 0.2f};     // BakeLighting: drawn otherwise
    float Fade = 1.0f;                           // UpdateFade
    bool Facing = true;                          // UpdateFade: the camera on the normal's side

    // The fade and facing flag from the camera position and the band's four
    // squared fade distances.
    void UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq);
};

// One band piece: an element of the render_parts table AsteroidBand::BuildPieces builds. A piece is one far-draw unit (CliAsteroid::DrawFarPiece).
struct AsteroidBandPiece
{
    int FirstParticle;
    int EndParticle;                  // one past the last; may equal the particle count
    Vector Center;                  // the middle particle, or the middle two averaged
    float Radius;                     // the larger distance to the two end particles
};

// AsteroidBand::m_CullMode, the cull_mode key: the side of the ring that is not drawn (a
// particle faces front when the camera is on its normal's side).
enum AsteroidBandCull : int
{
    ASTEROID_BAND_CULL_NONE = 0,
    ASTEROID_BAND_CULL_BACK = 1,
    ASTEROID_BAND_CULL_FRONT = 2,
};

// A [Band] / [ExclusionBand] ring: the field's own (CliAsteroid::m_Band) or one of its exclusion
// bands.
struct AsteroidBand
{
private:
    TexShape const* m_Shape = nullptr;  // shape
    Universe::IZone* m_Zone = nullptr;  // the field's zone, or the exclusion band's "zone"
    float m_AmbientIntensity = 1.0f;    // ambient_intensity
    float m_TintedDiffuse[3] = {1.0f, 1.0f, 1.0f};   // ApplyTints: color_shift * field diffuse
    ColorRGB m_TintedAmbient = {1.0f, 1.0f, 1.0f};   // ApplyTints: color_shift * field ambient
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f};      // color_shift
    ColorRGB m_AmbientIncrease = {0.0f, 0.0f, 0.0f}; // SetAmbientIncrease: the field's
                                                     // ambient_increase / 255
    std::vector<AsteroidBandParticle> m_Particles;
    float m_TextureAspect = 1.0f;       // texture_aspect * 1.15
    float m_Height = 1000.0f;           // height; halved by BuildExclusionRings
    int m_VertIncrease = 1;             // vert_increase (at least 1)
    AsteroidBandCull m_CullMode = ASTEROID_BAND_CULL_NONE; // the cull_mode key
    float m_MaxAlpha = 1.0f;            // an exclusion band: its near-field fraction
    int m_RenderParts = 0;              // render_parts: the piece count
public:
    int FirstPiece = 0;                 // the field-wide index of piece 0
private:
    std::vector<AsteroidBandPiece> m_Pieces;
    float m_FadeDist[4] = {1500.0f, 2500.0f, 100000.0f, 130000.0f}; // fade; multiplied by height in
                                                                    // BuildExclusionRings
    bool m_OffsetPercent = false;       // offset_percent; otherwise offset_dist
    float m_Offset = 0.0f;
    bool m_Lit = false;                 // BakeLighting has baked the particle colours
    int m_UpdateCount = 0;              // Update calls while m_Lit is clear

    // BuildExclusionRings()'s steps.
    void ComputeNormals();
    void BuildPieces();

public:
    void SetZone(Universe::IZone* value) { m_Zone = value; }
    void SetMaxAlpha(float value) { m_MaxAlpha = value; }
    int GetRenderParts() const { return m_RenderParts; }

    AsteroidBand();
    // [Band] / [ExclusionBand] values; `shape` is looked up in shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // The particle ring around the zone and its pieces.
    void BuildExclusionRings();
    // Bake the particle colours from the lights near the zone.
    void BakeLighting();
    // Per frame: the lighting once, then every particle's fade.
    void Update(Vector const* camPos);
    // The quads of one piece.
    void DrawPiece(int pieceIndex);
    // A piece's centre and radius.
    float* GetPiecePos(int pieceIndex, float* outXYZ);
    float GetPieceRadius(int pieceIndex);
    // The tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // Copies the three floats; rgb is the field's ambient_increase divided by 255.
    void SetAmbientIncrease(ColorRGB const* rgb);
};

// One vertex of the asteroid meshes, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, as
// IRenderableMesh::CopyVertexData writes it and CliAsteroidFillVertexSource describes it.
struct AsteroidMeshVertex
{
    Vector Position;     // +0x00
    Vector Normal;       // +0x0c
    unsigned Diffuse;    // +0x18
    float Tex[2][2];     // +0x1c, +0x24 the two texture coordinate sets
};
static_assert(offsetof(AsteroidMeshVertex, Normal) == 0x0c, "asteroid mesh vertex normal +0x0c");
static_assert(offsetof(AsteroidMeshVertex, Diffuse) == 0x18, "asteroid mesh vertex diffuse +0x18");
static_assert(offsetof(AsteroidMeshVertex, Tex) == 0x1c, "asteroid mesh vertex tex +0x1c");
static_assert(sizeof(AsteroidMeshVertex) == 0x2c, "asteroid mesh vertex stride 0x2c");

// CliAsteroidFillVertexSource fills the vertex-source descriptor m_MeshDesc: the published
// RpVertexSrcDesc (Render/IRenderPipeline.h), interleaved, five streams into the merged
// 0x2C-byte vertices -- position +0 (0xc), normal +0xc (0xc), diffuse +0x18 (4),
// texcoord 0 +0x1c (8), texcoord 1 +0x24 (8) -- XYZ | NORMAL | DIFFUSE | TEX2.

// One client asteroid field: the near-field asteroid cubes, the bands, the billboards and the
// dynamic asteroids of one [Asteroids] zone.
struct CliAsteroid
{
private:
    bool m_TestPlacement;                              // test_asteroid_placement: no near draw
    CmnAsteroid::AsteroidField* m_CmnField;
    CliAsteroidCubeMap m_Cubes;
public:
    Universe::IZone* Zone;
private:
    int m_CubeSize;                                      // cube_size
    int m_FillDist;                                      // fill_dist
    float m_EmptyCubeFreq;                               // empty_cube_frequency
    bool m_Loaded;                                      // the field ini opened
    RpVertexSrcDesc m_MeshDesc;                         // CliAsteroidFillVertexSource
    IMaterial* m_Material;                               // first IMeshRead material
    std::vector<AsteroidMeshVertex> m_MeshVertices;      // the merged mesh, read through m_MeshDesc
    std::vector<unsigned short> m_MeshIndices;
    unsigned m_PrimitiveType;                            // IMeshRead face-group primitive type
    ColorRGB m_DiffuseColor;                             // diffuse_color / tint_field / 255
    ColorRGB m_AmbientColor;                             // ambient_color / tint_field / 255
    float m_MaxAlpha;                                    // max_alpha
    unsigned char m_AmbientIncrease0;                    // ambient_increase
    unsigned char m_AmbientIncrease1;
    unsigned char m_AmbientIncrease2;
    bool m_ContainsFogZone;                             // contains_fog_zone
    CNebulaEffect* m_FogNebula;                          // the nebula the lighting pass fogs with
    float m_ExclusionSortTimer;
    Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
    ShapeDB m_Shapes;
    bool m_HasBand;                                     // [Band]
    AsteroidBand m_Band;                                // [Band]
    bool m_HasExclusionBands;
    std::vector<AsteroidBand> m_ExclusionBands;         // the [ExclusionBand] sections, in order
    unsigned m_ExclusionPieceCount;                      // the exclusion bands' m_RenderParts
    bool m_HasBillboards;                               // [AsteroidBillboards]
    AsteroidBillboardBlock m_Billboard;
    bool m_NebulaLookupPending;                         // the first update's nebula lookup
    // The [DynamicAsteroids] sections, in order. The rocks keep a pointer to their manager.
    std::vector<std::unique_ptr<CliDynamicAsteroid>> m_DynamicAsteroids;
    float m_FillDetailScale;                             // ApplyDetail: (1 - d) * 0.65 + d

public:
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    ColorRGB const& GetDiffuseColor() const { return m_DiffuseColor; }
    ColorRGB const& GetAmbientColor() const { return m_AmbientColor; }

    // Leaves m_TestPlacement, m_MeshDesc, m_PrimitiveType and the padding bytes unwritten
    // (see the body).
    CliAsteroid();

    // The asteroid detail level (m_FillDetailScale, the common field's fill
    // distance, the billboards, the exclusion distance, the dynamic asteroid slots).
    void ApplyDetail(float detail);

    // One field's draw for the frame: billboards, near field, dynamic asteroids.
    void Tick(CSpaceCamera* cam);

    // Release field resources on system unload or when the zone lookup fails.
    ~CliAsteroid();

    // Resolves zones against the active system itself.
    void LoadFieldINI(char const* fieldINIRel);

    // m_Band's m_RenderParts + m_ExclusionPieceCount.
    int PieceCount();

    // Piece world position; returns outXYZ (zeroed, with an FDUMP warning, for a
    // piece no band holds).
    float* GetPiecePos(int pieceIndex, float* outXYZ);

    // Piece radius (1.0f, with an FDUMP warning, for a piece no band holds).
    float GetPieceRadius(int pieceIndex);

    // Light the field around the point scale along the camera's view axis (the dynamic
    // asteroid draw calls it with 100.0f).
    void LightAround(CSpaceCamera* cam, float scale);

    // The per-frame update: the nebula lookup once, the exclusion re-sort, the CmnAsteroid
    // change events into the cube map (CCliMedAsteroidGameobj objects), empty cubes dropped,
    // the dynamic asteroid managers, then the band fades.
    void Update(CSpaceCamera* cam, float dt);

    // The far band draw for one piece index from the deferred node.
    void DrawFarPiece(CSpaceCamera* cam, int pieceIndex);

private:
    // Fragments of LoadFieldINI.
    // The [Field] section. lod is a local of LoadFieldINI.
    void ParseFieldSection(INIReader& reader, int& lod);
    // Give a band the field's tinted colours and ambient increase.
    void TintBand(AsteroidBand& band);
    void LoadExclusionBandSection(INIReader& reader);
    void LoadDynamicAsteroidsSection(INIReader& reader);
    void RaiseBillboardCount();
    // The tail: the archetype mesh merge into m_Material, m_MeshVertices and m_MeshIndices, and
    // the vertex source.
    void MergeCubeMesh(int lod, char const* fieldINIRel);

    // The near-field cube draw.
    void DrawNearField(CSpaceCamera* cam);
    // Fragments of DrawNearField, each used there twice: the exclusion test, the mesh upload and one
    // cube's draw.
    bool IsCubeExcluded(Vector const& cubePos, float& outEmptyFreq) const;
    bool UploadMesh(VertexMemoryLock* desc, int line);
    void DrawCube(D3DMATERIAL8 const* material, bool* blendState, const VertexMemoryLock* desc);
};

class CCliDynamicAsteroidGameobj; // CliDynamicAsteroidGameobj.h
struct IMaterial;                 // Render/IMaterial.h

// Client [DynamicAsteroids] manager: scatters, fades and recycles the dynamic asteroid
// gameobjs around the camera. Distinct from Archetype::CDynamicAsteroidArchetype and
// CDynamicAsteroid (CObject). Stored in CliAsteroid's m_DynamicAsteroids vector; its functions
// are in CliDynamicAsteroidGameobj.cpp, ResizeSlots in CliAsteroid.cpp.
struct CliDynamicAsteroid
{
private:
    Universe::IZone* m_Zone = nullptr;
    CmnAsteroid::AsteroidField* m_CmnField;
    Archetype::CDynamicAsteroidArchetype* m_Arch = nullptr;
    // One entry per rock: m_CountINI * m_DetailScale + 0.5, null while the rock is not created.
    // Empty while the rocks are switched off.
    std::vector<CCliDynamicAsteroidGameobj*> m_Slots;
    int m_CountINI = 10;                           // count
    float m_MaxVelocity = 50.0f;
    float m_MaxAngularVelocity = 5.0f;
    float m_PlacementRadius = 150.0f;
    float m_PlacementRadiusInner = 75.0f;          // radius*0.7
    Vector m_CameraPos = {0.0f, 0.0f, 0.0f};       // Draw: the camera's position
    bool m_SpawnAllowed = false;                  // Update (zone, tradelane, exclusion)
    bool m_AnyVisible = false;                    // Update: some slot above alpha 0.005
    RpVertexSrcDesc m_MeshDesc = {};              // CliAsteroidFillVertexSource, as the field
    IMaterial* m_Material = nullptr;               // IMeshRead::GetFaceGroupMaterial; released
    unsigned m_PrimitiveType = 0;                  // IMeshRead::GetFaceGroupPrimitiveType
    // The archetype's mesh, read through m_MeshDesc; empty without an archetype or mesh.
    std::vector<AsteroidMeshVertex> m_MeshVertices;
    std::vector<unsigned short> m_MeshIndices;
    float m_TintedDiffuse0 = 1.0f;
    float m_TintedDiffuse1 = 1.0f;
    float m_TintedDiffuse2 = 1.0f;
    float m_TintedAmbient0 = 1.0f;
    float m_TintedAmbient1 = 1.0f;
    float m_TintedAmbient2 = 1.0f;
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f};
    float m_DetailScale = 1.0f;
public:
    float InvDetailScale = 1.0f;

private:
    // As many empty slots as the section's count and the detail give.
    void AllocateSlots();
    // The archetype's material and mesh, copied.
    void LoadMesh();
    // Update()'s steps.
    void UpdateSpawnAllowed(Vector const& centre, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);
    void PlaceInSlot(int index, Vector const& centre);
    void StartEffect(CCliDynamicAsteroidGameobj* go);

public:
    explicit CliDynamicAsteroid(CmnAsteroid::AsteroidField* cmnField);
    // Release the archetype, the slots (MarkForRemoval(true)) and the material.
    ~CliDynamicAsteroid();
    CliDynamicAsteroid(CliDynamicAsteroid const&) = delete;
    CliDynamicAsteroid& operator=(CliDynamicAsteroid const&) = delete;

    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Vector const& GetCameraPos() const { return m_CameraPos; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }

    // Called from CliAsteroid::ApplyDetail after ReleaseSlots: the detail scales stored and as
    // many empty slots as they give.
    void ResizeSlots(float detailScale, float invDetailScale);

    // The [DynamicAsteroids] keys, the slot array rebuilt, the archetype's mesh
    // copied (IMeshRead / IRenderableMesh), then the vertex source descriptor. Called from
    // CliAsteroid::LoadFieldINI.
    void ParseINI(INIReader& reader);

    // Called from CliAsteroid::LoadFieldINI: the tints from the parent field --
    // diffuse = color_shift * the field's diffuse, ambient = color_shift * the field's ambient,
    // both clamped to 1.0 from above only.
    void ApplyParentTints(CliAsteroid* parent);

    // Every live slot gets MarkForRemoval(true) and is cleared. Called from
    // CliDynamicAsteroid::ParseINI and CliAsteroid::ApplyDetail.
    void ReleaseSlots();

    // The per-frame spawn / recycle / fade of the slots around a point ahead of
    // the camera. Called from CliAsteroid::Update.
    void Update(CSpaceCamera* cam, float dt, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);

    // Copy the mesh into a locked vertex buffer, then draw every visible
    // slot with its alpha, the field's ambient pass run once (*ambientDone). Called from the
    // per-field tick.
    void Draw(CSpaceCamera* cam, bool* ambientDone, CliAsteroid* field);

    // A new DynamicAsteroid gameobj for this manager: created from the
    // archetype, init'ed in the active system, collisions off, PostCreateInit, into the ObjDB.
    // Called from CliDynamicAsteroid::Update.
    CCliDynamicAsteroidGameobj* Spawn();
};

// Called from the [Asteroids] arm of the system INI load.
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname);
// StarSys tick: with ASTEROIDS on, CliAsteroid::Update on every field. camera is the active
// CSpaceCamera.
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt);
// Every registered field destroyed and freed, then the list emptied. Called
// from the StarSys system unload.
void CliAsteroidDestroyAll();
// Each of the three floats not below 1.0 (NaN included) becomes 1.0; nothing
// is clamped from below. Used for the dynamic asteroid tints and the billboard centre colour.
void CliAsteroidClampColorToOne(float* rgb);
// out = a * b per component; returns out.
ColorRGB* CliAsteroidMulColor(ColorRGB* out, float const* a, float const* b);
// The vertex source descriptor over vertCount asteroid mesh vertices. Used by the field mesh merge
// and the dynamic asteroid parse.
void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, AsteroidMeshVertex const* vertices, unsigned short vertCount);
// Asteroids perf option: the detail setting stored, the active camera's cut flag raised, then
// CliAsteroid::ApplyDetail on every field.
void CliAsteroidApplyGlobalDetail(float detail);
// The number of registered fields.
unsigned CliAsteroidRegistryCount();

// RS_ASTEROID_OPAQUE: LIGHTING on, SPECULARENABLE off, ALPHABLENDENABLE off (the opaque
// asteroid draw state). RS_ASTEROID_BLEND: the same with ALPHABLENDENABLE on, SRCBLEND
// SRCALPHA, DESTBLEND INVSRCALPHA. {state, value} pairs ending in 0, read by the field's near
// draw and the dynamic asteroid draw.
extern unsigned const RS_ASTEROID_OPAQUE[7];
extern unsigned const RS_ASTEROID_BLEND[11];

// D3DRS_ALPHAREF of the asteroid draws: translucent (fading) asteroids and opaque ones.
constexpr int ASTEROID_ALPHA_REF_BLEND = 5;
constexpr int ASTEROID_ALPHA_REF_OPAQUE = 0x7f;
// How far ahead of the camera CliAsteroid::LightAround samples the lighting.
constexpr float ASTEROID_LIGHT_AHEAD = 100.0f;
// The cube size of a field whose file sets none (the common field's default).
constexpr int ASTEROID_DEFAULT_CUBE_SIZE = 250;
// The exclusion distance IsExcluded leaves when no exclusion zone sets one.
constexpr float EXCLUSION_DIST_NONE = -1.0f;

typedef void (*CliAsteroidVisitFn)(CliAsteroid* field, void* ctx);
// Walk of the field registry.
void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx);

// Per-frame walk of the field registry, gated on ASTEROIDS: per field the billboards, the
// near-field cube mesh draw and the dynamic asteroids.
void CliAsteroidTickFields(CSpaceCamera* cam);
