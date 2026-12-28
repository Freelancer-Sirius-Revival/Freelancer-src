// CDosFileSystem: the FileSystem component over Win32 files and folders.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>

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

// An open folder resolves paths below itself.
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

// Opens a file or folder by path. A request with a parent is for a file that the UTF factory has
// refused because it is no archive.
Genresult CDosFileSystem::CreateOnSingleton(FileSystemDesc const* fsDesc, void** created)
{
    if (fsDesc->Parent != nullptr)
        return GR_OPEN_FAILED;

    const DWORD attributes = GetFileAttributesA(fsDesc->Path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        m_LastError = GetLastError();
        return GR_OPEN_FAILED;
    }

    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        CDosFileSystem* const child = new CDosFileSystem();
        child->SetAccessFlags(fsDesc->Access);
        child->AdoptDirectoryRoot(fsDesc->Path);
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }
    return OpenFileInstance(fsDesc->Path, fsDesc, created);
}

// path is the full path of the file in fsDesc.
Genresult CDosFileSystem::OpenFileInstance(const char* path, FileSystemDesc const* fsDesc, void** created)
{
    CDosFileSystem* const child = new CDosFileSystem();
    if (!child->OpenWin32File(path, fsDesc))
    {
        m_LastError = GetLastError();
        delete child;
        return GR_OPEN_FAILED;
    }
    child->SetRootFromPath(fsDesc->Path);
    child->SetAccessFlags(fsDesc->Access);
    child->SetFileInstance(1);
    *created = static_cast<IFileSystem*>(child);
    return GR_OK;
}

// Opens a folder, or a file when the descriptor asks for "DOS". Other files go back to DACOM for
// the UTF factory, with this folder as the parent.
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
        CDosFileSystem* const child = new CDosFileSystem();
        child->AdoptDirectoryRoot(resolved);
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }

    if (fsDesc->Implementation != nullptr && std::strcmp(fsDesc->Implementation, "DOS") == 0)
        return OpenFileInstance(resolved, fsDesc, created);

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
        m_LastError = GetLastError();
        return -1;
    }
    return (int)((unsigned long)found);
}

int DACOM_API CDosFileSystem::FindNext(unsigned long handle, WIN32_FIND_DATAA* findData)
{
    const BOOL result = FindNextFileA((HANDLE)(handle),
                                      findData);
    if (result == 0)
        m_LastError = GetLastError();
    return result;
}

int DACOM_API CDosFileSystem::FindClose(unsigned long handle)
{
    const BOOL result = ::FindClose((HANDLE)(handle));
    if (result == 0)
        m_LastError = GetLastError();
    return result;
}
