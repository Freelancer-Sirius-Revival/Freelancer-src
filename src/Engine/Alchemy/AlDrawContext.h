// How the effects draw: the shared state of the draws, the batch lists, the draw context and the
// particle vertex.
//
// Not standalone: included from AlchemyInternal.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

struct ICamera;

namespace AlchemyImpl
{
    struct AlchemyVertex;

    // The vertices and indices of one draw. Begin locks the dynamic buffers, the Submit functions
    // write into them, End unlocks them and Draw draws.
    class AlDrawContext
    {
    public:
        bool Begin(unsigned long primitive, unsigned long verts, unsigned long indices);
        unsigned long End();
        Genresult Draw();
        unsigned short SubmitVertex(float x, float y, float z, unsigned long diffuse, float u, float v);
        void SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);
        void SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2);

    private:
        unsigned long m_Prim = 0;
        unsigned short m_VertCount = 0;
        unsigned short m_IndexCount = 0;
        bool m_InBegin = false;
        AlchemyVertex* m_LockedVerts = nullptr;
        unsigned short* m_LockedIndices = nullptr;
        unsigned long m_RequestedVerts = 0;
        unsigned long m_RequestedIndices = 0;
        unsigned int m_VBOffset = 0;
        unsigned int m_IBOffset = 0;
    };

    struct AlchemyVertex
    {
        float x;
        float y;
        float z;
        unsigned long Diffuse;
        float u;
        float v;
    };

    // The vertices and indices of one particle: a quad for the billboards. For the beam, a ring of
    // four vertices with a vertex in its centre, and the eight triangles to the previous ring.
    constexpr unsigned long QUAD_VERTEX_COUNT = 4;
    constexpr unsigned long QUAD_INDEX_COUNT = 6;
    constexpr unsigned long TRIANGLE_INDEX_COUNT = 3;
    constexpr unsigned long BEAM_RING_VERTEX_COUNT = 5;
    constexpr unsigned long BEAM_RING_INDEX_COUNT = 24;

    extern const unsigned int ALCHEMY_VB_FVF; // D3DFVF_XYZ|DIFFUSE|TEX1
    // FlushAppearanceBatches draws the lists in this order.
    enum AppearanceBatchList : unsigned long
    {
        BATCH_LIST_BASIC = 0,
        BATCH_LIST_RECT = 1,
        BATCH_LIST_PERP = 2,
        BATCH_LIST_BEAM = 3,
        BATCH_LIST_COUNT = 4,
        BATCH_LIST_NONE = 0xFFFFFFFF
    };

    // What CopyCounters copies out. The effects never raise the first and the third counter.
    enum DrawCounter
    {
        DRAW_COUNTER_BATCHES = 1,
        DRAW_COUNTER_BASIC = 3,
        DRAW_COUNTER_RECT = 4,
        DRAW_COUNTER_PERP = 5,
        DRAW_COUNTER_ORIENTED = 6,
        DRAW_COUNTER_BEAM = 7,
        DRAW_COUNTER_DUST = 8,
        DRAW_COUNTER_COUNT = ALCHEMY_DRAW_COUNTER_COUNT
    };

    // What all effects draw with. CAlchemy fills it in.
    struct EffectDrawState
    {
        // Borrowed from the component that Alchemy is a part of.
        IRenderPipeline* Pipeline = nullptr;
        ITextureLibrary2* TextureLibrary = nullptr;
        IRPVertexBuffer* VertexBuffer = nullptr;
        IRPIndexBuffer* IndexBuffer = nullptr;
        IRPDraw* Draw = nullptr;

        // The dynamic vertex buffer of all draws, and the size of the largest draw.
        void* VBHandle = nullptr;
        unsigned long MaxVertices = 0;
        unsigned long MaxIndices = 0;

        // The camera of the draw in progress.
        ICamera* Camera = nullptr;
        bool InDraw = false;
        // The client sets it from BATCH_PARTICLES.
        bool UseMaterialBatcher = false;
        unsigned long Counters[DRAW_COUNTER_COUNT] = {};
    };
    extern EffectDrawState g_DrawState;

    // The appearances that EndDraw draws together, one list per class. The lists hold no
    // references. BeginDraw empties them when the batcher is on.
    void ClearBatchLists();
    Genresult EnqueueAppearanceToList(AppearanceBatchList list, IDAComponent* appearance);
    void FlushAppearanceBatches();
}
