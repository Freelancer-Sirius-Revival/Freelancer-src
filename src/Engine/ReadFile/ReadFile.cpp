// The file subsystem: the FileSystem component in its DOS (Win32 directory), UTF (resource
// archive) and MEM (in-memory buffer) forms, and the SearchPath component.
//
// DllMain registers four factories. CDosFileSystem reads Win32 files (DosFileSystem.cpp),
// CUTFFileSystem walks the archive formats (.cmp, .3db, .vms, .txm, .sph ...) with a UTFWalker
// (UTFFileSystem.cpp, UTFWalker.cpp), CMemFileSystem serves a memory buffer (MemFileSystem.cpp)
// and CSearchPathInstance tries a list of roots separated by ';' (SearchPathInstance.cpp); the
// three file systems share CFileSystemBase (FileSystemBase.cpp). This file holds the module's
// globals, the factories of the MEM FileSystem and of the SearchPath component and DllMain;
// the declarations are in ReadFileInternal.h. The ABI (IFileSystem, ISearchPath, IDataBuffer)
// is src/include/ReadFile/ReadFile.h; the object contracts are in docs/re/readfile.md.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <new>

CDosFileSystem* g_DosFactory = nullptr;
CRITICAL_SECTION* g_DosRootLock = nullptr;
ICOManager* g_Dacom = nullptr;

// Constants local to this file.
namespace
{
    // The registration priorities of the factories: the DOS file system comes after the
    // others (ICOManager::RegisterComponent).
    constexpr unsigned long DOS_REGISTER_PRIORITY = 0x40000000;
    constexpr unsigned long REGISTER_PRIORITY = 0x80000000;
} // namespace

Genresult DACOM_API CNamedFactory::QueryInterface(const char* iid, void** out)
{
    *out = nullptr;
    if (std::strcmp(IID_IComponentFactory, iid) != 0)
        return GR_INTERFACE_UNSUPPORTED;
    IComponentFactory* face = this;
    *out = face;
    face->AddRef();
    return GR_OK;
}

unsigned long DACOM_API CNamedFactory::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

unsigned long DACOM_API CNamedFactory::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return remaining;
}

// Only the full descriptor includes the memory buffer fields.
Genresult DACOM_API CMemFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    if (desc->Size != sizeof(FileSystemDesc) || std::strcmp(desc->InterfaceName, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CMemFileSystem* object = new (std::nothrow) CMemFileSystem();
    if (object == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    FileSystemDesc* memDesc = static_cast<FileSystemDesc*>(desc);
    const Genresult initResult = object->InitializeFromDescriptor(memDesc);
    if (initResult != GR_OK)
    {
        delete object;
        *instance = nullptr;
        return initResult;
    }
    *instance = static_cast<IFileSystem*>(object);
    return GR_OK;
}

// Retail: 0x06b78090
Genresult DACOM_API CSearchPathFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    if (desc->Size != sizeof(ComponentDesc) || std::strcmp(desc->InterfaceName, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CSearchPathInstance* object = new (std::nothrow) CSearchPathInstance();
    if (object == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    *instance = static_cast<ISearchPath*>(object);
    return GR_OK;
}

// DACOM tries higher priorities first, newest first on ties. Registering UTF before
// MEM gives FileSystem requests the order MEM, UTF, DOS.
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        g_DosFactory = new (std::nothrow) CDosFileSystem();
        if (g_DosFactory == nullptr)
            return TRUE;
        g_DosRootLock = &g_DosFactory->Lock;
        g_Dacom = DACOM_Acquire();
        if (g_Dacom == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(g_DosFactory, "FileSystem",
                                   reinterpret_cast<void*>((uintptr_t)DOS_REGISTER_PRIORITY));
        g_DosFactory->Release();

        // A null UTF or MEM factory (allocation failure) is skipped, a null SearchPath factory
        // ends the attach.
        CUTFFileSystem* utfFactory = new (std::nothrow) CUTFFileSystem();
        if (utfFactory != nullptr)
        {
            g_Dacom->RegisterComponent(utfFactory, "FileSystem",
                                       reinterpret_cast<void*>((uintptr_t)REGISTER_PRIORITY));
            utfFactory->Release();
        }

        CMemFactory* memFactory = new (std::nothrow) CMemFactory();
        if (memFactory != nullptr)
        {
            g_Dacom->RegisterComponent(memFactory, "FileSystem",
                                       reinterpret_cast<void*>((uintptr_t)REGISTER_PRIORITY));
            memFactory->Release();
        }

        CSearchPathFactory* searchFactory = new (std::nothrow) CSearchPathFactory();
        if (searchFactory == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(searchFactory, "SearchPath",
                                   reinterpret_cast<void*>((uintptr_t)REGISTER_PRIORITY));
        searchFactory->Release();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        // Only g_Dacom is released. No UnregisterComponent; g_Dacom is not cleared.
        if (g_Dacom != nullptr)
            g_Dacom->Release();
    }
    return TRUE;
}
