// The bands of an asteroid field: rings of particles around the zone or an exclusion zone.
//
// Retail: freelancer.exe, Client\Space\AsteroidBand.

#pragma once

#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

#include <vector>

class INIReader;
class ShapeDB;
struct TexShape;

namespace Universe
{
    struct IZone;
}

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
    bool HasPiece(int pieceIndex) const
    {
        return pieceIndex >= FirstPiece && pieceIndex < FirstPiece + m_RenderParts;
    }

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
    float GetPieceRadius(int pieceIndex) const;
    // From the colours of the field.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // 0 to 1.
    void SetAmbientIncrease(ColorRGB const& increase);

private:
    void DrawQuad(AsteroidBandParticle const& from, AsteroidBandParticle const& to, float u0,
                  float u1) const;
};
