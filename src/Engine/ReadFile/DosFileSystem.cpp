// CDosFileSystem: the FileSystem component over Win32 files and folders.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    // Ends path with '\' and returns the length without it.
    unsigned long SealDirectoryPathPrefix(char* path, unsigned long pathChars)
    {
        if (path == nullptr || pathChars < 2)
            return 0;
        unsigned long len = (unsigned long)(std::strlen(path));
        if (len + 1 >= pathChars)
            len = pathChars - 2;
        if (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/'))
            --len;
        path[len] = '\\';
        path[len + 1] = '\0';
        return len;
    }
} // namespace

CDosFileSystem::CDosFileSystem()
{
    m_RootPath[0] = '\\';
    m_RootPath[1] = '\0';
}

// Only the registered factory accepts a parent. An open folder resolves paths below itself.
// Retail: 0x06b74470
Genresult DACOM_API CDosFileSystem::CreateInstance(ComponentDesc* desc, void** instance)
{
    if ((desc->Size != offsetof(FileSystemDesc, MemBuffer) && desc->Size != offsetof(FileSystemDesc, FindHandle)) ||
        std::strcmp(desc->InterfaceName, "FileSystem") != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    FileSystemDesc* fsDesc = static_cast<FileSystemDesc*>(desc);
    Genresult result = GR_OK;
    void* created = nullptr;

    if (fsDesc->Path == nullptr)
        result = GR_GENERIC;
    else if (fsDesc->Access != GENERIC_READ || fsDesc->Creation != OPEN_EXISTING)
        result = GR_GENERIC;
    else if (m_FileInstance != 0)
        result = GR_GENERIC;
    else if (this == g_DosFactory)
        result = CreateOnSingleton(fsDesc, &created);
    else if (fsDesc->Parent != nullptr)
        result = GR_GENERIC;
    else
        result = CreateRelative(fsDesc, &created);

    *instance = created;
    return result;
}

void CDosFileSystem::AdoptDirectoryRoot(const char* path)
{
    CopyPath(m_RootPath, sizeof(m_RootPath), path);
    m_PathPrefix = SealDirectoryPathPrefix(m_RootPath, sizeof(m_RootPath));
}

// Opens a file or folder by path, or takes over the parent's file handle in Extra.
Genresult CDosFileSystem::CreateOnSingleton(const FileSystemDesc* fsDesc, void** created)
{
    CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
    *created = (child != nullptr) ? static_cast<IFileSystem*>(child) : nullptr;

    if (fsDesc->Parent != nullptr)
    {
        if (child == nullptr)
            return GR_GENERIC;
        child->AttachNestedChild(static_cast<IFileSystem*>(fsDesc->Parent));
        child->SetFileHandle((HANDLE)(fsDesc->Extra));
        child->SetFileInstance(1);
        child->SetAccessFlags(fsDesc->Access);
        child->SetRootFromPath(fsDesc->Path);
        return GR_OK;
    }

    const DWORD attributes = GetFileAttributesA(fsDesc->Path);
    if (attributes != INVALID_FILE_ATTRIBUTES)
    {
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            child->SetAccessFlags(fsDesc->Access);
            child->AdoptDirectoryRoot(fsDesc->Path);
            return GR_OK;
        }
        if (child->OpenWin32File(fsDesc->Path, fsDesc))
        {
            child->SetRootFromPath(fsDesc->Path);
            child->SetAccessFlags(fsDesc->Access);
            child->SetFileInstance(1);
            return GR_OK;
        }
    }

    delete child;
    *created = nullptr;
    m_LastError = GetLastError();
    return GR_OPEN_FAILED;
}

// Opens a folder, or a file when the descriptor asks for "DOS". Other files go back to DACOM, so
// that the UTF factory is asked before the DOS one.
Genresult CDosFileSystem::CreateRelative(FileSystemDesc* fsDesc, void** created)
{
    char resolved[0x105];
    if (!JoinRoot(m_RootPath, fsDesc->Path, resolved, MAX_PATH))
        return GR_GENERIC;

    const DWORD attributes = GetFileAttributesA(resolved);
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return GR_GENERIC;

    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
        if (child == nullptr)
            return GR_GENERIC;
        child->AdoptDirectoryRoot(resolved);
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }

    if (fsDesc->Implementation != nullptr && std::strcmp(fsDesc->Implementation, "DOS") == 0)
    {
        CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
        if (child == nullptr)
            return GR_GENERIC;
        if (!child->OpenWin32File(resolved, fsDesc))
        {
            delete child;
            m_LastError = GetLastError();
            return GR_OPEN_FAILED;
        }
        child->SetRootFromPath(fsDesc->Path);
        child->SetAccessFlags(fsDesc->Access);
        child->SetFileInstance(1);
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }

    fsDesc->Parent = static_cast<IFileSystem*>(this);
    const Genresult result = g_Dacom->CreateInstance(fsDesc, created);
    fsDesc->Parent = nullptr;
    return result;
}

int DACOM_API CDosFileSystem::FindFirst(const char* pattern, WIN32_FIND_DATAA* findData)
{
    if (m_FileInstance != 0)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    char resolved[0x105] = {};
    if (!JoinRoot(m_RootPath, pattern, resolved, MAX_PATH))
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return -1;
    }
    const HANDLE found =
        FindFirstFileA(resolved, findData);
    if (found == INVALID_HANDLE_VALUE)
    {
        CopyNestedLastError();
        return -1;
    }
    return (int)((unsigned long)found);
}

int DACOM_API CDosFileSystem::FindNext(unsigned long handle, WIN32_FIND_DATAA* findData)
{
    const BOOL result = FindNextFileA((HANDLE)(handle),
                                      findData);
    if (result == 0)
        CopyNestedLastError();
    return result;
}

int DACOM_API CDosFileSystem::FindClose(unsigned long handle)
{
    const BOOL result = ::FindClose((HANDLE)(handle));
    if (result == 0)
        CopyNestedLastError();
    return result;
}
