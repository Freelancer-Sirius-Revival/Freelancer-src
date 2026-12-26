// Triangles of clouds and rock pictures, written into the shared vertex buffer and drawn with one
// call.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

#include "Render/IRenderPipeline.h"
#include "Space/Effects/EffectVertex.h"

class BillboardBatch
{
public:
    // Locks room for vertexCount vertices. False without vertices and when the lock fails.
    bool Begin(int vertexCount);
    bool IsOpen() const { return m_Next != nullptr; }
    // At most as many as Begin has made room for.
    void Add(const Vector& position, unsigned color, float u, float v);
    // The vertices written since Begin.
    void Draw();

private:
    VertexMemoryLock m_Lock = {};
    EffectVertex* m_Next = nullptr; // null while nothing is locked
};
