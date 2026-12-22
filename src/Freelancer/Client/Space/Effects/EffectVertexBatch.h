// A growable XYZ|DIFFUSE|TEX1 (FVF 0x142, stride 0x18) vertex batch with 16-bit indices, used by
// the beam, particle and tunnel effects.
//
// Distinct from ScreenQuadState (the FlashLight/HUD path) and from OpenGL.h (the fixed 0x3000
// OpenGL emulator). Do not merge. The effect batch itself is a static of Effect.cpp.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include <stddef.h>
#include <vector>

struct ICamera;

// One CPU vertex, stride 0x18, FVF XYZ|DIFFUSE|TEX1.
struct EffectVertex
{
    float x;              // +0x00
    float y;              // +0x04
    float z;              // +0x08
    unsigned char b;      // +0x0C  D3DCOLOR byte order B,G,R,A
    unsigned char g;      // +0x0D
    unsigned char r;      // +0x0E
    unsigned char a;      // +0x0F
    float u;              // +0x10
    float v;              // +0x14
};

static_assert(sizeof(EffectVertex) == 0x18, "Effect vertex stride 0x18");

// A vertex and index batch. The effects fill g_EffectVertexBatch.
struct EffectVertexBatch
{
private:
    unsigned m_Type;                // D3DPRIMITIVETYPE; D3DPT_POINTLIST at first
    std::vector<EffectVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    bool m_CloseLoop;              // DrawPrimitive repeats vertex 0 at the end
    bool m_StripMode;
    unsigned m_StripCounter;
    unsigned char m_ColorR;
    unsigned char m_ColorG;
    unsigned char m_ColorB;
    unsigned char m_ColorA;
    float m_U;
    float m_V;

public:
    // White, UV 0.
    EffectVertexBatch();
    ~EffectVertexBatch();
    EffectVertexBatch(EffectVertexBatch const&) = delete;
    EffectVertexBatch& operator=(EffectVertexBatch const&) = delete;

    void SetType(unsigned type) { m_Type = type; }
    void SetCloseLoop(bool closeLoop) { m_CloseLoop = closeLoop; }
    void SetStripMode(bool stripMode) { m_StripMode = stripMode; }
    void SetU(float u) { m_U = u; }
    void SetV(float v) { m_V = v; }

    // The colour bytes of the beam builders: low byte of the truncated Scale * component * 255.0
    // for red, green and blue (no clamp), alpha 0xff. Defined in BeamEffect.cpp.
    void SetColorScaled(float scale, float r, float g, float b);

    // The colour of the next vertices as bytes.
    void SetColorBytes(unsigned char r, unsigned char g, unsigned char b, unsigned char a);

    // Draws the vertices unindexed with the batch's primitive type; a closed batch first repeats
    // its first vertex at the end. Nothing without vertices.
    void DrawPrimitive();

    // The texture-stage and render-state tables, the code_beam texture, the camera's view as
    // the modelview, DrawIndexedPrimitiveUp of g_EffectVertexBatch, restore.
    static void Flush(ICamera* cam);

    // Remove every vertex and index and leave strip and closed mode.
    void Reset();

    // Append one vertex from current Color/UV; returns new index (count-1).
    int Append(float x, float y, float z);

    // Push one triangle (3 indices).
    void PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2);

    // Push quad as two triangles (i0,i1,i2) + (i0,i2,i3).
    void PushQuad(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);

    // Colour bytes = low byte of the truncated component * 255.0, alpha 0xff.
    void SetColor(float r, float g, float b);
};

// The Effect.cpp frame batch for beams and cross-billboards.
extern EffectVertexBatch g_EffectVertexBatch;

