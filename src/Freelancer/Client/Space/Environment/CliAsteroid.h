// The client asteroid field object, one per [Asteroids] entry of the system, kept in the
// CliAsteroid.cpp field registry.
//
// Distinct from Archetype::CliAsteroid (the ICliObj companion) and from
// CmnAsteroid::AsteroidField (the Common.dll field simulation, m_CmnField).
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ShapeDB.h"
#include "CliAsteroidMed.h"
#include "Common/CliVc6Vector.h"
#include "Common/ColorRGB.h"

#include <cstddef>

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
    float Phase;                      // index / m_RockCount, the density-cull threshold
};

// The field's billboard rocks (CliAsteroid::m_Billboard): a sphere of sprite rocks ahead of the
// camera, drawn beyond the real asteroid cubes.
struct AsteroidBillboardBlock
{
private:
    // The field sets up the block in its constructor and loader and frees the rocks itself.
    friend struct CliAsteroid;

    float m_SphereRadius;              // ctor 2500; EnsureRocks: the rock sphere's
                                      // R = Q*start_dist*tan(35deg) / (1 - tan(35deg))
    float m_SphereAhead;                // ctor 4000; EnsureRocks: R + Q*start_dist,
                                      // the distance of the rock sphere's centre ahead
    float m_StartDist;                  // ctor 1500 / start_dist
    AsteroidBillboardRock* m_Rocks;    // EnsureRocks operator new
    int m_Count;                        // count
    int m_RockCount;                    // ftol(m_Count * m_CountScale), ctor 100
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
    float m_ColorShift0;                // color_shift
    float m_ColorShift1;
    float m_ColorShift2;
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

// One band particle: an element of the ring AsteroidBand::BuildExclusionRings allocates.
struct AsteroidBandParticle
{
    Vector Pos;                     // on the ring, in world space
    float HalfHeight;                 // 1000 at creation, then the band's halved height
    Vector Normal;                  // from the two neighbours
    float ColorFront[3];              // BakeLighting: drawn when facing (1.0 at creation)
    float ColorBack[3];               // BakeLighting: drawn otherwise (0.2 at creation)
    float Fade;                       // UpdateFade (1.0 at creation)
    bool Facing;                     // UpdateFade: the camera on the normal's side

    // The fade and facing flag from the camera position and the band's four
    // squared fade distances.
    void UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq);
};

// One band piece: an element of the render_parts table AsteroidBand::BuildExclusionRings
// allocates. A piece is one far-draw unit (CliAsteroid::DrawFarPiece).
#pragma pack(push, 1)
struct AsteroidBandPiece
{
    int FirstParticle;
    int EndParticle;                  // one past the last; may equal the particle count
    Vector Center;                  // the middle particle, or the middle two averaged
    float Radius;                     // the larger distance to the two end particles
};
#pragma pack(pop)

// AsteroidBand::m_CullMode, the cull_mode key: the side of the ring that is not drawn (a
// particle faces front when the camera is on its normal's side).
enum AsteroidBandCull : int
{
    ASTEROID_BAND_CULL_NONE = 0,
    ASTEROID_BAND_CULL_BACK = 1,
    ASTEROID_BAND_CULL_FRONT = 2,
};

// A [Band] / [ExclusionBand] ring: embedded in CliAsteroid (m_Band) and allocated per
// exclusion band. Init initialises it, ParseINI parses it.
struct AsteroidBand
{
private:
    TexShape const* m_Shape;           // shape
    Universe::IZone* m_Zone;            // the field's zone, or the exclusion band's "zone"
    float m_AmbientIntensity;           // ambient_intensity
    float m_TintedDiffuse[3];           // ApplyTints: color_shift * field diffuse
    ColorRGB m_TintedAmbient;           // ApplyTints: color_shift * field ambient
    ColorRGB m_ColorShift;              // color_shift
    ColorRGB m_AmbientIncrease;         // SetAmbientIncrease: the field's ambient_increase / 255
    AsteroidBandParticle* m_Particles;
    float m_TextureAspect;              // texture_aspect * 1.15
    int m_ParticleCount;
    float m_Height;                     // height; halved by BuildExclusionRings
    int m_VertIncrease;                 // vert_increase (at least 1)
    AsteroidBandCull m_CullMode;        // the cull_mode key
    float m_MaxAlpha;                   // 1.0; an exclusion band's near-field fraction
    int m_RenderParts;                  // render_parts: the piece count
public:
    int FirstPiece;                   // the field-wide index of piece 0
private:
    AsteroidBandPiece* m_Pieces;
    float m_FadeDist[4];                // fade; multiplied by height in BuildExclusionRings
    bool m_OffsetPercent;              // offset_percent; otherwise offset_dist
    float m_Offset;
    bool m_Lit;                        // BakeLighting has baked the particle colours
    int m_UpdateCount;                  // Update calls while m_Lit is clear

    // BuildExclusionRings()'s steps.
    void ComputeNormals();
    void BuildPieces();

public:
    void SetZone(Universe::IZone* value) { m_Zone = value; }
    void SetMaxAlpha(float value) { m_MaxAlpha = value; }
    int GetRenderParts() const { return m_RenderParts; }

    // The initial values (a subset of the fields; see the body), for the band embedded in
    // CliAsteroid and for the exclusion bands on the heap. Not a constructor: the embedded
    // band is set up in the order of the field's constructor.
    void Init();
    // [Band] / [ExclusionBand] values; `shape` is looked up in shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // Free the particles and pieces.
    void FreeRingMesh();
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
    void* m_MeshVerts;                                   // merged stride-0x2C verts
    void* m_MeshIndices;                                 // ushort indices
    unsigned m_MeshIndexCount;
    unsigned m_PrimitiveType;                            // IMeshRead face-group primitive type
    float m_DiffuseColor0;                               // diffuse_color / tint_field / 255
    float m_DiffuseColor1;
    float m_DiffuseColor2;
    float m_AmbientColor0;                               // ambient_color / tint_field / 255
    float m_AmbientColor1;
    float m_AmbientColor2;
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
    // The [ExclusionBand] bands, a VC6 vector (the ctor zeroes the three pointers; the
    // allocator byte is never read; LoadFieldINI inserts through it).
    Archetype::CliVc6Vector<AsteroidBand*> m_ExclusionBands;
    unsigned m_ExclusionPieceCount;                      // the exclusion bands' m_RenderParts
    bool m_HasBillboards;                               // [AsteroidBillboards]
    AsteroidBillboardBlock m_Billboard;
    bool m_NebulaLookupPending;                         // the first update's nebula lookup
    // The field's CliDynamicAsteroid managers, a VC6 vector of pointers (same handling
    // as m_ExclusionBands).
    Archetype::CliVc6Vector<CliDynamicAsteroid*> m_DynamicAsteroids;
    float m_FillDetailScale;                             // ApplyDetail: (1 - d) * 0.65 + d
    // The original has a byte here, 1 from the constructor and never written again;
    // DrawFarPiece tested it.

public:
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    // The diffuse colour's red, green and blue components.
    float GetDiffuseColor0() const { return m_DiffuseColor0; }
    float GetDiffuseColor1() const { return m_DiffuseColor1; }
    float GetDiffuseColor2() const { return m_DiffuseColor2; }
    // The three ambient colour floats from m_AmbientColor0 on.
    float const* GetAmbientColor() const { return &m_AmbientColor0; }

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
    // Every non-null exclusion band freed, then the vector erased; the storage is kept.
    void ClearExclusionBands();
    void PushExclusionBand(AsteroidBand* band);
    void PushDynamicAsteroid(CliDynamicAsteroid* dyn);
    // Every non-null dynamic asteroid manager destroyed and freed, then the vector erased.
    void ClearDynamicAsteroids();
    // The [Field] section. lod is a local of LoadFieldINI.
    void ParseFieldSection(INIReader& reader, int& lod);
    // Give a band the field's tinted colours and ambient increase.
    void TintBand(AsteroidBand& band);
    void LoadExclusionBandSection(INIReader& reader);
    void LoadDynamicAsteroidsSection(INIReader& reader);
    void RaiseBillboardCount();
    // The tail: the archetype mesh merge into m_Material, m_MeshVerts, m_MeshIndices and
    // m_MeshIndexCount, and the vertex source.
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

// The dynamic asteroid mesh copy CliDynamicAsteroid::ParseINI builds (zeroed): the
// IRenderableMesh vertices (stride 0x2c, XYZ | NORMAL | DIFFUSE | TEX2) and ushort indices.
struct CliDynamicAsteroidMesh
{
    unsigned char* Verts;      // operator new(VertCount * 0x2c)
    int VertCount;
    unsigned short* Indices;   // operator new(IndexCount * 2)
    int IndexCount;
};

// Client [DynamicAsteroids] manager: scatters, fades and recycles the dynamic asteroid
// gameobjs around the camera. Distinct from Archetype::CDynamicAsteroidArchetype and
// CDynamicAsteroid (CObject). Stored in CliAsteroid's m_DynamicAsteroids vector; its functions
// are in CliDynamicAsteroidGameobj.cpp, ResizeSlots in CliAsteroid.cpp.
struct CliDynamicAsteroid
{
private:
    Universe::IZone* m_Zone;
    CmnAsteroid::AsteroidField* m_CmnField;
    Archetype::CDynamicAsteroidArchetype* m_Arch;
    CCliDynamicAsteroidGameobj** m_SlotPtrs;       // m_SlotCount gameobjs (null = free)
    int m_CountINI;                                // "count" (default 10)
    int m_SlotCount;                               // ftol(m_CountINI * m_DetailScale + 0.5)
    float m_MaxVelocity;                           // default 50
    float m_MaxAngularVelocity;                    // default 5
    float m_PlacementRadius;                       // default 150
    float m_PlacementRadiusInner;                  // default 75 / radius*0.7
    Vector m_CameraPos;                            // Draw: the camera's position
    bool m_SpawnAllowed;                          // Update (zone, tradelane, exclusion)
    bool m_AnyVisible;                            // Update: some slot above alpha 0.005
    RpVertexSrcDesc m_MeshDesc;                   // CliAsteroidFillVertexSource, as the field
    IMaterial* m_Material;                         // IMeshRead::GetFaceGroupMaterial; released
    unsigned m_PrimitiveType;                      // IMeshRead::GetFaceGroupPrimitiveType
    CliDynamicAsteroidMesh* m_Mesh;               // ParseINI
    unsigned m_MeshVertTotal;
    unsigned m_MeshIndexTotal;
    float m_TintedDiffuse0;
    float m_TintedDiffuse1;
    float m_TintedDiffuse2;
    float m_TintedAmbient0;
    float m_TintedAmbient1;
    float m_TintedAmbient2;
    float m_ColorShift0;
    float m_ColorShift1;
    float m_ColorShift2;
    float m_DetailScale;
public:
    float InvDetailScale;

private:
    // m_SlotCount from the section's count and the detail, and that many empty slots.
    void AllocateSlots();
    // The archetype's material and mesh, copied.
    void LoadMesh();
    // Update()'s steps.
    void UpdateSpawnAllowed(Vector const& centre, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);
    void PlaceInSlot(int index, Vector const& centre);
    void StartEffect(CCliDynamicAsteroidGameobj* go);

public:
    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Vector const& GetCameraPos() const { return m_CameraPos; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }

    // Called from CliAsteroid::ApplyDetail after ReleaseSlots: the slot array freed, the detail
    // scales stored, the slot count recomputed from m_CountINI and a new zeroed slot array
    // allocated (operator new even for 0 slots).
    void ResizeSlots(float detailScale, float invDetailScale);

    // The manager constructor over raw operator new memory: only the fields it names are
    // written. Called from CliAsteroid::LoadFieldINI.
    CliDynamicAsteroid* Construct(CmnAsteroid::AsteroidField* cmnField);

    // Release the archetype, the slots (MarkForRemoval(true)), the slot array,
    // the material and the mesh copy. The record itself is not freed here.
    void Destroy();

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
// The vertex source descriptor over stride-0x2c XYZ | NORMAL | DIFFUSE | TEX2 vertices. Used by
// the field mesh merge and the dynamic asteroid parse.
void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount);
// CliAsteroid.cpp's 3DMathEngine, acquired on first use.
struct CI3DMathEngine;
CI3DMathEngine* CliAsteroidMathEngine();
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
// The stride of the asteroid mesh vertex (XYZ | NORMAL | DIFFUSE | TEX2).
constexpr unsigned ASTEROID_VERTEX_STRIDE = 0x2C;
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
