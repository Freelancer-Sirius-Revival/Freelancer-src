// Vertices with 16 bit indices that beam, particle and tunnel effects fill and draw.

#pragma once

#include "EffectVertex.h"

#include <vector>

struct ICamera;
struct TexShape;

struct EffectVertexBatch
{
private:
    unsigned m_Type;                // D3DPRIMITIVETYPE
    std::vector<EffectVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    bool m_CloseLoop;              // DrawPrimitive ends at the first vertex again
    bool m_StripMode;
    unsigned m_StripCounter;
    unsigned m_Color;               // D3DCOLOR
    float m_U;
    float m_V;

public:
    // White, texture coordinates 0.
    EffectVertexBatch();
    ~EffectVertexBatch();
    EffectVertexBatch(const EffectVertexBatch&) = delete;
    EffectVertexBatch& operator=(const EffectVertexBatch&) = delete;

    void SetType(unsigned type) { m_Type = type; }
    void SetCloseLoop(bool closeLoop) { m_CloseLoop = closeLoop; }
    void SetStripMode(bool stripMode) { m_StripMode = stripMode; }
    void SetU(float u) { m_U = u; }
    void SetV(float v) { m_V = v; }

    // Like SetColor with every component times scale.
    void SetColorScaled(float scale, float r, float g, float b);

    void SetColorBytes(unsigned char r, unsigned char g, unsigned char b, unsigned char a);

    // Draws the vertices without the indices.
    void DrawPrimitive();

    // Draws the triangles in the view of cam. Their light is added to the picture.
    void Flush(ICamera* cam, const TexShape& shape) const;

    // Also leaves the strip and the closed mode.
    void Reset();

    // A vertex with the current colour and texture coordinates. Returns its index. In strip mode
    // the first and third vertices are repeated before every fourth one.
    int Append(float x, float y, float z);

    void PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2);

    // The triangles i0, i1, i2 and i0, i2, i3.
    void PushQuad(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);

    // 0 to 1, without a limit: larger values wrap around. Alpha is 255.
    void SetColor(float r, float g, float b);
};
