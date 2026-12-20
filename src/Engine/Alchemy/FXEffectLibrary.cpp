// The method bodies of CFXEffectLibrary: the archetype registry, ALE load and save, and effect
// instantiation. Declared in FXEffectLibrary.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#include "FXEffectLibrary.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Shared.h"
#include "FXEffectArchetype.h"
#include "FXEffectObject.h"
#include "Decomp/BitCast.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // The UTF folder of the effect library file.
    static const char ALE_NODE_NAME[] = "ALEffectLib";

    CFXEffectLibrary::~CFXEffectLibrary() noexcept(false)
    {
        DetachEffectList();
    }

    // Retail: 0x062229f0
    Genresult DACOM_API CFXEffectLibrary::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxEffectLibrary) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffectLibrary*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06222ab0
    unsigned long DACOM_API CFXEffectLibrary::Release()
    {
        // The decrement saturates at 0, and the count is set back to 1 before the map
        // teardown and operator delete.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CFXEffectLibrary();
        ::operator delete(this);
        return 0;
    }

    // Retail: 0x0621fd30
    Genresult DACOM_API CFXEffectLibrary::BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary)
    {
        g_EffectAlchemy = alchemy;
        g_EffectNodeLibrary = nodeLibrary;
        return GR_OK;
    }

    // The unsigned-key map owns archetypes; each stable map
    // record also carries borrowed Next/Prev links for insertion-order iteration.
    // Temporary smart-pointer copies preserve the individual reference calls.
    // Retail: 0x0621fd50
    Genresult DACOM_API CFXEffectLibrary::InsertArchetype(IFxEffectArchetype* archetype,
                                                          unsigned long* outHash)
    {
        const unsigned long hash = g_EffectAlchemy->HashNodeName(archetype->GetName());
        ComReference<IFxEffectArchetype> existing;
        if (FindByHash(hash, &existing.Pointer) >= 0)
        {
            const char* newName = archetype->GetName();
            const char* existingName = existing.Pointer->GetName();
            if (std::strcmp(existingName, newName) != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      __FILE__, __LINE__, "Different name generates same Hash");
            }
            return GR_GENERIC;
        }
        if (outHash != nullptr)
            *outHash = hash;
        ALELibEntry* inserted = nullptr;
        {
            ComReference<IFxEffectArchetype> owner(archetype);
            {
                ALELibEntry pair(owner);
                ArchetypeMap::iterator position = m_Entries->lower_bound(hash);
                if (position == m_Entries->end() || position->first != hash)
                {
                    ArchetypeMap::iterator entry = m_Entries->emplace_hint(position, hash, pair);
                    inserted = &entry->second;
                }
            }
        }
        if (inserted == nullptr)
            return GR_GENERIC;
        inserted->Next = nullptr;
        if (m_Tail != nullptr)
        {
            m_Tail->Next = inserted;
            inserted->Prev = m_Tail;
        }
        else
        {
            inserted->Prev = nullptr;
            m_Head = inserted;
        }
        m_Tail = inserted;
        ++m_EntryCount;
        return GR_OK;
    }

    // Retail: 0x0621ff90
    Genresult DACOM_API CFXEffectLibrary::RemoveByHash(unsigned long hash)
    {
        ArchetypeMap::iterator found = m_Entries->find(hash);
        if (found == m_Entries->end())
            return GR_GENERIC;
        ALELibEntry* entry = &found->second;
        ALELibEntry* prev = entry->Prev;
        ALELibEntry* next = entry->Next;
        if (prev != nullptr)
            prev->Next = next;
        else
            m_Head = next;
        if (next != nullptr)
            next->Prev = prev;
        else
            m_Tail = prev;
        entry->Prev = nullptr;
        entry->Next = nullptr;
        {
            ArchetypeMap::node_type removed = m_Entries->extract(found);
            removed.mapped().Reference.Reset();
        }
        --m_EntryCount;
        return GR_OK;
    }

    // The new effect comes FIRST, then FindByHash(key as a raw dword). A failure releases
    // the archetype if one came back and the new effect, and returns GR_ALE_CREATE_FAIL.
    // Otherwise the effect is initialised from {8, "FxEffect", archetype, rootParent}; if out
    // is not null, *out = effect, whatever the result is; the archetype reference is released
    // and the result returned.
    // Retail: 0x06220020
    Genresult DACOM_API CFXEffectLibrary::CreateEffect(IDAComponent* rootParent, void* key, IFxEffect** out)
    {
        CFXEffectObject* const effect = new CFXEffectObject();
        IFxEffectArchetype* archetype = nullptr;
        const unsigned long hash = (unsigned long)reinterpret_cast<unsigned int>(key);
        if (FindByHash(hash, &archetype) != GR_OK)
        {
            if (archetype != nullptr)
                archetype->Release();
            // An effect name the loaded .ale files do not define leaves the new effect unused.
            effect->Release();
            return GR_ALE_CREATE_FAIL;
        }

        FXEffectCreateDesc desc;
        desc.Size = sizeof(ComponentDesc);
        desc.InterfaceName = "FxEffect";
        desc.Archetype = archetype;
        desc.RootParent = rootParent;
        const Genresult result = effect->Initialize(&desc);
        if (out != nullptr)
            *out = effect;
        if (archetype != nullptr)
            archetype->Release();
        return result;
    }

    // Write archetypes in insertion order. Individual write failures leave the result at GR_OK.
    // Retail: 0x06220140
    Genresult DACOM_API CFXEffectLibrary::SaveALE(IFileSystem* filesys)
    {
        ALEChunk chunk;
        chunk.SetFilesys(filesys);
        chunk.CreateNode(ALE_NODE_NAME);
        chunk.OpenNode(ALE_NODE_NAME);
        chunk.OpenChunk(filesys, ALE_NODE_NAME, 1);
        const unsigned long versionBits = ALE_VERSION11_BITS;
        chunk.WriteBytes(&versionBits, sizeof(versionBits));
        chunk.WriteBytes(&m_EntryCount, sizeof(m_EntryCount));
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            IFxEffectArchetype* archetype = entry->Reference.Pointer;
            chunk.WriteString(archetype->GetName());
            unsigned char header16[16];
            archetype->GetHeader16(header16);
            chunk.WriteBytes(header16, 12);
            chunk.WriteBytes(header16 + 12, 4);
            unsigned long recCount = archetype->GetRec16Count();
            chunk.WriteBytes(&recCount, sizeof(recCount));
            for (long index = 0; index < (long)recCount; ++index)
            {
                ALERec16 rec;
                archetype->GetRec16((unsigned long)index, &rec);
                chunk.WriteBytes(&rec, sizeof(rec));
            }
            recCount = archetype->GetRec8Count();
            chunk.WriteBytes(&recCount, sizeof(recCount));
            for (long index = 0; index < (long)recCount; ++index)
            {
                ALERec8 rec;
                archetype->GetRec8((unsigned long)index, &rec);
                chunk.WriteBytes(&rec, sizeof(rec));
            }
            entry = entry->Next;
        }
        chunk.OpenNode(ALE_LEAVE_NODE);
        chunk.CloseChunk();
        return GR_OK;
    }

    // Failed header reads close only; failed record-count reads
    // take the successful leave/close epilogue. Neither path releases the current
    // archetype. Its construction EH owns storage only until construction ends.
    // Retail: 0x06220310
    Genresult DACOM_API CFXEffectLibrary::LoadALE(IFileSystem* filesys)
    {
        if (filesys->OpenNode(ALE_NODE_NAME) == 0)
            return GR_ALE_LOAD_FAIL;

        ALEChunk chunk;
        chunk.OpenChunk(filesys, ALE_NODE_NAME, 0);
        unsigned long versionBits = 0;
        long count = 0;
        if (chunk.ReadBytes(&versionBits, sizeof(versionBits)) < 0 || chunk.ReadBytes(&count, sizeof(count)) < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }

        const float version = BitCast<float>(versionBits);
        const float threshold = BitCast<float>(ALE_VERSION11_BITS);

        for (long index = 0; index < count; ++index)
        {
            CFXEffectArchetype* const archetype = new (std::nothrow) CFXEffectArchetype();
            char name[ALE_NAME_MAX];
            if (chunk.ReadString(name, ALE_NAME_MAX) < 0)
            {
                archetype->Release();
                continue;
            }
            archetype->SetName(name);

            unsigned char header16[16];
            // Less or unordered skips the two header reads.
            if (version >= threshold)
            {
                if (chunk.ReadBytes(header16, 12) < 0 || chunk.ReadBytes(header16 + 12, 4) < 0)
                {
                    chunk.CloseChunk();
                    return GR_ALE_LOAD_FAIL;
                }
            }
            else
            {
                std::memset(header16, 0, sizeof(header16));
            }
            archetype->SetHeader16(header16);

            long recCount = 0;
            if (chunk.ReadBytes(&recCount, sizeof(recCount)) < 0)
                break;
            for (long recIndex = 0; recIndex < recCount; ++recIndex)
            {
                ALERec16 rec;
                if (chunk.ReadBytes(&rec, sizeof(rec)) < 0)
                    break;
                archetype->AddRec16(&rec, nullptr, rec.ID);
            }

            if (chunk.ReadBytes(&recCount, sizeof(recCount)) < 0)
                break;
            for (long recIndex = 0; recIndex < recCount; ++recIndex)
            {
                ALERec8 rec;
                if (chunk.ReadBytes(&rec, sizeof(rec)) < 0)
                    break;
                archetype->AddRec8(&rec);
            }
            InsertArchetype(archetype, nullptr);
            archetype->Release();
        }

        filesys->OpenNode(ALE_LEAVE_NODE);
        chunk.CloseChunk();
        return GR_OK;
    }

    // Retail: 0x06220600
    Genresult DACOM_API CFXEffectLibrary::ClearEffects()
    {
        m_EntryCount = 0;
        ClearEffectList();
        return GR_OK;
    }

    // A nonzero callback result stops enumeration and still returns GR_OK.
    // Retail: 0x062206d0
    Genresult DACOM_API CFXEffectLibrary::EnumerateArchetypes(EffectLibraryEnumCallback callback,
                                                            void* context)
    {
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            if (callback(entry->Reference.Pointer, context) != 0)
                break;
            entry = entry->Next;
        }
        return GR_OK;
    }

    // A miss returns GR_GENERIC with *out untouched. A hit sets *out to the archetype, then
    // AddRefs it and returns GR_OK.
    // Retail: 0x06220760
    Genresult DACOM_API CFXEffectLibrary::FindByHash(unsigned long hash, IFxEffectArchetype** out)
    {
        ArchetypeMap::iterator entry = m_Entries->find(hash);
        if (entry == m_Entries->end())
            return GR_GENERIC;
        IFxEffectArchetype* found = entry->second.Reference.Pointer;
        *out = found;
        found->AddRef();
        return GR_OK;
    }

    // Return the original name or a borrowed pointer into the shared suffix buffer.
    // Retail: 0x06220840
    Genresult DACOM_API CFXEffectLibrary::MakeUniqueName(const char* name, const char** out)
    {
        const char* currentName = name;
        char base[0x100];
        char ext[0x20];
        int suffix = 0;
        while (ContainsHash(HashNameCRC(currentName)))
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
            // The counter wraps at 32 bits; unsigned avoids signed overflow.
            unsigned int suffixBits;
            suffixBits = (unsigned int)suffix;
            ++suffixBits;
            suffix = (int)suffixBits;
            std::sprintf(g_EffectResolvedName, "%s#%d%s", base, suffix, ext);
            currentName = g_EffectResolvedName;
        }
        *out = currentName;
        return GR_OK;
    }

    // Retail: 0x06220950
    Genresult DACOM_API CFXEffectLibrary::RemapAllRec16FieldD(unsigned long oldID,
                                                               unsigned long newID)
    {
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            entry->Reference.Pointer->RemapRec16FieldD(oldID, newID);
            entry = entry->Next;
        }
        return GR_OK;
    }

    unsigned char CFXEffectLibrary::ContainsHash(unsigned long hash) const
    {
        return m_Entries->find(hash) != m_Entries->end() ? 1 : 0;
    }

    void CFXEffectLibrary::DetachEffectList()
    {
        while (m_Head != nullptr)
        {
            ALELibEntry* entry = m_Head;
            m_Head = entry->Next;
            entry->Next = nullptr;
            entry->Prev = nullptr;
        }
        m_Head = nullptr;
        m_Tail = nullptr;
    }

    // Release archetypes in descending hash order before erasing the map entries.
    void CFXEffectLibrary::ClearMapEntries(ArchetypeMap* storage)
    {
        for (ArchetypeMap::reverse_iterator entry = storage->rbegin();
             entry != storage->rend(); ++entry)
        {
            entry->second.Reference.Reset();
        }
        storage->clear();
    }

    void CFXEffectLibrary::DestroyMapStorage(ArchetypeMap* storage)
    {
        ClearMapEntries(storage);
        delete storage;
        m_Entries = nullptr;
    }

    void CFXEffectLibrary::ClearEffectList()
    {
        DetachEffectList();
        ClearMapEntries(m_Entries);
    }

} // namespace AlchemyImpl
