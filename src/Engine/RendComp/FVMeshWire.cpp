// The VMeshWire component: keeps the lines of a mesh and draws them.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMeshWire.cpp.

#include "RendCompInternal.h"
#include "Render/IMesh.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <utility>

// The per-archetype wrapper: the VWireData blob and a reference count.
class CVmeshWireInstance final : public CCountedComponent<CVmeshWireInstance, IVMeshWire>
{
private:
    VwireDataHeader* m_Blob;     // the whole VWireData leaf, owned
    VmeshDataID m_DataID;

public:
    CVmeshWireInstance(VwireDataHeader* blob, const VmeshDataID& dataID) : m_Blob(blob), m_DataID(dataID) {}
    ~CVmeshWireInstance() { delete[] reinterpret_cast<unsigned char*>(m_Blob); }

    // Retail: 0x06c304f0
    IDAComponent* FindInterface(const char* iid)
    {
        return std::strcmp(iid, IID_IVMeshWire) == 0 ? this : nullptr;
    }

    // Retail: 0x06c2f7d0
    void* DACOM_API GetWireData() const override
    {
        return m_Blob;
    }

    // Uses the vertices of the mesh data and its own indices.
    int DACOM_API Draw() override
    {
        VmeshData const* data = VMeshDataFind(m_DataID);
        if (data == nullptr)
            return GR_NOT_FOUND;
        VmeshGroup* group = data->Group;
        if (group == nullptr)
            return -1;
        if (group->EnsureVB() < 0)
            return -1;
        VBListing listing;
        listing.VertexBuffer = data->VertexBuffer;
        listing.Fvf = data->Fvf;
        listing.BaseVertex = data->BaseVertex;
        unsigned int startIndex = 0;
        void* const scratchIB = (void*)((intptr_t)-1);
        g_Services.IndexBuffer->CopyIndices(scratchIB, &startIndex,
                                   m_Blob->IndexArray(),
                                   m_Blob->Count);
        g_Services.IndexBuffer->SelectIB(scratchIB, m_Blob->IBBias + listing.BaseVertex, 0, 0);
        IRPDraw* draw = g_Services.Draw;
        return draw->DrawIndexedPrimitive(D3DPT_LINELIST, 0, m_Blob->NumVertices, startIndex, m_Blob->Count);
    }

    // Null when the mesh data is not loaded.
    // Retail: 0x06c2f7e0
    void* DACOM_API GetMeshData() const override
    {
        VmeshData const* data = VMeshDataFind(m_DataID);
        if (data == nullptr)
            return nullptr;
        return data->Header;
    }
};

// The VMeshWire engine component: a map from archetype to its wire wrapper.
class CFVMeshWire final : public CAggregatedComponent<CFVMeshWire, IEngineComponent>
{
private:
    // The map holds references.
    std::map<int, CVmeshWireInstance*> m_Archetypes;

public:
    ~CFVMeshWire() { ClearArchetypes(); }

    // IEngineComponent, also as IAggregateComponent.
    // Retail: 0x06c305f0
    IDAComponent* FindInterface(const char* iid)
    {
        if (std::strcmp(iid, IID_IEngineComponent) == 0 || std::strcmp(iid, IID_IAggregateComponent) == 0)
            return this;
        return nullptr;
    }

    // Releases every value, then drops the nodes.
    void ClearArchetypes()
    {
        std::map<int, CVmeshWireInstance*>::iterator it = m_Archetypes.begin();
        while (it != m_Archetypes.end())
        {
            if (it->second != nullptr)
                it->second->Release();
            ++it;
        }
        m_Archetypes.clear();
    }

    void EraseArchetype(int key)
    {
        std::map<int, CVmeshWireInstance*>::iterator it = m_Archetypes.find(key);
        if (it == m_Archetypes.end())
            return;
        if (it->second != nullptr)
            it->second->Release();
        m_Archetypes.erase(it);
    }

    // Retail: 0x06c2f5e0
    int DACOM_API Initialize() override
    {
        return 0;
    }

    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) override;

    // Retail: 0x06c2fb40
    int DACOM_API CreateInstance(InstanceIndex /*Instance*/, ArchetypeIndex /*Archetype*/) override
    {
        return 0;
    }

    // Retail: 0x06c2fb50
    int DACOM_API DestroyInstance(InstanceIndex /*Instance*/) override
    {
        return 0;
    }

    // Retail: 0x06c2da60
    int DACOM_API UpdateInstance(InstanceIndex /*Instance*/, float /*deltaSeconds*/) override
    {
        return 0;
    }

    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;

    // Retail: 0x06c2fb50
    int DACOM_API Notify(float /*deltaSeconds*/) override
    {
        return 0;
    }
};

// Helpers local to this file.
namespace
{
    // Whether the leaf has its header and all indices that the header counts.
    bool WireDataFits(const unsigned char* leaf, unsigned long size)
    {
        if (size < sizeof(VwireDataHeader))
            return false;
        const unsigned long count = reinterpret_cast<const VwireDataHeader*>(leaf)->Count;
        return size >= sizeof(VwireDataHeader) + count * sizeof(unsigned short);
    }
} // namespace

// When the leaf is missing or damaged, the VMeshWire node stays open.
int DACOM_API CFVMeshWire::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    IFileSystem* file = fileSystem;
    const int result = file->OpenNode("VMeshWire");
    if (result == 0)
        return result;

    FileSystemDesc desc;
    desc.Init("VWireData", "FileSystem");
    std::unique_ptr<unsigned char[]> blob;
    const int handle = file->OpenByDesc(&desc);
    if (handle != (int)NO_FILE_HANDLE)
    {
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        blob.reset(new unsigned char[size]);
        unsigned long readCount = 0;
        if (file->Read((unsigned long)handle, blob.get(), size, &readCount, 0) == 0 ||
            !WireDataFits(blob.get(), size))
            blob.reset();
        file->CloseFile((unsigned long)handle);
    }
    if (blob == nullptr)
    {
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                "couldnt load vmeshwire persistant wire_data; bad version?");
        return 0;
    }

    // The wrapper deletes the leaf.
    VwireDataHeader* header = reinterpret_cast<VwireDataHeader*>(blob.release());
    CVmeshWireInstance* wire =
        new CVmeshWireInstance(header, VMeshDataIDForPart(file, header->CRC));
    if (result >= 0)
    {
        const int key = (int)((intptr_t)archetype);
        std::pair<std::map<int, CVmeshWireInstance*>::iterator, bool> inserted =
            m_Archetypes.insert(std::make_pair(key, static_cast<CVmeshWireInstance*>(nullptr)));
        CVmeshWireInstance*& slot = inserted.first->second;
        if (slot != wire)
        {
            if (slot != nullptr)
                slot->Release();
            slot = wire;
            wire->AddRef();
        }
    }
    wire->Release();
    file->OpenNode("..");
    return result;
}

// The copy shares the lines of the old archetype.
// Retail: 0x06c2fa20
int DACOM_API CFVMeshWire::DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype)
{
    const int oldKey = (int)((intptr_t)oldArchetype);
    std::map<int, CVmeshWireInstance*>::iterator found = m_Archetypes.find(oldKey);
    if (found == m_Archetypes.end())
        return 0;
    CVmeshWireInstance* shared = found->second;
    const int newKey = (int)((intptr_t)newArchetype);
    std::pair<std::map<int, CVmeshWireInstance*>::iterator, bool> inserted =
        m_Archetypes.insert(std::make_pair(newKey, static_cast<CVmeshWireInstance*>(nullptr)));
    CVmeshWireInstance*& slot = inserted.first->second;
    if (slot != nullptr)
        slot->Release();
    slot = shared;
    if (shared != nullptr)
        shared->AddRef();
    return 0;
}

// Retail: 0x06c2f900
int DACOM_API CFVMeshWire::DestroyArchetype(ArchetypeIndex archetype)
{
    EraseArchetype((int)((intptr_t)archetype));
    return 0;
}

// The caller releases the object. On an error *out is unchanged.
// Retail: 0x06c2fac0
int DACOM_API CFVMeshWire::QueryArchetype(ArchetypeIndex archetype, const char* name, void** out)
{
    if (std::strcmp(name, IID_IVMeshWire) != 0)
        return -1;
    std::map<int, CVmeshWireInstance*>::iterator found =
        m_Archetypes.find((int)((intptr_t)archetype));
    if (found == m_Archetypes.end())
        return -1;
    found->second->AddRef();
    *out = found->second;
    return 0;
}

// Retail: 0x06c2fb60
int DACOM_API CFVMeshWire::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    ArchetypeIndex archetype = g_Services.Engine->GetInstanceArchetype(instance);
    if (archetype == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Services.Engine->ReleaseHandle(archetype);
    return QueryArchetype(archetype, iid, out);
}

// Retail: 0x06c2f490
void RegisterVMeshWire()
{
    RegisterComponentFactory<CComponentFactoryOf<CFVMeshWire, IEngineComponent, EngineComponentDesc>>(
        NAME_VMESH_WIRE, DACOM_REGISTER_PRIORITY_HIGHER);
}
