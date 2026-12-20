// CMeshArchetype, the deformable mesh read from a part's UTF file, and its face groups: loading
// (face groups, geometry, bone weights, the UV deformation tables), skinning into the part's
// vertex buffer, the index buffer fill and the draw of each face group through its material.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformablePartArchetype.cpp and DeformablePart.cpp.

#include "Deformable2Internal.h"
#include "DeformMath.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Render/Slots.h"
#include "Render/FvfSize.h"
#include "Decomp/BitCast.h"
#include "Decomp/MsvcrtCompat.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

// Constants local to this file.
namespace
{
    // The magic number of the fast inverse square root: the bits of the first estimate are this
    // minus half the bits of the input.
    constexpr unsigned int INV_SQRT_MAGIC = 0x5F3759DF;
} // namespace

// Helpers local to this file.
namespace
{
    void ExpandTristrip(const unsigned short* strip, int stripCount, unsigned short* out,
                        int* outCount);

    void RebaseFaceIndices(FaceGroup* group);
    void HoldFileSystem(IFileSystem** slot, IFileSystem* fs);
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot);
    void DropFileSystem(IFileSystem** slot);
    void NegateVec3(const Vector* source, Vector* dest);
    void Transpose3X3(const Matrix* source, Matrix* dest);
} // namespace

// Types and helpers local to this file.
namespace
{
    // A mapped UTF node: an open handle, its size, a read-only file mapping and a view of it,
    // and the file system they came from, with a reference held.
    struct MappedFileNode
    {
        int Handle;         // -1 none
        unsigned long Size;
        int Mapping;        // -1 none
        void* View;
        IFileSystem* Fs;

        void Close();

        void Init(IFileSystem* fs);

        int Map(const char* nodeName, unsigned long findHandle);
    };

    // The open-and-map sequence of the loaders.
    void OpenMappedFileNode(MappedFileNode* node, const char* nodeName)
    {
        FileSystemDesc desc;
        desc.Init(nodeName, FILE_SYSTEM_NAME);
        node->Handle = node->Fs->OpenByDesc(&desc);
        if (node->Handle == -1)
            return;
        node->Size = node->Fs->GetSize((unsigned long)node->Handle, 0);
        node->Mapping = node->Fs->CreateMapping((unsigned long)node->Handle, 0, PAGE_READONLY, 0, 0, 0);
        if (node->Mapping == -1)
            return;
        node->View = (void*)((uintptr_t)((unsigned int)(
            node->Fs->MapFileView((unsigned long)node->Mapping, FILE_MAP_READ, 0, 0, 0))));
    }

} // namespace

// Return to the parent UTF node after loading a child.
const char* const PARENT_NODE = "..";

// Read groups in file order. Even a failed material lookup consumes a group slot.
// Retail: 0x065f7760
bool CMeshArchetype::LoadFaceGroups(IFileSystem* fs)
{
    if (fs->OpenNode("Face_groups") == 0)
        return false;

    int count = 0;
    FileSystemDesc countDesc;
    countDesc.Init("Count", FILE_SYSTEM_NAME);
    const int countHandle = fs->OpenByDesc(&countDesc);
    if (countHandle != -1)
    {
        int value = 0;
        unsigned long got = 0;
        if (fs->Read((unsigned long)countHandle, &value, 4, &got, 0) != 0 && got == 4)
            count = value;
        fs->CloseFile((unsigned long)countHandle);
    }
    int* block = (int*)new unsigned char[(size_t)count * sizeof(FaceGroup) + 4];
    *block = count;
    FaceGroup* groups = reinterpret_cast<FaceGroup*>((block + 1));
    int groupIndex = 0;
    while (groupIndex < count)
    {
        groups[groupIndex].Construct();
        groupIndex += 1;
    }
    m_FaceGroups = groups;

    WIN32_FIND_DATAA findData;
    const int finder = fs->FindFirst("Group*", &findData);
    if (finder != -1)
    {
        for (;;)
        {
            FaceGroup* group = &m_FaceGroups[m_FaceGroupCount];
            IFileSystem* child = nullptr;
            DropFileSystem(&child);
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, FILE_SYSTEM_NAME);
            childDesc.FindHandle = (unsigned long)finder;
            if (fs->CreateInstance(&childDesc,
                                   (void**)(&child)) < 0)
            {
                char message[0x2000];
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, FormatFdumpText(message, "couldnt open dfm face group"));
                DropFileSystem(&child);
            }
            else
            {
                MappedFileNode materialNode;
                HoldFileSystem(&materialNode.Fs, child);
                materialNode.Handle = -1;
                materialNode.Size = 0;
                materialNode.View = nullptr;
                OpenMappedFileNode(&materialNode, "Material_name");
                const char* materialName = (const char*)materialNode.View;
                if (materialName == nullptr)
                {
                    materialNode.Close();
                    DropFileSystem(&materialNode.Fs);
                    DropFileSystem(&child);
                }
                else
                {
                    group->MaterialCRC = DACOM_CRC::GetCRC32(materialName);
                    NameKey query;
                    query.Name = materialName;
                    query.CRC = DACOM_CRC::GetCRC32(materialName);
                    if (g_MaterialLibrary
                            ->FindMaterialByCRC(&query, &group->Material) < 0)
                    {
                        char message[0x2000];
                        // The message names the material and the face group's node (the mesh
                        // keeps only the CRC of its own name). The original logs "???" and an
                        // empty string.
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              __FILE__, __LINE__,
                              FormatFdumpText(message, "couldnt find material %s for %s",
                                                  materialName, findData.cFileName));
                        materialNode.Close();
                        DropFileSystem(&materialNode.Fs);
                        DropFileSystem(&child);
                    }
                    else
                    {
                        MappedFileNode indexNode;
                        HoldFileSystem(&indexNode.Fs, child);
                        indexNode.Handle = -1;
                        indexNode.Size = 0;
                        indexNode.View = nullptr;
                        OpenMappedFileNode(&indexNode, "Tristrip_indices");
                        if (indexNode.Size != 0)
                        {
                            // A strip of fewer than three indices leaves the group without
                            // indices.
                            const int stripCount = (int)(indexNode.Size >> 1);
                            if (stripCount >= 3)
                            {
                                group->Indices = (unsigned short*)new unsigned char[(size_t)(stripCount * 6 - 12)];
                                ExpandTristrip((const unsigned short*)indexNode.View,
                                               stripCount, group->Indices,
                                               (int*)(&group->IndexCount));
                            }
                        }
                        else
                        {
                            FileSystemDesc faceDesc;
                            faceDesc.Init("Face_indices", FILE_SYSTEM_NAME);
                            const int faceHandle = child->OpenByDesc(&faceDesc);
                            if (faceHandle != -1)
                            {
                                const unsigned long faceBytes =
                                    child->GetSize((unsigned long)faceHandle, 0);
                                const unsigned long faceCount = faceBytes >> 1;
                                unsigned short* buffer = (unsigned short*)new unsigned char[(size_t)faceCount * 2];
                                unsigned long got = 0;
                                if (child->Read((unsigned long)faceHandle, buffer,
                                                faceCount * 2, &got, 0) != 0)
                                {
                                    group->IndexCount = faceCount;
                                    group->Indices = buffer;
                                }
                                else
                                {
                                    delete[] (unsigned char*)buffer;
                                }
                                child->CloseFile((unsigned long)faceHandle);
                            }
                        }
                        group->Kind = D3DPT_TRIANGLELIST;
                        if (group->IndexCount != 0)
                            RebaseFaceIndices(group);
                        indexNode.Close();
                        materialNode.Close();
                        DropFileSystem(&child);
                    }
                }
            }

            m_FaceGroupCount += 1;
            if (m_FaceGroupCount >= count)
                break;
            if (fs->FindNext((unsigned long)finder, &findData) == 0)
                break;
        }
        fs->FindClose((unsigned long)finder);
    }
    fs->OpenNode(PARENT_NODE);
    return true;
}

// No tests.
// Retail: 0x065f7c70
void FaceGroup::Construct()
{
    Kind = D3DPT_TRIANGLELIST;
    MaterialCRC = 0;
    Material = nullptr;
    UVBinding = nullptr;
    IndexMin = 0;
    IndexMax = 0;
    Indices = nullptr;
    IndexCount = 0;
    UVBoneIndex = 0xFFFFFFFF;
}

// Retail: 0x065f7d10
void MappedFileNode::Close()
{
    if (Handle != -1)
    {
        if (Mapping != -1)
        {
            if (View != nullptr)
            {
                Fs->UnmapFileView((unsigned long)((uintptr_t)View));
                View = nullptr;
            }
            Fs->CloseFile((unsigned long)Mapping);
        }
        Fs->CloseFile((unsigned long)Handle);
        Handle = -1;
    }
    DropFileSystem(&Fs);
}

// Helpers local to this file.
namespace
{
    // Tristrip -> triangle list. stripCount - 2 is tested unsigned, so only 0 skips and a
    // stripCount below 2 wraps.
    // Retail: 0x065f7d70
    void ExpandTristrip(const unsigned short* strip, int stripCount, unsigned short* out,
                        int* outCount)
    {
        *outCount = 0;
        const unsigned int limit = (unsigned int)(stripCount - 2);
        if (limit == 0)
            return;
        unsigned int walk = 0;
        const unsigned short* cursor = strip + 2;
        do
        {
            const unsigned short a = cursor[-2];
            const unsigned short b = cursor[-1];
            const unsigned short c = cursor[0];
            if (a != b && b != c && c != a)
            {
                out[*outCount] = a;
                if ((walk & 1) == 0)
                {
                    out[*outCount + 1] = b;
                    out[*outCount + 2] = c;
                }
                else
                {
                    out[*outCount + 1] = c;
                    out[*outCount + 2] = b;
                }
                *outCount += 3;
            }
            walk += 1;
            cursor += 1;
        } while (walk < (unsigned int)(stripCount - 2));
    }

    // Index min/max, then rebase to the min.
    // Retail: 0x065f7e00
    void RebaseFaceIndices(FaceGroup* group)
    {
        unsigned short* indices = group->Indices;
        const unsigned long count = group->IndexCount;
        const unsigned short last = indices[count - 1];
        const unsigned short first = indices[0];
        group->IndexMin = (first < last) ? first : last;
        group->IndexMax = (first >= last) ? first : last;
        for (unsigned long index = 0; index < count; ++index)
        {
            const unsigned long value = indices[index];
            if (value < group->IndexMin)
                group->IndexMin = value;
            else if (value > group->IndexMax)
                group->IndexMax = value;
        }
        const unsigned short base = (unsigned short)group->IndexMin;
        for (unsigned long index = 0; index < count; ++index)
            indices[index] = (unsigned short)(indices[index] - base);
    }
} // namespace

// Interleave positions and normals, then split the flat bone and weight chains into
// per-vertex ranges using Point_bone_count.
// Retail: 0x065f7e80
bool CMeshArchetype::LoadGeometry(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    FileSystemDesc desc;
    desc.Init("Point_indices", FILE_SYSTEM_NAME);
    const int indexHandle = fs->OpenByDesc(&desc);
    if (indexHandle != -1)
    {
        const unsigned long indexBytes = fs->GetSize((unsigned long)indexHandle, 0);
        const unsigned long indexCount = indexBytes >> 2;
        unsigned char* indices = new unsigned char[(size_t)indexCount * 4];
        unsigned long got = 0;
        if (fs->Read((unsigned long)indexHandle, indices, indexCount * 4, &got, 0) != 0)
        {
            m_PointIndexCount = (int)indexCount;
            m_PointIndices = (unsigned long*)indices;
        }
        else
        {
            delete[] indices;
        }
        fs->CloseFile((unsigned long)indexHandle);
    }

    MappedFileNode pointNode;
    HoldFileSystem(&pointNode.Fs, fs);
    pointNode.Handle = -1;
    pointNode.Size = 0;
    pointNode.View = nullptr;
    OpenMappedFileNode(&pointNode, "Points");
    const unsigned long* pointView = (const unsigned long*)pointNode.View;

    MappedFileNode normalNode;
    HoldFileSystem(&normalNode.Fs, fs);
    normalNode.Handle = -1;
    normalNode.Size = 0;
    normalNode.View = nullptr;
    OpenMappedFileNode(&normalNode, "Vertex_normals");
    const unsigned long* normalView = (const unsigned long*)normalNode.View;

    const unsigned int vertexCount = (unsigned int)(pointNode.Size / 12);
    this->m_VertexCount = (int)vertexCount;
    unsigned long* vertices =
        (unsigned long*)new unsigned char[(size_t)vertexCount * 0x18];
    this->m_Vertices = vertices;
    for (unsigned int index = 0; index < (unsigned int)this->m_VertexCount; ++index)
    {
        unsigned long* out = vertices + index * 6;
        out[0] = pointView[index * 3 + 0];
        out[1] = pointView[index * 3 + 1];
        out[2] = pointView[index * 3 + 2];
        out[3] = normalView[index * 3 + 0];
        out[4] = normalView[index * 3 + 1];
        out[5] = normalView[index * 3 + 2];
    }
    normalNode.Close();
    DropFileSystem(&normalNode.Fs);
    pointNode.Close();
    DropFileSystem(&pointNode.Fs);

    desc.Init("UV0_indices", FILE_SYSTEM_NAME);
    const int uvIndexHandle = fs->OpenByDesc(&desc);
    if (uvIndexHandle != -1)
    {
        // Whole indices only.
        const unsigned long uvIndexBytes =
            (fs->GetSize((unsigned long)uvIndexHandle, 0) >> 2) << 2;
        unsigned char* uvIndices = new unsigned char[(size_t)uvIndexBytes];
        unsigned long got = 0;
        if (fs->Read((unsigned long)uvIndexHandle, uvIndices, uvIndexBytes, &got,
                     0) != 0)
            this->m_UVIndices = (unsigned long*)uvIndices;
        else
            delete[] uvIndices;
        fs->CloseFile((unsigned long)uvIndexHandle);
    }

    desc.Init("UV0", FILE_SYSTEM_NAME);
    const int uvHandle = fs->OpenByDesc(&desc);
    if (uvHandle != -1)
    {
        const unsigned long uvBytes = fs->GetSize((unsigned long)uvHandle, 0);
        const unsigned long uvCount = uvBytes >> 3;
        unsigned char* uvData = new unsigned char[(size_t)uvCount * 8];
        unsigned long got = 0;
        if (fs->Read((unsigned long)uvHandle, uvData, uvCount * 8, &got, 0) != 0)
        {
            this->m_UVCount = (int)uvCount;
            this->m_UVData = uvData;
        }
        else
        {
            delete[] uvData;
        }
        fs->CloseFile((unsigned long)uvHandle);
    }

    MappedFileNode countNode;
    countNode.Init(fs);
    countNode.Map("Point_bone_count", 0xFFFFFFFF);
    const unsigned long* boneCounts = (const unsigned long*)countNode.View;

    MappedFileNode idNode;
    idNode.Init(fs);
    idNode.Map("Bone_id_chain", 0xFFFFFFFF);
    const unsigned long* boneIDs = (const unsigned long*)idNode.View;

    MappedFileNode weightNode;
    weightNode.Init(fs);
    weightNode.Map("Bone_weight_chain", 0xFFFFFFFF);
    const unsigned long* weights = (const unsigned long*)weightNode.View;

    const unsigned int pairCount = (unsigned int)(idNode.Size >> 2);
    m_SkinPairs = new SkinPair[pairCount];
    for (unsigned int index = 0; index < pairCount; ++index)
    {
        m_SkinPairs[index].BoneID = (int)boneIDs[index];
        BitCopy(m_SkinPairs[index].Weight, weights[index]);
    }

    SkinPair* cursor = m_SkinPairs;
    m_SkinTable = new SkinVertex[(unsigned int)this->m_VertexCount];
    for (unsigned int index = 0; index < (unsigned int)this->m_VertexCount; ++index)
    {
        const unsigned long influence = boneCounts[index];
        m_SkinTable[index].BoneCount = (int)influence;
        m_SkinTable[index].Pairs = cursor;
        cursor += influence;
    }

    weightNode.Close();
    idNode.Close();
    countNode.Close();
    fs->OpenNode(PARENT_NODE);
    return true;
}

// Mapping is not touched (every reader tests Handle first).
// Retail: 0x065f8360
void MappedFileNode::Init(IFileSystem* fileSystem)
{
    HoldFileSystem(&this->Fs, fileSystem);
    Handle = -1;
    Size = 0;
    View = nullptr;
}

// Leave any opened handles for Close, including on mapping or view failure.
// Retail: 0x065f8390
int MappedFileNode::Map(const char* nodeName, unsigned long findHandle)
{
    FileSystemDesc desc;
    desc.Init(nodeName, FILE_SYSTEM_NAME);
    desc.FindHandle = findHandle;
    Handle = Fs->OpenByDesc(&desc);
    if (Handle == -1)
        return -8;
    Size = Fs->GetSize((unsigned long)Handle, 0);
    Mapping = Fs->CreateMapping((unsigned long)Handle, 0, PAGE_READONLY, 0, 0, 0);
    if (Mapping == -1)
        return -6;
    View = (void*)((uintptr_t)((unsigned int)(
        Fs->MapFileView((unsigned long)Mapping, FILE_MAP_READ, 0, 0, 0))));
    if (View != nullptr)
        return 0;
    return -1;
}

// Use the UV bone ID count as the row count for all nine streams.
// Retail: 0x065f8480
bool CMeshArchetype::LoadUVDeformTables(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    MappedFileNode boneIDNode;
    HoldFileSystem(&boneIDNode.Fs, fs);
    boneIDNode.Size = 0;
    boneIDNode.View = nullptr;
    OpenMappedFileNode(&boneIDNode, "UV_bone_id");

    MappedFileNode vertexCountNode;
    HoldFileSystem(&vertexCountNode.Fs, fs);
    vertexCountNode.Handle = -1;
    vertexCountNode.Size = 0;
    vertexCountNode.View = nullptr;
    OpenMappedFileNode(&vertexCountNode, "UV_vertex_count");

    MappedFileNode planeNode;
    HoldFileSystem(&planeNode.Fs, fs);
    planeNode.Handle = -1;
    planeNode.Size = 0;
    planeNode.View = nullptr;
    OpenMappedFileNode(&planeNode, "UV_plane_distance");

    MappedFileNode xToUNode;
    HoldFileSystem(&xToUNode.Fs, fs);
    xToUNode.Handle = -1;
    xToUNode.Size = 0;
    xToUNode.View = nullptr;
    OpenMappedFileNode(&xToUNode, "Bone_X_to_U_scale");

    MappedFileNode yToVNode;
    HoldFileSystem(&yToVNode.Fs, fs);
    yToVNode.Handle = -1;
    yToVNode.Size = 0;
    yToVNode.View = nullptr;
    yToVNode.Map("Bone_Y_to_V_scale", 0xFFFFFFFF);

    MappedFileNode minDuNode;
    HoldFileSystem(&minDuNode.Fs, fs);
    minDuNode.Handle = -1;
    minDuNode.Size = 0;
    minDuNode.View = nullptr;
    minDuNode.Map("Min_du", 0xFFFFFFFF);

    MappedFileNode maxDuNode;
    HoldFileSystem(&maxDuNode.Fs, fs);
    maxDuNode.Handle = -1;
    maxDuNode.Size = 0;
    maxDuNode.View = nullptr;
    maxDuNode.Map("Max_du", 0xFFFFFFFF);

    MappedFileNode minDvNode;
    HoldFileSystem(&minDvNode.Fs, fs);
    minDvNode.Handle = -1;
    minDvNode.Size = 0;
    minDvNode.View = nullptr;
    minDvNode.Map("Min_dv", 0xFFFFFFFF);

    MappedFileNode maxDvNode;
    maxDvNode.Init(fs);
    maxDvNode.Map("Max_dv", 0xFFFFFFFF);

    const unsigned long* const columns[9] = {
        (const unsigned long*)boneIDNode.View,
        (const unsigned long*)vertexCountNode.View,
        (const unsigned long*)planeNode.View,
        (const unsigned long*)xToUNode.View,
        (const unsigned long*)yToVNode.View,
        (const unsigned long*)minDuNode.View,
        (const unsigned long*)maxDuNode.View,
        (const unsigned long*)minDvNode.View,
        (const unsigned long*)maxDvNode.View,
    };
    m_UVDeformCount = (int)(boneIDNode.Size >> 2);
    if (m_UVDeformCount != 0)
    {
        m_UVDeform = new UVDeformRecord[(unsigned int)m_UVDeformCount];
        for (unsigned int index = 0; index < (unsigned int)m_UVDeformCount; ++index)
        {
            UVDeformRecord& record = m_UVDeform[index];
            record.BoneID = (int)columns[0][index];
            record.VertexCount = (int)columns[1][index];
            BitCopy(record.PlaneDistance, columns[2][index]);
            BitCopy(record.BoneXToU, columns[3][index]);
            BitCopy(record.BoneYToV, columns[4][index]);
            BitCopy(record.MinDu, columns[5][index]);
            BitCopy(record.MaxDu, columns[6][index]);
            BitCopy(record.MinDv, columns[7][index]);
            BitCopy(record.MaxDv, columns[8][index]);
        }
    }

    maxDvNode.Close();
    minDvNode.Close();
    maxDuNode.Close();
    minDuNode.Close();
    yToVNode.Close();
    xToUNode.Close();
    planeNode.Close();
    vertexCountNode.Close();
    boneIDNode.Close();
    fs->OpenNode(PARENT_NODE);
    return true;
}

// The tail of LoadTables: a counted array of vertex lists, one per bound bone.
void CMeshArchetype::BuildBoneVertexLists(FLODHolder* holder, IFileSystem* fs)
{
    const int boneCount = holder->GetBindCursor();
    const unsigned char allocatorByte = (unsigned char)((uintptr_t)fs);
    unsigned char* block = new unsigned char[(size_t)boneCount * sizeof(BoneVertexList) + sizeof(int)];
    *(int*)block = boneCount;
    BoneVertexList* lists = reinterpret_cast<BoneVertexList*>((block + sizeof(int)));
    int listIndex = 0;
    while (listIndex < boneCount)
    {
        lists[listIndex].Allocator = allocatorByte;
        lists[listIndex].Start = nullptr;
        lists[listIndex].Finish = nullptr;
        lists[listIndex].CapacityEnd = nullptr;
        listIndex += 1;
    }
    m_BoneVerts = lists;

    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        const SkinVertex* skin = &m_SkinTable[vertex];
        int index = 0;
        while (index < skin->BoneCount)
        {
            lists[skin->Pairs[index].BoneID].PushBack((unsigned short)vertex);
            index += 1;
        }
        vertex += 1;
    }
}

// Constants local to this file.
namespace
{
    const unsigned long DEFORM_VERTEX_FORMAT = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
} // namespace

// Build both directions of the skinning lookup, from bones to vertices and from vertices
// to output slots.
// Retail: 0x065f89e0
bool CMeshArchetype::LoadTables(FLODHolder* holder, IFileSystem* fs)
{
    if (!LoadFaceGroups(fs))
        return false;
    if (!LoadGeometry(fs))
        return false;
    if (!LoadUVDeformTables(fs))
        return false;
    BindUVBoneIDsToFaceGroups();
    BuildVertexRemap();
    BuildBoneVertexLists(holder, fs);

    m_VertexFlagCount = m_VertexCount;
    m_VertexDirtyFlags = new unsigned char[(size_t)m_VertexFlagCount];
    std::memset(m_VertexDirtyFlags, 0, (size_t)m_VertexFlagCount);
    m_VertexFormat = DEFORM_VERTEX_FORMAT;
    return true;
}

// Retail: 0x065f8b00
CMeshArchetype::CMeshArchetype(const char* name)
    : CDeformMesh(name)
{
    m_VertexFormat = 0;
    m_PointIndexCount = 0;
    m_PointIndices = nullptr;
    m_FaceGroupCount = 0;
    m_FaceGroups = nullptr;
    m_ExtraVertexCount = 0;
    m_VertexCount = 0;
    m_Vertices = nullptr;
    m_SkinPairs = nullptr;
    m_SkinTable = nullptr;
    m_BoneVerts = nullptr;
    m_VertexDirtyFlags = nullptr;
    m_VertexFlagCount = 0;
    m_SkinnedVertexCount = 0;
    m_SkinnedBoneCount = 0;
    m_EyeUVTransformCount = 0;
    m_UVCount = 0;
    m_UVData = nullptr;
    m_UVIndices = nullptr;
    m_UVDeformCount = 0;
    m_UVDeform = nullptr;
    m_RemapStart = nullptr;
    m_RemapFinish = nullptr;
    m_RemapCapacity = nullptr;
    m_Skinned = 0;
    m_SphereReady = 0;
    m_SphereCenter = {0.0f, 0.0f, 0.0f};
    m_SphereRadius = 0.0f;
    m_RemapAllocator = (unsigned char)((uintptr_t)name);
}

// Retail: 0x065f8b40
int CMeshArchetype::GetIndexCount()
{
    int total = 0;
    for (int index = 0; index < m_FaceGroupCount; ++index)
        total += (int)(m_FaceGroups[index].IndexCount);
    return total;
}

// Retail: 0x065f8b60
int CMeshArchetype::GetVertexCapacity()
{
    return (int)m_ExtraVertexCount + m_PointIndexCount;
}

// The stream buffers are deleted unconditionally.
// Retail: 0x065f8b90
CMeshArchetype::~CMeshArchetype()
{
    if (m_FaceGroups != nullptr)
    {
        int* header = (int*)m_FaceGroups - 1;
        int count = *header;
        int index = count - 1;
        while (index >= 0)
        {
            FaceGroup* group = &m_FaceGroups[index];
            delete[] (unsigned char*)group->Indices;
            ReleaseFaceGroupMaterialSlot(&group->Material);
            index -= 1;
        }
        delete[] (unsigned char*)header;
        m_FaceGroups = nullptr;
        m_FaceGroupCount = 0;
    }

    delete[] (unsigned char*)m_PointIndices;
    delete[] (unsigned char*)m_Vertices;
    delete[] m_SkinPairs;
    delete[] m_SkinTable;
    delete[] (unsigned char*)m_UVIndices;
    delete[] (unsigned char*)m_UVData;
    delete[] m_UVDeform;

    if (m_BoneVerts != nullptr)
    {
        int* header = (int*)m_BoneVerts - 1;
        int count = *header;
        int index = count - 1;
        while (index >= 0)
        {
            m_BoneVerts[index].Destroy();
            index -= 1;
        }
        delete[] (unsigned char*)header;
        m_BoneVerts = nullptr;
    }

    VertexRemapList* remapCursor = m_RemapStart;
    VertexRemapList* remapEnd = m_RemapFinish;
    while (remapCursor != remapEnd)
    {
        remapCursor->Destroy();
        remapCursor += 1;
    }
    delete[] m_RemapStart;
    m_RemapStart = nullptr;
    m_RemapFinish = nullptr;
    m_RemapCapacity = nullptr;

    delete[] m_VertexDirtyFlags;
    m_VertexDirtyFlags = nullptr;
    m_PointIndices = nullptr;
    m_Vertices = nullptr;
    m_SkinPairs = nullptr;
    m_SkinTable = nullptr;
    m_UVIndices = nullptr;
    m_UVData = nullptr;
    m_UVDeform = nullptr;
}

// Cache the sphere of the undeformed mesh. The final pass expands only its radius.
// Retail: 0x065f8d00
unsigned char CMeshArchetype::GetBoundSphere(float* outRadius, Vector* outCenter)
{
    if (m_SphereReady == 0)
    {
        const unsigned int count = (unsigned int)m_VertexCount;
        const float* const points = (const float*)m_Vertices;
        m_SphereCenter.z = 0.0f;
        m_SphereCenter.y = 0.0f;
        m_SphereCenter.x = 0.0f;
        m_SphereRadius = 0.0f;
        const unsigned char nonEmpty = (count != 0) ? 1 : 0;
        if (nonEmpty != 0)
        {
            unsigned int minX = 0;
            unsigned int maxX = 0;
            unsigned int minY = 0;
            unsigned int maxY = 0;
            unsigned int minZ = 0;
            unsigned int maxZ = 0;
            unsigned int index = 1;
            while (index < count)
            {
                const float* const p = points + index * 3;
                if ((double)p[0] < points[minX * 3])
                    minX = index;
                else if ((double)p[0] > points[maxX * 3])
                    maxX = index;
                if ((double)p[1] < points[minY * 3 + 1])
                    minY = index;
                else if ((double)p[1] > points[maxY * 3 + 1])
                    maxY = index;
                if ((double)p[2] < points[minZ * 3 + 2])
                    minZ = index;
                else if ((double)p[2] > points[maxZ * 3 + 2])
                    maxZ = index;
                index += 1;
            }
            const float dx = points[maxX * 3] - points[minX * 3];
            const float dy = points[maxY * 3 + 1] - points[minY * 3 + 1];
            const float dz = points[maxZ * 3 + 2] - points[minZ * 3 + 2];
            float sum[3];
            sum[0] = points[minX * 3] + points[maxX * 3];
            sum[1] = points[maxY * 3 + 1] + points[minY * 3 + 1];
            sum[2] = points[maxZ * 3 + 2] + points[minZ * 3 + 2];
            float center[3];
            ScaleVec3(center, sum, 0.5f);
            m_SphereCenter = {center[0], center[1], center[2]};
            float extent = (dx > dy) ? dx : dy;
            if (!(extent > dz))
                extent = dz;
            const double radius = (double)extent * 0.5;
            m_SphereRadius = (float)radius;
            float radiusSq = (float)(radius * radius);

            index = 0;
            while (index < count)
            {
                const float* const p = points + index * 3;
                float d[3];
                SubVec3(d, p, &m_SphereCenter.x);
                const double distSq = ((double)d[1] * d[1] + (double)d[2] * d[2]) +
                                      (double)d[0] * d[0];
                if (distSq > (double)radiusSq)
                {
                    const double dist = std::sqrt(distSq);
                    const float distF = (float)dist;
                    const double newRadius =
                        (dist + (double)m_SphereRadius) * 0.5;
                    m_SphereRadius = (float)newRadius;
                    radiusSq = (float)(newRadius * newRadius);
                    const float shift = (float)((double)distF - newRadius);
                    float toward[3];
                    ScaleVec3(toward, p, shift);
                    float kept[3];
                    ScaleVec3(kept, &m_SphereCenter.x, m_SphereRadius);
                    float blend[3];
                    WriteVec3(blend, toward[0] + kept[0], toward[1] + kept[1], toward[2] + kept[2]);
                    const double inv = 1.0 / (double)distF;
                    float newCenter[3];
                    WriteVec3(newCenter, (float)((double)blend[0] * inv),
                              (float)((double)blend[1] * inv),
                              (float)((double)blend[2] * inv));
                    m_SphereCenter = {newCenter[0], newCenter[1], newCenter[2]};
                }
                index += 1;
            }

            // The passes above step through the 24-byte position and normal records with a
            // 12-byte stride, so they read the first half of the records, normals included, as
            // points. The radius is then enlarged, center unchanged, until every position lies
            // inside, so that nothing drawn is culled by it; the original stops before this
            // step. A sphere that already holds every position is not touched.
            double farthestSq = 0.0;
            for (unsigned int record = 0; record < count; ++record)
            {
                const float* const position = points + record * 6;
                const double ex = (double)position[0] - m_SphereCenter.x;
                const double ey = (double)position[1] - m_SphereCenter.y;
                const double ez = (double)position[2] - m_SphereCenter.z;
                const double distSq = (ex * ex + ey * ey) + ez * ez;
                if (distSq > farthestSq)
                    farthestSq = distSq;
            }
            if (farthestSq > (double)m_SphereRadius * (double)m_SphereRadius)
            {
                const double farthest = std::sqrt(farthestSq);
                float needed = (float)farthest;
                if ((double)needed < farthest)
                    needed = std::nextafter(needed, FLT_MAX);
                m_SphereRadius = needed;
            }
        }
        m_SphereReady = nonEmpty;
    }
    *outCenter = m_SphereCenter;
    *outRadius = m_SphereRadius;
    return 1;
}

// Positions and normals share an index stream. Texture coordinates use their own indices.
// Retail: 0x065f90c0
void CMeshArchetype::FillStreamDesc(RpVertexSrcDesc* out)
{
    std::memset(out, 0, sizeof(RpVertexSrcDesc));
    out->SrcFvf = m_VertexFormat;
    out->Flags = RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED;
    out->SrcCount = m_PointIndexCount;
    out->Position.Base = (const unsigned char*)m_Vertices;
    out->Position.ByteSize = 0xC;
    out->Position.Stride = 0x18;
    out->Position.IndexArray = m_PointIndices;
    out->Position.Count = m_VertexCount;
    out->Normal.Base = (unsigned char*)m_Vertices + 0xC;
    out->Normal.ByteSize = 0xC;
    out->Normal.Stride = 0x18;
    out->Normal.IndexArray = m_PointIndices;
    out->Normal.Count = m_VertexCount;
    if (m_UVData == nullptr)
        return;

    out->Tex[0].Base = (const unsigned char*)m_UVData;
    out->Tex[0].ByteSize = 8;
    out->Tex[0].Stride = 8;
    out->Tex[0].IndexArray = m_UVIndices;
    out->Tex[0].Count = m_UVCount;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x065f9150
    void HoldFileSystem(IFileSystem** slot, IFileSystem* fs)
    {
        *slot = fs;
        if (fs != nullptr)
            fs->AddRef();
    }

    // Retail: 0x065f9170
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot)
    {
        if (*materialSlot == nullptr)
            return;
        IMaterial* material = *materialSlot;
        material->Release();
        *materialSlot = nullptr;
    }

    // Retail: 0x065f9170
    void DropFileSystem(IFileSystem** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Release();
            *slot = nullptr;
        }
    }
} // namespace

// Retail: 0x065f9430
void BoneVertexList::Destroy()
{
    delete[] (unsigned char*)Start;
    Start = nullptr;
    Finish = nullptr;
    CapacityEnd = nullptr;
}

// Appends one index at the vector's finish.
// Retail: 0x065f96b0
void BoneVertexList::PushBack(unsigned short vertexIndex)
{
    int used = 0;
    int cap = 0;
    if (Start != nullptr && Finish != nullptr)
        used = (int)(Finish - Start);
    if (Start != nullptr && CapacityEnd != nullptr)
        cap = (int)(CapacityEnd - Start);
    if (used >= cap)
    {
        int newCap = (cap <= 0) ? 4 : cap * 2;
        unsigned short* newBuf = (unsigned short*)new (std::nothrow) unsigned char[(size_t)newCap * sizeof(unsigned short)];
        if (newBuf == nullptr)
            return;
        if (Start != nullptr && used > 0)
            std::memcpy(newBuf, Start, (size_t)used * sizeof(unsigned short));
        if (Start != nullptr)
            delete[] (unsigned char*)Start;
        Start = newBuf;
        Finish = newBuf + used;
        CapacityEnd = newBuf + newCap;
    }
    if (Finish == nullptr)
        return;
    *Finish = vertexIndex;
    Finish += 1;
}

// Frees the index storage.
// Retail: 0x065f9ba0
void VertexRemapList::Destroy()
{
    delete[] (unsigned char*)Start;
    Start = nullptr;
    Finish = nullptr;
    CapacityEnd = nullptr;
}


// Helpers local to this file.
namespace
{
    // Out[i] = weight * matrix[i] (12 floats).
    // Retail: 0x065f6ad0
    void ScaleBoneMatrix(Transform* out, const Transform* bone, float weight)
    {
        float* const outFloats = &out->rotation.e[0][0];
        const float* const boneFloats = &bone->rotation.e[0][0];
        int index = 0;
        while (index < 12)
        {
            outFloats[index] = weight * boneFloats[index];
            index += 1;
        }
    }

    // Out[i] += weight * matrix[i], one float rounding per element.
    // Retail: 0x065f6b00
    void AccumulateBoneMatrix(Transform* out, const Transform* bone, float weight)
    {
        float* const outFloats = &out->rotation.e[0][0];
        const float* const boneFloats = &bone->rotation.e[0][0];
        int index = 0;
        while (index < 12)
        {
            outFloats[index] = (float)((double)weight * boneFloats[index] +
                                            (double)outFloats[index]);
            index += 1;
        }
    }

    // Out = M3x4 * point (translation m[9..11]).
    // Retail: 0x065f6b30
    void TransformPoint(float* out, const Transform* xform, const float* point)
    {
        // point is re-read per row (matters only if out aliases it).
        out[0] = (float)((((double)xform->rotation.e[0][2] * point[2] +
                                      (double)xform->rotation.e[0][1] * point[1]) +
                                     (double)xform->rotation.e[0][0] * point[0]) +
                                    xform->translation.x);
        out[1] = (float)((((double)xform->rotation.e[1][2] * point[2] +
                                      (double)xform->rotation.e[1][0] * point[0]) +
                                     (double)xform->rotation.e[1][1] * point[1]) +
                                    xform->translation.y);
        out[2] = (float)((((double)xform->rotation.e[2][2] * point[2] +
                                      (double)xform->rotation.e[2][0] * point[0]) +
                                     (double)xform->rotation.e[2][1] * point[1]) +
                                    xform->translation.z);
    }

    // out = M3x3 * direction; TransformPoint without the translation, same summation order.
    // Retail: 0x065f6b90
    void TransformDirection(float* out, const Transform* xform, const float* direction)
    {
        out[0] = (float)(((double)xform->rotation.e[0][2] * direction[2] +
                                     (double)xform->rotation.e[0][1] * direction[1]) +
                                    (double)xform->rotation.e[0][0] * direction[0]);
        out[1] = (float)(((double)xform->rotation.e[1][2] * direction[2] +
                                     (double)xform->rotation.e[1][0] * direction[0]) +
                                    (double)xform->rotation.e[1][1] * direction[1]);
        out[2] = (float)(((double)xform->rotation.e[2][2] * direction[2] +
                                     (double)xform->rotation.e[2][0] * direction[0]) +
                                    (double)xform->rotation.e[2][1] * direction[1]);
    }

    // Reuse a valid VB or recreate it at the descriptor capacity.
    unsigned char EnsurePartVertexBuffer(DeformVBDesc* vb, IRPVertexBuffer* vertexBuffer,
                                         unsigned long fvf, int /*Count*/)
    {
        vb->Listing.Fvf = fvf;
        vb->Listing.BaseVertex = 0;
        if (vertexBuffer->IsVBValid(vb->Listing.VertexBuffer) != 0)
            return 1;
        vertexBuffer->DestroyVB(&vb->Listing.VertexBuffer);
        return vertexBuffer->CreateVB((unsigned int)vb->Listing.Fvf,
                                      (unsigned int)vb->Capacity,
                                      (unsigned int**)(&vb->Listing.VertexBuffer),
                                      0) >= 0
                   ? 1
                   : 0;
    }
} // namespace

// Changed bones mark their vertices in m_VertexDirtyFlags. Blend each marked vertex once, then copy its
// position and normal to every remapped destination.
// Retail: 0x065f6bf0
unsigned char CMeshArchetype::Skin(FLODHolder* holder, DeformVBDesc* vb, unsigned char force)
{
    const Transform* const root =
        &holder->GetBoneSlots()[0].LocalTransform;
    Vector rootPos;
    MathTransformVec3(&rootPos, &root->rotation, &root->translation);
    Transform inverseRoot;
    NegateVec3(&rootPos, &inverseRoot.translation);
    Transpose3X3(&root->rotation, &inverseRoot.rotation);

    m_SkinnedVertexCount = 0;
    m_SkinnedBoneCount = 0;
    int boneIndex = 0;
    while (boneIndex < holder->GetBindCursor())
    {
        CBoneRuntime* const bone = &holder->GetBoneSlots()[boneIndex];
        const BoneVertexList* const list = &m_BoneVerts[boneIndex];
        const unsigned char boneFlags = bone->Flags;
        if ((boneFlags & BONE_FLAG_POSE_CHANGED) != 0 || force != 0)
        {
            bone->Flags = (unsigned char)(boneFlags & (unsigned char)~BONE_FLAG_POSE_CHANGED);
            if (list->Start != nullptr && (list->Finish - list->Start) != 0)
            {
                m_SkinnedBoneCount += 1;
                if (m_Skinned == 0)
                {
                    bone->ResetWorldMatrix();
                }
                else
                {
                    bone->ComposeWorldMatrix(&inverseRoot);
                    unsigned char* const dirty = m_VertexDirtyFlags;
                    const unsigned short* cursor = list->Start;
                    while (list->Finish != cursor)
                    {
                        dirty[*cursor] = 1;
                        cursor += 1;
                    }
                }
            }
        }
        boneIndex += 1;
    }

    // m_VertexFormat is D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1: 32 bytes per vertex.
    const int stride = (int)FvfStride(m_VertexFormat);
    const VertexRemapList* const remap = m_RemapStart;
    unsigned char* locked = nullptr;
    const int capacity = GetVertexCapacity();
    IRPVertexBuffer* const vertexBuffer = g_VertexBuffer;
    if (EnsurePartVertexBuffer(vb, vertexBuffer, m_VertexFormat, capacity) == 0)
        return 0;
    vb->Listing.BaseVertex = 0;
    if (vertexBuffer->LockVB(vb->Listing.VertexBuffer,
                             (unsigned int*)(&vb->Listing.BaseVertex),
                             (void**)(&locked),
                             (unsigned int)capacity) < 0)
        return 0;

    if (force != 0)
    {
        RpVertexSrcDesc streamDesc;
        FillStreamDesc(&streamDesc);
        if (g_VertexBuffer->CopyVertices(
                vb->Listing.VertexBuffer, (unsigned int*)&vb->Listing.BaseVertex, &streamDesc, 0,
                (unsigned int)m_PointIndexCount) < 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                  "failed to copy deformable verts during update_verts");
            g_VertexBuffer->UnlockVB(vb->Listing.VertexBuffer);
            return 0;
        }
    }

    unsigned char* const dirty = m_VertexDirtyFlags;
    const unsigned char* const positions = (const unsigned char*)m_Vertices;
    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        if (dirty[vertex] != 0)
        {
            dirty[vertex] = 0;
            m_SkinnedVertexCount += 1;
            const SkinVertex* const skinVertex = &m_SkinTable[vertex];
            const SkinPair* const pairs = skinVertex->Pairs;
            const float* const source =
                (const float*)(positions + (size_t)vertex * 0x18);
            const Transform* const first = &holder->GetBoneSlots()[pairs[0].BoneID].WorldMatrix;
            float out[6];
            const int count = skinVertex->BoneCount;
            if (count == 1)
            {
                TransformPoint(out, first, source);
                TransformDirection(out + 3, first, source + 3);
            }
            else
            {
                Transform blend;
                ScaleBoneMatrix(&blend, first, pairs[0].Weight);
                if (count == 4)
                    AccumulateBoneMatrix(&blend, &holder->GetBoneSlots()[pairs[3].BoneID].WorldMatrix,
                                         pairs[3].Weight);
                if (count == 4 || count == 3)
                    AccumulateBoneMatrix(&blend, &holder->GetBoneSlots()[pairs[2].BoneID].WorldMatrix,
                                         pairs[2].Weight);
                if (count == 4 || count == 3 || count == 2)
                    AccumulateBoneMatrix(&blend, &holder->GetBoneSlots()[pairs[1].BoneID].WorldMatrix,
                                         pairs[1].Weight);
                TransformPoint(out, &blend, source);
                TransformDirection(out + 3, &blend, source + 3);
                const float lenSq = (float)(
                    ((double)out[4] * out[4] + (double)out[5] * out[5]) +
                    (double)out[3] * out[3]);
                const int bits = (int)(INV_SQRT_MAGIC - (unsigned int)(BitCast<int>(lenSq) >> 1));
                const float estimate = BitCast<float>(bits);
                const double y0 = (double)estimate;
                const double invLen =
                    (1.5 - y0 * y0 * (double)lenSq * 0.5) * y0;
                out[3] = (float)((double)out[3] * invLen);
                out[4] = (float)((double)out[4] * invLen);
                out[5] = (float)((double)out[5] * invLen);
            }
            const unsigned int* cursor = remap[vertex].Start;
            const unsigned int* const end = remap[vertex].Finish;
            while (cursor != end)
            {
                std::memcpy(locked + (size_t)(*cursor) * (size_t)stride,
                            out, 6 * sizeof(float));
                cursor += 1;
            }
        }
        vertex += 1;
    }
    g_VertexBuffer->UnlockVB(vb->Listing.VertexBuffer);
    return 1;
}

// Helpers local to this file.
namespace
{
    // dest = -source.
    // Retail: 0x065f70b0
    void NegateVec3(const Vector* source, Vector* dest)
    {
        dest->x = -source->x;
        dest->y = -source->y;
        dest->z = -source->z;
    }

    // 3x3 transpose. Every element is loaded before the first store, so an in-place transpose
    // works.
    // Retail: 0x065f70d0
    void Transpose3X3(const Matrix* source, Matrix* dest)
    {
        Matrix copy = *source;
        dest->e[0][0] = copy.e[0][0];
        dest->e[0][1] = copy.e[1][0];
        dest->e[0][2] = copy.e[2][0];
        dest->e[1][0] = copy.e[0][1];
        dest->e[1][1] = copy.e[1][1];
        dest->e[1][2] = copy.e[2][1];
        dest->e[2][0] = copy.e[0][2];
        dest->e[2][1] = copy.e[1][2];
        dest->e[2][2] = copy.e[2][2];
    }
} // namespace

// Undo each group's local index rebasing while appending it to the shared index buffer.
// Retail: 0x065f7240
unsigned char CMeshArchetype::FillIndexBuffer(DeformIBDesc* ib)
{
    const int indexCount = GetIndexCount();
    IRPIndexBuffer* const indexBuffer = g_IndexBuffer;
    unsigned short* locked = nullptr;
    if (indexBuffer->IsIBValid(ib->Scratch.IndexBuffer) == 0)
    {
        indexBuffer->DestroyIB(&ib->Scratch.IndexBuffer);
        if (indexBuffer->CreateIB((unsigned int)ib->Capacity,
                                  (unsigned int**)(&ib->Scratch.IndexBuffer),
                                  0) < 0)
            return 0;
    }
    ib->Scratch.Bias = 0;
    if (indexBuffer->LockIB(ib->Scratch.IndexBuffer,
                            (unsigned int*)(&ib->Scratch.Bias),
                            (void**)(&locked),
                            (unsigned int)indexCount) < 0)
        return 0;
    int groupIndex = 0;
    while (groupIndex < m_FaceGroupCount)
    {
        const FaceGroup* const group = &m_FaceGroups[groupIndex];
        unsigned long index = 0;
        while (index < group->IndexCount)
        {
            *locked = (unsigned short)(group->Indices[index] +
                                                  (unsigned short)group->IndexMin);
            locked += 1;
            index += 1;
        }
        groupIndex += 1;
    }
    g_IndexBuffer->UnlockIB(ib->Scratch.IndexBuffer);
    return 1;
}

// startIndex is the accumulated index buffer start. No tests of the context or the material.
// Retail: 0x065f7340
int FaceGroup::Draw(MaterialSubmitContext* context, int startIndex)
{
    if (IndexCount == 0)
        return 0;
    const int numVerts =
        (int)IndexMax - (int)IndexMin + 1;
    context->MaterialContext = UVBinding;
    IMaterial* groupMaterial = this->Material;
    groupMaterial->Bind(context);
    groupMaterial->Submit(context, Kind, IndexMin, (unsigned long)numVerts,
                     (unsigned long)startIndex, IndexCount, MATERIAL_SUBMIT_USE_BUFFERS);
    groupMaterial->Teardown(context);
    return numVerts;
}

// Pass the UV binding to the material only for the duration of the draw. All groups share
// the eye transform counter.
// Retail: 0x065f73a0
unsigned char CMeshArchetype::Draw(ICamera* camera, DeformPart* part)
{
    CBoneRuntime* const boneSlots = part->LOD->GetBoneSlots();
    const Transform* const root =
        &boneSlots[0].LocalTransform;
    const Transform* const view = camera->GetViewTransform();
    int viewSpaceLights = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        Transform composed;
        AcquireMathEngine()->MulTransform(composed,
                                          *view,
                                          *root);
        Transform modelview = composed;
        g_Pipeline->SetModelview(&modelview);
    }
    else
    {
        Transform identity;
        TransformSetIdentity(identity);
        g_Pipeline->SetWorld(&identity);
    }

    MaterialSubmitContext context;
    context.Inst = boneSlots[0].Instance;
    context.World = root;
    context.View = view;
    context.SourceVertices = nullptr;
    context.Indices = nullptr;
    context.VertexListing = &part->VB.Listing;
    context.IndexScratch = &part->IB.Scratch;
    context.ReplacedMaterial = nullptr;
    context.MaterialContext = nullptr;

    UVDeformBinding binding;
    binding.Record = nullptr;
    binding.Bone = nullptr;
    binding.EyeUVTransformCount = 0;
    unsigned long start = 0;
    int groupIndex = 0;
    while (groupIndex < m_FaceGroupCount)
    {
        FaceGroup* const group = &m_FaceGroups[groupIndex];
        if (m_UVDeformCount != 0 && (long)group->UVBoneIndex >= 0)
        {
            UVDeformRecord* const record = &m_UVDeform[group->UVBoneIndex];
            binding.Record = record;
            binding.Bone = &part->LOD->GetBoneSlots()[record->BoneID];
            group->UVBinding = &binding;
        }
        group->Draw(&context, (int)start);
        start += group->IndexCount;
        groupIndex += 1;
    }
    m_EyeUVTransformCount = binding.EyeUVTransformCount;
    return 1;
}

// A face group whose material's ClassName is "EyeMaterial" gets UVBoneIndex 0.
// Retail: 0x065f7590
void CMeshArchetype::BindUVBoneIDsToFaceGroups()
{
    for (int index = 0; index < m_FaceGroupCount; ++index)
    {
        FaceGroup* group = &m_FaceGroups[index];
        if (group->Material == nullptr)
            continue;
        const char* name = group->Material->ClassName();
        // The 12th byte of "EyeMaterial" is its terminator, so comparing 12 bytes compares the
        // whole name.
        if (std::strncmp(name, EYE_MATERIAL_NAME, 12) == 0)
            group->UVBoneIndex = 0;
    }
}

// Helpers local to this file.
namespace
{
    void RemapListPush(VertexRemapList* list, unsigned int pointIndex)
    {
        if (list == nullptr)
            return;
        int used = 0;
        int cap = 0;
        if (list->Start != nullptr && list->Finish != nullptr)
            used = (int)(list->Finish - list->Start);
        if (list->Start != nullptr && list->CapacityEnd != nullptr)
            cap = (int)(list->CapacityEnd - list->Start);
        if (used >= cap)
        {
            int newCap = (cap <= 0) ? 4 : cap * 2;
            unsigned int* newBuf = (unsigned int*)new (std::nothrow) unsigned char[(size_t)newCap * sizeof(unsigned int)];
            if (newBuf == nullptr)
                return;
            if (list->Start != nullptr && used > 0)
                std::memcpy(newBuf, list->Start, (size_t)used * sizeof(unsigned int));
            if (list->Start != nullptr)
                delete[] (unsigned char*)list->Start;
            list->Start = newBuf;
            list->Finish = newBuf + used;
            list->CapacityEnd = newBuf + newCap;
        }
        if (list->Finish == nullptr)
            return;
        *list->Finish = pointIndex;
        list->Finish += 1;
    }
} // namespace

// Record every output slot for each source vertex so Skin can update all its copies.
// Retail: 0x065f75f0
void CMeshArchetype::BuildVertexRemap()
{
    if (m_VertexCount == 0)
        return;

    const size_t vertexCount = (size_t)((unsigned int)m_VertexCount);
    VertexRemapList* lists = new VertexRemapList[vertexCount]();
    m_RemapStart = lists;
    m_RemapFinish = lists + vertexCount;
    m_RemapCapacity = m_RemapFinish;

    const unsigned long* indices = m_PointIndices;
    const unsigned int count = (unsigned int)m_PointIndexCount;
    for (unsigned int index = 0; index < count; ++index)
    {
        const unsigned int vertex = indices[index];
        if (vertex < (unsigned int)m_VertexCount)
            RemapListPush(&lists[vertex], index);
    }
}
