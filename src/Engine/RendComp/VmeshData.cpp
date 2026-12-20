// VMeshData, the vertex and face data of a .vms mesh: loading the "VMeshData" leaf of a file
// system, and the cache that shares one VmeshData per name CRC between users.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMeshData.cpp.

#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Render/FvfSize.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

// Helpers local to this file.
namespace
{
    bool VMeshDataMapInsert(VmeshData* data);
    void VMeshDataMapErase(VmeshData* data);
} // namespace

// ---------------------------------------------------------------------------------------
// VMeshData.
// ---------------------------------------------------------------------------------------

namespace
{
    // The leaf holds its header and the facegroups, indices and vertices the header counts.
    bool VMeshDataLeafFits(const unsigned char* bytes, unsigned long size)
    {
        if (size < sizeof(VmeshDataHeader))
            return false;
        const VmeshDataHeader* header = reinterpret_cast<const VmeshDataHeader*>(bytes);
        const unsigned long needed = (unsigned long)(header->VertexArray() - bytes) +
                                     (unsigned long)header->Vertices * FvfStride(header->Fvf);
        return size >= needed;
    }
} // namespace

// A CRC hit is AddRef'd and returned. Otherwise the "VMeshData" leaf of the given (per-.vms)
// file system is read whole; a failed open or read, or a leaf too short for what its header
// counts, is an ERROR and 0. Old-format leaves (flag bit 0 clear) are refused with a WARNING.
// Retail: 0x06c2dd20
VmeshData* VMeshDataLoad(IFileSystem* file, const char* name)
{
    NameKey key;
    key.Name = name;
    key.CRC = DACOM_CRC::GetCRC32(name);
    VmeshData* found = VMeshDataFind(&key);
    if (found != nullptr)
    {
        found->AddRef();
        return found;
    }

    unsigned long size = 0;
    unsigned char* bytes = nullptr;
    int read = 0;
    FileSystemDesc desc;
    desc.Init("VMeshData", "FileSystem");
    const int handle = file->OpenByDesc(&desc);
    if (handle != (int)NO_FILE_HANDLE)
    {
        const unsigned long leafSize = file->GetSize((unsigned long)handle, 0);
        unsigned char* buffer = new unsigned char[leafSize];
        unsigned long readCount = 0;
        read = file->Read((unsigned long)handle, buffer, leafSize, &readCount, 0);
        if (read != 0 && !VMeshDataLeafFits(buffer, leafSize))
            read = 0;
        if (read != 0)
        {
            size = leafSize;
            bytes = buffer;
        }
        else
            delete[] buffer;
        file->CloseFile((unsigned long)handle);
    }
    if (read == 0)
    {
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                "couldnt load vmesh persistant data; bad version?");
        return nullptr;
    }

    VmeshData* data = new VmeshData(name, size);
    data->Header = reinterpret_cast<VmeshDataHeader*>(bytes);
    if ((data->Header->Flags & VMESH_FACEGROUP_RELATIVE_INDICES) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "mesh in old format: %s", name);
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
        delete data;
        return nullptr;
    }

    const unsigned int faceGroups = data->Header->FaceGroups;
    IMaterial** materials =
        new IMaterial*[faceGroups];
    for (unsigned int index = 0; index < faceGroups; ++index)
        materials[index] = nullptr;
    data->Materials = materials;
    return data;
}

// Map entry, group membership, name, leaf bytes and the material array go (the materials
// themselves are released by the parts' destructors), then the negative event.
// Retail: 0x06c2df00
VmeshData::~VmeshData()
{
    VMeshDataMapErase(this);
    if (Group != nullptr)
        Group->Remove(this);
    if (Name != nullptr)
        std::free(Name);
    delete[] reinterpret_cast<unsigned char*>(Header);
    delete[] Materials;
    LogStream::LogEvent("Memory_VMeshData", -SizeKib, 0x610);
}

// SizeKib = (int)size * (double)1/1024, stored as float.
// Retail: 0x06c2df60
VmeshData::VmeshData(const char* meshName, unsigned long size)
{
    SizeKib = (float)((double)((int)size) * 0.0009765625);
    CRC = 0;
    Next = nullptr;
    Prev = nullptr;
    Group = nullptr;
    VertexBuffer = nullptr;
    Fvf = 0;
    BaseVertex = 0;
    IndexBuffer = nullptr;
    StartIndex = 0;
    Materials = nullptr;
    Header = nullptr;
    RefCount = 1;
    this->Name = _strdup(meshName);
    CRC = DACOM_CRC::GetCRC32(this->Name);
    VMeshDataMapInsert(this);
    LogStream::LogEvent("Memory_VMeshData", SizeKib, 0x610);
}

// Retail: 0x06c2dfe0
int VmeshData::AddRef()
{
    RefCount += 1;
    return RefCount;
}

// At <= 0 the object is destroyed; returns the decremented count.
// Retail: 0x06c2dff0
int VmeshData::Release()
{
    RefCount -= 1;
    const int count = RefCount;
    if (count <= 0)
    {
        delete this;
    }
    return count;
}

// Channel sizes and FVF masks.
struct VmeshFvfChannel
{
    unsigned int ChannelID;
    unsigned int FvfMask;
    unsigned int ElemBytes;
};

// Constants local to this file.
namespace
{
    // The VMesh position mask only includes the three low position bits.
    constexpr int VMESH_POSITION_MASK = 0xE;
    const VmeshFvfChannel FVF_CHANNEL_TABLE[] = {
        {MESH_CHANNEL_POSITION, VMESH_POSITION_MASK, sizeof(Vector)},
        {0x800, 0xC, 0x30},
        {MESH_CHANNEL_NORMAL, D3DFVF_NORMAL, sizeof(Vector)},
        {MESH_CHANNEL_TEX0, D3DFVF_TEX1, 2 * sizeof(float)},
        {MESH_CHANNEL_TEX1, D3DFVF_TEX2, 2 * sizeof(float)},
        {MESH_CHANNEL_DIFFUSE, D3DFVF_DIFFUSE, sizeof(D3DCOLOR)},
    };

    const unsigned int FVF_CHANNEL_COUNT =
        (unsigned int)(sizeof(FVF_CHANNEL_TABLE) / sizeof(FVF_CHANNEL_TABLE[0]));
} // namespace

// Texture channels test the number of coordinate sets. Other channels use a bit mask.
bool VMeshChannelPresent(unsigned long fvf, unsigned int channelID)
{
    bool present = false;
    for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
    {
        const VmeshFvfChannel* entry = &FVF_CHANNEL_TABLE[index];
        if (channelID != entry->ChannelID)
            continue;
        if ((entry->FvfMask & D3DFVF_TEXCOUNT_MASK) == 0)
            present = (fvf & entry->FvfMask) != 0;
        else if ((fvf & D3DFVF_TEXCOUNT_MASK) == 0)
            present = false;
        else
            present = ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) >= (channelID - MESH_CHANNEL_TEX0);
        if (present)
            return true;
    }
    return present;
}

// Absent channel -> 0; otherwise the element sizes of every present channel that precedes it
// in the table.
// Retail: 0x06c31280
int VMeshChannelByteOffset(unsigned long fvf, unsigned int channelID)
{
    int offset = 0;
    if (!VMeshChannelPresent(fvf, channelID))
        return offset;
    for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
    {
        const VmeshFvfChannel* entry = &FVF_CHANNEL_TABLE[index];
        if (channelID == entry->ChannelID)
            break;
        if (VMeshChannelPresent(fvf, entry->ChannelID))
            offset += (int)entry->ElemBytes;
    }
    return offset;
}

// Helpers local to this file.
namespace
{
    int VMeshChannelElemBytes(unsigned int channelID)
    {
        for (unsigned int index = 0; index < FVF_CHANNEL_COUNT; ++index)
        {
            if (FVF_CHANNEL_TABLE[index].ChannelID == channelID)
                return (int)(FVF_CHANNEL_TABLE[index].ElemBytes);
        }
        return 0;
    }
} // namespace

// Vertices start after the facegroups and the index array (VmeshDataHeader::VertexArray); a
// VmeshRef's range adds VertexStart * stride.
// The record's IndexArray is never written.
// Retail: 0x06c2e020
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            VmeshChannelRecord* out)
{
    const unsigned long fvf = header->Fvf;
    if (!VMeshChannelPresent(fvf, channelID))
        return false;
    const unsigned int stride = FvfStride(fvf);
    const unsigned char* vertices = header->VertexArray();
    out->Pointer = (unsigned char*)(vertices + vertexStart * stride +
                                              VMeshChannelByteOffset(fvf, channelID));
    out->ElemBytes = VMeshChannelElemBytes(channelID);
    out->Stride = (int)stride;
    out->VertexCount = (int)vertexCount;
    return true;
}

// Helpers local to this file.
namespace
{
    void VMeshFillVertexStream(const VmeshDataHeader* header, unsigned long vertexStart,
                               unsigned long vertexCount, unsigned int channelID,
                               RpVertexStream* out)
    {
        VmeshChannelRecord record;
        if (!VMeshFillChannelRecord(header, vertexStart, vertexCount, channelID, &record))
            return;

        out->Base = static_cast<const unsigned char*>(record.Pointer);
        out->ByteSize = record.ElemBytes;
        out->Stride = record.Stride;
        out->Count = record.VertexCount;
    }
} // namespace

// A zeroed descriptor with the position, normal, two texcoord and diffuse streams that are
// present, the interleaved flag, the FVF and the vertex count.
// Retail: 0x06c2e510
void VMeshBuildVertexDesc(const VmeshDataHeader* header, unsigned long vertexStart,
                          unsigned long vertexCount, RpVertexSrcDesc* out)
{
    *out = RpVertexSrcDesc{};
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_POSITION, &out->Position);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_NORMAL, &out->Normal);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_TEX0, &out->Tex[0]);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_TEX1, &out->Tex[1]);
    VMeshFillVertexStream(header, vertexStart, vertexCount, MESH_CHANNEL_DIFFUSE, &out->Diffuse);
    out->Flags = RP_VERTEX_SRC_INTERLEAVED;
    out->SrcFvf = header->Fvf;
    out->SrcCount = vertexCount;
}

// Variables local to this file.
namespace
{
    // Mesh data indexed by CRC.
    std::map<unsigned long, VmeshData*> s_VmeshDataMap;
} // namespace

// Look up by CRC alone. The returned mesh is borrowed.
// Retail: 0x06c2e720
VmeshData* VMeshDataFind(const NameKey* key)
{
    std::map<unsigned long, VmeshData*>::iterator it = s_VmeshDataMap.find(key->CRC);
    if (it == s_VmeshDataMap.end())
        return nullptr;
    return it->second;
}

// Helpers local to this file.
namespace
{
    // Map[data->CRC] = data (an existing node keeps its key and gets the new value).
    // Retail: 0x06c2e780
    bool VMeshDataMapInsert(VmeshData* data)
    {
        if (data == nullptr)
            return false;
        s_VmeshDataMap[data->CRC] = data;
        return true;
    }

    // Erase every node keyed by data->CRC.
    // Retail: 0x06c2e8b0
    void VMeshDataMapErase(VmeshData* data)
    {
        if (data == nullptr)
            return;
        s_VmeshDataMap.erase(data->CRC);
    }
} // namespace
