// The mesh data of a .vms file. The same data in several model files is loaded once and shared.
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
#include <string>
#include <utility>

// Helpers local to this file.
namespace
{
    void VMeshDataMapInsert(VmeshData* data);
    void VMeshDataMapErase(VmeshData* data);
} // namespace

namespace
{
    // False when the leaf is shorter than its header says.
    bool VMeshDataLeafFits(const unsigned char* bytes, unsigned long size)
    {
        if (size < sizeof(VmeshDataHeader))
            return false;
        const VmeshDataHeader* header = reinterpret_cast<const VmeshDataHeader*>(bytes);
        const unsigned long needed = (unsigned long)(header->VertexArray() - bytes) +
                                     (unsigned long)header->Vertices * FvfStride(header->Fvf);
        return size >= needed;
    }

    // Reads the size and the header of a VMeshData leaf. The result names any data with this CRC
    // when the leaf is missing or has no whole header.
    VmeshDataID ReadMeshDataID(IFileSystem* file, const char* leafPath, unsigned long crc)
    {
        VmeshDataID id = {};
        id.CRC = crc;
        FileSystemDesc desc;
        desc.Init(leafPath, "FileSystem");
        const int handle = file->OpenByDesc(&desc);
        if (handle == (int)NO_FILE_HANDLE)
            return id;
        const unsigned long leafSize = file->GetSize((unsigned long)handle, 0);
        unsigned long readCount = 0;
        if (leafSize >= sizeof(id.Header) &&
            file->Read((unsigned long)handle, &id.Header, sizeof(id.Header), &readCount, 0) != 0)
            id.LeafSize = leafSize;
        file->CloseFile((unsigned long)handle);
        return id;
    }
} // namespace

// The caller releases the data. Null when the leaf is missing, too short or in the old format.
// Retail: 0x06c2dd20
VmeshData* VMeshDataLoad(IFileSystem* file, const char* name)
{
    VmeshData* found =
        VMeshDataFind(ReadMeshDataID(file, "VMeshData", DACOM_CRC::GetCRC32(name)));
    if (found != nullptr)
    {
        found->AddRef();
        return found;
    }

    unsigned char* bytes = nullptr;
    unsigned long leafSize = 0;
    int read = 0;
    FileSystemDesc desc;
    desc.Init("VMeshData", "FileSystem");
    const int handle = file->OpenByDesc(&desc);
    if (handle != (int)NO_FILE_HANDLE)
    {
        leafSize = file->GetSize((unsigned long)handle, 0);
        unsigned char* buffer = new unsigned char[leafSize];
        unsigned long readCount = 0;
        read = file->Read((unsigned long)handle, buffer, leafSize, &readCount, 0);
        if (read != 0 && !VMeshDataLeafFits(buffer, leafSize))
            read = 0;
        if (read != 0)
            bytes = buffer;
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

    VmeshDataHeader* header = reinterpret_cast<VmeshDataHeader*>(bytes);
    if ((header->Flags & VMESH_FACEGROUP_RELATIVE_INDICES) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "mesh in old format: %s", name);
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
        delete[] bytes;
        return nullptr;
    }

    VmeshData* data = new VmeshData(name, header, leafSize);
    const unsigned int faceGroups = header->FaceGroups;
    IMaterial** materials =
        new IMaterial*[faceGroups];
    for (unsigned int index = 0; index < faceGroups; ++index)
        materials[index] = nullptr;
    data->Materials = materials;
    return data;
}

// The parts release the materials.
// Retail: 0x06c2df00
VmeshData::~VmeshData()
{
    VMeshDataMapErase(this);
    if (Group != nullptr)
        Group->Remove(this);
    std::free(Name);
    delete[] reinterpret_cast<unsigned char*>(Header);
    delete[] Materials;
}

// Takes over the leaf.
// Retail: 0x06c2df60
VmeshData::VmeshData(const char* meshName, VmeshDataHeader* header, unsigned long leafSize)
{
    Next = nullptr;
    Prev = nullptr;
    Group = nullptr;
    VertexBuffer = nullptr;
    Fvf = 0;
    BaseVertex = 0;
    IndexBuffer = nullptr;
    StartIndex = 0;
    Materials = nullptr;
    Header = header;
    LeafSize = leafSize;
    RefCount = 1;
    this->Name = _strdup(meshName);
    CRC = DACOM_CRC::GetCRC32(this->Name);
    VMeshDataMapInsert(this);
}

// Retail: 0x06c2dfe0
int VmeshData::AddRef()
{
    RefCount += 1;
    return RefCount;
}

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

struct VmeshFvfChannel
{
    unsigned int ChannelID;
    unsigned int FvfMask;
    unsigned int ElemBytes;
};

// Constants local to this file.
namespace
{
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

// The texture channels depend on the number of texture sets.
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

// 0 when the channel is missing.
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

// Retail: 0x06c2e020
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            MeshStreamView* out)
{
    const unsigned long fvf = header->Fvf;
    if (!VMeshChannelPresent(fvf, channelID))
        return false;
    const unsigned int stride = FvfStride(fvf);
    const unsigned char* vertices = header->VertexArray();
    out->Data = vertices + vertexStart * stride + VMeshChannelByteOffset(fvf, channelID);
    out->ElementSize = (unsigned long)VMeshChannelElemBytes(channelID);
    out->Stride = stride;
    out->Count = vertexCount;
    return true;
}

// Helpers local to this file.
namespace
{
    void VMeshFillVertexStream(const VmeshDataHeader* header, unsigned long vertexStart,
                               unsigned long vertexCount, unsigned int channelID,
                               RpVertexStream* out)
    {
        MeshStreamView record;
        if (!VMeshFillChannelRecord(header, vertexStart, vertexCount, channelID, &record))
            return;

        out->Base = record.Data;
        out->ByteSize = record.ElementSize;
        out->Stride = record.Stride;
        out->Count = record.Count;
    }
} // namespace

// Streams that the vertices do not have stay empty.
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
    // By the CRC of the name, in the order of loading.
    typedef std::multimap<unsigned long, VmeshData*> VmeshDataMap;
    VmeshDataMap s_VmeshDataMap;
} // namespace

// Without a leaf size, the data with this name that was loaded first.
// Retail: 0x06c2e720
VmeshData* VMeshDataFind(const VmeshDataID& id)
{
    const auto range = s_VmeshDataMap.equal_range(id.CRC);
    for (VmeshDataMap::iterator it = range.first; it != range.second; ++it)
    {
        VmeshData* data = it->second;
        if (id.LeafSize == 0 ||
            (data->LeafSize == id.LeafSize &&
             std::memcmp(data->Header, &id.Header, sizeof(id.Header)) == 0))
            return data;
    }
    return nullptr;
}

// Data in the model file itself comes first. A file without it uses data from another file.
VmeshDataID VMeshDataIDForPart(IFileSystem* file, unsigned long crc)
{
    VmeshDataID id = {};
    id.CRC = crc;

    // The library is at the root of the model file.
    FileSystemDesc desc;
    desc.Init("\\VMeshLibrary", "FileSystem");
    IFileSystem* library = nullptr;
    IFileSystem* current = file;
    current->AddRef();
    while (current != nullptr && current->CreateInstance(&desc, (void**)(&library)) < 0)
    {
        IFileSystem* parent = nullptr;
        current->GetParentFileSystem(&parent);
        current->Release();
        current = parent;
    }
    if (current == nullptr)
        return id;
    current->Release();

    WIN32_FIND_DATAA findData;
    const int find = library->FindFirst("*.*", &findData);
    if (find != (int)NO_FILE_HANDLE)
    {
        bool more = true;
        while (more && DACOM_CRC::GetCRC32(findData.cFileName) != crc)
            more = library->FindNext((unsigned long)find, &findData) != 0;
        if (more)
        {
            const std::string leafPath = std::string(findData.cFileName) + "\\VMeshData";
            id = ReadMeshDataID(library, leafPath.c_str(), crc);
        }
        library->FindClose((unsigned long)find);
    }
    library->Release();
    return id;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06c2e780
    void VMeshDataMapInsert(VmeshData* data)
    {
        s_VmeshDataMap.insert(std::make_pair(data->CRC, data));
    }

    // Retail: 0x06c2e8b0
    void VMeshDataMapErase(VmeshData* data)
    {
        const auto range = s_VmeshDataMap.equal_range(data->CRC);
        for (VmeshDataMap::iterator it = range.first; it != range.second; ++it)
        {
            if (it->second == data)
            {
                s_VmeshDataMap.erase(it);
                return;
            }
        }
    }
} // namespace
