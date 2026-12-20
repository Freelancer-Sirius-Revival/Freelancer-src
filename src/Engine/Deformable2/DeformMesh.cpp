// CDeformMesh, the reference-counted base of deformable meshes, and the mesh cache that maps
// the CRC of a mesh name to the shared mesh.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableMesh.cpp.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Decomp/MsvcrtCompat.h"

#include <cstddef>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>


// Helpers local to this file.
namespace
{

    // The mesh cache: maps CRC32(name) to the mesh. Both kinds of CDeformMesh live in it.
    std::map<unsigned long, CDeformMesh*> s_MeshCache;
} // namespace

// Return one reference to the shared mesh. A cache hit keeps the original skinning choice.
// If the DFM tables fail to load, try the engine's VMesh interface.
// Retail: 0x065f26f0
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            unsigned char skinned)
{
    const unsigned long key = DACOM_CRC::GetCRC32(name);
    std::map<unsigned long, CDeformMesh*>::iterator found = s_MeshCache.find(key);
    if (found != s_MeshCache.end())
    {
        CDeformMesh* cached = found->second;
        cached->AddRef();
        return cached;
    }

    CDeformMesh* result = nullptr;
    CMeshArchetype* mesh = new CMeshArchetype(name);
    if (mesh->LoadTables(holder, meshFs))
    {
        mesh->SetSkinned(skinned);
        result = mesh;
    }
    else
    {
        mesh->Release();
        NameKey archName;
        archName.Name = name;
        archName.CRC = DACOM_CRC::GetCRC32(name);
        ArchetypeIndex handle = g_Engine->CreateArchetypeHandle(&archName, meshFs);
        IVMeshPart* meshPart = nullptr;
        if (g_Engine->QueryEngineComponent(handle, IID_IVMeshLibrary,
                                           reinterpret_cast<void**>(&meshPart)) < 0)
        {
            g_Engine->ReleaseHandle(handle);
        }
        else
        {
            result = new CVmeshWrapper(name, handle, meshPart);
        }
        if (meshPart != nullptr)
            meshPart->Release();
    }

    if (result == nullptr)
    {
        char message[0x2000];
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              FormatFdumpText(message, "Deformable: Could not load mesh %s", name));
        return nullptr;
    }
    s_MeshCache[key] = result;
    return result;
}

CDeformMesh::CDeformMesh(const char* name)
    : m_RefCount(1)
    , m_NameCRC(DACOM_CRC::GetCRC32(name))
{
}

// Retail: 0x065f28e0
void CDeformMesh::AddRef()
{
    m_RefCount += 1;
}

// The cache holds no reference. Remove the entry before destroying the last copy.
// Retail: 0x065f28f0
int CDeformMesh::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining > 0)
        return remaining;
    s_MeshCache.erase(m_NameCRC);
    delete this;
    return remaining;
}

// Retail: 0x065f8ca0
int CDeformMesh::GetIndexCount()
{
    return 0;
}

// The same body as GetIndexCount.
// Retail: 0x065f8ca0
int CDeformMesh::GetVertexCapacity()
{
    return 0;
}

// Retail: 0x065f8cb0
unsigned char CDeformMesh::FillIndexBuffer(DeformIBDesc* /*Ib*/)
{
    return 0;
}

// Retail: 0x065f8cc0
unsigned char CDeformMesh::Skin(FLODHolder* /*Holder*/, DeformVBDesc* /*Vb*/,
                                unsigned char /*force*/)
{
    return 0;
}

// Retail: 0x065f8cd0
unsigned char CDeformMesh::GetBoundSphere(float* /*OutRadius*/, Vector* /*OutCenter*/)
{
    return 0;
}

// No fields to free.
// Retail: 0x065f8ce0
CDeformMesh::~CDeformMesh()
{
}
