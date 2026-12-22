// The planetary ring (TexturePanels, an IPlanetRing): a ring of textured segments around a
// planet, loaded from the file named by the solar's ring key and drawn in pieces.
//
// Load reads the ring's own NebulaClouds; DrawPanels draws them.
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

// Piece record, eight per ring, built by Load: a run of ring segments plus the bounding sphere
// of their vertices.
struct TexturePanelPiece
{
    int FirstSegment; // the previous piece's LastSegment (0 for piece 0)
    int LastSegment;  // int(1e-4f + (p + 1) * m_NumSegments / RING_PIECE_COUNT)
    Vector Center;  // (bbox max + bbox min) * 0.5, returned by GetPieceCenter
    float Radius;     // |bbox max - Center|, returned by GetPieceRadius
};

// IPlanetRing : Universe::IZoneImmersion (single primary base).
class IPlanetRing : public Universe::IZoneImmersion
{
public:
    virtual void Load(char const* iniPath, char const* nickname) = 0;
    virtual void Clear() = 0;
    virtual void Update(ICamera* camera, float dt) = 0;
    virtual void DrawPiece(ICamera* camera, int pieceIndex) = 0;
    virtual void DrawPanels(CSpaceCamera* camera) = 0;
    virtual int GetPieceCount() = 0;
    virtual Vector const* GetPieceCenter(int index) = 0;
    virtual float GetPieceRadius(int index) = 0;
    virtual float GetVisibility() = 0;
    virtual Universe::IZone const* GetZone() = 0;
    virtual double GetZonePos(float* out3) = 0;
    virtual void ApplyDetail(float detail) = 0;
    virtual ~IPlanetRing();
};

// The planetary ring.
struct CTexturePanels : IPlanetRing
{
    CTexturePanels();
    double GetImmersion(Vector const& point) const override;
    void Load(char const* iniPath, char const* nickname) override;
    void Clear() override;
    void Update(ICamera* camera, float dt) override;
    void DrawPiece(ICamera* camera, int pieceIndex) override;
    void DrawPanels(CSpaceCamera* camera) override;
    int GetPieceCount() override;
    Vector const* GetPieceCenter(int index) override;
    float GetPieceRadius(int index) override;
    float GetVisibility() override;
    Universe::IZone const* GetZone() override;
    double GetZonePos(float* out3) override;
    void ApplyDetail(float detail) override;
    ~CTexturePanels() override;

private:
    ShapeDB m_Shapes;                     // destroyed automatically on constructor failure
    Universe::IZone const* m_Zone;          // Load: Universe::GetZone(nickname)
    int m_NumSegments;                      // default 32
    float m_TransitionDist;
    std::vector<Vector> m_MeshVertices;     // ring mesh, 2 * m_NumSegments points in world space
    std::vector<TexturePanelPiece> m_Pieces;
    ColorRGB m_Color;
    float m_Opacity;
    TexShape const* m_Shape;               // Exterior shape=
    TexShape const* m_DetailShape;         // detail_shape=
    float m_DetailTileU;                    // detail_tile[0] (ctor default 10.0)
    int m_DetailTileV;                      // int(detail_tile[1]) (ctor default 2)
    std::list<NebulaClouds> m_Clouds;       // the [Clouds] sections, in order
    float m_Visibility;                     // written by Update from GetImmersion
    bool m_Loaded;

private:
    // Load's phases.
    void ParseExteriorSection(INIReader& reader);
    void BuildMesh(float outerRadius, float innerRadius);
    void BuildPieces();
    void DropUnsupportedShapes();
    // Bind the ring's textures and states; 0 without a shape.
    bool SetupPipeline();
};

CTexturePanels* TexturePanelsCreate();

// Destroy all TexturePanels in the global Create list.
void TexturePanelsDestroyAll();

// The live rings in the order of their creation.
std::list<CTexturePanels*> const& TexturePanelsList();

// The StarSys tick's walk: Update(camera, dt) on every live TexturePanels.
void TexturePanelsUpdateAll(ICamera* camera, float dt);

// Store the panels detail, then ApplyDetail on every live TexturePanels.
void TexturePanelsApplyDetailAll(float detail);

// DrawPanels(camera) on every live TexturePanels (space draw pass).
void TexturePanelsDrawAll(CSpaceCamera* camera);

