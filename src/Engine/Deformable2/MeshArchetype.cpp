// The mesh of a .dfm file: loading, skinning and drawing.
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
#include "X86Math/X86Math.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

// Constants local to this file.
namespace
{
    // For the first estimate of 1 / sqrt(x) from the bits of x.
    constexpr unsigned int INV_SQRT_MAGIC = 0x5F3759DF;
    constexpr unsigned long NO_UV_BONE = 0xFFFFFFFF;
} // namespace

// Helpers local to this file.
namespace
{
    void ExpandTristrip(const unsigned short* strip, int stripCount, unsigned short* out,
                        int* outCount);

    void RebaseFaceIndices(FaceGroup* group);
    void ReadGroupIndices(FaceGroup* group, IFileSystem* child);
    void ReleaseFaceGroupMaterialSlot(IMaterial** materialSlot);
    void DropFileSystem(IFileSystem** slot);
    void NegateVec3(const Vector* source, Vector* dest);

    // LoadDeformMesh logs the name of the mesh after this.
    void ReportBadTable(const char* tableName)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:Deformable: the table '%s' does not fit the mesh\n",
                __FILE__, __LINE__, tableName);
    }

    bool HasElements(const UtfNodeView& node, unsigned int count, unsigned int elementBytes)
    {
        return count == 0 || (node.Data<void>() != nullptr && node.Size() / elementBytes >= count);
    }

    bool AreIndicesBelow(const unsigned long* indices, int count, unsigned long limit)
    {
        for (int index = 0; index < count; ++index)
        {
            if (indices[index] >= limit)
                return false;
        }
        return true;
    }

    // Each vertex needs at least one entry that is not used up, and all vertices together at most
    // pairCount.
    bool AreBoneCountsUsable(const unsigned long* boneCounts, int vertexCount, unsigned int pairCount)
    {
        unsigned int left = pairCount;
        for (int index = 0; index < vertexCount; ++index)
        {
            if (left == 0 || boneCounts[index] > left)
                return false;
            left -= boneCounts[index];
        }
        return true;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // False when the material is missing. The group then has no indices and is not drawn.
    bool LoadFaceGroup(FaceGroup* group, IFileSystem* child, const char* groupName)
    {
        UtfNodeView materialNode(child, "Material_name");
        const char* materialName = materialNode.Data<char>();
        if (materialName == nullptr)
            return false;
        group->MaterialCRC = DACOM_CRC::GetCRC32(materialName);
        NameKey query;
        query.Name = materialName;
        query.CRC = DACOM_CRC::GetCRC32(materialName);
        if (g_MaterialLibrary->FindMaterialByCRC(&query, &group->Material) < 0)
        {
            char message[0x2000];
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                    FormatFdumpText(message, "couldnt find material %s for %s", materialName,
                                    groupName));
            return false;
        }

        ReadGroupIndices(group, child);
        return true;
    }

    // The indices become relative to the smallest one.
    void ReadGroupIndices(FaceGroup* group, IFileSystem* child)
    {
        UtfNodeView indexNode(child, "Tristrip_indices");
        if (indexNode.Size() != 0)
        {
            const int stripCount = (int)(indexNode.Size() >> 1);
            if (stripCount >= 3)
            {
                group->Indices = new unsigned short[(size_t)(stripCount * 3 - 6)];
                ExpandTristrip(indexNode.Data<unsigned short>(), stripCount, group->Indices,
                               (int*)(&group->IndexCount));
            }
        }
        else
        {
            ReadUtfArray(child, "Face_indices", &group->Indices, &group->IndexCount);
        }
        group->Kind = D3DPT_TRIANGLELIST;
        if (group->IndexCount != 0)
            RebaseFaceIndices(group);
    }

    // 0 when the file is missing or has a negative number.
    int ReadGroupCount(IFileSystem* fs)
    {
        int value = 0;
        if (ReadUtfNode(fs, "Count", &value, sizeof(value)) && value > 0)
            return value;
        return 0;
    }
} // namespace

const char* const PARENT_NODE = "..";

// A group without its material keeps its place.
// Retail: 0x065f7760
bool CMeshArchetype::LoadFaceGroups(IFileSystem* fs)
{
    if (fs->OpenNode("Face_groups") == 0)
        return false;

    const int count = ReadGroupCount(fs);
    if (count == 0)
    {
        fs->OpenNode(PARENT_NODE);
        return true;
    }

    WIN32_FIND_DATAA findData;
    const unsigned long finder = (unsigned long)fs->FindFirst("Group*", &findData);
    if (finder != NO_FILE_HANDLE)
    {
        for (;;)
        {
            m_FaceGroups.emplace_back();
            FaceGroup* group = &m_FaceGroups.back();
            IFileSystem* child = nullptr;
            DropFileSystem(&child);
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, FILE_SYSTEM_NAME);
            childDesc.FindHandle = finder;
            if (fs->CreateInstance(&childDesc,
                                   (void**)(&child)) < 0)
            {
                char message[0x2000];
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, FormatFdumpText(message, "couldnt open dfm face group"));
                DropFileSystem(&child);
            }
            else
            {
                LoadFaceGroup(group, child, findData.cFileName);
                DropFileSystem(&child);
            }

            m_FaceGroupCount += 1;
            if (m_FaceGroupCount >= count)
                break;
            if (fs->FindNext(finder, &findData) == 0)
                break;
        }
        fs->FindClose(finder);
    }
    fs->OpenNode(PARENT_NODE);
    return true;
}

// Retail: 0x065f7c70
FaceGroup::FaceGroup()
    : Kind(D3DPT_TRIANGLELIST),
      MaterialCRC(0),
      Material(nullptr),
      UVBinding(nullptr),
      IndexMin(0),
      IndexMax(0),
      Indices(nullptr),
      IndexCount(0),
      UVBoneIndex(NO_UV_BONE)
{
}

// Helpers local to this file.
namespace
{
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

    // Makes the smallest index 0.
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

// Each vertex uses as many entries of the bone and weight lists as "Point_bone_count" says.
// Retail: 0x065f7e80
bool CMeshArchetype::LoadGeometry(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    unsigned long indexCount = 0;
    unsigned long* indices = nullptr;
    if (ReadUtfArray(fs, "Point_indices", &indices, &indexCount))
    {
        m_PointIndexCount = (int)indexCount;
        m_PointIndices = indices;
    }

    {
        UtfNodeView pointNode(fs, "Points");
        const Vector* points = pointNode.Data<Vector>();
        UtfNodeView normalNode(fs, "Vertex_normals");
        const Vector* normals = normalNode.Data<Vector>();

        const unsigned int vertexCount = (unsigned int)(pointNode.Size() / sizeof(Vector));
        if (!HasElements(normalNode, vertexCount, sizeof(Vector)) ||
            !HasElements(pointNode, vertexCount, sizeof(Vector)))
        {
            ReportBadTable("Vertex_normals");
            fs->OpenNode(PARENT_NODE);
            return false;
        }
        this->m_VertexCount = (int)vertexCount;
        m_Vertices = new DeformVertex[vertexCount];
        for (unsigned int index = 0; index < vertexCount; ++index)
        {
            BitCopy(m_Vertices[index].Position, points[index]);
            BitCopy(m_Vertices[index].Normal, normals[index]);
        }
    }

    unsigned long uvIndexCount = 0;
    ReadUtfArray(fs, "UV0_indices", &m_UVIndices, &uvIndexCount);

    unsigned long uvCount = 0;
    if (ReadUtfArray(fs, "UV0", &m_UVData, &uvCount))
        m_UVCount = (int)uvCount;
    if (m_UVData != nullptr && (uvIndexCount < (unsigned long)m_PointIndexCount ||
                                !AreIndicesBelow(m_UVIndices, m_PointIndexCount, uvCount)))
    {
        ReportBadTable("UV0_indices");
        fs->OpenNode(PARENT_NODE);
        return false;
    }

    {
        UtfNodeView countNode(fs, "Point_bone_count");
        const unsigned long* boneCounts = countNode.Data<unsigned long>();
        UtfNodeView idNode(fs, "Bone_id_chain");
        const unsigned long* boneIDs = idNode.Data<unsigned long>();
        UtfNodeView weightNode(fs, "Bone_weight_chain");
        const unsigned long* weights = weightNode.Data<unsigned long>();

        const unsigned int pairCount = (unsigned int)(idNode.Size() >> 2);
        if (!HasElements(countNode, m_VertexCount, sizeof(unsigned long)) ||
            !HasElements(idNode, pairCount, sizeof(unsigned long)) ||
            !HasElements(weightNode, pairCount, sizeof(unsigned long)) ||
            !AreBoneCountsUsable(boneCounts, m_VertexCount, pairCount))
        {
            ReportBadTable("Point_bone_count");
            fs->OpenNode(PARENT_NODE);
            return false;
        }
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
    }
    fs->OpenNode(PARENT_NODE);
    return true;
}

// Row i of the table has entry i of each file.
// Retail: 0x065f8480
bool CMeshArchetype::LoadUVDeformTables(IFileSystem* fs)
{
    if (fs->OpenNode("Geometry") == 0)
        return false;

    {
        UtfNodeView boneIDNode(fs, "UV_bone_id");
        UtfNodeView vertexCountNode(fs, "UV_vertex_count");
        UtfNodeView planeNode(fs, "UV_plane_distance");
        UtfNodeView xToUNode(fs, "Bone_X_to_U_scale");
        UtfNodeView yToVNode(fs, "Bone_Y_to_V_scale");
        UtfNodeView minDuNode(fs, "Min_du");
        UtfNodeView maxDuNode(fs, "Max_du");
        UtfNodeView minDvNode(fs, "Min_dv");
        UtfNodeView maxDvNode(fs, "Max_dv");

        const unsigned long* const columns[9] = {
            boneIDNode.Data<unsigned long>(),
            vertexCountNode.Data<unsigned long>(),
            planeNode.Data<unsigned long>(),
            xToUNode.Data<unsigned long>(),
            yToVNode.Data<unsigned long>(),
            minDuNode.Data<unsigned long>(),
            maxDuNode.Data<unsigned long>(),
            minDvNode.Data<unsigned long>(),
            maxDvNode.Data<unsigned long>(),
        };
        m_UVDeformCount = (int)(boneIDNode.Size() >> 2);
        const UtfNodeView* const nodes[9] = {&boneIDNode, &vertexCountNode, &planeNode, &xToUNode, &yToVNode,
                                             &minDuNode, &maxDuNode, &minDvNode, &maxDvNode};
        for (const UtfNodeView* node : nodes)
        {
            if (HasElements(*node, m_UVDeformCount, sizeof(unsigned long)))
                continue;
            ReportBadTable("UV_bone_id");
            fs->OpenNode(PARENT_NODE);
            return false;
        }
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
    }
    fs->OpenNode(PARENT_NODE);
    return true;
}

bool CMeshArchetype::AreTablesUsable(const FLODHolder* holder) const
{
    if (!AreIndicesBelow(m_PointIndices, m_PointIndexCount, m_VertexCount))
    {
        ReportBadTable("Point_indices");
        return false;
    }
    for (const FaceGroup& group : m_FaceGroups)
    {
        if (group.IndexCount != 0 && group.IndexMax >= (unsigned long)m_PointIndexCount)
        {
            ReportBadTable("Face_groups");
            return false;
        }
    }
    const int boneCount = holder->GetSkeleton()->BoneCount;
    for (int vertex = 0; vertex < m_VertexCount; ++vertex)
    {
        const SkinVertex& skin = m_SkinTable[vertex];
        // The first bone is used even with a count of 0.
        for (int index = 0; index == 0 || index < skin.BoneCount; ++index)
        {
            if (skin.Pairs[index].BoneID < 0 || skin.Pairs[index].BoneID >= boneCount)
            {
                ReportBadTable("Bone_id_chain");
                return false;
            }
        }
    }
    for (int index = 0; index < m_UVDeformCount; ++index)
    {
        if (m_UVDeform[index].BoneID < 0 || m_UVDeform[index].BoneID >= boneCount)
        {
            ReportBadTable("UV_bone_id");
            return false;
        }
    }
    return true;
}

bool CMeshArchetype::FitsSkeleton(const FLODHolder* holder) const
{
    return m_BoneVerts.size() == (size_t)holder->GetSkeleton()->BoneCount;
}

void CMeshArchetype::BuildBoneVertexLists(FLODHolder* holder)
{
    const int boneCount = holder->GetSkeleton()->BoneCount;
    m_BoneVerts.resize((size_t)boneCount);

    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        const SkinVertex* skin = &m_SkinTable[vertex];
        int index = 0;
        while (index < skin->BoneCount)
        {
            const int boneID = skin->Pairs[index].BoneID;
            if (boneID >= 0 && boneID < boneCount)
                m_BoneVerts[(size_t)boneID].push_back((unsigned short)vertex);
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

// Retail: 0x065f89e0
bool CMeshArchetype::LoadTables(FLODHolder* holder, IFileSystem* fs)
{
    if (!LoadFaceGroups(fs))
        return false;
    if (!LoadGeometry(fs))
        return false;
    if (!LoadUVDeformTables(fs))
        return false;
    if (!AreTablesUsable(holder))
        return false;
    BindUVBoneIDsToFaceGroups();
    BuildVertexRemap();
    BuildBoneVertexLists(holder);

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
    m_ExtraVertexCount = 0;
    m_VertexCount = 0;
    m_Vertices = nullptr;
    m_SkinPairs = nullptr;
    m_SkinTable = nullptr;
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
    m_Skinned = false;
    m_SphereReady = false;
    m_SphereCenter = {0.0f, 0.0f, 0.0f};
    m_SphereRadius = 0.0f;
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

// Retail: 0x065f8b90
CMeshArchetype::~CMeshArchetype()
{
    for (size_t index = m_FaceGroups.size(); index-- > 0;)
    {
        FaceGroup* group = &m_FaceGroups[index];
        delete[] group->Indices;
        ReleaseFaceGroupMaterialSlot(&group->Material);
    }

    delete[] m_PointIndices;
    delete[] m_Vertices;
    delete[] m_SkinPairs;
    delete[] m_SkinTable;
    delete[] m_UVIndices;
    delete[] m_UVData;
    delete[] m_UVDeform;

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

// Uses the positions and normals of the first half of the vertices as points, as Freelancer 1.1
// does. EnlargeBoundSphere corrects the radius.
void CMeshArchetype::FitBoundSphere()
{
    const unsigned int count = (unsigned int)m_VertexCount;
    const float* const points = reinterpret_cast<const float*>(m_Vertices);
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
    Vector sum;
    sum.x = points[minX * 3] + points[maxX * 3];
    sum.y = points[maxY * 3 + 1] + points[minY * 3 + 1];
    sum.z = points[maxZ * 3 + 2] + points[minZ * 3 + 2];
    m_SphereCenter = {sum.x * 0.5f, sum.y * 0.5f, sum.z * 0.5f};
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
        const Vector d = {p[0] - m_SphereCenter.x, p[1] - m_SphereCenter.y,
                          p[2] - m_SphereCenter.z};
        const double distSq = ((double)d.y * d.y + (double)d.z * d.z) +
                              (double)d.x * d.x;
        if (distSq > (double)radiusSq)
        {
            const double dist = std::sqrt(distSq);
            const float distF = (float)dist;
            const double newRadius =
                (dist + (double)m_SphereRadius) * 0.5;
            m_SphereRadius = (float)newRadius;
            radiusSq = (float)(newRadius * newRadius);
            const float shift = (float)((double)distF - newRadius);
            const Vector toward = {p[0] * shift, p[1] * shift, p[2] * shift};
            const Vector kept = {m_SphereCenter.x * m_SphereRadius,
                                 m_SphereCenter.y * m_SphereRadius,
                                 m_SphereCenter.z * m_SphereRadius};
            const Vector blend = {toward.x + kept.x, toward.y + kept.y,
                                  toward.z + kept.z};
            const double inv = 1.0 / (double)distF;
            m_SphereCenter = {(float)((double)blend.x * inv),
                              (float)((double)blend.y * inv),
                              (float)((double)blend.z * inv)};
        }
        index += 1;
    }
}

// Makes the sphere large enough for all vertices, otherwise parts of the character disappear at
// the edge of the screen.
void CMeshArchetype::EnlargeBoundSphere()
{
    const unsigned int count = (unsigned int)m_VertexCount;
    double farthestSq = 0.0;
    for (unsigned int record = 0; record < count; ++record)
    {
        const Vector& position = m_Vertices[record].Position;
        const double ex = (double)position.x - m_SphereCenter.x;
        const double ey = (double)position.y - m_SphereCenter.y;
        const double ez = (double)position.z - m_SphereCenter.z;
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

// The sphere of the character without an animation.
// Retail: 0x065f8d00
bool CMeshArchetype::GetBoundSphere(float* outRadius, Vector* outCenter)
{
    if (!m_SphereReady)
    {
        m_SphereCenter.z = 0.0f;
        m_SphereCenter.y = 0.0f;
        m_SphereCenter.x = 0.0f;
        m_SphereRadius = 0.0f;
        if (m_VertexCount != 0)
        {
            FitBoundSphere();
            EnlargeBoundSphere();
        }
        m_SphereReady = m_VertexCount != 0;
    }
    *outCenter = m_SphereCenter;
    *outRadius = m_SphereRadius;
    return true;
}

// Retail: 0x065f90c0
void CMeshArchetype::FillStreamDesc(RpVertexSrcDesc* out)
{
    std::memset(out, 0, sizeof(RpVertexSrcDesc));
    out->SrcFvf = m_VertexFormat;
    out->Flags = RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED;
    out->SrcCount = m_PointIndexCount;
    out->Position.Base = (const unsigned char*)m_Vertices;
    out->Position.ByteSize = sizeof(Vector);
    out->Position.Stride = sizeof(DeformVertex);
    out->Position.IndexArray = m_PointIndices;
    out->Position.Count = m_VertexCount;
    out->Normal.Base = (const unsigned char*)m_Vertices + offsetof(DeformVertex, Normal);
    out->Normal.ByteSize = sizeof(Vector);
    out->Normal.Stride = sizeof(DeformVertex);
    out->Normal.IndexArray = m_PointIndices;
    out->Normal.Count = m_VertexCount;
    if (m_UVData == nullptr)
        return;

    out->Tex[0].Base = (const unsigned char*)m_UVData;
    out->Tex[0].ByteSize = sizeof(MeshUV);
    out->Tex[0].Stride = sizeof(MeshUV);
    out->Tex[0].IndexArray = m_UVIndices;
    out->Tex[0].Count = m_UVCount;
}

// Helpers local to this file.
namespace
{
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


// Helpers local to this file.
namespace
{
    // Retail: 0x065f6ad0
    void ScaleTransform(Transform* out, const Transform& bone, float weight)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                out->rotation.e[row][col] = weight * bone.rotation.e[row][col];
        }
        out->translation.x = weight * bone.translation.x;
        out->translation.y = weight * bone.translation.y;
        out->translation.z = weight * bone.translation.z;
    }

    // Retail: 0x065f6b00
    void AccumulateTransform(Transform* out, const Transform& bone, float weight)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                out->rotation.e[row][col] = (float)((double)weight * bone.rotation.e[row][col] +
                                                    (double)out->rotation.e[row][col]);
        }
        out->translation.x =
            (float)((double)weight * bone.translation.x + (double)out->translation.x);
        out->translation.y =
            (float)((double)weight * bone.translation.y + (double)out->translation.y);
        out->translation.z =
            (float)((double)weight * bone.translation.z + (double)out->translation.z);
    }

    bool EnsurePartVertexBuffer(DeformVBDesc* vb, IRPVertexBuffer* vertexBuffer,
                                unsigned long fvf, int /*Count*/)
    {
        vb->Listing.Fvf = fvf;
        vb->Listing.BaseVertex = 0;
        if (vertexBuffer->IsVBValid(vb->Listing.VertexBuffer) != 0)
            return true;
        vertexBuffer->DestroyVB(&vb->Listing.VertexBuffer);
        return vertexBuffer->CreateVB((unsigned int)vb->Listing.Fvf,
                                      (unsigned int)vb->Capacity,
                                      &vb->Listing.VertexBuffer,
                                      0) >= 0;
    }

    DeformVertex BlendVertex(const CBoneRuntime* bones, const SkinVertex& skinVertex,
                             const DeformVertex& source)
    {
        const SkinPair* const pairs = skinVertex.Pairs;
        const Transform& first = bones[pairs[0].BoneID].WorldMatrix;
        DeformVertex skinned;
        const int count = skinVertex.BoneCount;
        if (count == 1)
        {
            skinned.Position = TransformPoint(first, source.Position);
            skinned.Normal = RotateVector(first.rotation, source.Normal);
        }
        else
        {
            Transform blend;
            ScaleTransform(&blend, first, pairs[0].Weight);
            if (count == 4)
                AccumulateTransform(&blend, bones[pairs[3].BoneID].WorldMatrix, pairs[3].Weight);
            if (count == 4 || count == 3)
                AccumulateTransform(&blend, bones[pairs[2].BoneID].WorldMatrix, pairs[2].Weight);
            if (count == 4 || count == 3 || count == 2)
                AccumulateTransform(&blend, bones[pairs[1].BoneID].WorldMatrix, pairs[1].Weight);
            skinned.Position = TransformPoint(blend, source.Position);
            Vector& normal = skinned.Normal;
            normal = RotateVector(blend.rotation, source.Normal);
            const float lenSq = (float)(
                ((double)normal.y * normal.y + (double)normal.z * normal.z) +
                (double)normal.x * normal.x);
            const int bits = (int)(INV_SQRT_MAGIC - (unsigned int)(BitCast<int>(lenSq) >> 1));
            const float estimate = BitCast<float>(bits);
            const double y0 = (double)estimate;
            const double invLen =
                (1.5 - y0 * y0 * (double)lenSq * 0.5) * y0;
            normal.x = (float)((double)normal.x * invLen);
            normal.y = (float)((double)normal.y * invLen);
            normal.z = (float)((double)normal.z * invLen);
        }
        return skinned;
    }
} // namespace

// Skins the vertices of the bones that moved.
// Retail: 0x065f6bf0
bool CMeshArchetype::Skin(FLODHolder* holder, DeformVBDesc* vb, bool force)
{
    const Transform* const root =
        &holder->GetBoneSlots()[0].LocalTransform;
    Vector rootPos = InverseRotateVector(root->rotation, root->translation);
    Transform inverseRoot;
    NegateVec3(&rootPos, &inverseRoot.translation);
    Transpose3X3(&root->rotation, &inverseRoot.rotation);

    m_SkinnedVertexCount = 0;
    m_SkinnedBoneCount = 0;
    MarkChangedBones(holder, inverseRoot, force);

    DeformBufferVertex* locked = nullptr;
    const int capacity = GetVertexCapacity();
    IRPVertexBuffer* const vertexBuffer = g_VertexBuffer;
    if (!EnsurePartVertexBuffer(vb, vertexBuffer, m_VertexFormat, capacity))
        return false;
    vb->Listing.BaseVertex = 0;
    if (vertexBuffer->LockVB(vb->Listing.VertexBuffer,
                             (unsigned int*)(&vb->Listing.BaseVertex),
                             (void**)(&locked),
                             (unsigned int)capacity) < 0)
        return false;

    if (force)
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
            return false;
        }
    }

    unsigned char* const dirty = m_VertexDirtyFlags;
    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        if (dirty[vertex] != 0)
        {
            dirty[vertex] = 0;
            m_SkinnedVertexCount += 1;
            const DeformVertex skinned =
                BlendVertex(holder->GetBoneSlots(), m_SkinTable[vertex], m_Vertices[vertex]);
            for (const unsigned int slot : m_Remap[vertex])
                std::memcpy(&locked[slot], &skinned, sizeof(skinned));
        }
        vertex += 1;
    }
    g_VertexBuffer->UnlockVB(vb->Listing.VertexBuffer);
    return true;
}

void CMeshArchetype::MarkChangedBones(FLODHolder* holder, const Transform& inverseRoot,
                                      bool force)
{
    int boneIndex = 0;
    while (boneIndex < holder->GetBindCursor())
    {
        CBoneRuntime* const bone = &holder->GetBoneSlots()[boneIndex];
        const std::vector<unsigned short>& list = m_BoneVerts[(size_t)boneIndex];
        const unsigned char boneFlags = bone->Flags;
        if ((boneFlags & BONE_FLAG_POSE_CHANGED) != 0 || force)
        {
            bone->ClearPoseChanged();
            if (!list.empty())
            {
                m_SkinnedBoneCount += 1;
                if (!m_Skinned)
                {
                    bone->ResetWorldMatrix();
                }
                else
                {
                    bone->ComposeWorldMatrix(&inverseRoot);
                    for (const unsigned short vertex : list)
                        m_VertexDirtyFlags[vertex] = 1;
                }
            }
        }
        boneIndex += 1;
    }
}

// Helpers local to this file.
namespace
{
    // Retail: 0x065f70b0
    void NegateVec3(const Vector* source, Vector* dest)
    {
        dest->x = -source->x;
        dest->y = -source->y;
        dest->z = -source->z;
    }
} // namespace

// Retail: 0x065f7240
bool CMeshArchetype::FillIndexBuffer(DeformIBDesc* ib)
{
    const int indexCount = GetIndexCount();
    IRPIndexBuffer* const indexBuffer = g_IndexBuffer;
    unsigned short* locked = nullptr;
    if (indexBuffer->IsIBValid(ib->Scratch.IndexBuffer) == 0)
    {
        indexBuffer->DestroyIB(&ib->Scratch.IndexBuffer);
        if (indexBuffer->CreateIB((unsigned int)ib->Capacity,
                                  &ib->Scratch.IndexBuffer,
                                  0) < 0)
            return false;
    }
    ib->Scratch.Bias = 0;
    if (indexBuffer->LockIB(ib->Scratch.IndexBuffer,
                            (unsigned int*)(&ib->Scratch.Bias),
                            (void**)(&locked),
                            (unsigned int)indexCount) < 0)
        return false;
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
    return true;
}

// Returns the number of vertices.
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
    // The context has only the buffers, so the batcher has nothing to copy.
    groupMaterial->Submit(context, Kind, IndexMin, (unsigned long)numVerts,
                          (unsigned long)startIndex, IndexCount,
                          MATERIAL_SUBMIT_USE_BUFFERS | MATERIAL_SUBMIT_KEEP_VERTICES |
                              MATERIAL_SUBMIT_KEEP_INDICES | MATERIAL_SUBMIT_COMPUTE_DEPTH);
    groupMaterial->Teardown(context);
    return numVerts;
}

// Retail: 0x065f73a0
bool CMeshArchetype::Draw(ICamera* camera, DeformPart* part)
{
    CBoneRuntime* const boneSlots = part->LOD->GetBoneSlots();
    const Transform* const root =
        &boneSlots[0].LocalTransform;
    const Transform* const view = camera->GetViewTransform();
    int viewSpaceLights = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        Transform modelview = MultiplyTransforms(*view, *root);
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
    return true;
}

// Retail: 0x065f7590
void CMeshArchetype::BindUVBoneIDsToFaceGroups()
{
    for (int index = 0; index < m_FaceGroupCount; ++index)
    {
        FaceGroup* group = &m_FaceGroups[index];
        if (group->Material == nullptr)
            continue;
        const char* name = group->Material->ClassName();
        if (std::strncmp(name, EYE_MATERIAL_NAME, sizeof(EYE_MATERIAL_NAME)) == 0)
            group->UVBoneIndex = 0;
    }
}

// Retail: 0x065f75f0
void CMeshArchetype::BuildVertexRemap()
{
    if (m_VertexCount == 0)
        return;

    m_Remap.resize((size_t)((unsigned int)m_VertexCount));

    const unsigned long* indices = m_PointIndices;
    const unsigned int count = (unsigned int)m_PointIndexCount;
    for (unsigned int index = 0; index < count; ++index)
    {
        const unsigned int vertex = indices[index];
        if (vertex < (unsigned int)m_VertexCount)
            m_Remap[vertex].push_back(index);
    }
}
