// CSearchPathInstance: the SearchPath component, which tries a list of folders separated by ';'.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cctype>
#include <cstring>

// Helpers local to this file.
namespace
{
    // Opens each folder of path in turn. "\\server\share" counts as one. Changes path.
    template <typename FFactoryType>
    bool OpenSearchPathEntry(FFactoryType* factory, char* path, IFileSystem** out)
    {
        FileSystemDesc desc = {};
        desc.Size = offsetof(FileSystemDesc, MemBuffer);
        desc.InterfaceName = "FileSystem";
        desc.Implementation = "DOS";
        desc.Path = path;
        desc.Access = GENERIC_READ;
        desc.ShareMode = FILE_SHARE_READ;
        desc.Creation = OPEN_EXISTING;
        desc.Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc.FindHandle = NO_FILE_HANDLE;

        bool result = false;
        IFileSystem* created = nullptr;
        *out = nullptr;
        char* rest = nullptr;
        const char first = path[0];
        if ((first == '\\' || first == '/') && (path[1] == '\\' || path[1] == '/'))
        {
            if (path[2] == '\\' || path[2] == '/')
                return false;
            char* cursor = path + 3;
            if (*cursor == '\0')
                return false;
            while (*cursor != '\\' && *cursor != '/')
            {
                cursor = cursor + 1;
                if (*cursor == '\0')
                    return false;
            }
            cursor = cursor + 1;
            if (*cursor == '\\' || *cursor == '/')
                return false;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
        }
        else
        {
            char* cursor = path + 1;
            if (std::isalpha((unsigned char)first) != 0 && path[1] == ':')
                cursor = path + 3;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
        }

        if (factory->CreateInstance(&desc, reinterpret_cast<void**>(&created)) == GR_OK)
        {
            if (rest != nullptr && *rest != '\0')
                result = OpenSearchPathEntry(created, rest, out);
            else
            {
                *out = created;
                created->AddRef();
                result = true;
            }
        }
        if (created != nullptr)
            created->Release();
        return result;
    }
} // namespace

// Retail: 0x06b78210
CSearchPathInstance::~CSearchPathInstance()
{
    ReleaseChildren();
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
    for (int index = 0; index < m_ChildCount; ++index)
    {
        IFileSystem* child = m_Children[(size_t)index];
        if (child == nullptr)
            continue;
        result = child->CreateInstance(desc, instance);
        if (result == GR_OK)
            return result;
    }
    return result;
}

// Works on a copy, since opening a folder changes the text.
int DACOM_API CSearchPathInstance::SetPath(const char* pathList)
{
    if (pathList == nullptr)
        return GR_INVALID_PARMS;
    ReleaseChildren();
    std::strncpy(m_PathText, pathList, MAX_PATH);
    char local[0x108];
    std::memset(local, 0, sizeof(local));
    std::memcpy(local, m_PathText, MAX_PATH);
    m_ChildCount = SplitSearchPath(local, 0);
    return 0;
}

// Opens the folders from the last to the first and returns their number. Empty entries are skipped.
int CSearchPathInstance::SplitSearchPath(char* str, int depth)
{
    char* segment = str;
    char* semi = std::strchr(segment, ';');
    while (semi != nullptr)
    {
        *semi = '\0';
        if (semi != segment)
        {
            const int count = SplitSearchPath(semi + 1, depth + 1);
            OpenSearchPathSlot((size_t)depth, segment);
            return count;
        }
        segment = semi + 1;
        semi = std::strchr(segment, ';');
    }
    int count = depth;
    if (*segment != '\0')
        ++count;
    if (count != 0)
        m_Children.assign((size_t)count, nullptr);
    if (*segment != '\0')
        OpenSearchPathSlot((size_t)(count - 1), segment);
    return count;
}

void CSearchPathInstance::OpenSearchPathSlot(size_t slot, char* segment)
{
    OpenSearchPathEntry(g_Dacom, segment, &m_Children[slot]);
}

// Retail: 0x06b77fc0
int DACOM_API CSearchPathInstance::GetPath(char* dest, unsigned long maxChars)
{
    char* out = dest;
    unsigned long len = (unsigned long)(std::strlen(m_PathText)) + 1;
    unsigned long copyLen = maxChars;
    if (maxChars >= len)
        copyLen = len;
    if (copyLen == 0 || out == nullptr)
        return (int)copyLen;
    std::memcpy(out, m_PathText, copyLen);
    out[copyLen - 1] = '\0';
    return (int)copyLen;
}

void CSearchPathInstance::ReleaseChildren()
{
    for (size_t index = m_Children.size(); index > 0; --index)
    {
        if (m_Children[index - 1] != nullptr)
            m_Children[index - 1]->Release();
    }
    m_Children.clear();
}
