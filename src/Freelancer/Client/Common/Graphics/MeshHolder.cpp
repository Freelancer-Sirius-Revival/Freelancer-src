// Loading of .3db meshes into engine instances, and the cache of preloaded models.
//
// Retail: freelancer.exe, ObjectHandle and the mesh load.

#include "MeshHolder.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Render/RenderPipeline.h"

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <vector>
#include <windows.h>

namespace
{
    // Retail: 0x0059ec60
    void __cdecl MeshAnalyzeSetUserData(long instance, void* context)
    {
        DALib::g_Engine->SetInstanceUserData(instance, context);
    }

    // Not released at exit; Win3DModelCacheClear releases the entries.
    std::vector<Win3DModelCacheEntry> s_Win3DModelCache;

    Win3DModelCacheEntry* FindModelCacheEntry(ArchetypeIndex archHandle)
    {
        size_t const count = s_Win3DModelCache.size();
        for (size_t index = 0; index < count; ++index)
        {
            if (s_Win3DModelCache[index].ArchHandle == archHandle)
                return &s_Win3DModelCache[index];
        }
        return nullptr;
    }

    void AppendModelCacheEntry(ArchetypeIndex archHandle)
    {
        Win3DModelCacheEntry entry;
        entry.ArchHandle = archHandle;
        entry.MaterialEntry = nullptr;
        entry.AuxMaterialEntry = nullptr;
        s_Win3DModelCache.push_back(entry);
    }
} // namespace

// Retail: 0x00420d10
CMeshHolder::~CMeshHolder()
{
    // The owner releases the instance and the materials.
}

void CClientMeshHolder::AnalyzeBoundInstance()
{
    long const inst = EngineInstance;
    CompoundInstanceAnalyze(inst, MeshAnalyzeSetUserData, &m_InstanceColor);
}

void CClientMeshHolder::Construct()
{
    EngineInstance = INVALID_INSTANCE_INDEX;
    m_MaterialEntry = nullptr;
    m_AuxMaterialEntry = nullptr;
    m_AnimOrArchIndex = NO_ANIM_SCRIPT;
    m_InstanceColor.Ambient.r = 1.0f;
    m_InstanceColor.Ambient.g = 1.0f;
    m_InstanceColor.Ambient.b = 1.0f;
    m_InstanceColor.Ambient.a = 1.0f;
    m_InstanceColor.DiffuseAlpha = 1.0f;
}

// Retail: 0x00420d40
void CMeshHolder::Construct()
{
    EngineInstance = INVALID_INSTANCE_INDEX;
    m_MaterialEntry = nullptr;
    m_AuxMaterialEntry = nullptr;
}

// Retail: 0x00420d60
bool CMeshHolder::HasInstance() const
{
    return EngineInstance != INVALID_INSTANCE_INDEX;
}

// Retail: 0x00420f70
void CMeshHolder::Release()
{
    if (EngineInstance != INVALID_INSTANCE_INDEX)
        DALib::g_Engine->DestroyInstance(EngineInstance);
    EngineInstance = INVALID_INSTANCE_INDEX;
    Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
    Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
}

// Retail: 0x0059ef20
CClientMeshHolder::~CClientMeshHolder()
{
    ReleaseWithAnim();
}

// Retail: 0x0059eee0
void CClientMeshHolder::ReleaseWithAnim()
{
    if (m_AnimOrArchIndex != NO_ANIM_SCRIPT)
    {
        DALib::g_Anim->CloseScript(reinterpret_cast<void*>(m_AnimOrArchIndex));
        m_AnimOrArchIndex = NO_ANIM_SCRIPT;
    }
    if (HasInstance())
        Release();
}

// Returns the result of the mesh load even when no instance could be created.
// Retail: 0x00420dd0
bool CMeshHolder::Load(char const* path, char const* auxPath)
{
    bool ok = false;

    FileSystemDesc desc;
    desc.Init(path, "FileSystem");

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == GR_OK)
    {
        if (path != nullptr)
            m_MaterialEntry =
                Archetype::ResolveMaterialEntry(path, true, DEFAULT_TEXTURE_SIZE_LIMIT);
        if (auxPath != nullptr)
            m_AuxMaterialEntry =
                Archetype::ResolveMaterialEntry(auxPath, true, DEFAULT_TEXTURE_SIZE_LIMIT);

        long handle = INVALID_ARCHETYPE_INDEX;
        ok = Archetype::LoadMesh(fsOut, &handle, nullptr);
        if (ok)
        {
            // With an instance already bound this also releases the two entries resolved above.
            if (EngineInstance != INVALID_INSTANCE_INDEX)
            {
                DALib::g_Engine->DestroyInstance(EngineInstance);
                EngineInstance = INVALID_INSTANCE_INDEX;
                Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
                Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
            }
            const ArchetypeIndex handlePtr = handle;
            EngineInstance = DALib::g_Engine->CreateInstance(handlePtr, nullptr);
            DALib::g_Engine->ReleaseHandle(handlePtr);
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return ok;
}

// Retail: 0x00420f30
void CMeshHolder::SetMaterials(char const* path, char const* auxPath)
{
    if (path != nullptr)
        m_MaterialEntry = Archetype::ResolveMaterialEntry(path, true, DEFAULT_TEXTURE_SIZE_LIMIT);
    if (auxPath != nullptr)
        m_AuxMaterialEntry =
            Archetype::ResolveMaterialEntry(auxPath, true, DEFAULT_TEXTURE_SIZE_LIMIT);
}

// Retail: 0x00420d70
bool CMeshHolder::BindInstance(ArchetypeIndex archHandle)
{
    if (EngineInstance != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->DestroyInstance(EngineInstance);
        EngineInstance = INVALID_INSTANCE_INDEX;
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
    }
    EngineInstance = DALib::g_Engine->CreateInstance(archHandle, nullptr);
    return EngineInstance != INVALID_INSTANCE_INDEX;
}

// Retail: 0x00421030
const Transform* CMeshHolder::GetTransform() const
{
    return DALib::g_Engine->GetInstanceTransform(EngineInstance);
}

// Retail: 0x00421090
float CMeshHolder::GetBoundingSphere(Vector* outCenter) const
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(EngineInstance, INSTANCE_EXTENT_SUBTREE, &radius, outCenter);
    const Transform* const instanceXform = DALib::g_Engine->GetInstanceTransform(EngineInstance);
    Vector const world = TransformPoint(*instanceXform, *outCenter);
    outCenter->x = world.x;
    outCenter->y = world.y;
    outCenter->z = world.z;
    return radius;
}

// Retail: 0x00421050
void CMeshHolder::SetMatrix(const Transform* xform)
{
    DALib::g_Engine->SetInstanceMatrix(EngineInstance, xform);
}

// Retail: 0x00421120
void CMeshHolder::Render(void* camera, unsigned long flags)
{
    DALib::g_Renderer->RenderInstance(camera, EngineInstance, 1.0f, flags, nullptr, nullptr);
}

// Retail: 0x00420fd0
void CMeshHolder::SetPosition(Vector const* position)
{
    DALib::g_Engine->SetInstancePosition(EngineInstance, position);
}

// Retail: 0x00420fb0
const Vector* CMeshHolder::GetPosition() const
{
    return DALib::g_Engine->GetInstancePosition(EngineInstance);
}

// Retail: 0x00420ff0
const Matrix* CMeshHolder::GetOrientation() const
{
    return DALib::g_Engine->GetInstanceOrientation(EngineInstance);
}

// Retail: 0x00421010
void CMeshHolder::SetOrientation(Matrix const* orientation)
{
    DALib::g_Engine->SetInstanceOrientation(EngineInstance, orientation);
}

// Retail: 0x00421070
void CMeshHolder::Update()
{
    DALib::g_Engine->UpdateInstance(EngineInstance, 0, 0.0f);
}

// Retail: 0x004a1af0
void CClientMeshHolder::SetColor(ColorRGBA8 const& colour)
{
    m_InstanceColor.Ambient.r = colour.r / 255.0f;
    m_InstanceColor.Ambient.g = colour.g / 255.0f;
    m_InstanceColor.Ambient.b = colour.b / 255.0f;
    m_InstanceColor.DiffuseAlpha = colour.a / 255.0f;
}

// Retail: 0x0059ec80
bool CClientMeshHolder::LoadFromPath(char const* relPath, char const* materialPath,
                                     bool registerCache)
{
    NameKey name = {};
    name.Name = relPath;
    name.CRC = DACOM_CRC::GetCRC32(relPath);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        if (BindInstance(found))
            AnalyzeBoundInstance();
        DALib::g_Engine->ReleaseHandle(found);
        return HasInstance();
    }

    FileSystemDesc desc;
    desc.Init(relPath, "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == GR_OK)
    {
        SetMaterials(relPath, materialPath);

        long loadedHandle = INVALID_ARCHETYPE_INDEX;
        int* const animIndex = &m_AnimOrArchIndex;
        if (registerCache)
        {
            // Win3DModelCacheClear releases the handle.
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (FindModelCacheEntry(loaded) == nullptr)
                    AppendModelCacheEntry(loaded);
                if (BindInstance(loaded))
                    AnalyzeBoundInstance();
            }
        }
        else
        {
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (BindInstance(loaded))
                    AnalyzeBoundInstance();
                DALib::g_Engine->ReleaseHandle(loaded);
            }
        }
    }

    bool const result = HasInstance();
    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

// Retail: 0x0059e980
bool Win3DModelCachePreload(char const* path, char const* auxPath)
{
    NameKey name = {};
    name.Name = path;
    name.CRC = DACOM_CRC::GetCRC32(path);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // The new cache entry keeps the handle of FindArchetype.
        if (FindModelCacheEntry(found) == nullptr)
        {
            AppendModelCacheEntry(found);
            return true;
        }
        DALib::g_Engine->ReleaseHandle(found);
        return true;
    }

    bool result = false;
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == GR_OK)
    {
        IFileSystem* const filesys = fsOut;
        Archetype::CliMaterialEntry* const material =
            Archetype::ResolveMaterialEntryFromFs(filesys, path, true, DEFAULT_TEXTURE_SIZE_LIMIT);
        Archetype::CliMaterialEntry* const auxMaterial =
            Archetype::ResolveMaterialEntry(auxPath, true, DEFAULT_TEXTURE_SIZE_LIMIT);

        long loadedHandle = INVALID_ARCHETYPE_INDEX;
        int animIndex = CClientMeshHolder::NO_ANIM_SCRIPT;
        if (Archetype::LoadMesh(filesys, &loadedHandle, &animIndex))
        {
            const ArchetypeIndex loaded = loadedHandle;
            if (FindModelCacheEntry(loaded) == nullptr)
                AppendModelCacheEntry(loaded);
            // The previous materials of the entry are overwritten, not released.
            size_t const count = s_Win3DModelCache.size();
            for (size_t index = 0; index < count; ++index)
            {
                if (s_Win3DModelCache[index].ArchHandle == loaded)
                {
                    s_Win3DModelCache[index].MaterialEntry = material;
                    s_Win3DModelCache[index].AuxMaterialEntry = auxMaterial;
                }
            }
            result = true;
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

// Retail: 0x0059e8d0
void Win3DModelCacheClear()
{
    size_t const count = s_Win3DModelCache.size();
    for (size_t index = 0; index < count; ++index)
    {
        Win3DModelCacheEntry& entry = s_Win3DModelCache[index];
        if (entry.ArchHandle != INVALID_ARCHETYPE_INDEX)
        {
            DALib::g_Engine->ReleaseHandle(entry.ArchHandle);
            entry.ArchHandle = INVALID_ARCHETYPE_INDEX;
        }
        Archetype::ReleaseMaterialEntrySlot(&entry.MaterialEntry);
        Archetype::ReleaseMaterialEntrySlot(&entry.AuxMaterialEntry);
    }
    s_Win3DModelCache.clear();
}

// Retail: 0x0059f0d0
bool CClientMeshHolder::QueryAABB(ClientMeshAABB* outAABB)
{
    if (!HasInstance())
        return false;

    ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(EngineInstance);
    DALib::g_Renderer->GetBounds(arch, 1.0f, outAABB->Values);
    DALib::g_Engine->ReleaseHandle(arch);
    return true;
}
