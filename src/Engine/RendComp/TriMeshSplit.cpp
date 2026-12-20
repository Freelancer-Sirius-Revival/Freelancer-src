// The vertex compaction of the TriMesh archetype into private or shared descriptors. Declared in
// TriMeshArch.h.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <cstring>

// ---------------------------------------------------------------------------------------
// Vertex compaction (private / shared descriptors)
// ---------------------------------------------------------------------------------------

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
    long* TriMeshNewMap(unsigned long count)
    {
        long* map = (long*)new unsigned char[count * 4];
        std::memset(map, 0xFF, count * 4);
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
        dest->IndexArray = (unsigned long*)new unsigned char[destVertexCount * 4];
        dest->Count = destElementCount;
        dest->Base = new unsigned char[dest->Stride * destElementCount];
        const unsigned long* sourceIndices = source->IndexArray;
        unsigned long* destIndices = (unsigned long*)dest->IndexArray;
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
        long* vertexMap = TriMeshNewMap(source->SrcCount);
        long* positionMap = nullptr;
        if (((unsigned char)source->SrcFvf & D3DFVF_XYZ) != 0)
            positionMap = TriMeshNewMap(source->Position.Count);
        long* normalMap = nullptr;
        if (((unsigned char)source->SrcFvf & D3DFVF_NORMAL) != 0)
            normalMap = TriMeshNewMap(source->Normal.Count);
        long* tex0Map = nullptr;
        if ((source->SrcFvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX1)
            tex0Map = TriMeshNewMap(source->Tex[0].Count);
        long* tex1Map = nullptr;
        if ((source->SrcFvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX2)
            tex1Map = TriMeshNewMap(source->Tex[1].Count);
        long* colorMap = nullptr;
        if (((unsigned char)source->SrcFvf & D3DFVF_DIFFUSE) != 0)
            colorMap = TriMeshNewMap(source->Diffuse.Count);

        unsigned long verticesUsed = 0;
        unsigned long positionsUsed = 0;
        unsigned long normalsUsed = 0;
        unsigned long tex0Used = 0;
        unsigned long tex1Used = 0;
        unsigned long colorsUsed = 0;
        const unsigned long* positionIndices = source->Position.IndexArray;
        const unsigned long* normalIndices = source->Normal.IndexArray;
        const unsigned long* tex0Indices = source->Tex[0].IndexArray;
        const unsigned long* tex1Indices = source->Tex[1].IndexArray;
        const unsigned long* colorIndices = source->Diffuse.IndexArray;
        for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
        {
            TriMeshGroup* group = list[groupIndex];
            group->Unrebase();
            for (unsigned long corner = 0; corner < group->IndexCount; ++corner)
            {
                const unsigned short vertex = group->Indices[corner];
                if (vertexMap[vertex] != -1)
                    continue;
                verticesUsed += 1;
                vertexMap[vertex] = -2;
                if (positionMap != nullptr && positionMap[positionIndices[vertex]] == -1)
                {
                    positionMap[positionIndices[vertex]] = -2;
                    positionsUsed += 1;
                }
                if (normalMap != nullptr && normalMap[normalIndices[vertex]] == -1)
                {
                    normalMap[normalIndices[vertex]] = -2;
                    normalsUsed += 1;
                }
                if (tex0Map != nullptr && tex0Map[tex0Indices[vertex]] == -1)
                {
                    tex0Map[tex0Indices[vertex]] = -2;
                    tex0Used += 1;
                }
                if (tex1Map != nullptr && tex1Map[tex1Indices[vertex]] == -1)
                {
                    tex1Map[tex1Indices[vertex]] = -2;
                    tex1Used += 1;
                }
                if (colorMap != nullptr && colorMap[colorIndices[vertex]] == -1)
                {
                    colorMap[colorIndices[vertex]] = -2;
                    colorsUsed += 1;
                }
            }
        }

        if (verticesUsed == source->SrcCount && positionsUsed == source->Position.Count &&
            normalsUsed == source->Normal.Count && tex0Used == source->Tex[0].Count &&
            tex1Used == source->Tex[1].Count && colorsUsed == source->Diffuse.Count)
        {
            delete[] (const unsigned char*)vertexMap;
            delete[] (const unsigned char*)positionMap;
            delete[] (const unsigned char*)normalMap;
            delete[] (const unsigned char*)tex0Map;
            delete[] (const unsigned char*)tex1Map;
            delete[] (const unsigned char*)colorMap;
            for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex)
                list[groupIndex]->Rebase();
            return -1;
        }

        dest->Flags = source->Flags;
        dest->SrcFvf = source->SrcFvf;
        TriMeshDenseMap(vertexMap, (long)source->SrcCount, -2);
        TriMeshDenseMap(positionMap, (long)source->Position.Count, -2);
        TriMeshDenseMap(normalMap, (long)source->Normal.Count, -2);
        TriMeshDenseMap(tex0Map, (long)(source->Tex[0].Count), -2);
        TriMeshDenseMap(tex1Map, (long)(source->Tex[1].Count), -2);
        TriMeshDenseMap(colorMap, (long)source->Diffuse.Count, -2);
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
        const long sourceCount = (long)source->SrcCount;
        if (positionMap != nullptr)
            TriMeshCompactStream(&source->Position, sourceCount, &dest->Position, verticesUsed, positionsUsed,
                                 vertexMap, positionMap);
        if (normalMap != nullptr)
            TriMeshCompactStream(&source->Normal, sourceCount, &dest->Normal, verticesUsed, normalsUsed,
                                 vertexMap, normalMap);
        if (tex0Map != nullptr)
            TriMeshCompactStream(&source->Tex[0], sourceCount, &dest->Tex[0], verticesUsed, tex0Used,
                                 vertexMap, tex0Map);
        if (tex1Map != nullptr)
            TriMeshCompactStream(&source->Tex[1], sourceCount, &dest->Tex[1], verticesUsed, tex1Used,
                                 vertexMap, tex1Map);
        if (colorMap != nullptr)
            TriMeshCompactStream(&source->Diffuse, sourceCount, &dest->Diffuse, verticesUsed, colorsUsed,
                                 vertexMap, colorMap);
        delete[] (const unsigned char*)vertexMap;
        delete[] (const unsigned char*)positionMap;
        delete[] (const unsigned char*)normalMap;
        delete[] (const unsigned char*)tex0Map;
        delete[] (const unsigned char*)tex1Map;
        delete[] (const unsigned char*)colorMap;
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
    TriMeshGroup** shared = new TriMeshGroup*[size];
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
        if (TriMeshCompactInto(shared, sharedCount, &Vertices, &compacted) == 0)
        {
            TriMeshDescFree(&Vertices);
            Vertices = compacted;
        }
    }
    delete[] shared;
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
    unsigned long sumPositions = 0;
    unsigned long sumNormals = 0;
    unsigned long sumTex0 = 0;
    unsigned long sumTex1 = 0;
    unsigned long sumColors = 0;
    for (size_t index = 0; index < count; ++index)
    {
        const RpVertexSrcDesc* desc = begin[index]->Vertices;
        if (desc == &Vertices)
            return 0;
        if (first->Vertices->SrcFvf == desc->SrcFvf && first->Vertices->Flags == desc->Flags)
        {
            const unsigned long fvf = desc->SrcFvf;
            sumVertices += desc->SrcCount;
            if (((unsigned char)fvf & D3DFVF_XYZ) != 0)
                sumPositions += desc->Position.Count;
            if (((unsigned char)fvf & D3DFVF_NORMAL) != 0)
                sumNormals += desc->Normal.Count;
            if ((fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX1)
                sumTex0 += desc->Tex[0].Count;
            if ((fvf & D3DFVF_TEXCOUNT_MASK) >= D3DFVF_TEX2)
                sumTex1 += desc->Tex[1].Count;
            if (((unsigned char)fvf & D3DFVF_DIFFUSE) != 0)
                sumColors += desc->Diffuse.Count;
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

    const RpVertexSrcDesc* firstDesc = first->Vertices;
    Vertices.Flags = firstDesc->Flags;
    Vertices.SrcFvf = firstDesc->SrcFvf;
    Vertices.SrcCount = sumVertices;
    Vertices.Position.Count = sumPositions;
    Vertices.Position.ByteSize = firstDesc->Position.ByteSize;
    Vertices.Position.Stride = firstDesc->Position.Stride;
    Vertices.Position.IndexArray = (unsigned long*)new unsigned char[sumVertices * 4];
    Vertices.Position.Base = new unsigned char[firstDesc->Position.Stride * sumPositions];
    if (sumNormals != 0)
    {
        Vertices.Normal.Count = sumNormals;
        Vertices.Normal.ByteSize = firstDesc->Normal.ByteSize;
        Vertices.Normal.Stride = firstDesc->Normal.Stride;
        Vertices.Normal.IndexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        Vertices.Normal.Base = new unsigned char[firstDesc->Normal.Stride * sumNormals];
    }
    if (sumTex0 != 0)
    {
        Vertices.Tex[0].Count = sumTex0;
        Vertices.Tex[0].ByteSize = firstDesc->Tex[0].ByteSize;
        Vertices.Tex[0].Stride = firstDesc->Tex[0].Stride;
        Vertices.Tex[0].IndexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        Vertices.Tex[0].Base = new unsigned char[firstDesc->Tex[0].Stride * sumTex0];
    }
    if (sumTex1 != 0)
    {
        Vertices.Tex[1].Count = sumTex1;
        Vertices.Tex[1].ByteSize = firstDesc->Tex[1].ByteSize;
        Vertices.Tex[1].Stride = firstDesc->Tex[1].Stride;
        Vertices.Tex[1].IndexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        Vertices.Tex[1].Base = new unsigned char[firstDesc->Tex[1].Stride * sumTex1];
    }
    if (sumColors != 0)
    {
        Vertices.Diffuse.Count = sumColors;
        Vertices.Diffuse.ByteSize = firstDesc->Diffuse.ByteSize;
        Vertices.Diffuse.Stride = firstDesc->Diffuse.Stride;
        Vertices.Diffuse.IndexArray = (unsigned long*)new unsigned char[sumVertices * 4];
        Vertices.Diffuse.Base = new unsigned char[firstDesc->Diffuse.Stride * sumColors];
    }

    unsigned long doneVertices = 0;
    unsigned long donePositions = 0;
    unsigned long doneNormals = 0;
    unsigned long doneTex0 = 0;
    unsigned long doneTex1 = 0;
    unsigned long doneColors = 0;
    for (size_t index = 0; index < count; ++index)
    {
        TriMeshGroup* group = begin[index];
        group->Unrebase();
        for (unsigned long corner = 0; corner < group->IndexCount; ++corner)
            group->Indices[corner] = (unsigned short)(
                group->Indices[corner] + (unsigned short)doneVertices);
        RpVertexSrcDesc* desc = group->Vertices;
        unsigned long* positionOut = (unsigned long*)Vertices.Position.IndexArray;
        TriMeshAppendIndices(positionOut, doneVertices, desc->Position.IndexArray, desc->SrcCount, donePositions);
        TriMeshAppendElements((unsigned char*)Vertices.Position.Base, Vertices.Position.Stride,
                              donePositions, desc->Position.Base, desc->Position.Stride, desc->Position.Count, 0xC);
        if (sumNormals != 0)
        {
            TriMeshAppendIndices((unsigned long*)Vertices.Normal.IndexArray, doneVertices,
                                 desc->Normal.IndexArray, desc->SrcCount, doneNormals);
            TriMeshAppendElements((unsigned char*)Vertices.Normal.Base, Vertices.Normal.Stride,
                                  doneNormals, desc->Normal.Base, desc->Normal.Stride, desc->Normal.Count, 0xC);
        }
        if (sumTex0 != 0)
        {
            TriMeshAppendIndices((unsigned long*)Vertices.Tex[0].IndexArray, doneVertices,
                                 desc->Tex[0].IndexArray, desc->SrcCount, doneTex0);
            TriMeshAppendElements((unsigned char*)(Vertices.Tex[0].Base), Vertices.Tex[0].Stride,
                                  doneTex0, desc->Tex[0].Base, desc->Tex[0].Stride, desc->Tex[0].Count,
                                  Vertices.Tex[0].ByteSize);
        }
        if (sumTex1 != 0)
        {
            TriMeshAppendIndices((unsigned long*)Vertices.Tex[1].IndexArray, doneVertices,
                                 desc->Tex[1].IndexArray, desc->SrcCount, doneTex1);
            TriMeshAppendElements((unsigned char*)(Vertices.Tex[1].Base), Vertices.Tex[1].Stride,
                                  doneTex1, desc->Tex[1].Base, desc->Tex[1].Stride, desc->Tex[1].Count,
                                  Vertices.Tex[1].ByteSize);
        }
        if (sumColors != 0)
        {
            TriMeshAppendIndices((unsigned long*)Vertices.Diffuse.IndexArray, doneVertices,
                                 desc->Diffuse.IndexArray, desc->SrcCount, doneColors);
            TriMeshAppendElements((unsigned char*)Vertices.Diffuse.Base, Vertices.Diffuse.Stride,
                                  doneColors, desc->Diffuse.Base, desc->Diffuse.Stride, desc->Diffuse.Count,
                                  Vertices.Diffuse.ByteSize);
        }
        doneVertices += desc->SrcCount;
        doneNormals += desc->Normal.Count;
        doneTex0 += desc->Tex[0].Count;
        doneTex1 += desc->Tex[1].Count;
        donePositions += desc->Position.Count;
        doneColors += desc->Diffuse.Count;
        TriMeshDescFree(desc);
        delete desc;
        group->Vertices = &Vertices;
        group->Rebase();
    }
    return 0;
}
