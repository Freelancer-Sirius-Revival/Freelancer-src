// The client's per-object part cache: merged CPU vertex (16 bytes, XYZ and a tag) and 16-bit
// index buffers built per engine instance hierarchy, for the wireframe and damage-hide
// consumers.
//
// Retail: freelancer.exe, Client\cmn\cached_wire.cpp (the part cache).

#pragma once

#include "Common/Fuse.h" // std::vector<unsigned short>, which Common.dll exports
#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "X86Math/X86Math.h"

#include <cstddef>
#include <map>
#include <vector>

struct IVMeshWire;
struct IMeshRead;
struct ICamera;

// Position and tag colour share one vertex stream.
#pragma pack(push, 1)
struct PartCacheVertex
{
    float x;
    float y;
    float z;
    unsigned Tag;
};
#pragma pack(pop)

struct PartCacheEntry
{
private:
    // The cache builds, searches, hides and draws its entries.
    friend struct PartCache;

    std::vector<PartCacheVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    InstanceIndex m_InstanceID;  // borrowed from the target hierarchy
    unsigned m_Tag;              // packed colour copied to each vertex
    bool m_Hidden;
    bool m_Active;

    void BuildFromWire(IVMeshWire* wire, Transform const* xform);
    void BuildFromMeshEdges(IMeshRead* mesh, Transform const* xform);
    // The edge indices of mesh; with a non-zero indexCount they and their vertices are stored.
    unsigned BuildFromMesh(IMeshRead* mesh, Transform const* xform, unsigned indexCount);
    void AddVertex(Vector const& source, Transform const& xform);

public:
    PartCacheEntry();
    void Build(InstanceIndex instance, unsigned tag);
    // Retag the vertices only when the colour changes.
    void Activate(unsigned tag);
};

static_assert(sizeof(PartCacheVertex) == 0x10, "FPartCacheVertex 0x10");

// The cache of one object's part hierarchy, held by the HUD's target view.
struct PartCache
{
private:
    std::vector<PartCacheEntry> m_Entries; // root followed by its descendants in engine order
    unsigned m_TotalIndices = 0;
    unsigned m_TotalVertices = 0;
    std::vector<unsigned short> m_MergedIndices;

public:
    // Drop all entries and the merged indices.
    void Clear();

    // Rebuild whole hierarchy cache for Instance with Tag color.
    // Returns true on success (m_TotalIndices <= 16000); false on invalid instance or overflow.
    bool Build(InstanceIndex instance, unsigned tag);

    // Mark part (and optional children) hidden.
    void MarkHidden(InstanceIndex instance, bool recurseChildren);

    // Clear m_Active on non-root parts that are hidden.
    void ClearHiddenActive();

    // Activate part, optionally retag vertices; recurse children if asked.
    // Returns true if the instance or any requested descendant was found.
    bool ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag);

    // Draw the active parts as one line list (XYZ + diffuse tag), untextured and unlit.
    void Draw(ICamera* camera, Transform const* xform);

private:
    PartCacheEntry* FindRecord(InstanceIndex instance);
};

// The instance -> saved LOD map BindRendererLods fills and RestoreRendererLods replays.
typedef std::map<long, int> RendererLODMap;

// An invalid instance returns 0. Otherwise: when saved is given, record the current LOD of
// instance, clamp preferredLOD to [.., lodCount-1] and set it; then every child the same,
// except the child's clamp is lodCount (max index + 1). Returns the largest max LOD index seen
// (0 when none is positive).
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved);

// Restore saved LODs, clamped to the levels each instance still has.
void RestoreRendererLods(RendererLODMap const& saved);
