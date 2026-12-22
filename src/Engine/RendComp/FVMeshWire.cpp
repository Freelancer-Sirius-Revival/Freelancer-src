// The VMeshWire component: archetypes that hold the wire (line) data of a mesh and draw it
// as lines through IRPDraw.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMeshWire.cpp.

#include "RendCompInternal.h"
#include "Render/IMesh.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <utility>

// The per-archetype wrapper: the VWireData blob and a reference count.
class CVmeshWireInstance final : public CCountedComponent<CVmeshWireInstance, IVMeshWire>
{
private:
    VwireDataHeader* m_Blob;     // the whole VWireData leaf, owned

public:
    explicit CVmeshWireInstance(VwireDataHeader* blob) : m_Blob(blob) {}
    ~CVmeshWireInstance() { delete[] reinterpret_cast<unsigned char*>(m_Blob); }

    // Retail: 0x06c304f0
    IDAComponent* FindInterface(const char* iid)
    {
        return std::strcmp(iid, IID_IVMeshWire) == 0 ? this : nullptr;
    }

    // Retail: 0x06c2f7d0
    void* DACOM_API GetWireData() override
    {
        return m_Blob;
    }

    // Use the shared mesh vertices with the wire's own indices in the scratch buffer.
    int DACOM_API Draw() override
    {
        NameKey key;
        key.Name = nullptr;
        key.CRC = m_Blob->CRC;
        VmeshData* data = VMeshDataFind(&key);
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

    // The VMeshData header for the blob's CRC, or 0.
    // Retail: 0x06c2f7e0
    void* DACOM_API GetMeshData() override
    {
        NameKey key;
        key.Name = nullptr;
        key.CRC = m_Blob->CRC;
        VmeshData* data = VMeshDataFind(&key);
        if (data == nullptr)
            return nullptr;
        return data->Header;
    }
};

// The VMeshWire engine component: a map from archetype to its wire wrapper.
class CFVMeshWire final : public CAggregatedComponent<CFVMeshWire, IEngineComponent>
{
private:
    // Stored instances retain their own references.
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

    // Erases the key; its value is released.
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

    // Empty. Returns 0.
    // Retail: 0x06c2fb50
    int DACOM_API DestroyInstance(InstanceIndex /*Instance*/) override
    {
        return 0;
    }

    // Empty. Returns 0.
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

// The wrapper owns the entire VWireData leaf. A failed read, or a leaf shorter than its header
// and the indices it counts, leaves the VMeshWire node open.
int DACOM_API CFVMeshWire::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    IFileSystem* file = fileSystem;
    const int result = file->OpenNode("VMeshWire");
    if (result == 0)
        return result;

    FileSystemDesc desc;
    desc.Init("VWireData", "FileSystem");
    unsigned char* blob = nullptr;
    int read = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != (int)NO_FILE_HANDLE)
    {
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        unsigned char* buffer = new unsigned char[size];
        unsigned long readCount = 0;
        read = file->Read((unsigned long)handle, buffer, size, &readCount, 0);
        if (read != 0 &&
            (size < sizeof(VwireDataHeader) ||
             size < sizeof(VwireDataHeader) +
                        (unsigned long)reinterpret_cast<const VwireDataHeader*>(buffer)->Count *
                            sizeof(unsigned short)))
            read = 0;
        if (read != 0)
            blob = buffer;
        else
            delete[] buffer;
        file->CloseFile((unsigned long)handle);
    }
    if (read == 0)
    {
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                "couldnt load vmeshwire persistant wire_data; bad version?");
        return 0;
    }

    CVmeshWireInstance* wire = new CVmeshWireInstance(reinterpret_cast<VwireDataHeader*>(blob));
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

// Look up the OLD archetype; on a hit the NEW key shares its wrapper
// (the previous value released, the shared one AddRef'd). The blob is not copied. Returns 0 on
// either path.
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

// A present key is erased (its wrapper released). Returns 0.
// Retail: 0x06c2f900
int DACOM_API CFVMeshWire::DestroyArchetype(ArchetypeIndex archetype)
{
    EraseArchetype((int)((intptr_t)archetype));
    return 0;
}

// Only "1.11_IVMeshWire" (exact 16-byte compare); a
// wrong IID or an unknown archetype returns -1 with out untouched. A hit AddRefs the wrapper.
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

// The instance's archetype (INVALID_ARCHETYPE_INDEX -> -1), the handle released again, then
// this component's own QueryArchetype.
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
