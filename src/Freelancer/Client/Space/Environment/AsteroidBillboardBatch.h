// The vertex batch for the billboards of an asteroid field (CliAsteroid::m_Billboard).
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

// loop-closing and quad-splitting modes (Flags bits 0..2).

#include "CliAsteroid.h"
#include "Render/IRenderPipeline.h"

struct CSpaceCamera;
struct IVertexBufferManager;

namespace Exclusion
{
    class CAsteroidExclusionZoneMgr;
}

// A position in the locked vertices.
struct BillboardVertexCursor
{
    explicit BillboardVertexCursor(int stride);

    // To the next vertex. The argument is not used.
    void Advance(int param1);

    unsigned char* Ptr;
    int Stride;
};

// Turn up, the up axis the billboards of one block keep from frame to frame, square to the view
// axis of the camera and return their right axis. A camera that looks along up sets both to its
// own axes.
Vector UpdateBillboardAxes(Vector& up, Matrix const& cameraOrientation);

// AsteroidBillboardBatch::Saved.
struct BillboardSavedVertex
{
    Vector Pos;
    unsigned Color;
    float u;
    float v;
};

// AsteroidBillboardBatch::Flags.
enum BillboardBatchFlag
{
    BILLBOARD_FLAG_SAVE_FIRST = 0x1, // the next vertex goes to Saved[0]
    BILLBOARD_FLAG_CLOSE_LOOP = 0x2, // the draw ends with Saved[0]
    BILLBOARD_FLAG_QUADS = 0x4      // every four vertices are written as two triangles
};

// Collects vertices in a locked vertex buffer and draws them with one call.
class AsteroidBillboardBatch
{
public:
    explicit AsteroidBillboardBatch(unsigned fvf);
    ~AsteroidBillboardBatch();

    // Holds a reference to both. Null is allowed.
    void SetInterfaces(IRenderPipeline* pipeline, IVertexBufferManager* vbMgr);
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
    BillboardSavedVertex Saved[2];
    unsigned char Flags;            // BillboardBatchFlag
    unsigned QuadCounter;
    float u;
    float v;
    unsigned Color;                 // D3DCOLOR
    BillboardVertexCursor PosCursor;
    BillboardVertexCursor ColorCursor;
    BillboardVertexCursor UVCursor;

private:
    AsteroidBillboardBatch(AsteroidBillboardBatch const&) = delete;
    AsteroidBillboardBatch& operator=(AsteroidBillboardBatch const&) = delete;
};

extern AsteroidBillboardBatch g_AsteroidBillboardBatch;

// table: pairs of a state and a value up to a state of 0.
void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table);
