// UTFWalker: reads the records of a UTF archive in place, resolves paths and handles, and
// searches with wildcards.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <list>
#include <new>

#include "DACOM/CallDacomStricmp.h"

// Helpers local to this file.
namespace
{
    // The folded values of the characters from 0x80 up.
    const unsigned char UTF_FOLD_BELOW_TABLE[128] = {
        0x62, 0x75, 0x69, 0x6C, 0x64, 0x73, 0x5C, 0x64, 0x61, 0x6C, 0x69, 0x62, 0x73, 0x5C, 0x64, 0x61,
        0x6C, 0x69, 0x62, 0x73, 0x2D, 0x62, 0x75, 0x69, 0x6C, 0x64, 0x5C, 0x62, 0x75, 0x69, 0x6C, 0x64,
        0x5C, 0x53, 0x72, 0x63, 0x5C, 0x44, 0x4F, 0x53, 0x46, 0x69, 0x6C, 0x65, 0x5C, 0x52, 0x65, 0x61,
        0x64, 0x46, 0x69, 0x6C, 0x65, 0x5C, 0x42, 0x61, 0x73, 0x65, 0x55, 0x54, 0x46, 0x2E, 0x63, 0x70,
        0x70, 0x00, 0x00, 0x00, 0x61, 0x74, 0x74, 0x65, 0x6D, 0x70, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x74,
        0x6F, 0x20, 0x63, 0x6C, 0x6F, 0x73, 0x65, 0x20, 0x69, 0x6E, 0x76, 0x61, 0x6C, 0x69, 0x64, 0x20,
        0x68, 0x61, 0x6E, 0x64, 0x6C, 0x65, 0x20, 0x28, 0x25, 0x73, 0x29, 0x00, 0x31, 0x2E, 0x31, 0x31,
        0x5F, 0x49, 0x46, 0x69, 0x6C, 0x65, 0x53, 0x79, 0x73, 0x74, 0x65, 0x6D, 0x00, 0x00, 0x00, 0x00,
    };

    char FoldUTFWildChar(char value)
    {
        const unsigned char byte = (unsigned char)value;
        if (byte >= 0x80)
            return (char)(UTF_FOLD_BELOW_TABLE[byte - 0x80]);
        if (byte >= 'A' && byte <= 'Z')
            return (char)(byte + ('a' - 'A'));
        if (byte == '\\')
            return '/';
        return (char)byte;
    }

    // Matches '*' and '?'.
    int MatchUTFStarQuestion(const char* name, const char* pattern)
    {
        char patternChar = *pattern;
        for (;;)
        {
            if (patternChar == '*')
            {
                int matched = MatchUTFStarQuestion(name, pattern + 1);
                if (matched != 0 || *name == '\0')
                    return matched;

                while (true)
                {
                    name = name + 1;
                    matched = MatchUTFStarQuestion(name, pattern + 1);
                    if (matched != 0)
                        break;
                    if (*name == '\0')
                        return 0;
                }
                return matched;
            }
            if (patternChar == '\0')
            {
                if (*name == '\0')
                    return 1;
                if (FoldUTFWildChar(patternChar) != FoldUTFWildChar(*name))
                    return 0;
            }
            else if (patternChar != '?')
            {
                if (FoldUTFWildChar(patternChar) != FoldUTFWildChar(*name))
                    return 0;
            }
            else if (*name == '\0')
                return 0;
            patternChar = pattern[1];
            pattern = pattern + 1;
            name = name + 1;
        }
    }

    // A pattern without a dot matches every extension; one that starts with a dot matches every
    // name.
    int MatchUTFWildcard(const char* name, const char* pattern)
    {
        char preparedPattern[264];
        char preparedName[264];
        const char* patternDot = std::strchr(pattern, '.');
        if (patternDot == nullptr)
        {
            CopyPath(preparedPattern, sizeof(preparedPattern), pattern);
            const unsigned long len = (unsigned long)(std::strlen(preparedPattern));
            if (len + 2 < sizeof(preparedPattern))
            {
                preparedPattern[len] = '.';
                preparedPattern[len + 1] = '*';
                preparedPattern[len + 2] = '\0';
            }
        }
        else if (patternDot == pattern)
        {
            preparedPattern[0] = '*';
            CopyPath(preparedPattern + 1, sizeof(preparedPattern) - 1, pattern);
        }
        else
            CopyPath(preparedPattern, sizeof(preparedPattern), pattern);

        CopyPath(preparedName, sizeof(preparedName), name);
        if (std::strchr(name, '.') == nullptr)
        {
            const unsigned long len = (unsigned long)(std::strlen(preparedName));
            if (len + 1 < sizeof(preparedName))
            {
                preparedName[len] = '.';
                preparedName[len + 1] = '\0';
            }
        }
        return MatchUTFStarQuestion(preparedName, preparedPattern);
    }
} // namespace

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset)
{
    unsigned long value = 0;
    std::memcpy(&value, base + offset, sizeof(value));
    return value;
}

// Helpers local to this file.
namespace
{
    void UTFPackedToFileTime(unsigned long packed, FILETIME* out)
    {
        DosDateTimeToFileTime((WORD)packed, (WORD)(packed >> 16), out);
    }

    constexpr unsigned long ALL_FILES_MASK = 0x002A2E2A;

    constexpr unsigned long MAPPED_PAGE_SIZE = 0x1000;

    const char* FindUTFComponentEnd(const char* cursor)
    {
        while (*cursor != '\0')
        {
            if (*cursor == '\\' || *cursor == '/')
                return cursor;
            cursor = cursor + 1;
        }
        return nullptr;
    }
} // namespace

UTFWalker::UTFWalker(bool largeNodes, const char* archivePath)
    : m_LargeNodes(largeNodes), m_FaultReported(false), m_ArchivePath(archivePath), m_View(nullptr),
      m_ReadableSize(0), m_LastRecordOffset(0), m_DataSection(0), m_RootHandle(nullptr),
      m_Strings(nullptr), m_StringsReadable(0), m_SafeNameEnd(0), m_FreeCount(0), m_LastError(0)
{
    std::memset(&m_FirstBlock, 0, sizeof(m_FirstBlock));
    std::memset(m_ArchiveTimes, 0, sizeof(m_ArchiveTimes));
}

UTFWalker::~UTFWalker()
{
    while (m_FirstBlock.Next != nullptr)
    {
        UTFFindBlock* block = m_FirstBlock.Next;
        m_FirstBlock.Next = block->Next;
        delete block;
    }
}

// Small records have no times of their own; they get those of the file.
bool UTFWalker::InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize)
{
    if (!m_LargeNodes &&
        GetFileTime(file, &m_ArchiveTimes[ARCHIVE_TIME_CREATION], &m_ArchiveTimes[ARCHIVE_TIME_ACCESS],
                    &m_ArchiveTimes[ARCHIVE_TIME_WRITE]) == 0)
        return false;
    const unsigned char* header = static_cast<const unsigned char*>(mapView);
    if (header == nullptr || mapSize <= UTF_HEADER_SIZE)
        return false;
    m_View = header;
    if (ReadUTFDword(header, offsetof(UTFHeader, NodeSize)) !=
        (m_LargeNodes ? UTF_LARGE_NODE_SIZE : UTF_SMALL_NODE_SIZE))
        return false;
    const unsigned long treeOffset = ReadUTFDword(header, offsetof(UTFHeader, TreeOffset));
    const unsigned long stringOffset = ReadUTFDword(header, offsetof(UTFHeader, StringOffset));
    const unsigned long nodeSize = m_LargeNodes ? UTF_LARGE_NODE_SIZE : UTF_SMALL_NODE_SIZE;
    if (treeOffset >= mapSize || mapSize - treeOffset < nodeSize || stringOffset >= mapSize)
    {
        ReportFault("the node tree is outside the file, so the file is skipped", "\\");
        return false;
    }
    m_ReadableSize = mapSize;
    if (file != INVALID_HANDLE_VALUE)
        m_ReadableSize = (mapSize + MAPPED_PAGE_SIZE - 1) & ~(MAPPED_PAGE_SIZE - 1);
    m_LastRecordOffset = mapSize - treeOffset - nodeSize;
    m_DataSection = ReadUTFDword(header, offsetof(UTFHeader, DataOffset));
    const unsigned char* tree = header + treeOffset;
    m_RootHandle = AllocHandle(tree);
    m_Strings = reinterpret_cast<const char*>(header + stringOffset);
    m_StringsReadable = m_ReadableSize - stringOffset;
    SetSafeNameEnd();
    return true;
}

// The offset behind the last terminator in the name block.
void UTFWalker::SetSafeNameEnd()
{
    unsigned long offset = ReadUTFDword(m_View, offsetof(UTFHeader, StringSize));
    if (offset > m_StringsReadable)
        offset = m_StringsReadable;
    while (offset != 0 && m_Strings[offset - 1] != '\0')
        --offset;
    m_SafeNameEnd = offset;
}

void UTFWalker::ReportFault(const char* problem, const char* node) const
{
    if (m_FaultReported)
        return;
    m_FaultReported = true;
    char message[0x400];
    _snprintf(message, sizeof(message), "UTF file '%s', node '%s': %s\n", m_ArchivePath, node, problem);
    message[sizeof(message) - 1] = '\0';
    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, message);
}

int UTFWalker::GetAttributes(const char* path, const UTFHandle* base) const
{
    const unsigned char* node = ResolveBase(base);
    if (node == nullptr)
        return -1;
    node = WalkPath(node, path);
    if (node == nullptr)
        return -1;
    return IsDirectoryRecord(node) ? FILE_ATTRIBUTE_DIRECTORY : 0;
}

// Retail: 0x06b717a0
bool UTFWalker::IsValidHandle(unsigned long value) const
{
    if (value == NO_FILE_HANDLE)
        return false;
    std::list<UTFHandle>::const_iterator it = m_Handles.begin();
    while (it != m_Handles.end())
    {
        if ((unsigned long)(&*it) == value)
            return true;
        ++it;
    }
    return false;
}

// Retail: 0x06b71790
UTFHandle* UTFWalker::HandleFromValue(unsigned long value)
{
    if (value == NO_FILE_HANDLE)
        return nullptr;
    return reinterpret_cast<UTFHandle*>(value);
}

UTFHandle* UTFWalker::Open(const char* path, const UTFHandle* base, unsigned long findID)
{
    const unsigned char* node = nullptr;
    if (findID != NO_FILE_HANDLE)
    {
        const UTFFindSlot* slot = SlotFromID(findID);
        if (slot == nullptr || slot->Next == nullptr)
            return nullptr;
        node = slot->Last;
    }
    else
    {
        node = ResolveBase(base);
        if (node != nullptr)
            node = WalkPath(node, path);
    }
    if (node == nullptr)
        return nullptr;
    if (!IsDirectoryRecord(node) && !IsDataInFile(node))
    {
        ReportFault("the data ends outside the file, so the node is skipped", RecordName(node));
        return nullptr;
    }
    return AllocHandle(node);
}

// Retail: 0x06b719b0
void UTFWalker::CloseHandle(UTFHandle* handle)
{
    if (handle != nullptr)
    {
        handle->Node = nullptr;
        ++m_FreeCount;
    }
}

// Only the last part of pattern is a mask.
int UTFWalker::FindFirst(const char* pattern, WIN32_FIND_DATAA* out, const UTFHandle* base)
{
    const unsigned char* node = base != nullptr ? base->Node : m_RootHandle->Node;

    const char* lastSeparator = nullptr;
    const char* scan = pattern;
    while (*scan != '\0')
    {
        if (IsJoinSeparator(*scan))
            lastSeparator = scan;
        scan = scan + 1;
    }
    const char* mask = pattern;
    if (lastSeparator != nullptr)
    {
        mask = lastSeparator + 1;
        if (lastSeparator != pattern)
        {
            char directory[MAX_PATH];
            size_t length = (size_t)(lastSeparator - pattern);
            if (length > sizeof(directory) - 1)
                length = sizeof(directory) - 1;
            std::memcpy(directory, pattern, length);
            directory[length] = '\0';
            if (node == nullptr)
                node = m_RootHandle->Node;
            if (node != nullptr)
                node = WalkPath(node, directory);
        }
    }
    if (node == nullptr || !IsDirectoryRecord(node))
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return -1;
    }

    const unsigned char* first = nullptr;
    unsigned long remaining = 0;
    if (m_LargeNodes)
        first = RecordAt(ReadUTFDword(node, UTF_LARGE_CHILD_OR_DATA));
    else
    {
        first = RecordAt(ReadUTFDword(node, UTF_SMALL_CHILD_OR_DATA));
        remaining = ReadUTFDword(node, UTF_SMALL_COUNT_OR_SIZE);
    }

    UTFFindBlock* block = &m_FirstBlock;
    unsigned long index = 0;
    unsigned long slotIndex = 0;
    for (;;)
    {
        slotIndex = 0;
        while (slotIndex < UTF_FIND_BLOCK_SLOTS && block->Slots[slotIndex].Next != nullptr)
        {
            ++slotIndex;
            ++index;
        }
        if (slotIndex < UTF_FIND_BLOCK_SLOTS)
            break;
        if (block->Next == nullptr)
        {
            UTFFindBlock* added =
                new (std::nothrow) UTFFindBlock{};
            block->Next = added;
            if (added == nullptr)
            {
                m_LastError = ERROR_OUT_OF_STRUCTURES;
                return -1;
            }
        }
        block = block->Next;
    }

    UTFFindSlot* slot = &block->Slots[slotIndex];
    slot->Next = first;
    slot->Last = nullptr;
    std::strncpy(slot->Pattern, mask, MAX_PATH);
    slot->Remaining = remaining;
    slot->LoopCheck.Start(first);
    const unsigned long id = index + 1;
    if (!FindNext(id, out))
    {
        FindClose(id);
        return -1;
    }
    return (int)id;
}

// The match is kept for Open.
bool UTFWalker::FindNext(unsigned long id, WIN32_FIND_DATAA* out)
{
    UTFFindSlot* slot = SlotFromID(id);
    if (slot == nullptr || slot->Next == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return false;
    }
    if (slot->Next == m_RootHandle->Node)
    {
        m_LastError = ERROR_NO_MORE_FILES;
        return false;
    }
    const char* mask = slot->Pattern;
    const bool all = mask[0] == '*' &&
                      (mask[1] == '\0' ||
                       ReadUTFDword(reinterpret_cast<const unsigned char*>(mask), 0) == ALL_FILES_MASK);
    if (!all && MatchUTFWildcard(RecordName(slot->Next), mask) == 0)
    {
        for (;;)
        {
            AdvanceSlot(slot);
            if (slot->Next == m_RootHandle->Node)
            {
                m_LastError = ERROR_NO_MORE_FILES;
                return false;
            }
            if (MatchUTFWildcard(RecordName(slot->Next), mask) != 0)
                break;
        }
    }

    const unsigned char* record = slot->Next;
    if (m_LargeNodes)
    {
        out->dwFileAttributes = ReadUTFDword(record, UTF_LARGE_FLAGS);
        UTFPackedToFileTime(ReadUTFDword(record, UTF_LARGE_CREATION_TIME), &out->ftCreationTime);
        UTFPackedToFileTime(ReadUTFDword(record, UTF_LARGE_ACCESS_TIME), &out->ftLastAccessTime);
        UTFPackedToFileTime(ReadUTFDword(record, UTF_LARGE_WRITE_TIME), &out->ftLastWriteTime);
        out->nFileSizeHigh = 0;
        out->dwReserved0 = 0;
        out->nFileSizeLow = ReadUTFDword(record, UTF_LARGE_DATA_SIZE);
        out->dwReserved1 = 0;
    }
    else
    {
        const bool directory = (ReadUTFDword(record, UTF_SMALL_NAME) >> UTF_SMALL_DIRECTORY_SHIFT) != 0;
        out->dwFileAttributes = directory ? FILE_ATTRIBUTE_DIRECTORY : 0u;
        out->ftCreationTime = m_ArchiveTimes[ARCHIVE_TIME_CREATION];
        out->ftLastAccessTime = m_ArchiveTimes[ARCHIVE_TIME_ACCESS];
        out->ftLastWriteTime = m_ArchiveTimes[ARCHIVE_TIME_WRITE];
        out->nFileSizeHigh = 0;
        out->nFileSizeLow = directory ? 0 : ReadUTFDword(record, UTF_SMALL_COUNT_OR_SIZE);
        out->dwReserved0 = 0;
        out->dwReserved1 = 0;
    }
    const char* name = RecordName(record);
    unsigned long length = 0;
    while (name[length] != '\0' && length < MAX_PATH - 1)
    {
        out->cFileName[length] = name[length];
        ++length;
    }
    out->cFileName[length] = '\0';
    out->cAlternateFileName[0] = '\0';
    slot->Last = record;
    AdvanceSlot(slot);
    return true;
}

bool UTFWalker::FindClose(unsigned long id)
{
    UTFFindSlot* slot = SlotFromID(id);
    if (slot == nullptr || slot->Next == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return false;
    }
    slot->Next = nullptr;
    return true;
}

bool UTFWalker::GetFileTimes(const UTFHandle* handle, FILETIME* creation, FILETIME* access,
                             FILETIME* write) const
{
    if (handle == nullptr)
        return false;
    if (!m_LargeNodes)
    {
        if (creation != nullptr)
            *creation = m_ArchiveTimes[ARCHIVE_TIME_CREATION];
        if (access != nullptr)
            *access = m_ArchiveTimes[ARCHIVE_TIME_ACCESS];
        if (write != nullptr)
            *write = m_ArchiveTimes[ARCHIVE_TIME_WRITE];
        return true;
    }
    const unsigned char* node = handle->Node;
    if (node == nullptr)
        return false;
    if (creation != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, UTF_LARGE_CREATION_TIME), creation);
    if (access != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, UTF_LARGE_ACCESS_TIME), access);
    if (write != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, UTF_LARGE_WRITE_TIME), write);
    return true;
}

bool UTFWalker::IsDirectoryRecord(const unsigned char* record) const
{
    if (m_LargeNodes)
        return (record[UTF_LARGE_FLAGS] & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return (ReadUTFDword(record, UTF_SMALL_NAME) >> UTF_SMALL_DIRECTORY_SHIFT) != 0;
}

const char* UTFWalker::RecordName(const unsigned char* record) const
{
    unsigned long offset = 0;
    if (m_LargeNodes)
        offset = ReadUTFDword(record, UTF_LARGE_NAME);
    else
        offset = (ReadUTFDword(record, UTF_SMALL_NAME) & UTF_SMALL_NAME_MASK) + UTF_SMALL_NAME_SKIP;
    if (offset >= m_SafeNameEnd)
    {
        // A name outside the name block.
        if (offset >= m_StringsReadable ||
            std::memchr(m_Strings + offset, '\0', m_StringsReadable - offset) == nullptr)
            return "";
    }
    return m_Strings + offset;
}

const unsigned char* UTFWalker::RecordAt(unsigned long offset) const
{
    if (offset > m_LastRecordOffset)
    {
        ReportFault("a node is outside the file, so the list of nodes ends here", "");
        return m_RootHandle->Node;
    }
    return m_RootHandle->Node + offset;
}

const unsigned char* UTFWalker::NextSibling(const unsigned char* record, UTFLoopCheck* loopCheck) const
{
    const unsigned char* next = RecordAt(ReadUTFDword(record, UTF_LARGE_NEXT_SIBLING));
    if (next != m_RootHandle->Node && loopCheck->IsRepeated(next))
    {
        ReportFault("the list of nodes leads back to itself and ends here", RecordName(record));
        return m_RootHandle->Node;
    }
    return next;
}

bool UTFWalker::IsDataInFile(const unsigned char* record) const
{
    const unsigned long size =
        ReadUTFDword(record, m_LargeNodes ? UTF_LARGE_DATA_SIZE : UTF_SMALL_COUNT_OR_SIZE);
    if (size == 0)
        return true;
    const unsigned long offset =
        ReadUTFDword(record, m_LargeNodes ? UTF_LARGE_CHILD_OR_DATA : UTF_SMALL_CHILD_OR_DATA);
    return (unsigned long long)m_DataSection + offset + size <= m_ReadableSize;
}

const unsigned char* UTFWalker::ResolveBase(const UTFHandle* base) const
{
    const unsigned char* node = nullptr;
    if (base != nullptr)
        node = base->Node;
    if (node == nullptr)
        node = m_RootHandle->Node;
    return node;
}

const unsigned char* UTFWalker::FindChild(const char* name, const unsigned char* directory) const
{
    const unsigned char* root = m_RootHandle->Node;
    if (m_LargeNodes)
    {
        const unsigned char* record = RecordAt(ReadUTFDword(directory, UTF_LARGE_CHILD_OR_DATA));
        UTFLoopCheck loopCheck;
        loopCheck.Start(record);
        while (record != root)
        {
            if (CallDacomStricmp(name, RecordName(record)) == 0)
                return record;
            record = NextSibling(record, &loopCheck);
        }
        return nullptr;
    }
    unsigned long offset = ReadUTFDword(directory, UTF_SMALL_CHILD_OR_DATA);
    const unsigned long end = offset + ReadUTFDword(directory, UTF_SMALL_COUNT_OR_SIZE) * UTF_SMALL_NODE_SIZE;
    while (offset < end)
    {
        const unsigned char* record = RecordAt(offset);
        if (record == root)
            return nullptr;
        if (CallDacomStricmp(name, RecordName(record)) == 0)
            return record;
        offset = offset + UTF_SMALL_NODE_SIZE;
    }
    return nullptr;
}

// Starts at node, also when path begins with a separator.
const unsigned char* UTFWalker::WalkPath(const unsigned char* node, const char* path) const
{
    const char* cursor = path;
    if (*cursor == '\\' || *cursor == '/')
        cursor = cursor + 1;
    if (*cursor == '\0')
        return node;
    char component[MAX_PATH];
    for (;;)
    {
        if (!IsDirectoryRecord(node))
            return nullptr;
        const char* end = FindUTFComponentEnd(cursor);
        if (end == nullptr)
            return FindChild(cursor, node);
        size_t length = (size_t)(end - cursor);
        if (length > sizeof(component) - 1)
            length = sizeof(component) - 1;
        std::memcpy(component, cursor, length);
        component[length] = '\0';
        node = FindChild(component, node);
        if (node == nullptr)
            return nullptr;
        cursor = end + 1;
        if (*cursor == '\0')
            return node;
    }
}

// Reuses a closed handle. The addresses of handles do not change.
UTFHandle* UTFWalker::AllocHandle(const unsigned char* node)
{
    if (m_FreeCount != 0)
    {
        std::list<UTFHandle>::iterator it = m_Handles.begin();
        while (it != m_Handles.end())
        {
            if (it->Node == nullptr)
            {
                --m_FreeCount;
                it->Node = node;
                it->Position = 0;
                return &*it;
            }
            ++it;
        }
    }
    UTFHandle handle;
    handle.LargeNodes = m_LargeNodes;
    handle.Node = node;
    handle.Position = 0;
    m_Handles.push_back(handle);
    return &m_Handles.back();
}

UTFFindSlot* UTFWalker::SlotFromID(unsigned long id)
{
    unsigned long index = id - 1;
    UTFFindBlock* block = &m_FirstBlock;
    while (index >= UTF_FIND_BLOCK_SLOTS)
    {
        block = block->Next;
        if (block == nullptr)
            return nullptr;
        index = index - UTF_FIND_BLOCK_SLOTS;
    }
    return &block->Slots[index];
}

void UTFWalker::AdvanceSlot(UTFFindSlot* slot) const
{
    if (m_LargeNodes)
    {
        slot->Next = NextSibling(slot->Next, &slot->LoopCheck);
        return;
    }
    if (slot->Remaining > 1)
    {
        --slot->Remaining;
        slot->Next = RecordAt((unsigned long)(slot->Next - m_RootHandle->Node) + UTF_SMALL_NODE_SIZE);
        return;
    }
    slot->Next = m_RootHandle->Node;
}
