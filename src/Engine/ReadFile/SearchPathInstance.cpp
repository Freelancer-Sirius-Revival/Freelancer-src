// CSearchPathInstance: the SearchPath component, which tries a list of folders separated by ';'.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cctype>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The first separator, or the end of text.
    char* FindSeparator(char* text)
    {
        while (*text != '\0' && !IsJoinSeparator(*text))
            ++text;
        return text;
    }

    // The end of the first folder in path. "\\server\share" counts as one folder, and a drive belongs
    // to the folder behind it. Null for an incomplete share.
    char* FindFirstFolderEnd(char* path)
    {
        if (IsJoinSeparator(path[0]) && IsJoinSeparator(path[1]))
        {
            char* const server = path + 2;
            char* const serverEnd = FindSeparator(server);
            if (serverEnd == server || *serverEnd == '\0' || IsJoinSeparator(serverEnd[1]))
                return nullptr;
            return FindSeparator(serverEnd + 1);
        }
        char* start = path + 1;
        if (std::isalpha((unsigned char)path[0]) != 0 && path[1] == ':')
            start = path[2] != '\0' ? path + 3 : path + 2;
        return FindSeparator(start);
    }

    // Opens each folder of path in turn and returns the last one. Null when one cannot be opened.
    IFileSystem* OpenFolderPath(std::string path)
    {
        IFileSystem* folder = nullptr;
        char* rest = &path[0];
        while (*rest != '\0')
        {
            FileSystemDesc desc;
            desc.Init(rest, "FileSystem");
            desc.Implementation = "DOS";

            IFileSystem* next = nullptr;
            rest = FindFirstFolderEnd(rest);
            if (rest != nullptr)
            {
                if (*rest != '\0')
                {
                    *rest = '\0';
                    ++rest;
                }
                void** const out = reinterpret_cast<void**>(&next);
                if (folder != nullptr)
                    folder->CreateInstance(&desc, out);
                else
                    g_Dacom->CreateInstance(&desc, out);
            }
            if (folder != nullptr)
                folder->Release();
            if (next == nullptr)
                return nullptr;
            folder = next;
        }
        return folder;
    }
} // namespace

// Retail: 0x06b78210
CSearchPathInstance::~CSearchPathInstance()
{
    ReleaseFolders();
}

IDAComponent* CSearchPathInstance::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_ISearchPath) == 0 || std::strcmp(iid, IID_IComponentFactory) == 0)
        return this;
    return nullptr;
}

// The first folder that has the file wins.
Genresult DACOM_API CSearchPathInstance::CreateInstance(ComponentDesc* desc, void** instance)
{
    *instance = nullptr;
    Genresult result = GR_OPEN_FAILED;
    for (IFileSystem* const folder : m_Folders)
    {
        result = folder->CreateInstance(desc, instance);
        if (result == GR_OK)
            return result;
    }
    return result;
}

// Empty entries and folders that cannot be opened are left out.
int DACOM_API CSearchPathInstance::SetPath(const char* pathList)
{
    if (pathList == nullptr)
        return GR_INVALID_PARMS;
    ReleaseFolders();
    CopyPath(m_PathText, MAX_PATH + 1, pathList);
    const char* entry = m_PathText;
    while (*entry != '\0')
    {
        const size_t length = std::strcspn(entry, ";");
        IFileSystem* const folder = OpenFolderPath(std::string(entry, length));
        if (folder != nullptr)
            m_Folders.push_back(folder);
        entry += length;
        if (*entry == ';')
            ++entry;
    }
    return 0;
}

// Retail: 0x06b77fc0
int DACOM_API CSearchPathInstance::GetPath(char* dest, unsigned long maxChars)
{
    unsigned long copied = (unsigned long)std::strlen(m_PathText) + 1;
    if (copied > maxChars)
        copied = maxChars;
    if (copied != 0 && dest != nullptr)
        CopyPath(dest, copied, m_PathText);
    return (int)copied;
}

void CSearchPathInstance::ReleaseFolders()
{
    for (IFileSystem* const folder : m_Folders)
        folder->Release();
    m_Folders.clear();
}
