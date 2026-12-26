// Vertices with 16 bit indices that beam, particle and tunnel effects fill and draw.

#pragma once

#include <stddef.h>
#include <vector>

struct ICamera;

// The format D3DFVF_XYZ
// D3DFVF_DIFFUSE
// D3DFVF_TEX1.
struct EffectVertex
{
    float x;
    float y;
    float z;
    unsigned char b;      // b, g, r, a: the byte order of a D3DCOLOR
    unsigned char g;
    unsigned char r;
    unsigned char a;
    float u;
    float v;
};

static_assert(sizeof(EffectVertex) == 0x18, "Effect vertex stride 0x18");

struct EffectVertexBatch
{
private:
    unsigned m_Type;                // D3DPRIMITIVETYPE
    std::vector<EffectVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    bool m_CloseLoop;              // DrawPrimitive ends at the first vertex again
    bool m_StripMode;
    unsigned m_StripCounter;
    unsigned char m_ColorR;
    unsigned char m_ColorG;
    unsigned char m_ColorB;
    unsigned char m_ColorA;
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

    // Draws g_EffectVertexBatch with the texture of the beams, in the view of cam.
    static void Flush(ICamera* cam);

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

// The beams and particles of one frame.
extern EffectVertexBatch g_EffectVertexBatch;
