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

#include <wrl/client.h>

// The per-archetype wrapper: the VWireData blob and a reference count.
class CVmeshWireInstance final : public CCountedComponent<CVmeshWireInstance, IVMeshWire>
{
private:
    std::unique_ptr<unsigned char[]> m_Leaf;     // the whole VWireData leaf
    VmeshDataID m_DataID;

    VwireDataHeader* Wire() const { return reinterpret_cast<VwireDataHeader*>(m_Leaf.get()); }

public:
    CVmeshWireInstance(std::unique_ptr<unsigned char[]> leaf, const VmeshDataID& dataID)
        : m_Leaf(std::move(leaf)), m_DataID(dataID)
    {
    }

    // Retail: 0x06c304f0
    IDAComponent* FindInterface(const char* iid)
    {
        return std::strcmp(iid, IID_IVMeshWire) == 0 ? this : nullptr;
    }

    // Retail: 0x06c2f7d0
    void* DACOM_API GetWireData() const override
    {
        return m_Leaf.get();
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
                                            Wire()->IndexArray(), Wire()->Count);
        g_Services.IndexBuffer->SelectIB(scratchIB, Wire()->IBBias + listing.BaseVertex, 0, 0);
        IRPDraw* draw = g_Services.Draw;
        return draw->DrawIndexedPrimitive(D3DPT_LINELIST, 0, Wire()->NumVertices, startIndex, Wire()->Count);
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
    std::map<ArchetypeIndex, Microsoft::WRL::ComPtr<CVmeshWireInstance>> m_Archetypes;

public:
    // IEngineComponent, also as IAggregateComponent.
    // Retail: 0x06c305f0
    IDAComponent* FindInterface(const char* iid)
    {
        if (std::strcmp(iid, IID_IEngineComponent) == 0 || std::strcmp(iid, IID_IAggregateComponent) == 0)
            return this;
        return nullptr;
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

int DACOM_API CFVMeshWire::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    const int result = fileSystem->OpenNode("VMeshWire");
    if (result == 0)
        return result;

    FileSystemDesc desc;
    desc.Init("VWireData", "FileSystem");
    std::unique_ptr<unsigned char[]> leaf;
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle != (int)NO_FILE_HANDLE)
    {
        const unsigned long size = fileSystem->GetSize((unsigned long)handle, 0);
        leaf.reset(new unsigned char[size]);
        unsigned long readCount = 0;
        if (fileSystem->Read((unsigned long)handle, leaf.get(), size, &readCount, 0) == 0 ||
            !WireDataFits(leaf.get(), size))
            leaf.reset();
        fileSystem->CloseFile((unsigned long)handle);
    }
    if (leaf == nullptr)
    {
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                "couldnt load vmeshwire persistant wire_data; bad version?");
        fileSystem->OpenNode("..");
        return 0;
    }

    const VmeshDataID dataID =
        VMeshDataIDForPart(fileSystem, reinterpret_cast<const VwireDataHeader*>(leaf.get())->CRC);
    if (result >= 0)
        m_Archetypes[archetype].Attach(new CVmeshWireInstance(std::move(leaf), dataID));
    fileSystem->OpenNode("..");
    return result;
}

// The copy shares the lines of the old archetype.
// Retail: 0x06c2fa20
int DACOM_API CFVMeshWire::DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype)
{
    const auto found = m_Archetypes.find(oldArchetype);
    if (found != m_Archetypes.end())
        m_Archetypes[newArchetype] = found->second;
    return 0;
}

// Retail: 0x06c2f900
int DACOM_API CFVMeshWire::DestroyArchetype(ArchetypeIndex archetype)
{
    m_Archetypes.erase(archetype);
    return 0;
}

// The caller releases the object. On an error *out is unchanged.
// Retail: 0x06c2fac0
int DACOM_API CFVMeshWire::QueryArchetype(ArchetypeIndex archetype, const char* name, void** out)
{
    if (std::strcmp(name, IID_IVMeshWire) != 0)
        return -1;
    const auto found = m_Archetypes.find(archetype);
    if (found == m_Archetypes.end())
        return -1;
    *out = found->second.Get();
    found->second->AddRef();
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
