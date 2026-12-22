// The base class of the meshes, and the meshes that are loaded, by the CRC of their name.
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

    // The map holds no references.
    std::map<unsigned long, CDeformMesh*> s_MeshCache;
} // namespace

// The caller releases the mesh. A mesh that is loaded already keeps its value of skinned. Two files
// can have the same name and different skeletons; the later one replaces the other in the cache. A
// file without the tables of a .dfm mesh is tried as a VMesh.
// Retail: 0x065f26f0
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            bool skinned)
{
    const unsigned long key = DACOM_CRC::GetCRC32(name);
    std::map<unsigned long, CDeformMesh*>::iterator found = s_MeshCache.find(key);
    if (found != s_MeshCache.end() && found->second->FitsSkeleton(holder))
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

// Retail: 0x065f28f0
int CDeformMesh::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining > 0)
        return remaining;
    std::map<unsigned long, CDeformMesh*>::iterator cached = s_MeshCache.find(m_NameCRC);
    if (cached != s_MeshCache.end() && cached->second == this)
        s_MeshCache.erase(cached);
    delete this;
    return remaining;
}

// Retail: 0x065f8ca0
int CDeformMesh::GetIndexCount()
{
    return 0;
}

// Retail: 0x065f8ca0
int CDeformMesh::GetVertexCapacity()
{
    return 0;
}

// Retail: 0x065f8cb0
bool CDeformMesh::FillIndexBuffer(DeformIBDesc* /*Ib*/)
{
    return false;
}

// Retail: 0x065f8cc0
bool CDeformMesh::Skin(FLODHolder* /*Holder*/, DeformVBDesc* /*Vb*/,
                                bool /*force*/)
{
    return false;
}

// Retail: 0x065f8cd0
bool CDeformMesh::GetBoundSphere(float* /*OutRadius*/, Vector* /*OutCenter*/)
{
    return false;
}

bool CDeformMesh::FitsSkeleton(const FLODHolder* /*holder*/) const
{
    return true;
}

// Retail: 0x065f8ce0
CDeformMesh::~CDeformMesh()
{
}
