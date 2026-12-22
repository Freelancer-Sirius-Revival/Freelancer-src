// The node library registry: insert, remove, look up, enumerate and clear prototypes, unique
// names, and loading and saving the library. Declared in FXNodeLibrary.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#include "FXNodeLibrary.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Shared.h"
#include "GenericFXObjectBase.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace AlchemyImpl
{
    // The UTF folder of the node library file.
    static const char NODE_LIB_NAME[] = "AlchemyNodeLibrary";

    IGenericFx* NodePrototypeRegistry::Find(unsigned long hash) const
    {
        const auto entry = m_Prototypes.find(hash);
        return entry == m_Prototypes.end() ? nullptr : entry->second.Pointer;
    }

    // The result is GR_OK even when a write fails.
    Genresult NodePrototypeRegistry::Save(IFileSystem* filesys)
    {
        ALEChunk chunk;
        chunk.SetFilesys(filesys);
        chunk.CreateNode(NODE_LIB_NAME);
        chunk.OpenNode(NODE_LIB_NAME);
        chunk.OpenChunk(filesys, NODE_LIB_NAME, true);
        const unsigned long versionBits = ALE_VERSION11_BITS;
        chunk.WriteBytes(&versionBits, sizeof(versionBits));
        const unsigned long count = (unsigned long)m_InsertionOrder.size();
        chunk.WriteBytes(&count, sizeof(count));
        for (IGenericFx* prototype : m_InsertionOrder)
            WriteNodeLibProperties(&chunk, prototype);
        chunk.OpenNode(ALE_LEAVE_NODE);
        chunk.CloseChunk();
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::MakeUniqueName(const char* nameRaw, const char** outRaw)
    {
        // The result is the borrowed original name or g_NodeLibraryResolvedName.
        const char* currentName = nameRaw;
        const char** out = outRaw;
        char base[256];
        char ext[32];
        int suffix = 0;
        while (Find(HashNameCRC(currentName)) != nullptr)
        {
            if (suffix == 0)
            {
                std::strcpy(base, currentName);
                char* hashMark = std::strrchr(base, '#');
                if (hashMark != nullptr)
                {
                    *hashMark = '\0';
                    suffix = MsvcrtAtoi(hashMark + 1);
                }
                const char* dot = std::strrchr(currentName, '.');
                if (dot != nullptr)
                    std::strcpy(ext, dot);
                else
                    ext[0] = '\0';
            }
            unsigned int suffixBits;
            suffixBits = (unsigned int)suffix;
            ++suffixBits;
            suffix = (int)suffixBits;
            std::sprintf(g_NodeLibraryResolvedName, "%s#%d%s", base, suffix, ext);
            currentName = g_NodeLibraryResolvedName;
        }
        *out = currentName;
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::CreateByHash(unsigned long hash, IDAComponent** out)
    {
        IGenericFx* const prototype = Find(hash);
        return prototype == nullptr ? GR_ALE_CREATE_FAIL : prototype->CloneNode(out);
    }

    Genresult NodePrototypeRegistry::FindWithRef(unsigned long hash, IDAComponent** out)
    {
        IGenericFx* const prototype = Find(hash);
        if (prototype == nullptr)
            return GR_ALE_CREATE_FAIL;
        prototype->AddRef();
        *out = prototype;
        return GR_OK;
    }

    // An existing hash keeps its prototype and leaves outHash untouched, even on a name collision.
    Genresult NodePrototypeRegistry::Insert(IFxNodeLibrary* library, const char* name,
                                             IDAComponent* node, unsigned long* outHash)
    {
        const unsigned long hash = library->HashNodeName(name);
        ComReference<IDAComponent> existing;
        library->FindNodeByHash(hash, &existing.Pointer);
        if (existing.Pointer != nullptr)
        {
            const char* existingName;
            AsFXNode(existing.Pointer)->GetInstanceName(&existingName);
            if (std::strcmp(existingName, name) != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      __FILE__, __LINE__, "Different name generates same Hash");
            }
            return GR_OK;
        }

        AsFXNode(node)->SetInstanceName(name);
        if (outHash != nullptr)
            *outHash = hash;
        IGenericFx* const prototype = AsFXNode(node);
        if (!m_Prototypes.emplace(hash, ComReference<IGenericFx>(prototype)).second)
            return GR_GENERIC;
        m_InsertionOrder.push_back(prototype);
        return GR_OK;
    }

    // Hash 0 cannot be removed.
    Genresult NodePrototypeRegistry::Remove(unsigned long hash)
    {
        const auto entry = m_Prototypes.find(hash);
        if (entry == m_Prototypes.end() || hash == 0)
            return GR_GENERIC;
        m_InsertionOrder.erase(std::find(m_InsertionOrder.begin(), m_InsertionOrder.end(), entry->second.Pointer));
        m_Prototypes.erase(entry);
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::Enumerate(NodeLibraryEnumCallback callback, void* context)
    {
        for (IGenericFx* prototype : m_InsertionOrder)
        {
            if (callback(prototype, context) != 0)
                break;
        }
        return GR_OK;
    }

    void NodePrototypeRegistry::Clear()
    {
        m_InsertionOrder.clear();
        m_Prototypes.clear();
    }

    // The shared embedded/standalone loader retains one IFxNode and
    // its property set until insertion. Header failures close without leaving;
    // record failures leave then close. EH only closes, after releasing owners.
    // Retail: 0x06228b90
    Genresult NodePrototypeRegistry::Load(IFxNodeLibrary* library, IFileSystem* filesys)
    {
        if (filesys->OpenNode(NODE_LIB_NAME) == 0)
            return GR_ALE_LOAD_FAIL;

        ALEChunk chunk;
        chunk.OpenChunk(filesys, NODE_LIB_NAME, false);
        unsigned long versionBits = 0;
        int count = 0;
        if (chunk.ReadBytes(&versionBits, sizeof(versionBits)) < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }
        Genresult result = chunk.ReadBytes(&count, sizeof(count));
        if (result < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }

        for (int index = 0; index < count; ++index)
        {
            char name[ALE_NAME_MAX];
            result = chunk.ReadString(name, sizeof(name));
            if (result < 0)
                break;
            FixColideFieldAlias(name);

            ComReference<IDAComponent> created;
            ComReference<IGenericFx> fx;
            ComponentDesc desc;
            desc.Size = sizeof(desc);
            desc.InterfaceName = name;
            result = DACOM_Acquire()->CreateInstance(
                &desc, reinterpret_cast<void**>(&created.Pointer));
            if (result < 0)
            {
                const std::string message = std::string("Unable to create instance of node \"") +
                    name + "\". Aborting node library load.\n";
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      __FILE__, __LINE__, message.c_str());
                break;
            }

            result = created.Pointer->QueryInterface(
                IID_IFxNode, reinterpret_cast<void**>(&fx.Pointer));
            if (result < 0)
            {
                const std::string message = std::string("DACOM class \"") + name +
                    "\" does not implement IFxNode. Aborting node library load.\n";
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      __FILE__, __LINE__, message.c_str());
                break;
            }

            ComReference<IFxNodePropertySet> set;
            fx.Pointer->GetPropertySet(&set.Pointer);
            ReadNodeLibProperties(&chunk, set.Pointer, versionBits);
            const char* currentName = nullptr;
            set.Pointer->GetPropName(NODE_NAME_HASH, &currentName);
            if (currentName == nullptr || currentName[0] == '\0')
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      __FILE__, __LINE__, "This node has empty name. Alchemy give new name for this node.");
                currentName = "unnamed";
                unsigned long suffix = 0;
                while (Find(library->HashNodeName(currentName)) != nullptr)
                {
                    // The inline loader starts from the fixed literal "unnamed":
                    // every collision retains this base and an empty extension.
                    // Unsigned increment wraps the counter at 32 bits.
                    ++suffix;
                    std::sprintf(g_ResolvedName, "unnamed#%d", (int)suffix);
                    currentName = g_ResolvedName;
                }
                set.Pointer->SetPropName(NODE_NAME_HASH, currentName);
                set.Pointer->GetPropName(NODE_NAME_HASH, &currentName);
            }
            result = library->InsertNode(currentName, fx.Pointer, nullptr);
        }
        filesys->OpenNode(ALE_LEAVE_NODE);
        chunk.CloseChunk();
        return result;
    }

    // Retail: 0x0622afe0
    Genresult DACOM_API CFXNodeLibrary::QueryInterface(const char* iid, void** out)
    {
        // A 2-entry IID table of "1.11_IFxNodeLibrary" and "1.11_IDAComponent", both at
        // offset 0.
        if (Iids::EqualNoNullTest(iid, IID_IFxNodeLibrary) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IFxNodeLibrary*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0622b0a0
    unsigned long DACOM_API CFXNodeLibrary::Release()
    {
        // The decrement is guarded against underflow, and the count is re-armed to 1
        // before the teardown.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Retail: 0x06228b90
    Genresult DACOM_API CFXNodeLibrary::LoadNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Load(this, filesys);
    }

    // Retail: 0x062281c0
    Genresult DACOM_API CFXNodeLibrary::SaveNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Save(filesys);
    }

    // Retail: 0x062274b0
    Genresult DACOM_API CFXNodeLibrary::InsertNode(const char* name, IDAComponent* node,
                                                       unsigned long* outHash)
    {
        return m_NodeRegistry.Insert(this, name, node, outHash);
    }

    // Retail: 0x06227680
    Genresult DACOM_API CFXNodeLibrary::RemoveNodeByHash(unsigned long hash)
    {
        return m_NodeRegistry.Remove(hash);
    }

    // Retail: 0x06228b00
    Genresult DACOM_API CFXNodeLibrary::EnumerateNodes(NodeLibraryEnumCallback callback, void* context)
    {
        return m_NodeRegistry.Enumerate(callback, context);
    }

    // Retail: 0x062273c0
    Genresult DACOM_API CFXNodeLibrary::ClearNodeLibrary()
    {
        m_NodeRegistry.Clear();
        return GR_OK;
    }

    // Retail: 0x062277e0
    Genresult DACOM_API CFXNodeLibrary::MakeUniqueName(const char* name, const char** out)
    {
        return m_NodeRegistry.MakeUniqueName(name, out);
    }

    // Retail: 0x06227710
    Genresult DACOM_API CFXNodeLibrary::CreateNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.CreateByHash(hash, out);
    }

    // Retail: 0x06227770
    Genresult DACOM_API CFXNodeLibrary::FindNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.FindWithRef(hash, out);
    }

} // namespace AlchemyImpl
