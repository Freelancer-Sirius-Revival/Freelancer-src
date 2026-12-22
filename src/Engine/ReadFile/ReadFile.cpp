// The file subsystem: the FileSystem component in its DOS (Win32 directory), UTF (resource
// archive) and MEM (in-memory buffer) forms, and the SearchPath component.
//
// DllMain registers four factories. CDosFileSystem reads Win32 files (DosFileSystem.cpp),
// CUTFFileSystem walks the archive formats (.cmp, .3db, .vms, .txm, .sph ...) with a UTFWalker
// (UTFFileSystem.cpp, UTFWalker.cpp), CMemFileSystem serves a memory buffer (MemFileSystem.cpp)
// and CSearchPathInstance tries a list of roots separated by ';' (SearchPathInstance.cpp); the
// three file systems share CFileSystemBase (FileSystemBase.cpp). This file holds the module's
// globals and DllMain;
// the declarations are in ReadFileInternal.h. The ABI (IFileSystem, ISearchPath, IDataBuffer)
// is src/include/ReadFile/ReadFile.h; the object contracts are in docs/re/readfile.md.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include "DACOM/DacomComponentFactory.h"

#include <new>

CDosFileSystem* g_DosFactory = nullptr;
CRITICAL_SECTION* g_DosRootLock = nullptr;
ICOManager* g_Dacom = nullptr;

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
                                   DACOM_REGISTER_PRIORITY_LOWER);
        g_DosFactory->Release();

        CUTFFileSystem* utfFactory = new (std::nothrow) CUTFFileSystem();
        if (utfFactory != nullptr)
        {
            g_Dacom->RegisterComponent(utfFactory, "FileSystem",
                                       DACOM_REGISTER_PRIORITY_HIGHER);
            utfFactory->Release();
        }

        RegisterComponentFactory<CComponentFactoryOf<CMemFileSystem, IFileSystem, FileSystemDesc>>(
            "FileSystem", DACOM_REGISTER_PRIORITY_HIGHER);
        RegisterComponentFactory<CComponentFactoryOf<CSearchPathInstance, ISearchPath, ComponentDesc>>(
            "SearchPath", DACOM_REGISTER_PRIORITY_HIGHER);
    }
    return TRUE;
}
