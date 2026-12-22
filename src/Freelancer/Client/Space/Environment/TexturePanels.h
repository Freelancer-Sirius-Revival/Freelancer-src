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
struct TexturePanelPiece
{
    int FirstSegment;
    int LastSegment;  // also the first segment of the next piece
    Vector Center;  // in the world
    float Radius;
};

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
    ShapeDB m_Shapes;
    Universe::IZone const* m_Zone;          // null for a ring without its zone, which is not drawn
    int m_NumSegments;
    float m_TransitionDist;
    std::vector<Vector> m_MeshVertices;     // the inner and outer edge, 2 for every segment, in the
                                            // world
    std::vector<TexturePanelPiece> m_Pieces;
    ColorRGB m_Color;
    float m_Opacity;
    TexShape const* m_Shape;               // shape
    TexShape const* m_DetailShape;         // detail_shape
    float m_DetailTileU;                    // detail_tile, across the ring
    int m_DetailTileV;                      // detail_tile, along the ring
    std::list<NebulaClouds> m_Clouds;       // [Clouds]
    float m_Visibility;                     // 0 to 1, from the place of the camera
    bool m_Loaded;

private:
    // The steps of Load.
    void ParseExteriorSection(INIReader& reader);
    void BuildMesh(float outerRadius, float innerRadius);
    void BuildPieces();
    void DropUnsupportedShapes();
    // False without a shape.
    bool SetupPipeline();
};

CTexturePanels* TexturePanelsCreate();

// When the system is unloaded.
void TexturePanelsDestroyAll();

// In the order of their creation.
std::list<CTexturePanels*> const& TexturePanelsList();

void TexturePanelsUpdateAll(ICamera* camera, float dt);

// 0 to 1.
void TexturePanelsApplyDetailAll(float detail);

void TexturePanelsDrawAll(CSpaceCamera* camera);
