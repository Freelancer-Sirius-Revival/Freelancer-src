// The vertex batch for the billboards of an asteroid field (AsteroidBillboardBlock).
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

#include "Render/IRenderPipeline.h"

struct IVertexBufferManager;

// A position in the locked vertices.
struct BillboardVertexCursor
{
    explicit BillboardVertexCursor(int stride);

    // To the next vertex.
    void Advance();

    unsigned char* Ptr;
    int Stride;
};

// Collects vertices in a locked vertex buffer and draws them with one call.
class AsteroidBillboardBatch
{
public:
    explicit AsteroidBillboardBatch(unsigned fvf);
    ~AsteroidBillboardBatch();

    // Holds a reference to both. Null is allowed.
    void SetInterfaces(IRenderPipeline* pipeline, IVertexBufferManager* vbMgr);
    // An empty batch of triangles, locked for vertexTotal vertices. False when there is nothing to
    // draw or the lock fails.
    bool Begin(int vertexTotal);
    // Draws the vertices written so far.
    void Flush();
    // An empty batch, white.
    void Reset();
    // fvf gives the place of the colour and the texture coordinates in a vertex.
    void BindCursors(unsigned char* base, unsigned fvf);
    // With the current colour and texture coordinates.
    void Vertex(float x, float y, float z);

    unsigned Prim;                  // D3DPRIMITIVETYPE
    int Count;                      // vertices written
    unsigned Fvf;
    IRenderPipeline* Pipeline;      // holds a reference
    IVertexBufferManager* VBMgr;    // holds a reference
    VertexMemoryLock Lock;
    float u;
    float v;
    unsigned Color;                 // D3DCOLOR
    BillboardVertexCursor PosCursor;
    BillboardVertexCursor ColorCursor;
    BillboardVertexCursor UVCursor;

private:
    AsteroidBillboardBatch(const AsteroidBillboardBatch&) = delete;
    AsteroidBillboardBatch& operator=(const AsteroidBillboardBatch&) = delete;
};

extern AsteroidBillboardBatch g_AsteroidBillboardBatch;

// table: pairs of a state and a value up to a state of 0.
void BillboardApplyRenderStates(IRenderPipeline* pipeline, const unsigned* table);
