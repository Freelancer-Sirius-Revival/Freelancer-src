// The ring around a planet, from the file of the solar's ring key, with its own clouds.
//
// Retail: freelancer.exe, Client\Space\PlanetRing.cpp (PlanetaryRings::PlanetRing).

#pragma once

#include "NebulaEffect.h"
#include "Common/Universe.h"
#include "Common/Graphics/ShapeDB.h"

#include <cstddef>
#include <list>
#include <vector>

class INIReader;

// The ring is drawn in pieces. The sphere around a piece decides whether it is in view.
struct PlanetRingPiece
{
    int FirstSegment;
    int LastSegment;  // also the first segment of the next piece
    Vector Center;  // in the world
    float Radius;
};

struct CPlanetRing final : Universe::IZoneImmersion
{
    CPlanetRing();
    double GetImmersion(Vector const& point) const override;
    void Load(char const* iniPath, char const* nickname);
    void Clear();
    void Update(ICamera const* camera, float dt);
    void DrawPiece(ICamera* camera, int pieceIndex);
    void DrawClouds(CSpaceCamera const* camera);
    int GetPieceCount() const;
    Vector const* GetPieceCenter(int index) const;
    float GetPieceRadius(int index) const;
    float GetVisibility() const;
    Universe::IZone const* GetZone() const;
    double GetZonePos(float* out3);
    void ApplyDetail(float detail);
    ~CPlanetRing();

private:
    ShapeDB m_Shapes;
    Universe::IZone const* m_Zone;          // null for a ring without its zone, which is not drawn
    int m_NumSegments;
    float m_TransitionDist;
    std::vector<Vector> m_MeshVertices;     // the inner and outer edge, 2 for every segment, in the
                                            // world
    std::vector<PlanetRingPiece> m_Pieces;
    ColorRGB m_Color;
    float m_Opacity;
    TexShape const* m_Shape;               // shape
    TexShape const* m_DetailShape;         // detail_shape
    float m_DetailTileU;                    // detail_tile, across the ring
    int m_DetailTileV;                      // detail_tile, along the ring
    std::list<NebulaClouds> m_Clouds;       // [Clouds]
    float m_Visibility;                     // 0 to 1, from the place of the camera
    bool m_Loaded;

    // The steps of Load.
    void ParseExteriorSection(INIReader& reader);
    void ParseTexturePanelsSection(INIReader& reader);
    void BuildMesh(float outerRadius, float innerRadius);
    void BuildPieces();
    void DropUnsupportedShapes();
    // False without a shape.
    bool SetupPipeline();
};

CPlanetRing* PlanetRingCreate();

// When the system is unloaded.
void PlanetRingsDestroyAll();

// In the order of their creation.
std::list<CPlanetRing*> const& PlanetRingList();

void PlanetRingsUpdateAll(ICamera const* camera, float dt);

// 0 to 1.
void PlanetRingsApplyDetailAll(float detail);

void PlanetRingsDrawClouds(CSpaceCamera const* camera);
