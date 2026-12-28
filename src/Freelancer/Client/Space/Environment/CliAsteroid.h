// The asteroid field on the client. CmnAsteroid::AsteroidField in Common has the positions of the
// asteroids; this class draws them, with bands, billboards and dynamic asteroids.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "AsteroidBand.h"
#include "AsteroidBillboardBlock.h"
#include "AsteroidMesh.h"
#include "CliAsteroidMed.h"
#include "CliDynamicAsteroid.h"
#include "Common/AsteroidSystem.h"
#include "Common/ColorRGB.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"

#include <list>
#include <memory>
#include <vector>

struct CSpaceCamera;
struct CNebulaEffect;

// The asteroid field of one zone.
struct CliAsteroid
{
private:
    bool m_TestPlacement = false;                      // test_asteroid_placement: the real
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
    AsteroidMesh m_Mesh;                                 // the meshes of all asteroids of a cube
    ColorRGB m_DiffuseColor;                             // tint_field included, 0 to 1
    ColorRGB m_AmbientColor;                             // tint_field included, 0 to 1
    float m_MaxAlpha;                                    // max_alpha
    unsigned char m_AmbientIncrease[3] = {};             // ambient_increase
    bool m_ContainsFogZone;                             // contains_fog_zone
    CNebulaEffect* m_FogNebula;                          // the nebula whose fog the field takes
    float m_ExclusionSortTimer;
    Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
    ShapeDB m_Shapes;
    bool m_HasBand;
    AsteroidBand m_Band;                                // [Band]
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

    // Lights the field at the point distance metres behind the camera.
    void LightAround(CSpaceCamera* cam, float distance);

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
    // Merges the meshes of the asteroids of a cube.
    void MergeCubeMesh(int lod, char const* fieldINIRel);

    // The real asteroids exist up to this distance from the camera, metres.
    float FillDistance() const;
    void ApplyFillDistance();

    AsteroidBand* FindBand(int pieceIndex);

    void DrawNearField(CSpaceCamera* cam);
    // The parts of DrawNearField.
    void DrawCubes(CSpaceCamera* cam);
    bool FindCube(Vector const& cubePos, Matrix& outOrient) const;
    bool IsCubeExcluded(Vector const& cubePos, float& outEmptyFreq) const;
    // Also sets the render states of the cubes.
    bool UploadMesh(VertexMemoryLock& outLock);
};

// fieldINIRel: relative to DATA.
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname);
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt);
// When the system is unloaded.
void CliAsteroidDestroyAll();
// The performance option for asteroids, 0 to 1. The billboards get new places.
void CliAsteroidApplyGlobalDetail(float detail);
unsigned CliAsteroidRegistryCount();

// For LightAround.
constexpr float ASTEROID_LIGHT_BEHIND = 100.0f;
// cube_size without the key.
constexpr int ASTEROID_DEFAULT_CUBE_SIZE = 250;
// No exclusion zone sets a distance.
constexpr float EXCLUSION_DIST_NONE = -1.0f;

// The fields of the system.
std::list<CliAsteroid*> const& GetAsteroidFields();

// Draws the fields when the option for asteroids is on.
void CliAsteroidTickFields(CSpaceCamera* cam);
