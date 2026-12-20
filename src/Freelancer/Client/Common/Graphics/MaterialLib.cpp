// The client's material cache: one entry per material file, keyed by the CRC of its path and
// holding the texture, material, material-animation and mesh handles loaded from it, with a
// reference count; and the material-batcher sink a room's opaque pass observes the batcher
// through.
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

        // Init probe/entry fields from path CRC.
        void Init(char const* path);
    };

    // Constants local to this file.
    namespace
    {
        // TextureID and MaterialID without a loaded group.
        const int NO_TEXTURE_GROUP = -1;
        const int NO_MATERIAL_GROUP = -1;

        // IVMeshLibrary::Load's LOD filter that loads every LOD.
        const int VMESH_LOAD_ALL_LODS = -1;

        // ForceRealizeMaterialEntry's and ReleaseMaterialEntrySlot's answer for a null entry.
        const int NO_ENTRY = -1;
    } // namespace

    // Init probe/entry fields from path CRC.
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

    // Types and helpers local to this file.
    namespace
    {
        // The cache lock: initialised at load, deleted at exit. There is no lazy "initialised
        // yet?" latch -- every user just enters the lock.
        struct MaterialCacheLock
        {
            CRITICAL_SECTION Cs;

            MaterialCacheLock() { InitializeCriticalSection(&Cs); }
            ~MaterialCacheLock() { DeleteCriticalSection(&Cs); }

            MaterialCacheLock(MaterialCacheLock const&) = delete;
            MaterialCacheLock& operator=(MaterialCacheLock const&) = delete;
        };
        MaterialCacheLock s_MaterialCacheLock;

        // The cache, keyed by path CRC. The ENTRY lives in the tree node, not in a separate
        // allocation, so the pointer every caller holds stays valid until the node is erased.
        // At exit the nodes are only freed -- nothing is released through the libraries.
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

        // Returns whether the entry was inserted. Only when the key was ALREADY there does the
        // existing entry gain a reference -- after the lock has been released.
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

        // The texture library load into entry->TextureID, with a temporary texture size limit while
        // the PERF_SLOT_HIGH_DETAIL_TEXTURES option is below 1.0. None of
        // DALib::g_TextureLib, filesys or entry is tested.
        // Retail: 0x0041ad30
        bool LoadMaterialTextures(IFileSystem* filesys, CliMaterialEntry* entry, unsigned textureSizeLimit)
        {
            unsigned long savedSizeLimit = 0;
            bool restoreSizeLimit = false;
            int sizeLimit = (int)textureSizeLimit;

            // Unordered takes the plain load.
            if (GetPerfOptionSlot(PERF_SLOT_HIGH_DETAIL_TEXTURES) < 1.0f)
            {
                // An explicit zero skips the texture load at low detail.
                if (sizeLimit == 0)
                    return false;

                restoreSizeLimit = true;
                // A negative limit selects the configured size. Zero here permits full size.
                if (sizeLimit < 0)
                    sizeLimit = s_LowDetailTextureSize;

                DALib::g_TextureLib->GetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, &savedSizeLimit);
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, (unsigned long)sizeLimit);
            }

            Genresult const result = DALib::g_TextureLib->LoadTextureGroup(filesys, &entry->TextureID);

            if (restoreSizeLimit)
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedSizeLimit);

            // The texture id is not looked at.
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
            // The DALib::OpenData-shaped descriptor, built inline.
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");

            IFileSystem* fsOut = nullptr;
            Genresult const openResult = static_cast<IFileSystem*>(DALib::g_DataFileSystem)->CreateInstance(
                &desc, reinterpret_cast<void**>(&fsOut));
            if (openResult < 0)
            {
                // The error and NOTHING else -- the empty entry stays in the cache and is still
                // returned below.
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: DATA: MaterialLib::Load(%s) couldn't load file.",
                      __FILE__, __LINE__, path);
            }
            else
            {
                IFileSystem* const filesys = fsOut;

                bool const texOk = LoadMaterialTextures(filesys, entry, textureSizeLimit);

                // The material load's RESULT is what the failure test reads.
                Genresult materialResult = GR_GENERIC;
                if (DALib::g_MaterialLib != nullptr)
                    materialResult =
                        DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->MaterialID);

                if (DALib::g_MatAnimLibrary != nullptr)
                    entry->MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
                if (DALib::g_VMeshLibrary != nullptr)
                    entry->MeshHandle = DALib::g_VMeshLibrary->Load(filesys, VMESH_LOAD_ALL_LODS);

                // Nothing loaded at all -> the entry leaves the cache (erased under the lock)
                // and the result becomes null.
                if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                    entry->MatAnimHandle == nullptr)
                {
                    unsigned long const key = entry->PathCRC;   // the node dies with the erase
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

        // For a cache hit and a fresh load alike.
        if (forceApply && entry->MaterialID != NO_MATERIAL_GROUP)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(entry->MaterialID, nullptr, 1.0f);
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }

        return entry;
    }

    // Borrow the caller's file system and load only on a cache miss.
    // Retail: 0x0041ade0
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned textureSizeLimit)
    {
        // The same steps as ResolveMaterialEntry from the caller's file system. Only a new
        // entry is loaded.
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

            // Erasing the node frees the entry.
            if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                entry->MatAnimHandle == nullptr)
            {
                unsigned long const key = entry->PathCRC;       // the node dies with the erase
                EnterCriticalSection(&s_MaterialCacheLock.Cs);
                s_MaterialCacheByCRC.erase(key);
                LeaveCriticalSection(&s_MaterialCacheLock.Cs);
                return nullptr;
            }
        }

        if (entry != nullptr && forceApply && entry->MaterialID != NO_MATERIAL_GROUP)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(entry->MaterialID, nullptr, 1.0f);
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }
        return entry;
    }

    // Keep the path order. A failed load still occupies an output slot.
    // Retail: 0x0041af40
    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum)
    {
        int count = 0;
        if (paths == nullptr)
            return count;
        // More pairs than maximum is an error, reported once.
        if (paths->Begin != nullptr && (unsigned)(paths->End - paths->Begin) >
                                           (unsigned)maximum)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\n",
                  __FILE__, __LINE__,
                  "too many material files passed to the material loader");
        }
        CliMaterialPathPair const* pair = paths->Begin;
        for (; pair != paths->End; ++pair)
        {
            if (count >= maximum)
                break;
            out[count] = ResolveMaterialEntry(pair->Path, true, pair->TextureSizeLimit);
            ++count;
        }
        return count;
    }

    // Force-realize one cache entry. Not a release.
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

    // Clear the caller's slot even when other references keep the entry alive.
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
                // Erasing the node frees the entry with it; entry is not touched afterwards.
                if (remaining <= 0)
                {
                    unsigned long const key = entry->PathCRC;   // the node dies with the erase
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
        // Called once from the client shutdown. Under the cache lock, and with no library null
        // tests anywhere.
        EnterCriticalSection(&s_MaterialCacheLock.Cs);

        // Every entry's handles given back (DestroyMaterialEntryResources, the body
        // ReleaseMaterialEntrySlot also uses). Reference counts are ignored.
        int count = 0;
        std::map<unsigned long, CliMaterialEntry>::iterator it = s_MaterialCacheByCRC.begin();
        for (; it != s_MaterialCacheByCRC.end(); ++it)
        {
            ++count;
            DestroyMaterialEntryResources(&it->second);
        }

        // erase(begin, end): every entry is freed with its node.
        s_MaterialCacheByCRC.clear();

        LeaveCriticalSection(&s_MaterialCacheLock.Cs);

        return count;
    }
}

// The material-batcher sink.

// Types and helpers local to this file.
namespace
{
    // The one IMaterialBatcherEvents of the client. While a room's opaque pass runs it is the
    // batcher's observer, and every queued record it flushes relights its object
    // (CRoomRuntime::LightObject) from the room and object stored with the record.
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
            // One interface: IMaterialBatcherEvents.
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
            // This runs on the static sink, whose count starts at 1 and only sees the batcher's
            // balanced AddRef / Release pairs, so the free is never reached.
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            free(this);
            return 0;
        }

        // Retail: 0x00451370
        void DACOM_API BeginFlush(unsigned char /*Clear*/) override
        {
        }

        // Retail: 0x00451370
        void DACOM_API EndFlush(unsigned char /*Clear*/) override
        {
        }

        void DACOM_API BeginRecord(void* /*Material*/, void* object, void* room) override;

        // Retail: 0x0041a630
        void DACOM_API EndRecord(void* /*Material*/, void* /*Object*/, void* /*Room*/) override
        {
        }
    };

    CRoomBatcherSink s_RoomBatcherSink;

    // Disable fog and restore the tagged object's lighting before the batcher draws it.
    // Retail: 0x0041a640
    void DACOM_API CRoomBatcherSink::BeginRecord(void* /*Material*/, void* object, void* room)
    {
        // The record's two tags: the object and its room.
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 0);
        if (object != nullptr)
            static_cast<CRoomRuntime*>(room)->LightObject(static_cast<CRoomObject*>(object));
    }
} // namespace

// Observer on. The original also raises a room pass flag here and drops it in RoomBatcherEnd;
// nothing reads it, so it is left out.
// Retail: 0x0041a670
void RoomBatcherBegin()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetBinOrder(1, 1);
    batcher->SetEvents(&s_RoomBatcherSink);
}

// Flush every bin (so the sink sees each record), observer off.
// Retail: 0x0041a6b0
void RoomBatcherEnd()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->FlushAll(1);
    batcher->SetEvents(nullptr);
    batcher->SetBinOrder(1, -1);
}

// Tag the records queued from here on.
// Retail: 0x0041a6f0
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object)
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(object);
    batcher->SetRecordTagContext(room);
}

// Untag.
// Retail: 0x0041a720
void RoomBatcherUntagObject()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(nullptr);
    batcher->SetRecordTagContext(nullptr);
}
