// CMemFileSystem: the FileSystem component over a memory buffer, with its IDataBuffer face.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstdlib>
#include <cstring>

// Types and helpers local to this file.
namespace
{
    // CMemFileSystem::m_MemFlags: who owns the view and how it may grow.
    enum MemFileState
    {
        MEM_FILE_OWNS_VIEW = 0x1,     // the view is released with the file (ReleaseMemBuffer)
        MEM_FILE_FIXED_SIZE = 0x2,    // wrapped caller buffer: writes are cut at m_AllocSize, no growing
        MEM_FILE_VIRTUAL_ALLOC = 0x4, // the view came from VirtualAlloc (else malloc)
    };

    // A growing view is rounded up to whole 4 KB pages after adding up to 64 KB of room.
    constexpr unsigned long VIEW_GROWTH_ROOM = 0xFFFF;
    constexpr unsigned long VIEW_PAGE_MASK = 0xFFFFF000;
} // namespace

int InvokeDosRootLockedCall(unsigned long firstArgument, unsigned long callback,
                            unsigned long secondArgument)
{
    // Lock g_DosRootLock, call callback(firstArgument, secondArgument) unconditionally, unlock,
    // return its result.
    typedef int(__stdcall* FLockedCallFn)(unsigned long, unsigned long);
    EnterCriticalSection(g_DosRootLock);
    const int result = ((FLockedCallFn)(callback))(firstArgument, secondArgument);
    LeaveCriticalSection(g_DosRootLock);
    return result;
}

CMemFileSystem::~CMemFileSystem()
{
    ReleaseMemBuffer();
    m_MappedView = nullptr;
    m_MappingHandle = nullptr;
    m_FileHandle = INVALID_HANDLE_VALUE;
}

Genresult DACOM_API CMemFileSystem::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(IID_IFileSystem, iid) == 0)
    {
        IFileSystem* face = this;
        face->AddRef();
        *out = face;
        return GR_OK;
    }
    if (std::strcmp(IID_IDataBuffer, iid) == 0)
    {
        IDataBuffer* face = &m_Inner;
        face->AddRef();
        *out = face;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x06b77290
Genresult DACOM_API CMemFileSystem::CreateInstance(ComponentDesc*, void** instance)
{
    *instance = nullptr;
    return GR_GENERIC;
}

// Wrap a fixed caller buffer or copy the initial data into growable storage.
// The creation mode decides whether the initial bytes count toward the file length.
Genresult CMemFileSystem::InitializeFromDescriptor(FileSystemDesc* desc)
{
    if (desc->Parent != nullptr)
        return GR_INVALID_PARMS;
    // "MEM" is compared case-sensitively.
    if (desc->Implementation == nullptr || std::strcmp(desc->Implementation, "MEM") != 0)
        return GR_GENERIC;

    m_Access = desc->Access;
    void* source = desc->MemBuffer;
    if ((desc->MemFlags & MEM_DESC_USE_BUFFER) == 0)
    {
        if (source != nullptr)
            m_AllocSize = desc->MemSize;
        if (m_AllocSize != 0)
        {
            m_MappedView = VirtualAlloc(nullptr, m_AllocSize, MEM_COMMIT, PAGE_READWRITE);
            if (m_MappedView == nullptr)
                m_AllocSize = 0;
        }
        m_MemFlags = m_MemFlags | (MEM_FILE_OWNS_VIEW | MEM_FILE_VIRTUAL_ALLOC);
    }
    else
    {
        m_MappedView = source;
        if (source == nullptr)
            m_AllocSize = 0;
        else
            m_AllocSize = desc->MemSize;
        if ((desc->MemFlags & MEM_DESC_OWN_BUFFER) != 0)
            m_MemFlags = m_MemFlags | MEM_FILE_OWNS_VIEW;
        m_MemFlags = m_MemFlags | MEM_FILE_FIXED_SIZE;
    }

    m_MappedSize = m_AllocSize;
    if (m_MappedView != nullptr)
    {
        // OPEN_EXISTING or OPEN_ALWAYS: the initial bytes are the file's content.
        if (desc->Creation > CREATE_ALWAYS && desc->Creation < TRUNCATE_EXISTING)
            m_LogicalSize = m_AllocSize;
        if (source != nullptr && source != m_MappedView && m_AllocSize != 0)
            std::memcpy(m_MappedView, source, m_AllocSize);
    }
    if (desc->Path != nullptr)
        CopyPath(m_RootPath, sizeof(m_RootPath), desc->Path);
    m_MappedPos = 0;
    return GR_OK;
}

// Retail: 0x06b77250
void CMemFileSystem::ReleaseMemBuffer()
{
    if ((m_MemFlags & MEM_FILE_OWNS_VIEW) != 0)
    {
        if ((m_MemFlags & MEM_FILE_VIRTUAL_ALLOC) != 0)
        {
            VirtualFree(m_MappedView, 0, MEM_RELEASE);
            m_MappedView = nullptr;
            return;
        }
        free(m_MappedView);
    }
    m_MappedView = nullptr;
}

// Consume leading dot components against the stored path. A failed parent step
// still leaves the remaining suffix to append.
int DACOM_API CMemFileSystem::ResolvePath(char* destArg, const char* srcArg,
                     unsigned long destCharsArg)
{
    char* dest = destArg;
    const char* src = srcArg;
    const long destChars = (long)destCharsArg;
    int result = 1;
    if (destChars <= 0)
        return 0;
    if (src[0] == '\\' || src[0] == '/')
    {
        std::strncpy(dest, src, (size_t)destChars);
        dest[destChars - 1] = '\0';
        return 1;
    }
    std::strncpy(dest, m_RootPath, (size_t)destChars);
    if (src[0] == '.')
    {
        if (IsJoinSeparator(src[1]))
            src = src + 2;
        while (src[0] == '.' && src[1] == '.')
        {
            const long length = (long)(std::strlen(dest));
            if (length <= 2)
                result = 0;
            else
            {
                dest[length - 1] = '\0';
                char* lastSeparator = nullptr;
                for (char* cursor = dest; *cursor != '\0'; ++cursor)
                {
                    if (IsJoinSeparator(*cursor))
                        lastSeparator = cursor;
                }
                if (lastSeparator != nullptr)
                    lastSeparator[1] = '\0';
                else
                    result = 0;
            }
            src = src + 2;
            if (IsJoinSeparator(src[0]))
                src = src + 1;
        }
    }
    const long length = (long)(std::strlen(dest));
    const long remaining = destChars - length;
    if (remaining > 0)
        std::strncpy(dest + length, src, (size_t)remaining);
    return result;
}

int DACOM_API CMemFileSystem::GetParentFileSystem(IFileSystem** out)
{
    *out = nullptr;
    return -1;
}

int DACOM_API CMemFileSystem::GetFilePosition(unsigned long handle, unsigned long* highOut)
{
    if (handle != 0)
        return -1;
    if (highOut != nullptr)
        *highOut = 0;
    return (int)m_MappedPos;
}

// A valid write returns success even if the buffer holds only part of the data.
// bytesWritten reports how far the cursor advanced.
int DACOM_API CMemFileSystem::Write(unsigned long handle, const void* buffer, unsigned long size,
                     unsigned long* bytesWritten, const void* positionOverride)
{
    if (handle != 0 || (m_Access & GENERIC_WRITE) == 0)
        return 0;
    if (positionOverride != nullptr)
        m_MappedPos = static_cast<const OVERLAPPED*>(positionOverride)->Offset;
    unsigned long toWrite = size;
    const unsigned long end = m_MappedPos + size;
    if (end > m_AllocSize)
    {
        if ((m_MemFlags & MEM_FILE_FIXED_SIZE) != 0)
        {
            if (m_MappedPos >= m_AllocSize)
                toWrite = 0;
            else
                toWrite = m_AllocSize - m_MappedPos;
        }
        else
        {
            // Unsigned, wraps, no clamp.
            const unsigned long newSize = (end + VIEW_GROWTH_ROOM) & VIEW_PAGE_MASK;
            void* newView = VirtualAlloc(nullptr, newSize, MEM_COMMIT, PAGE_READWRITE);
            if (newView == nullptr)
                toWrite = 0;
            else
            {
                if (m_MappedView != nullptr)
                {
                    std::memcpy(newView, m_MappedView, m_AllocSize);
                    VirtualFree(m_MappedView, 0, MEM_RELEASE);
                }
                m_MappedView = newView;
                m_AllocSize = newSize;
                m_MappedSize = newSize;
                m_MemFlags = m_MemFlags | MEM_FILE_VIRTUAL_ALLOC;
            }
        }
    }
    if (toWrite != 0)
        std::memcpy(static_cast<char*>(m_MappedView) + m_MappedPos, buffer, toWrite);
    if (bytesWritten != nullptr)
        *bytesWritten = toWrite;
    m_MappedPos = m_MappedPos + toWrite;
    if (toWrite != 0 && m_LogicalSize < m_MappedPos)
        m_LogicalSize = m_MappedPos;
    return 1;
}

// Set the logical length to the cursor even if allocation of a larger view fails.
// Retail: 0x06b774b0
int DACOM_API CMemFileSystem::SetEndOfFile(unsigned long)
{
    if ((m_Access & GENERIC_WRITE) == 0)
        return 0;
    if (m_MappedPos > m_AllocSize)
    {
        if ((m_MemFlags & MEM_FILE_FIXED_SIZE) != 0)
            return 0;
        // Same round-up as Write.
        const unsigned long newSize = (m_MappedPos + VIEW_GROWTH_ROOM) & VIEW_PAGE_MASK;
        void* newView = VirtualAlloc(nullptr, newSize, MEM_COMMIT, PAGE_READWRITE);
        if (newView != nullptr)
        {
            if (m_MappedView != nullptr)
            {
                std::memcpy(newView, m_MappedView, m_AllocSize);
                VirtualFree(m_MappedView, 0, MEM_RELEASE);
            }
            m_MappedView = newView;
            m_MemFlags = m_MemFlags | MEM_FILE_VIRTUAL_ALLOC;
            m_AllocSize = newSize;
            m_MappedSize = newSize;
        }
    }
    m_LogicalSize = m_MappedPos;
    return 1;
}

// Clamp the cursor to the logical end. Short reads, including zero bytes, succeed.
int DACOM_API CMemFileSystem::Read(unsigned long handle, void* buffer, unsigned long size,
                   unsigned long* bytesRead, unsigned long extra)
{
    if (handle != 0)
        return 0;
    if (extra != 0)
        m_MappedPos = reinterpret_cast<const OVERLAPPED*>(extra)->Offset;
    if (m_MappedPos > m_LogicalSize)
        m_MappedPos = m_LogicalSize;
    unsigned long remain = 0;
    if (m_MappedPos < m_LogicalSize)
        remain = m_LogicalSize - m_MappedPos;
    unsigned long got = size;
    if (got > remain)
        got = remain;
    // No checks on buffer or bytesRead.
    std::memcpy(buffer, static_cast<char*>(m_MappedView) + m_MappedPos, got);
    *bytesRead = got;
    m_MappedPos = m_MappedPos + got;
    return 1;
}

unsigned long DACOM_API CMemFileSystem::GetSize(unsigned long handle, unsigned long* highOut)
{
    if (handle != 0)
        return INVALID_FILE_SIZE;
    if (highOut != nullptr)
        *highOut = 0;
    return m_LogicalSize;
}

// For FILE_END subtract the offset from capacity, even when the file is shorter.
// Retail: 0x06b77460
int DACOM_API CMemFileSystem::SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                     unsigned long origin)
{
    if (handle != 0)
        return -1;
    unsigned long newPos = offLow;
    if (origin == FILE_CURRENT)
        newPos = m_MappedPos + offLow;
    else if (origin == FILE_END)
        newPos = m_AllocSize - offLow;
    m_MappedPos = newPos;
    if (offHighOut != nullptr)
        *offHighOut = 0;
    return (int)newPos;
}
