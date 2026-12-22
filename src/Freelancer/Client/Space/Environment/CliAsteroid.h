// The asteroid field on the client. CmnAsteroid::AsteroidField in Common has the positions of the
// asteroids; this class draws them, with bands, billboards and dynamic asteroids.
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
struct CliDynamicAsteroid;

// A rock of the billboards.
struct AsteroidBillboardRock
{
    Vector Pos;
    float HalfSize;
    float Alpha;
    bool Visible;
    bool FlipU;                      // swaps the u coordinates, and selects the colour of the
                                     // corner
    bool FlipV;                      // swaps the v coordinates, and selects the colour of the
                                     // corner
    bool SwapAxes;                   // the base lies along up instead of right
    bool NegateApex;                 // the tip is on the other side
    float Phase;                      // 0 to 1; hidden when above m_DensityScale
};

// Corner: FlipU + 2 * FlipV.
struct AsteroidBillboardColors
{
    ColorRGB Center;
    ColorRGB Corner[4];
};

// [AsteroidBillboards]: rock pictures in a sphere ahead of the camera, beyond the real asteroids.
struct AsteroidBillboardBlock
{
private:
    // The field fills the block.
    friend struct CliAsteroid;

    float m_SphereRadius;              // metres, from start_dist and the detail
    float m_SphereAhead;                // metres from the camera to the centre of the sphere
    float m_StartDist;                  // start_dist
    std::vector<AsteroidBillboardRock> m_Rocks;
    int m_Count;                        // count
    Universe::IZone* m_ZoneRef;
    float m_DensityScale;               // 0 to 1; hides rocks with a higher Phase
    TexShape const* m_Shape;           // shape
    float m_SizeMin;
    float m_SizeMax;
    float m_SphereFadeWidth;            // metres, the shell of the sphere in which the rocks fade
    float m_FadeDistPercent;            // fade_dist_percent
    Vector m_Up;                        // kept from frame to frame, so that the rocks do not roll
                                        // with the camera
    float m_NearFadeEnd;                // a rock at this depth is drawn fully
    float m_NearFadeStart;              // a closer rock is hidden
    int m_MaxLights;
    ColorRGB m_TintedDiffuse;
    ColorRGB m_TintedAmbient;
    ColorRGB m_ColorShift;              // color_shift
    float m_AmbientIntensity;
    float m_CountScale;
    float m_StartDistScale;
    bool m_Parsed;                     // ParseINI has read the section

public:
    // From the ambient light and up to m_MaxLights directional lights near pos.
    AsteroidBillboardColors ComputeLighting(Vector const& pos, Vector const& forward,
                                            Vector const& right) const;

    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType);
    // The steps of Draw.
    bool PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, bool scatterAll,
                   Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType,
                   float& distSq);
    bool FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward, float distSq);

    // shapes: the shapes of the field.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // For the current detail.
    void EnsureRocks();
    // False when the camera is too far from the zone to see a rock.
    bool NearCamera(Vector const& camPos);
    // One triangle.
    void EmitRock(AsteroidBillboardRock const& rock, Vector const& right, ColorRGB const& cornerColor,
                  ColorRGB const& centerColor);
    // A rock at the farther depth is drawn fully, one before the nearer depth not at all.
    void SetFadePlanes(float a, float b);
    // From the colours of the field.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // 0 to 1. Builds the rocks again.
    void SetQuality(float detail);
};

// A particle of a band.
struct AsteroidBandParticle
{
    Vector Pos = {0.0f, 0.0f, 0.0f};
    float HalfHeight = 1000.0f;
    Vector Normal = {0.0f, 0.0f, 0.0f};
    ColorRGB ColorFront = {1.0f, 1.0f, 1.0f};    // the side of the normal
    ColorRGB ColorBack = {0.2f, 0.2f, 0.2f};
    float Fade = 1.0f;                           // 0 to 1
    bool Facing = true;                          // the camera is on the side of the normal

    // The distances are squared. Between inner and near the particle fades in, between far and
    // outer it fades out.
    void UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq);
};

// A part of the ring that is drawn in one go (CliAsteroid::DrawFarPiece).
struct AsteroidBandPiece
{
    int FirstParticle;
    int EndParticle;                  // one after the last
    Vector Center;
    float Radius;
};

// cull_mode: the side of the ring that is not drawn. The front is the side of the normal.
enum AsteroidBandCull : int
{
    ASTEROID_BAND_CULL_NONE = 0,
    ASTEROID_BAND_CULL_BACK = 1,
    ASTEROID_BAND_CULL_FRONT = 2,
};

// [Band] and [ExclusionBand]: a ring of particles around the zone of the field or around an
// exclusion zone.
struct AsteroidBand
{
private:
    TexShape const* m_Shape = nullptr;  // shape
    Universe::IZone* m_Zone = nullptr;  // of the field or of the exclusion band
    float m_AmbientIntensity = 1.0f;    // ambient_intensity
    ColorRGB m_TintedDiffuse = {1.0f, 1.0f, 1.0f};   // color_shift included
    ColorRGB m_TintedAmbient = {1.0f, 1.0f, 1.0f};   // color_shift included
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f};      // color_shift
    ColorRGB m_AmbientIncrease = {0.0f, 0.0f, 0.0f}; // ambient_increase of the field, 0 to 1
    std::vector<AsteroidBandParticle> m_Particles;
    float m_TextureAspect = 1.0f;       // texture_aspect * 1.15
    float m_Height = 1000.0f;           // half the height once the ring is built
    int m_VertIncrease = 1;             // vert_increase, at least 1
    AsteroidBandCull m_CullMode = ASTEROID_BAND_CULL_NONE;
    float m_MaxAlpha = 1.0f;            // for an exclusion band how much of the near field is
                                        // visible
    int m_RenderParts = 0;              // render_parts
public:
    int FirstPiece = 0;                 // the number of the first piece in the field
private:
    std::vector<AsteroidBandPiece> m_Pieces;
    float m_FadeDist[4] = {1500.0f, 2500.0f, 100000.0f, 130000.0f}; // fade; metres once the ring is built
    bool m_OffsetPercent = false;       // the unit of m_Offset
    float m_Offset = 0.0f;
    bool m_Lit = false;                 // the colours of the particles are computed
    int m_UpdateCount = 0;

    // The steps of BuildExclusionRings.
    void ComputeNormals();
    void BuildPieces();

public:
    void SetZone(Universe::IZone* value) { m_Zone = value; }
    void SetMaxAlpha(float value) { m_MaxAlpha = value; }
    int GetRenderParts() const { return m_RenderParts; }

    AsteroidBand();
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // The particles and the pieces.
    void BuildExclusionRings();
    // The colours of the particles from the lights near the zone.
    void BakeLighting();
    // The fade of the particles. The second call computes the lighting.
    void Update(Vector const* camPos);
    void DrawPiece(int pieceIndex);
    float* GetPiecePos(int pieceIndex, float* outXYZ);
    float GetPieceRadius(int pieceIndex);
    // From the colours of the field.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // 0 to 1.
    void SetAmbientIncrease(ColorRGB const& increase);
};

// D3DFVF_XYZ
// D3DFVF_NORMAL
// D3DFVF_DIFFUSE
// D3DFVF_TEX2, as IRenderableMesh::CopyVertexData writes it.
struct AsteroidMeshVertex
{
    Vector Position;
    Vector Normal;
    unsigned Diffuse;
    float Tex[2][2];
};
static_assert(offsetof(AsteroidMeshVertex, Normal) == 0x0c, "asteroid mesh vertex normal +0x0c");
static_assert(offsetof(AsteroidMeshVertex, Diffuse) == 0x18, "asteroid mesh vertex diffuse +0x18");
static_assert(offsetof(AsteroidMeshVertex, Tex) == 0x1c, "asteroid mesh vertex tex +0x1c");
static_assert(sizeof(AsteroidMeshVertex) == 0x2c, "asteroid mesh vertex stride 0x2c");

// The asteroid field of one zone.
struct CliAsteroid
{
private:
    bool m_TestPlacement;                              // test_asteroid_placement: the real
                                                       // asteroids are not drawn
    CmnAsteroid::AsteroidField* m_CmnField;
    CliAsteroidCubeMap m_Cubes;
public:
    Universe::IZone* Zone;
private:
    int m_CubeSize;                                      // cube_size
    int m_FillDist;                                      // fill_dist
    float m_EmptyCubeFreq;                               // empty_cube_frequency
    bool m_Loaded;                                      // the file of the field was found
    RpVertexSrcDesc m_MeshDesc;                         // describes m_MeshVertices
    IMaterial* m_Material;
    std::vector<AsteroidMeshVertex> m_MeshVertices;      // the meshes of all asteroids of a cube
    std::vector<unsigned short> m_MeshIndices;
    unsigned m_PrimitiveType;
    ColorRGB m_DiffuseColor;                             // tint_field included, 0 to 1
    ColorRGB m_AmbientColor;                             // tint_field included, 0 to 1
    float m_MaxAlpha;                                    // max_alpha
    unsigned char m_AmbientIncrease0;                    // ambient_increase
    unsigned char m_AmbientIncrease1;
    unsigned char m_AmbientIncrease2;
    bool m_ContainsFogZone;                             // contains_fog_zone
    CNebulaEffect* m_FogNebula;                          // the nebula whose fog the field takes
    float m_ExclusionSortTimer;
    Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
    ShapeDB m_Shapes;
    bool m_HasBand;
    AsteroidBand m_Band;                                // [Band]
    bool m_HasExclusionBands;
    std::vector<AsteroidBand> m_ExclusionBands;         // [ExclusionBand]
    unsigned m_ExclusionPieceCount;                      // of all exclusion bands
    bool m_HasBillboards;
    AsteroidBillboardBlock m_Billboard;
    bool m_NebulaLookupPending;                         // the first update looks for the nebula
    // [DynamicAsteroids]. The rocks keep a pointer to it, so it must not move.
    std::vector<std::unique_ptr<CliDynamicAsteroid>> m_DynamicAsteroids;
    float m_FillDetailScale;                             // for the fill distance

public:
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    ColorRGB const& GetDiffuseColor() const { return m_DiffuseColor; }
    ColorRGB const& GetAmbientColor() const { return m_AmbientColor; }

    CliAsteroid();

    // 0 to 1.
    void ApplyDetail(float detail);

    // The billboards, the real and the dynamic asteroids.
    void Tick(CSpaceCamera* cam);

    ~CliAsteroid();

    // fieldINIRel: relative to DATA.
    void LoadFieldINI(char const* fieldINIRel);

    // The pieces of all bands.
    int PieceCount();

    // In the world. Zero for an unknown piece.
    float* GetPiecePos(int pieceIndex, float* outXYZ);

    // 1 for an unknown piece.
    float GetPieceRadius(int pieceIndex);

    // Lights the field at the point scale metres behind the camera.
    void LightAround(CSpaceCamera* cam, float scale);

    // Creates and removes asteroids and fades the bands. The first call looks for the nebula of the
    // field.
    void Update(CSpaceCamera* cam, float dt);

    // The bands are transparent and drawn piece by piece, sorted with the other effects.
    void DrawFarPiece(CSpaceCamera* cam, int pieceIndex);

private:
    // The parts of LoadFieldINI. lod: the level of detail of the meshes.
    void ParseFieldSection(INIReader& reader, int& lod);
    void TintBand(AsteroidBand& band);
    void LoadExclusionBandSection(INIReader& reader);
    void LoadDynamicAsteroidsSection(INIReader& reader);
    void RaiseBillboardCount();
    // Merges the meshes of the asteroids of a cube.
    void MergeCubeMesh(int lod, char const* fieldINIRel);

    void DrawNearField(CSpaceCamera* cam);
    // The parts of DrawNearField.
    bool IsCubeExcluded(Vector const& cubePos, float& outEmptyFreq) const;
    bool UploadMesh(VertexMemoryLock* desc, int line);
    void DrawCube(D3DMATERIAL8 const* material, bool* blendState, const VertexMemoryLock* desc);
};

class CCliDynamicAsteroidGameobj;
struct IMaterial;

// [DynamicAsteroids]: small asteroids that move around the camera. A rock that is left behind gets
// a new place ahead.
struct CliDynamicAsteroid
{
private:
    Universe::IZone* m_Zone = nullptr;
    CmnAsteroid::AsteroidField* m_CmnField;
    Archetype::CDynamicAsteroidArchetype* m_Arch = nullptr;
    // An entry is null until its rock is created. Empty while the rocks are switched off.
    std::vector<CCliDynamicAsteroidGameobj*> m_Slots;
    int m_CountINI = 10;                           // count
    float m_MaxVelocity = 50.0f;
    float m_MaxAngularVelocity = 5.0f;
    float m_PlacementRadius = 150.0f;
    float m_PlacementRadiusInner = 75.0f;
    Vector m_CameraPos = {0.0f, 0.0f, 0.0f};
    bool m_SpawnAllowed = false;                  // the point ahead of the camera is inside the
                                                  // zone, outside of exclusion zones and trade
                                                  // lanes
    bool m_AnyVisible = false;
    RpVertexSrcDesc m_MeshDesc = {};              // describes m_MeshVertices
    IMaterial* m_Material = nullptr;               // holds a reference
    unsigned m_PrimitiveType = 0;
    std::vector<AsteroidMeshVertex> m_MeshVertices;
    std::vector<unsigned short> m_MeshIndices;
    ColorRGB m_TintedDiffuse = {1.0f, 1.0f, 1.0f};
    ColorRGB m_TintedAmbient = {1.0f, 1.0f, 1.0f};
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f};
    float m_DetailScale = 1.0f;
public:
    float InvDetailScale = 1.0f;

private:
    // From count and the detail.
    void AllocateSlots();
    void LoadMesh();
    // The steps of Update.
    void UpdateSpawnAllowed(Vector const& centre, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);
    void PlaceInSlot(int index, Vector const& centre);
    void StartEffect(CCliDynamicAsteroidGameobj* go);

public:
    explicit CliDynamicAsteroid(CmnAsteroid::AsteroidField* cmnField);
    ~CliDynamicAsteroid();
    CliDynamicAsteroid(CliDynamicAsteroid const&) = delete;
    CliDynamicAsteroid& operator=(CliDynamicAsteroid const&) = delete;

    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Vector const& GetCameraPos() const { return m_CameraPos; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }

    // The rocks must be released before (ReleaseSlots). invDetailScale enlarges the rocks.
    void ResizeSlots(float detailScale, float invDetailScale);

    void ParseINI(INIReader& reader);

    // From the colours of the field.
    void ApplyParentTints(CliAsteroid* parent);

    // The object database deletes the rocks later.
    void ReleaseSlots();

    // Around a point ahead of the camera.
    void Update(CSpaceCamera* cam, float dt, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);

    // ambientDone: the field is already lit in this frame.
    void Draw(CSpaceCamera* cam, bool* ambientDone, CliAsteroid* field);

    // Without collisions.
    CCliDynamicAsteroidGameobj* Spawn();
};

// fieldINIRel: relative to DATA.
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname);
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt);
// When the system is unloaded.
void CliAsteroidDestroyAll();
void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, AsteroidMeshVertex const* vertices, unsigned short vertCount);
// The performance option for asteroids, 0 to 1. The billboards get new places.
void CliAsteroidApplyGlobalDetail(float detail);
unsigned CliAsteroidRegistryCount();

// Pairs of a state and a value up to a state of 0.
extern unsigned const RS_ASTEROID_OPAQUE[7];
extern unsigned const RS_ASTEROID_BLEND[11];

// D3DRS_ALPHAREF
constexpr int ASTEROID_ALPHA_REF_BLEND = 5;
constexpr int ASTEROID_ALPHA_REF_OPAQUE = 0x7f;
// LightAround collects the lights around a point this far behind the camera.
constexpr float ASTEROID_LIGHT_AHEAD = 100.0f;
// cube_size without the key.
constexpr int ASTEROID_DEFAULT_CUBE_SIZE = 250;
// No exclusion zone sets a distance.
constexpr float EXCLUSION_DIST_NONE = -1.0f;

typedef void (*CliAsteroidVisitFn)(CliAsteroid* field, void* ctx);
void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx);

// Draws the fields when the option for asteroids is on.
void CliAsteroidTickFields(CSpaceCamera* cam);
