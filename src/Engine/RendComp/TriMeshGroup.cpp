// The face groups and vertex streams of a TriMesh.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#include "TriMeshArch.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// Retail: 0x06c23dc0
void TriMeshStreamFree(RpVertexStream* stream)
{
    delete[] stream->Base;
    delete[] stream->IndexArray;
    stream->Base = nullptr;
    stream->ByteSize = 0;
    stream->Stride = 0;
    stream->IndexArray = nullptr;
    stream->Count = 0;
}

// Retail: 0x06c24c60
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest, unsigned long indexCount)
{
    dest->ByteSize = source->ByteSize;
    dest->Stride = source->Stride;
    dest->Count = source->Count;
    if (source->Base != nullptr)
    {
        unsigned char* elements = new unsigned char[source->Count * source->Stride];
        dest->Base = elements;
        std::memcpy(elements, source->Base, source->Count * source->Stride);
    }
    else
        dest->Base = nullptr;
    if (source->IndexArray != nullptr)
    {
        unsigned long* indices = new unsigned long[indexCount];
        std::memcpy(indices, source->IndexArray, indexCount * sizeof(unsigned long));
        dest->IndexArray = indices;
    }
    else
        dest->IndexArray = nullptr;
}

const VertexStreamInfo VERTEX_STREAMS[STREAM_COUNT] = {
    {MESH_CHANNEL_POSITION, "Points", "Point_indices", sizeof(Vector), 0, D3DFVF_XYZ, 0},
    {MESH_CHANNEL_NORMAL, "Vertex_normals", "Vertex_normal_indices", sizeof(Vector), 0, D3DFVF_NORMAL, 0},
    {MESH_CHANNEL_TEX0, "UV0", "UV0_indices", 2 * sizeof(float), D3DFVF_TEXCOUNT_MASK, D3DFVF_TEX1, 0},
    {MESH_CHANNEL_TEX1, "UV1", "UV1_indices", 2 * sizeof(float), D3DFVF_TEXCOUNT_MASK, D3DFVF_TEX2, D3DFVF_TEX1},
    {MESH_CHANNEL_DIFFUSE, "Color0", "Color0_indices", sizeof(D3DCOLOR), 0, D3DFVF_DIFFUSE, 0},
};

const RpVertexStream& StreamOf(const RpVertexSrcDesc& desc, VertexStreamKind kind)
{
    switch (kind)
    {
    case STREAM_NORMAL: return desc.Normal;
    case STREAM_TEX0: return desc.Tex[0];
    case STREAM_TEX1: return desc.Tex[1];
    case STREAM_DIFFUSE: return desc.Diffuse;
    default: return desc.Position;
    }
}

RpVertexStream& StreamOf(RpVertexSrcDesc& desc, VertexStreamKind kind)
{
    return const_cast<RpVertexStream&>(StreamOf(static_cast<const RpVertexSrcDesc&>(desc), kind));
}

RpVertexStream* StreamOfChannel(RpVertexSrcDesc& desc, unsigned long channel)
{
    for (int kind = 0; kind < STREAM_COUNT; ++kind)
    {
        if (VERTEX_STREAMS[kind].Channel == channel)
            return &StreamOf(desc, (VertexStreamKind)kind);
    }
    return nullptr;
}

bool FvfHasStream(unsigned long fvf, VertexStreamKind kind)
{
    const VertexStreamInfo& info = VERTEX_STREAMS[kind];
    return (fvf & (info.FvfClear | info.FvfSet)) >= info.FvfSet;
}

int ExtraStreamIndex(unsigned long channel)
{
    for (int extra = 0; extra < (int)TriMeshGroup::EXTRA_STREAM_COUNT; ++extra)
    {
        if (channel == ((unsigned long)MESH_CHANNEL_EXTRA0 << extra))
            return extra;
    }
    return -1;
}

RpVertexStream* TriMeshGroup::ChannelStream(unsigned long channel)
{
    const int extra = ExtraStreamIndex(channel);
    if (extra < 0)
        return StreamOfChannel(*Vertices, channel);
    return (ExtraStreams != nullptr) ? &ExtraStreams[extra] : nullptr;
}

// Retail: 0x06c23f90
void TriMeshDescFree(RpVertexSrcDesc* desc)
{
    for (int kind = 0; kind < STREAM_COUNT; ++kind)
        TriMeshStreamFree(&StreamOf(*desc, (VertexStreamKind)kind));
    std::memset(desc, 0, sizeof(RpVertexSrcDesc));
}

// Retail: 0x06c29190
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest)
{
    dest->Flags = source->Flags;
    dest->SrcFvf = source->SrcFvf;
    dest->SrcCount = source->SrcCount;
    for (int kind = 0; kind < STREAM_COUNT; ++kind)
        TriMeshStreamCopy(&StreamOf(*source, (VertexStreamKind)kind),
                          &StreamOf(*dest, (VertexStreamKind)kind), source->SrcCount);
}

RpVertexSrcDesc* TriMeshDescNew()
{
    return new RpVertexSrcDesc{};
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06c29250
    bool TriMeshDescHasIndexArrays(const RpVertexSrcDesc* desc, unsigned long channels)
    {
        for (int kind = 0; kind < STREAM_COUNT; ++kind)
        {
            if ((channels & VERTEX_STREAMS[kind].Channel) != 0 &&
                StreamOf(*desc, (VertexStreamKind)kind).IndexArray == nullptr)
                return false;
        }
        return true;
    }
} // namespace

// Retail: 0x06c276a0
void TriMeshGroup::Initialize()
{
    Type = D3DPT_TRIANGLELIST;
    MaterialCRC = 0;
    Material = nullptr;
    MaterialContext = nullptr;
    MinIndex = 0;
    MaxIndex = 0;
    Indices = nullptr;
    IndexCount = 0;
    EdgeIndices = nullptr;
    EdgeAngles = nullptr;
    EdgeCount = 0;
    Bucket = TRI_BUCKET_UNBOUND;
    Vertices = nullptr;
    SharedVertices = nullptr;
    ExtraIndexCounts = nullptr;
    ExtraStreams = nullptr;
}

TriMeshGroup* TriMeshGroupNew()
{
    TriMeshGroup* group = new TriMeshGroup;
    group->Initialize();
    return group;
}

// Retail: 0x06c29000
void TriMeshGroup::AllocateExtraStreams()
{
    if (ExtraStreams != nullptr)
        return;
    ExtraIndexCounts = new unsigned long[EXTRA_STREAM_COUNT]{};
    ExtraStreams = new RpVertexStream[EXTRA_STREAM_COUNT]{};
}

// Retail: 0x06c29040
void TriMeshGroup::FreeExtraStreams()
{
    if (ExtraStreams == nullptr)
        return;
    delete[] ExtraIndexCounts;
    ExtraIndexCounts = nullptr;
    for (unsigned long index = 0; index < EXTRA_STREAM_COUNT; ++index)
        TriMeshStreamFree(&ExtraStreams[index]);
    delete[] ExtraStreams;
    ExtraStreams = nullptr;
}

// angles can be null; there is one angle for two indices.
// Retail: 0x06c27910
void TriMeshGroup::SetEdges(unsigned long count, const unsigned short* indices, const float* angles)
{
    delete[] EdgeIndices;
    EdgeIndices = nullptr;
    delete[] EdgeAngles;
    EdgeAngles = nullptr;
    EdgeCount = 0;
    if (count == 0)
        return;
    EdgeIndices = new unsigned short[count];
    std::memcpy(EdgeIndices, indices, count * sizeof(unsigned short));
    if (angles != nullptr)
    {
        const unsigned long angleCount = count >> 1;
        EdgeAngles = new float[angleCount];
        std::memcpy(EdgeAngles, angles, angleCount * sizeof(float));
    }
    EdgeCount = count;
}

// Retail: 0x06c278b0
void TriMeshGroup::SetIndices(unsigned long count, const unsigned short* source)
{
    delete[] Indices;
    Indices = nullptr;
    if (count != 0)
    {
        Indices = new unsigned short[count];
        std::memcpy(Indices, source, count * sizeof(unsigned short));
    }
    MinIndex = 0;
    MaxIndex = 0;
    IndexCount = count;
}

// Gives the indices of the file again.
// Retail: 0x06c27a20
void TriMeshGroup::Unrebase()
{
    if (MinIndex == 0)
        return;
    for (unsigned long index = 0; index < IndexCount; ++index)
        Indices[index] = (unsigned short)(
            Indices[index] + (unsigned short)MinIndex);
    MinIndex = 0;
}

// Makes the smallest index 0, because Direct3D wants to know the used range of vertices.
// Retail: 0x06c279a0
void TriMeshGroup::Rebase()
{
    Unrebase();
    unsigned short* indices = this->Indices;
    const unsigned long count = IndexCount;
    // A damaged model can have no indices.
    if (count == 0)
    {
        MinIndex = 0;
        MaxIndex = 0;
        return;
    }
    const unsigned short first = indices[0];
    const unsigned short last = indices[count - 1];
    MinIndex = (first < last) ? first : last;
    MaxIndex = (first >= last) ? first : last;
    for (unsigned long index = 0; index < count; ++index)
    {
        const unsigned long value = indices[index];
        if (value < MinIndex)
            MinIndex = value;
        else if (value > MaxIndex)
            MaxIndex = value;
    }
    for (unsigned long index = 0; index < count; ++index)
        indices[index] = (unsigned short)(indices[index] - (unsigned short)MinIndex);
}

// Shared vertices belong to the archetype.
// Retail: 0x06c27720
void TriMeshGroup::ReleaseResources()
{
    SetEdges(0, nullptr, nullptr);
    if (Vertices != SharedVertices)
    {
        TriMeshDescFree(Vertices);
        delete Vertices;
    }
    Vertices = nullptr;
    SharedVertices = nullptr;
    FreeExtraStreams();
    delete[] Indices;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
}

// Retail: 0x06c27780
void TriMeshGroup::CopyFrom(const TriMeshGroup* source)
{
    SetIndices(source->IndexCount, source->Indices);
    SetEdges(source->EdgeCount, source->EdgeIndices, source->EdgeAngles);
    Type = source->Type;
    MinIndex = source->MinIndex;
    MaxIndex = source->MaxIndex;
    MaterialCRC = source->MaterialCRC;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
    Material = source->Material;
    if (Material != nullptr)
        Material->AddRef();
    MaterialContext = source->MaterialContext;
    SharedVertices = source->SharedVertices;
    Bucket = source->Bucket;
    if (source->Vertices != source->SharedVertices)
    {
        Vertices = TriMeshDescNew();
        TriMeshDescCopy(source->Vertices, Vertices);
    }
    else
        Vertices = source->Vertices;
    if (source->ExtraStreams != nullptr)
    {
        if (ExtraStreams != nullptr)
        {
            for (int index = 0; index < (int)EXTRA_STREAM_COUNT; ++index)
                TriMeshStreamFree(&ExtraStreams[index]);
        }
        else
            AllocateExtraStreams();
        for (int index = 0; index < (int)EXTRA_STREAM_COUNT; ++index)
        {
            ExtraIndexCounts[index] = source->ExtraIndexCounts[index];
            TriMeshStreamCopy(&source->ExtraStreams[index], &ExtraStreams[index],
                              source->ExtraIndexCounts[index]);
        }
    }
    else if (ExtraStreams != nullptr)
        FreeExtraStreams();
}

// Retail: 0x06c276e0
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source)
{
    TriMeshGroup* group = TriMeshGroupNew();
    group->CopyFrom(source);
    return group;
}

// Retail: 0x06c27a50
void TriMeshGroup::CopyHeader(const TriMeshGroup* source)
{
    Type = source->Type;
    MaterialCRC = source->MaterialCRC;
    if (Material != nullptr)
    {
        Material->Release();
        Material = nullptr;
    }
    Material = source->Material;
    if (Material != nullptr)
        Material->AddRef();
    MaterialContext = source->MaterialContext;
}

// Retail: 0x06c28f50
bool TriMeshGroup::HasChannels(unsigned long channels) const
{
    if ((channels & MESH_CHANNEL_EDGE_INDICES) != 0 && EdgeIndices == nullptr)
        return false;
    if ((channels & MESH_CHANNEL_EDGE_ANGLES) != 0 && EdgeAngles == nullptr)
        return false;
    for (unsigned long extra = 0; extra < EXTRA_STREAM_COUNT; ++extra)
    {
        if ((channels & ((unsigned long)MESH_CHANNEL_EXTRA0 << extra)) != 0 &&
            (ExtraStreams == nullptr || ExtraStreams[extra].IndexArray == nullptr))
            return false;
    }
    return TriMeshDescHasIndexArrays(Vertices, channels);
}

// Leaves out triangles without area and keeps the side that they show.
// Retail: 0x06c29090
void TriMeshGroup::ConvertStripToList()
{
    if (Type != D3DPT_TRIANGLESTRIP)
        return;
    // A damaged model can have fewer than three indices.
    const unsigned long triangleSlots = (IndexCount > 2) ? IndexCount - 2 : 0;
    std::vector<unsigned short> list(triangleSlots * 3);
    const unsigned short* strip = Indices;
    unsigned long written = 0;
    for (unsigned long index = 0; index < triangleSlots; ++index)
    {
        const unsigned short a = strip[index];
        const unsigned short b = strip[index + 1];
        const unsigned short c = strip[index + 2];
        if (a == b || b == c || c == a)
            continue;
        list[written] = a;
        if ((index & 1) != 0)
        {
            list[written + 1] = c;
            list[written + 2] = b;
        }
        else
        {
            list[written + 1] = b;
            list[written + 2] = c;
        }
        written += 3;
    }
    IndexCount = written;
    delete[] Indices;
    Indices = new unsigned short[written];
    std::memcpy(Indices, list.data(), written * sizeof(unsigned short));
    Type = D3DPT_TRIANGLELIST;
}
