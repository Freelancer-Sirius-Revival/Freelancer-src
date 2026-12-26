// The wireframe of an object and its parts, kept in memory with one entry per part, so that single
// parts can be hidden or coloured.
//
// Retail: freelancer.exe, Client\cmn\cached_wire.cpp (the part cache).

#pragma once

#include "Common/Fuse.h"
#include "EngBase/IEngineInstance.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <map>
#include <vector>

struct IVMeshWire;
struct IMeshRead;
struct ICamera;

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
    friend struct PartCache;

    std::vector<PartCacheVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    InstanceIndex m_InstanceID;
    unsigned m_Tag;              // packed colour of the vertices
    bool m_Hidden;
    bool m_Active;

    void BuildFromWire(const IVMeshWire* wire, const Transform* xform);
    void BuildFromMesh(IMeshRead* mesh, const Transform* xform);
    void AddVertex(const Vector& source, const Transform& xform);

public:
    PartCacheEntry();
    void Build(InstanceIndex instance, unsigned tag);
    void Activate(unsigned tag);
};

struct PartCache
{
private:
    std::vector<PartCacheEntry> m_Entries; // the root, then all its descendants
    unsigned m_TotalIndices = 0;
    unsigned m_TotalVertices = 0;
    std::vector<unsigned short> m_MergedIndices;

public:
    void Clear();

    // Replaces the content by the parts of instance. False for an invalid instance or more than
    // 16000 indices.
    bool Build(InstanceIndex instance, unsigned tag);

    void MarkHidden(InstanceIndex instance, bool recurseChildren);

    // Turns off every hidden part except the root.
    void ClearHiddenActive();

    // Shows the part in the colour tag. Returns true when at least one part was found.
    bool ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag);

    // Draws the active parts as unlit lines.
    void Draw(ICamera* camera, const Transform* xform);

private:
    PartCacheEntry* FindRecord(InstanceIndex instance);
};

// The LOD of each instance before BindRendererLods.
typedef std::map<long, int> RendererLODMap;

// Sets the LOD of an instance and its children, limited to the levels they have, and stores the
// previous ones in saved when it is given. Returns the highest level found.
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved);

// The saved LODs are limited to the levels that each instance still has.
void RestoreRendererLods(const RendererLODMap& saved);
