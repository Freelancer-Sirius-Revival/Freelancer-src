// The client's material cache, keyed by the CRC of the file path, and the observer that lights a
// room's objects while the material batcher draws them.
//
// Retail: freelancer.exe, Client\cmn\MaterialLib.cpp.

#include "MaterialLib.h"

#include "Core/PerfOptions.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "DALib/DALib.h"
#include "GameFlow/RoomControl.h"
#include "ReadFile/ReadFile.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <windows.h>

namespace Archetype
{
    struct CliMaterialEntry
    {
        unsigned long PathCRC;
        int TextureID;
        int MaterialID;
        void* MeshHandle;
        void* MatAnimHandle;
        int RefCount;

        void Init(char const* path);
    };

    namespace
    {
        // TextureID and MaterialID without a loaded group.
        const int NO_TEXTURE_GROUP = -1;
        const int NO_MATERIAL_GROUP = -1;

        // IVMeshLibrary::Load's LOD filter that loads every LOD.
        const int VMESH_LOAD_ALL_LODS = -1;

        // Returned for a null entry.
        const int NO_ENTRY = -1;
    } // namespace

    // Retail: 0x0041acf0
    void CliMaterialEntry::Init(char const* path)
    {
        PathCRC = DACOM_CRC::GetCRC32(path);
        TextureID = NO_TEXTURE_GROUP;
        MaterialID = NO_MATERIAL_GROUP;
        MeshHandle = nullptr;
        MatAnimHandle = nullptr;
        RefCount = 1;
    }

    namespace
    {
        struct MaterialCacheLock
        {
            CRITICAL_SECTION Cs;

            MaterialCacheLock() { InitializeCriticalSection(&Cs); }
            ~MaterialCacheLock() { DeleteCriticalSection(&Cs); }

            MaterialCacheLock(MaterialCacheLock const&) = delete;
            MaterialCacheLock& operator=(MaterialCacheLock const&) = delete;
        };
        MaterialCacheLock s_MaterialCacheLock;

        // The entries are kept in the tree nodes, so a pointer to an entry stays valid until the
        // entry is erased.
        std::map<unsigned long, CliMaterialEntry> s_MaterialCacheByCRC;

        // The texture size limit while the high-detail-textures option is below 1.0
        // ([Graphics] low_detail_texture_size of decomp_extended.ini).
        int s_LowDetailTextureSize = 8192;

        const DecompExtended::Key MATERIAL_KEYS[] = {
            DecompExtended::Int("Graphics", "low_detail_texture_size", &s_LowDetailTextureSize, 8192,
                              DecompExtended::SIDE_CLIENT, "pixels",
                              "Maximum texture width and height with high detail textures "
                              "disabled. Halve larger textures repeatedly until they "
                              "fit. Set to 0 to load all textures at full size.")
                .AtLeast(0.0),
        };

        DecompExtended::Registration s_MaterialKeysRegistration(MATERIAL_KEYS);

        // Returns true for a new entry. An entry that was already there gains a reference.
        // Retail: 0x0041a9a0
        bool FindOrInsertMaterialEntry(char const* path, CliMaterialEntry** out)
        {
            EnterCriticalSection(&s_MaterialCacheLock.Cs);
            CliMaterialEntry candidate;
            candidate.Init(path);
            std::pair<std::map<unsigned long, CliMaterialEntry>::iterator, bool> const result =
                s_MaterialCacheByCRC.insert(std::pair<unsigned long const, CliMaterialEntry>(
                    candidate.PathCRC, candidate));
            LeaveCriticalSection(&s_MaterialCacheLock.Cs);

            CliMaterialEntry* const entry = &result.first->second;
            *out = entry;
            if (!result.second)
                entry->RefCount += 1;
            return result.second;
        }

        // Limits the texture size during the load while the high detail textures option is below 1.
        // Retail: 0x0041ad30
        bool LoadMaterialTextures(IFileSystem* filesys, CliMaterialEntry* entry, unsigned textureSizeLimit)
        {
            unsigned long savedSizeLimit = 0;
            bool restoreSizeLimit = false;
            int sizeLimit = (int)textureSizeLimit;

            if (GetPerfOptionSlot(PERF_SLOT_HIGH_DETAIL_TEXTURES) < 1.0f)
            {
                // A size limit of 0 loads no textures at low detail.
                if (sizeLimit == 0)
                    return false;

                restoreSizeLimit = true;
                // A negative limit selects the configured size, where 0 means full size.
                if (sizeLimit < 0)
                    sizeLimit = s_LowDetailTextureSize;

                DALib::g_TextureLib->GetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, &savedSizeLimit);
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, (unsigned long)sizeLimit);
            }

            Genresult const result = DALib::g_TextureLib->LoadTextureGroup(filesys, &entry->TextureID);

            if (restoreSizeLimit)
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedSizeLimit);

            return result >= 0;
        }

        void DestroyMaterialEntryResources(CliMaterialEntry* entry)
        {
            if (entry->TextureID != NO_TEXTURE_GROUP)
            {
                DALib::g_TextureLib->GarbageCollect(entry->TextureID);
                entry->TextureID = NO_TEXTURE_GROUP;
            }

            if (entry->MaterialID != NO_MATERIAL_GROUP)
            {
                DALib::g_MaterialLib->DeleteGroup(entry->MaterialID);
                entry->MaterialID = NO_MATERIAL_GROUP;
            }

            if (entry->MatAnimHandle != nullptr)
            {
                DALib::g_MatAnimLibrary->UnloadAnimationGroup(entry->MatAnimHandle);
                entry->MatAnimHandle = nullptr;
            }

            if (entry->MeshHandle != nullptr)
            {
                DALib::g_VMeshLibrary->Unload(entry->MeshHandle);
                entry->MeshHandle = nullptr;
            }
        }
    } // namespace

    // Retail: 0x0041aa50
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned textureSizeLimit)
    {
        if (path == nullptr || path[0] == '\0')
            return nullptr;

        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");

            IFileSystem* fsOut = nullptr;
            Genresult const openResult = static_cast<IFileSystem*>(DALib::g_DataFileSystem)->CreateInstance(
                &desc, reinterpret_cast<void**>(&fsOut));
            if (openResult < 0)
            {
                // The empty entry stays in the cache and is returned.
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: DATA: MaterialLib::Load(%s) couldn't load file.",
                      __FILE__, __LINE__, path);
            }
            else
            {
                IFileSystem* const filesys = fsOut;

                bool const texOk = LoadMaterialTextures(filesys, entry, textureSizeLimit);

                Genresult materialResult = GR_GENERIC;
                if (DALib::g_MaterialLib != nullptr)
                    materialResult =
                        DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->MaterialID);

                if (DALib::g_MatAnimLibrary != nullptr)
                    entry->MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
                if (DALib::g_VMeshLibrary != nullptr)
                    entry->MeshHandle = DALib::g_VMeshLibrary->Load(filesys, VMESH_LOAD_ALL_LODS);

                // Nothing was loaded: remove the entry.
                if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                    entry->MatAnimHandle == nullptr)
                {
                    unsigned long const key = entry->PathCRC;
                    EnterCriticalSection(&s_MaterialCacheLock.Cs);
                    s_MaterialCacheByCRC.erase(key);
                    LeaveCriticalSection(&s_MaterialCacheLock.Cs);
                    entry = nullptr;
                }
            }

            if (fsOut != nullptr)
                fsOut->Release();
        }

        if (entry == nullptr)
            return nullptr;

        if (forceApply && entry->MaterialID != NO_MATERIAL_GROUP)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(entry->MaterialID, nullptr, 1.0f);
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }

        return entry;
    }

    // Retail: 0x0041ade0
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned textureSizeLimit)
    {
        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            bool texOk = LoadMaterialTextures(filesys, entry, textureSizeLimit);

            Genresult materialResult = GR_GENERIC;
            if (DALib::g_MaterialLib != nullptr)
                materialResult = DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->MaterialID);

            if (DALib::g_MatAnimLibrary != nullptr)
                entry->MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
            if (DALib::g_VMeshLibrary != nullptr)
                entry->MeshHandle = DALib::g_VMeshLibrary->Load(filesys, VMESH_LOAD_ALL_LODS);

            if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                entry->MatAnimHandle == nullptr)
            {
                unsigned long const key = entry->PathCRC;
                EnterCriticalSection(&s_MaterialCacheLock.Cs);
                s_MaterialCacheByCRC.erase(key);
                LeaveCriticalSection(&s_MaterialCacheLock.Cs);
                return nullptr;
            }
        }

        if (forceApply && entry->MaterialID != NO_MATERIAL_GROUP)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(entry->MaterialID, nullptr, 1.0f);
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }
        return entry;
    }

    // A path that fails to load still takes a place in out.
    // Retail: 0x0041af40
    int ResolveMaterialEntryList(std::vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum)
    {
        int count = 0;
        if (paths == nullptr)
            return count;
        if (paths->size() > (unsigned)maximum)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\n",
                  __FILE__, __LINE__,
                  "too many material files passed to the material loader");
        }
        for (CliMaterialPathPair const& pair : *paths)
        {
            if (count >= maximum)
                break;
            out[count] = ResolveMaterialEntry(pair.Path, true, pair.TextureSizeLimit);
            ++count;
        }
        return count;
    }

    // Retail: 0x0041afd0
    int ForceRealizeMaterialEntry(CliMaterialEntry* entry)
    {
        if (entry == nullptr)
            return NO_ENTRY;

        EnterCriticalSection(&s_MaterialCacheLock.Cs);
        if (entry->MaterialID != NO_MATERIAL_GROUP)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(entry->MaterialID, nullptr, 1.0f);
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }
        LeaveCriticalSection(&s_MaterialCacheLock.Cs);
        return 0;
    }

    // The slot is cleared even when other references keep the entry.
    // Retail: 0x0041b030
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot)
    {
        int remaining = NO_ENTRY;
        if (*slot != nullptr)
        {
            EnterCriticalSection(&s_MaterialCacheLock.Cs);
            CliMaterialEntry* entry = *slot;
            if (entry != nullptr)
            {
                --entry->RefCount;
                if (entry->RefCount <= 0)
                    DestroyMaterialEntryResources(entry);
                remaining = entry->RefCount;
                if (remaining <= 0)
                {
                    unsigned long const key = entry->PathCRC;
                    s_MaterialCacheByCRC.erase(key);
                }
            }
            LeaveCriticalSection(&s_MaterialCacheLock.Cs);
        }
        *slot = nullptr;
        return remaining;
    }

    // Retail: 0x0041b150
    int FlushMaterialCache()
    {
        EnterCriticalSection(&s_MaterialCacheLock.Cs);

        // The reference counts are ignored.
        int count = 0;
        for (auto& [crc, entry] : s_MaterialCacheByCRC)
        {
            ++count;
            DestroyMaterialEntryResources(&entry);
        }

        s_MaterialCacheByCRC.clear();

        LeaveCriticalSection(&s_MaterialCacheLock.Cs);

        return count;
    }
}

namespace
{
    // Lights each queued object (CRoomRuntime::LightObject) just before the batcher draws it.
    struct CRoomBatcherSink final : public IMaterialBatcherEvents
    {
    private:
        unsigned long m_RefCount;

    public:
        CRoomBatcherSink()
            : m_RefCount(1)
        {
        }

        // Retail: 0x0041a750
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (strcmp(iid, IID_IMaterialBatcherEvents) == 0)
            {
                AddRef();
                *out = static_cast<IMaterialBatcherEvents*>(this);
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail: 0x0051e8e0
        unsigned long DACOM_API AddRef() override
        {
            ++m_RefCount;
            return m_RefCount;
        }

        // Retail: 0x0041a800
        unsigned long DACOM_API Release() override
        {
            // Not reached: the only instance is static and its count starts at 1.
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            free(this);
            return 0;
        }

        // Retail: 0x00451370
        void DACOM_API BeginFlush(bool /*Clear*/) override
        {
        }

        // Retail: 0x00451370
        void DACOM_API EndFlush(bool /*Clear*/) override
        {
        }

        void DACOM_API BeginRecord(void* /*Material*/, void* object, void* room) override;

        // Retail: 0x0041a630
        void DACOM_API EndRecord(void* /*Material*/, void* /*Object*/, void* /*Room*/) override
        {
        }
    };

    CRoomBatcherSink s_RoomBatcherSink;

    // Retail: 0x0041a640
    void DACOM_API CRoomBatcherSink::BeginRecord(void* /*Material*/, void* object, void* room)
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 0);
        if (object != nullptr)
            static_cast<CRoomRuntime*>(room)->LightObject(static_cast<CRoomObject*>(object));
    }
} // namespace

// Retail: 0x0041a670
void RoomBatcherBegin()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetBinOrder(1, 1);
    batcher->SetEvents(&s_RoomBatcherSink);
}

// Draws the queued records while the observer is still set.
// Retail: 0x0041a6b0
void RoomBatcherEnd()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->FlushAll(true);
    batcher->SetEvents(nullptr);
    batcher->SetBinOrder(1, -1);
}

// Retail: 0x0041a6f0
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object)
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(object);
    batcher->SetRecordTagContext(room);
}

// Retail: 0x0041a720
void RoomBatcherUntagObject()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(nullptr);
    batcher->SetRecordTagContext(nullptr);
}
