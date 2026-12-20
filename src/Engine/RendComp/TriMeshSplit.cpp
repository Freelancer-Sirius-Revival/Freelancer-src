// The vertex compaction of the TriMesh archetype into private or shared descriptors. Declared in
// TriMeshArch.h.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

// ---------------------------------------------------------------------------------------
// Vertex compaction (private / shared descriptors)
// ---------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    constexpr long MAP_UNUSED = -1L;
    constexpr int MAP_REFERENCED = -2;
} // namespace

// Helpers local to this file.
namespace
{
    // Every entry equal to the sentinel is renumbered 0, 1, 2, ... in order.
    // Retail: 0x06c26c40
    void TriMeshDenseMap(long* map, long count, long sentinel)
    {
        long next = 0;
        for (long index = 0; index < count; ++index)
        {
            if (map[index] == sentinel)
            {
                map[index] = next;
                next += 1;
            }
        }
    }

    // Each entry starts at -1 until a referenced vertex or stream element marks it for compaction.
    std::unique_ptr<long[]> TriMeshNewMap(unsigned long count)
    {
        std::unique_ptr<long[]> map(new long[count]);
        std::fill(map.get(), map.get() + count, MAP_UNUSED);
        return map;
    }

    // Remap vertex indices and stream elements separately. The destination packs elements without padding.
    // Retail: 0x06c26c70
    void TriMeshCompactStream(const RpVertexStream* source, long sourceVertexCount, RpVertexStream* dest,
                              unsigned long destVertexCount, unsigned long destElementCount,
                              const long* vertexMap, const long* elementMap)
    {
        dest->ByteSize = source->ByteSize;
        dest->Stride = source->ByteSize;
        unsigned long* destIndices = new unsigned long[destVertexCount];
        dest->IndexArray = destIndices;
        dest->Count = destElementCount;
        dest->Base = new unsigned char[dest->Stride * destElementCount];
        const unsigned long* sourceIndices = source->IndexArray;
        for (long vertex = 0; vertex < sourceVertexCount; ++vertex)
        {
            const long newVertex = vertexMap[vertex];
            if (newVertex >= 0)
                destIndices[newVertex] = (unsigned long)(elementMap[sourceIndices[vertex]]);
        }
        for (unsigned long element = 0; element < source->Count; ++element)
        {
            const long newElement = elementMap[element];
            if (newElement >= 0)
                std::memcpy((unsigned char*)dest->Base + dest->Stride * newElement,
                            source->Base + source->Stride * element, source->ByteSize);
        }
    }

    // 0 after compacting into dest, -1 when every vertex and element is used.
    // Retail: 0x06c26700
    int TriMeshCompactInto(TriMeshGroup** list, int groupCount, const RpVertexSrcDesc* source,
                           RpVertexSrcDesc* dest)
    {
        // A stream the descriptor does not have gets no map.
        std::unique_ptr<long[]> vertexMap = TriMeshNewMap(source->SrcCount);
        std::unique_ptr<long[]> elementMaps[STREAM_COUNT];
        unsigned long elementsUsed[STREAM_COUNT] = {};
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
        {
            if (FvfHasStream(source->SrcFvf, (VertexStreamKind)kind))
                elementMaps[kind] = TriMeshNewMap(StreamOf(*source, (VertexStreamKind)kind).Count);
        }

        unsigned long verticesUsed = 0;
        for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
        {
            TriMeshGroup* group = list[groupIndex];
            group->Unrebase();
            for (unsigned long corner = 0; corner < group->IndexCount; ++corner)
            {
                const unsigned short vertex = group->Indices[corner];
                if (vertexMap[vertex] != MAP_UNUSED)
                    continue;
                verticesUsed += 1;
                vertexMap[vertex] = MAP_REFERENCED;
                for (int kind = 0; kind < STREAM_COUNT; ++kind)
                {
                    long* map = elementMaps[kind].get();
                    if (map == nullptr)
                        continue;
                    const unsigned long element = StreamOf(*source, (VertexStreamKind)kind).IndexArray[vertex];
                    if (map[element] == MAP_UNUSED)
                    {
                        map[element] = MAP_REFERENCED;
                        elementsUsed[kind] += 1;
                    }
                }
            }
        }

        bool allUsed = (verticesUsed == source->SrcCount);
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
            allUsed = allUsed && elementsUsed[kind] == StreamOf(*source, (VertexStreamKind)kind).Count;
        if (allUsed)
        {
            for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
                list[groupIndex]->Rebase();
            return -1;
        }

        dest->Flags = source->Flags;
        dest->SrcFvf = source->SrcFvf;
        TriMeshDenseMap(vertexMap.get(), (long)source->SrcCount, MAP_REFERENCED);
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
            TriMeshDenseMap(elementMaps[kind].get(), (long)StreamOf(*source, (VertexStreamKind)kind).Count, MAP_REFERENCED);
        const long* positionMap = elementMaps[STREAM_POSITION].get();
        for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
        {
            TriMeshGroup* group = list[groupIndex];
            for (unsigned long corner = 0; corner < group->IndexCount; ++corner)
                group->Indices[corner] = (unsigned short)(vertexMap[group->Indices[corner]]);
            for (unsigned long edge = 0; edge < group->EdgeCount; ++edge)
                group->EdgeIndices[edge] = (unsigned short)(positionMap[group->EdgeIndices[edge]]);
            group->Rebase();
        }
        dest->SrcCount = verticesUsed;
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
        {
            if (elementMaps[kind] != nullptr)
                TriMeshCompactStream(&StreamOf(*source, (VertexStreamKind)kind), (long)source->SrcCount,
                                     &StreamOf(*dest, (VertexStreamKind)kind), verticesUsed, elementsUsed[kind],
                                     vertexMap.get(), elementMaps[kind].get());
        }
        return 0;
    }
} // namespace

// The shared descriptor is copied when TriMeshCompactInto returns -1 (every shared vertex is
// used and nothing was written). The original keeps the fresh, empty descriptor there.
// Retail: 0x06c27aa0
void TriMeshGroup::PrivatizeVertices()
{
    if (Vertices != SharedVertices)
        return;
    Vertices = TriMeshDescNew();
    TriMeshGroup* list[1];
    list[0] = this;
    if (TriMeshCompactInto(list, 1, SharedVertices, Vertices) == -1)
        TriMeshDescCopy(SharedVertices, Vertices);
}

// In MESH_OPEN_EDIT mode the edited group is made private (PrivatizeVertices). Returns 0.
// Retail: 0x06c26610
int CTriMeshArch::PrivatizeCursorGroup()
{
    if (m_EditMode == MESH_OPEN_EDIT)
        m_Groups[m_Cursor]->PrivatizeVertices();
    return 0;
}

// Compact the groups still using the shared descriptor. Free its streams if every group is private.
// Retail: 0x06c26630
int CTriMeshArch::ShareGroupVertices(bool all)
{
    const size_t size = (m_Groups.data() == nullptr) ? 0 : m_Groups.size();
    std::vector<TriMeshGroup*> shared(size);
    int sharedCount = 0;
    for (size_t index = 0; index < m_Groups.size(); ++index)
    {
        TriMeshGroup* group = m_Groups[index];
        if (group->Vertices == group->SharedVertices)
        {
            shared[sharedCount] = group;
            sharedCount += 1;
        }
    }
    if (sharedCount <= 0)
        TriMeshDescFree(&Vertices);
    else if ((m_Groups.data() != nullptr && (size_t)sharedCount < m_Groups.size()) || all)
    {
        RpVertexSrcDesc compacted;
        std::memset(&compacted, 0, sizeof(compacted));
        if (TriMeshCompactInto(shared.data(), sharedCount, &Vertices, &compacted) == 0)
        {
            TriMeshDescFree(&Vertices);
            Vertices = compacted;
        }
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // Copies count elements of bytes bytes from source (at sourceStride) to dest + (offset + i) *
    // destStride -- the element loops of CompactVertices.
    void TriMeshAppendElements(unsigned char* dest, unsigned long destStride, unsigned long offset,
                               const unsigned char* source, unsigned long sourceStride, unsigned long count,
                               unsigned long bytes)
    {
        for (unsigned long element = 0; element < count; ++element)
            std::memcpy(dest + (element + offset) * destStride, source + sourceStride * element, bytes);
    }

    // The index loops of CompactVertices: dest[vertexOffset + v] = source[v] + elementOffset.
    void TriMeshAppendIndices(unsigned long* dest, unsigned long vertexOffset, const unsigned long* source,
                              unsigned long vertexCount, unsigned long elementOffset)
    {
        unsigned long* out = dest + vertexOffset;
        const unsigned long* in = source;
        for (unsigned long vertex = 0; vertex < vertexCount; ++vertex)
            out[vertex] = in[vertex] + elementOffset;
    }
} // namespace

// Combine private groups only when all formats and flags agree. A lone group transfers its
// streams directly to the archetype.
// Retail: 0x06c25140
int CTriMeshArch::CompactVertices()
{
    TriMeshGroup** begin = m_Groups.data();
    const size_t count = m_Groups.size();
    TriMeshGroup* first = begin[0];
    bool same = true;
    unsigned long sumVertices = 0;
    unsigned long sumElements[STREAM_COUNT] = {};
    for (size_t index = 0; index < count; ++index)
    {
        const RpVertexSrcDesc* desc = begin[index]->Vertices;
        if (desc == &Vertices)
            return 0;
        if (first->Vertices->SrcFvf == desc->SrcFvf && first->Vertices->Flags == desc->Flags)
        {
            sumVertices += desc->SrcCount;
            for (int kind = 0; kind < STREAM_COUNT; ++kind)
            {
                if (FvfHasStream(desc->SrcFvf, (VertexStreamKind)kind))
                    sumElements[kind] += StreamOf(*desc, (VertexStreamKind)kind).Count;
            }
        }
        else
            same = false;
    }
    TriMeshDescFree(&Vertices);
    if (!same)
        return 0;
    if (begin != nullptr && count == 1)
    {
        Vertices = *begin[0]->Vertices;
        delete begin[0]->Vertices;
        begin[0]->Vertices = &Vertices;
        return 0;
    }

    // The position stream is always made; another stream when the groups have elements of it.
    const RpVertexSrcDesc* firstDesc = first->Vertices;
    Vertices.Flags = firstDesc->Flags;
    Vertices.SrcFvf = firstDesc->SrcFvf;
    Vertices.SrcCount = sumVertices;
    bool made[STREAM_COUNT] = {};
    for (int kind = 0; kind < STREAM_COUNT; ++kind)
    {
        made[kind] = (kind == STREAM_POSITION || sumElements[kind] != 0);
        if (!made[kind])
            continue;
        const RpVertexStream& model = StreamOf(*firstDesc, (VertexStreamKind)kind);
        RpVertexStream& stream = StreamOf(Vertices, (VertexStreamKind)kind);
        stream.Count = sumElements[kind];
        stream.ByteSize = model.ByteSize;
        stream.Stride = model.Stride;
        stream.IndexArray = new unsigned long[sumVertices];
        stream.Base = new unsigned char[model.Stride * sumElements[kind]];
    }

    unsigned long doneVertices = 0;
    unsigned long doneElements[STREAM_COUNT] = {};
    for (size_t index = 0; index < count; ++index)
    {
        TriMeshGroup* group = begin[index];
        group->Unrebase();
        for (unsigned long corner = 0; corner < group->IndexCount; ++corner)
            group->Indices[corner] = (unsigned short)(
                group->Indices[corner] + (unsigned short)doneVertices);
        RpVertexSrcDesc* desc = group->Vertices;
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
        {
            const RpVertexStream& source = StreamOf(*desc, (VertexStreamKind)kind);
            if (made[kind])
            {
                RpVertexStream& stream = StreamOf(Vertices, (VertexStreamKind)kind);
                TriMeshAppendIndices(const_cast<unsigned long*>(stream.IndexArray), doneVertices,
                                     source.IndexArray, desc->SrcCount, doneElements[kind]);
                TriMeshAppendElements(const_cast<unsigned char*>(stream.Base), stream.Stride, doneElements[kind],
                                      source.Base, source.Stride, source.Count, stream.ByteSize);
            }
            doneElements[kind] += source.Count;
        }
        doneVertices += desc->SrcCount;
        TriMeshDescFree(desc);
        delete desc;
        group->Vertices = &Vertices;
        group->Rebase();
    }
    return 0;
}
