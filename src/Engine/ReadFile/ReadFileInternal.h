// The file subsystem's internal declarations: the module's constants and globals, the
// helpers more than one of its sources uses, the UTF and DOS records, and the classes
// (UTFWalker, CFileSystemBase with CDosFileSystem, CUTFFileSystem and CMemFileSystem,
// CSearchPathInstance). Only ReadFile's own sources include it. The
// shared functions are defined in the source of their main user: the path helpers in
// FileSystemBase.cpp, InvokeDosRootLockedCall in MemFileSystem.cpp, ReadUTFDword in
// UTFWalker.cpp; the globals in ReadFile.cpp.
//
// Retail: ReadFile.dll.

#pragma once

#include "ReadFile/ReadFile.h"
#include "DACOM/CountedComponent.h"

#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <string>
#include <vector>

// The file or archive cannot be opened, or a SearchPath has no folders. GetFileSystemError has the
// Win32 error, if there is one.
static const Genresult GR_OPEN_FAILED = (Genresult)0xFFFFFFFA;

class CDosFileSystem;
extern CDosFileSystem* g_DosFactory;
extern CRITICAL_SECTION* g_DosRootLock;
extern ICOManager* g_Dacom;

int InvokeDosRootLockedCall(unsigned long firstArgument, unsigned long callback,
                            unsigned long secondArgument);
void CopyPath(char* dest, unsigned long destChars, const char* source);
int CopyClampedPathSuffix(char* out, unsigned long maxChars, const char* source);
bool IsJoinSeparator(char value);
bool JoinRoot(const char* root, const char* rel, char* out, long outChars);

// The header of a UTF archive, at the start of the file.
struct UTFHeader
{
    unsigned long Magic;
    unsigned long Version;
    unsigned long TreeOffset;
    unsigned long TreeSize;
    unsigned long FirstFreeNode; // file offset of the first unused node, or 0; not read
    unsigned long NodeSize;
    unsigned long StringOffset;
    // The size of the name block.
    unsigned long StringSize;
    unsigned long StringUsedSize; // the part of the name block in use
    unsigned long DataOffset;     // start of the data that the records' data offsets count from
    // The unused blocks of the data, not read. Each starts with its size and the data offset of the
    // next one.
    unsigned long FirstFreeData; // file offset, or 0
    unsigned long FreeDataSize;  // of all blocks
    unsigned long FileTimeLow; // when the file was written
    unsigned long FileTimeHigh;
};

const unsigned long UTF_MAGIC = 0x20465455; // "UTF "
const unsigned long UTF_VERSION = 0x101;
const unsigned long UTF_HEADER_SIZE = 0x38;
static_assert(sizeof(UTFHeader) == UTF_HEADER_SIZE, "UTFHeader size");
static_assert(offsetof(UTFHeader, TreeOffset) == 0x08, "UTFHeader.TreeOffset");
static_assert(offsetof(UTFHeader, NodeSize) == 0x14, "UTFHeader.NodeSize");
static_assert(offsetof(UTFHeader, StringOffset) == 0x18, "UTFHeader.StringOffset");
static_assert(offsetof(UTFHeader, DataOffset) == 0x24, "UTFHeader.DataOffset");
static_assert(offsetof(UTFHeader, FileTimeLow) == 0x30, "UTFHeader.FileTimeLow");

// UTFHeader::NodeSize. All archives of the stock game have large nodes.
const unsigned long UTF_SMALL_NODE_SIZE = 0x0C;
const unsigned long UTF_LARGE_NODE_SIZE = 0x2C;

// Byte offsets in a large node record. The offsets of siblings and children count from the first
// node, which also ends a list of siblings. The times are DOS dates and times.
const unsigned long UTF_LARGE_NEXT_SIBLING = 0x00;
const unsigned long UTF_LARGE_NAME = 0x04;          // offset in the string block
const unsigned long UTF_LARGE_FLAGS = 0x08;         // FILE_ATTRIBUTE_* bits
const unsigned long UTF_LARGE_CHILD_OR_DATA = 0x10; // first child (directory) or data offset (leaf)
const unsigned long UTF_LARGE_DATA_SIZE = 0x1C;
const unsigned long UTF_LARGE_CREATION_TIME = 0x20;
const unsigned long UTF_LARGE_ACCESS_TIME = 0x24;
const unsigned long UTF_LARGE_WRITE_TIME = 0x28;

// Byte offsets in a small node record. Siblings follow each other. The first dword has the
// directory flag in its top bit and the name offset below it.
const unsigned long UTF_SMALL_NAME = 0x00;
const unsigned long UTF_SMALL_CHILD_OR_DATA = 0x04; // first child (directory) or data offset (leaf)
const unsigned long UTF_SMALL_COUNT_OR_SIZE = 0x08; // child count (directory) or data size (leaf)
const unsigned long UTF_SMALL_DIRECTORY_SHIFT = 31;
const unsigned long UTF_SMALL_NAME_MASK = 0x7FFFFFFF;
const unsigned long UTF_SMALL_NAME_SKIP = 4;

struct UTFArchiveMap
{
    HANDLE File;           // -1 when none
    HANDLE Mapping;
    void* View;
    unsigned long Size;
};

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset);

// An open node; Node is null after it was closed.
struct UTFHandle
{
    bool LargeNodes;
    const unsigned char* Node;
    unsigned long Position;

    bool IsDirectory() const
    {
        if (LargeNodes)
            return (Node[UTF_LARGE_FLAGS] & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return (ReadUTFDword(Node, UTF_SMALL_NAME) >> UTF_SMALL_DIRECTORY_SHIFT) != 0;
    }

    unsigned long Size() const
    {
        return ReadUTFDword(Node, LargeNodes ? UTF_LARGE_DATA_SIZE : UTF_SMALL_COUNT_OR_SIZE);
    }

    unsigned long DataOffset() const
    {
        return ReadUTFDword(Node, LargeNodes ? UTF_LARGE_CHILD_OR_DATA : UTF_SMALL_CHILD_OR_DATA);
    }
};

// Finds a list of siblings that leads back to itself. It compares each record with one earlier
// record, which it replaces after 8, 16, 32, ... records.
struct UTFLoopCheck
{
    const unsigned char* Mark;
    unsigned long Steps;
    unsigned long Limit;

    void Start(const unsigned char* first)
    {
        Mark = first;
        Steps = 0;
        Limit = 8;
    }

    bool IsRepeated(const unsigned char* record)
    {
        if (record == Mark)
            return true;
        if (++Steps == Limit)
        {
            Mark = record;
            Steps = 0;
            Limit *= 2;
        }
        return false;
    }
};

// A running search: the next record, the last match, the pattern and the number of records left.
struct UTFFindSlot
{
    const unsigned char* Next;
    const unsigned char* Last;
    char Pattern[0x108];
    unsigned long Remaining;
    UTFLoopCheck LoopCheck; // large nodes only
};

enum ArchiveTime
{
    ARCHIVE_TIME_CREATION,
    ARCHIVE_TIME_ACCESS,
    ARCHIVE_TIME_WRITE,
    ARCHIVE_TIME_COUNT,
};

struct DosOpenFile
{
    HANDLE File;
    HANDLE Mapping;
    void* View;
    unsigned long Size;
    unsigned long Pos;
};

struct DosMapToken
{
    DosOpenFile* Open;
};

// Reads the records of a UTF archive in place, in both layouts. In a damaged archive a list of
// siblings ends at a record outside the file or at a record that was already read, and a leaf with
// data outside the file cannot be opened. The first fault is written to FLSpew.txt.
class UTFWalker
{
public:
    // archivePath is for messages and must stay valid.
    UTFWalker(bool largeNodes, const char* archivePath);

    UTFHandle* GetRootHandle() const
    {
        return m_RootHandle;
    }

    // The start of the archive.
    const unsigned char* GetView() const
    {
        return m_View;
    }

    unsigned long GetLastError() const
    {
        return m_LastError;
    }

    // file is INVALID_HANDLE_VALUE for an archive in a memory buffer.
    bool InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize);

    // FILE_ATTRIBUTE_DIRECTORY or 0; -1 when path does not exist.
    int GetAttributes(const char* path, const UTFHandle* base) const;

    // True for every handle that Open has returned, also after it was closed.
    bool IsValidHandle(unsigned long value) const;

    // Null for NO_FILE_HANDLE. Does not check that the value is a handle.
    static UTFHandle* HandleFromValue(unsigned long value);

    // With a findID, opens the last match of that search; else follows path from base.
    UTFHandle* Open(const char* path, const UTFHandle* base, unsigned long findID);

    void CloseHandle(UTFHandle* handle);

    // A null base means the root.
    int FindFirst(const char* pattern, WIN32_FIND_DATAA* out, const UTFHandle* base);

    bool FindNext(unsigned long id, WIN32_FIND_DATAA* out);

    // False when there is no such search.
    bool FindClose(unsigned long id);

    bool GetFileTimes(const UTFHandle* handle, FILETIME* creation, FILETIME* access,
                      FILETIME* write) const;

private:
    void SetSafeNameEnd();

    void ReportFault(const char* problem, const char* node) const;

    bool IsDirectoryRecord(const unsigned char* record) const;

    // "" for a name outside the file.
    const char* RecordName(const unsigned char* record) const;

    // The record at an offset from the first node. The first node, which ends a list of siblings,
    // for an offset outside the file.
    const unsigned char* RecordAt(unsigned long offset) const;

    // The sibling after record, or the first node at the end. Large nodes only.
    const unsigned char* NextSibling(const unsigned char* record, UTFLoopCheck* loopCheck) const;

    bool IsDataInFile(const unsigned char* record) const;

    // A null or closed base means the root.
    const unsigned char* ResolveBase(const UTFHandle* base) const;

    const unsigned char* FindChild(const char* name, const unsigned char* directory) const;

    const unsigned char* WalkPath(const unsigned char* node, const char* path) const;

    UTFHandle* AllocHandle(const unsigned char* node);

    // An id is the place in m_FindSlots, counted from 1. Null when there is no such slot.
    UTFFindSlot* SlotFromID(unsigned long id);

    void AdvanceSlot(UTFFindSlot* slot) const;

    bool m_LargeNodes;
    mutable bool m_FaultReported;
    const char* m_ArchivePath;
    const unsigned char* m_View;
    unsigned long m_ReadableSize;     // of the view; a mapped file is filled up to a whole page
    unsigned long m_LastRecordOffset; // the last offset where a record fits in the file
    unsigned long m_DataSection;      // UTFHeader::DataOffset
    UTFHandle* m_RootHandle;
    const char* m_Strings;
    unsigned long m_StringsReadable;  // readable bytes from m_Strings on
    unsigned long m_SafeNameEnd;      // names that start before this offset have a terminator
    std::list<UTFHandle> m_Handles;
    unsigned long m_FreeCount;
    std::deque<UTFFindSlot> m_FindSlots; // a slot without Next is free
    unsigned long m_LastError;
    FILETIME m_ArchiveTimes[ARCHIVE_TIME_COUNT]; // small-node walker only
};

class CFileSystemBase : public CCountedComponent<CFileSystemBase, IFileSystem>
{
public:
    CFileSystemBase();

    virtual ~CFileSystemBase();

    void AttachNestedChild(IFileSystem* child);

    unsigned long NestedHandle(unsigned long handle) const;

    void CopyNestedLastError();

    // IFileSystem; the memory file system adds IDataBuffer.
    virtual IDAComponent* FindInterface(const char* iid);

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, const OVERLAPPED* overlapped) override;

    int DACOM_API Write(unsigned long, const void*, unsigned long, unsigned long*,
                         const void*) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;
    int DACOM_API SetEndOfFile(unsigned long) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long security, unsigned long protect, unsigned long maxSizeHigh,
                         unsigned long maxSizeLow, unsigned long name) override;
    void* DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long offHigh,
                                unsigned long offLow, unsigned long byteCount) override;

    int DACOM_API UnmapFileView(const void*) override
    {
        return 1;
    }
    int DACOM_API FindFirst(const char*, WIN32_FIND_DATAA*) override
    {
        return -1;
    }
    int DACOM_API FindNext(unsigned long, WIN32_FIND_DATAA*) override
    {
        return 0;
    }
    int DACOM_API FindClose(unsigned long) override
    {
        return 0;
    }
    int DACOM_API CreateNode(const char*, unsigned long) override;

    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    int DACOM_API OpenNode(const char* name) override;

    int DACOM_API GetPathAttributes(const char* relPath) override;
    int DACOM_API GetFileSystemError() const override
    {
        return (int)m_LastError;
    }
    int DACOM_API OpenByDesc(FileSystemDesc const* desc) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;
    int DACOM_API GetAccessFlags() const override
    {
        return (int)m_AccessFlags;
    }
    int DACOM_API GetParentFileSystem(IFileSystem** out) const override;
    int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                       unsigned long secondArgument) override;
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    void CloseMappedFile();

    HANDLE InsertWin32File(const char* path, const FileSystemDesc* desc);

    bool OpenWin32File(const char* path, const FileSystemDesc* desc);

    DosOpenFile* FindOpenFile(unsigned long handle);

    // The end of m_MapTokens for an unknown token.
    std::list<DosMapToken>::iterator FindMapToken(unsigned long token);

    void ReleaseOpenFile(DosOpenFile* open);

    void DetachTokensFromOpen(const DosOpenFile* open);

    // handle must not be the instance's own file.
    void CloseOneOpenFile(unsigned long handle);

    void CloseAllOpenFiles();

    HANDLE GetFileHandle() const { return m_FileHandle; }
    void SetFileHandle(HANDLE value) { m_FileHandle = value; }
    void SetMappingHandle(HANDLE value) { m_MappingHandle = value; }
    void* GetMappedView() const { return m_MappedView; }
    void SetMappedView(void* value) { m_MappedView = value; }
    unsigned long GetMappedSize() const { return m_MappedSize; }
    void SetMappedSize(unsigned long value) { m_MappedSize = value; }
    void SetAccessFlags(unsigned long value) { m_AccessFlags = value; }
    void SetFileInstance(unsigned long value) { m_FileInstance = value; }
    void SetRootFromPath(const char* path)
    {
        CopyPath(m_RootPath, sizeof(m_RootPath), path);
        m_PathPrefix = 0;
    }

protected:
    char m_RootPath[264];
    IFileSystem* m_NestedChild;
    unsigned long m_PathPrefix;

public:
    CRITICAL_SECTION Lock;

protected:
    HANDLE m_FileHandle;
    HANDLE m_MappingHandle;
    void* m_MappedView;
    unsigned long m_MappedSize;
    unsigned long m_MappedPos;
    unsigned long m_LastError;
    unsigned long m_AccessFlags;
    // Not 0 when the instance is a file rather than a folder; it cannot open others then.
    unsigned long m_FileInstance;
    std::map<unsigned long, DosOpenFile*> m_OpenFiles;
    std::list<DosMapToken> m_MapTokens; // each token is the address of an entry
};

class CDosFileSystem final : public CFileSystemBase
{
public:
    CDosFileSystem();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void AdoptDirectoryRoot(const char* path);

    Genresult CreateOnSingleton(FileSystemDesc const* fsDesc, void** created);

    Genresult OpenFileInstance(const char* path, FileSystemDesc const* fsDesc, void** created);

    Genresult CreateRelative(FileSystemDesc* fsDesc, void** created);
public:

    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;
};

class CUTFFileSystem final : public CFileSystemBase
{
public:
    CUTFFileSystem();

    ~CUTFFileSystem() override;

    // The archive's walker: a clone uses that of m_ArchiveOwner.
    UTFWalker* ActiveWalker() const;

    // The node this object starts at.
    UTFHandle* RootHandle() const;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void SetOwnPath(const char* path, UTFHandle* handle);

    static Genresult OpenArchiveFromDesc(FileSystemDesc const* desc, const char* openPath,
                                         IDataBuffer* dataBuffer, void** created);

    static Genresult OpenArchive(FileSystemDesc const* desc, UTFArchiveMap* map, void** out);

    Genresult CloneAtNode(FileSystemDesc const* desc, void** created);

public:
    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    // A path that is cut has no terminator.
    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;

    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    int DACOM_API OpenNode(const char* name) override;

    UTFHandle* ResolveHandle(unsigned long handle) const;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* /*highOut*/) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long*,
                         unsigned long origin) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    int DACOM_API GetPathAttributes(const char* path) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, const OVERLAPPED* /*overlapped*/) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long, unsigned long protect,
                         unsigned long, unsigned long, unsigned long) override;
    void* DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long,
                                unsigned long offLow, unsigned long byteCount) override;

    std::list<UTFHandle*>::iterator FindMapToken(unsigned long value);

    int DACOM_API UnmapFileView(const void*) override;

    int DACOM_API OpenByDesc(FileSystemDesc const* desc) override;

    int DACOM_API GetParentFileSystem(IFileSystem** out) const override;
    // Only for a file inside an archive; an archive has no parent.
    int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                       unsigned long secondArgument) override
    {
        return m_ParentFileSystem->InvokeLockedCallback(firstArgument, callback, secondArgument);
    }
    int DACOM_API SetEndOfFile(unsigned long) override;
    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;

private:
    // m_OwnPath is the path the object was opened with ("\" for the factory), m_CurrentPath the one
    // that OpenNode set.
    char m_OwnPath[264];
    unsigned long m_OwnPathPrefix;
    char m_CurrentPath[264];
    UTFHandle* m_OpenNodeHandle;
    CUTFFileSystem* m_ArchiveOwner;     // holds a reference
    CUTFFileSystem* m_ParentFileSystem; // holds a reference
    UTFWalker* m_Walker;               // only in an archive
    UTFHandle* m_OwnRootHandle;        // only in a clone; belongs to the walker of m_ArchiveOwner
    std::list<UTFHandle*> m_MapTokens; // each token is the address of an entry
};

class CMemFileSystem final : public CFileSystemBase
{
public:
    class CMemDataBuffer final : public IDataBuffer
    {
    public:
        explicit CMemDataBuffer(CMemFileSystem* ownerIn) : m_Owner(ownerIn) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }
        unsigned long DACOM_API AddRef() override { return m_Owner->AddRef(); }
        unsigned long DACOM_API Release() override { return m_Owner->Release(); }
        Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) override
        {
            *outPtr = m_Owner->GetMappedView();
            *outSize = m_Owner->m_AllocSize;
            return GR_OK;
        }

    private:
        CMemFileSystem* m_Owner;
    };

    CMemFileSystem()
        : CFileSystemBase(), m_Inner(this), m_AllocSize(0), m_MemFlags(0), m_Access(0), m_LogicalSize(0)
    {
    }

    ~CMemFileSystem() override;

    IDAComponent* FindInterface(const char* iid) override;

    Genresult DACOM_API CreateInstance(ComponentDesc*, void** instance) override;
    int DACOM_API GetAccessFlags() const override
    {
        return (int)m_Access;
    }
    Genresult InitializeFromDescriptor(FileSystemDesc* desc);

    // Frees the buffer when this object owns it.
    void ReleaseMemBuffer();
    bool GrowBuffer(unsigned long size);

    int DACOM_API CloseFile(unsigned long) override { return 0; }
    int DACOM_API UnmapFileView(const void*) override { return 0; }

    int DACOM_API OpenNode(const char*) override { return 0; }
    int DACOM_API GetPathAttributes(const char*) override { return 0; }
    int DACOM_API CreateNode(const char*, unsigned long) override { return 0; }

    int DACOM_API GetCurrentPath(unsigned long, char*) override { return 0; }
    int DACOM_API GetFileSystemError() const override { return 0; }

    int DACOM_API OpenByDesc(FileSystemDesc const*) override { return -1; }
    int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                       unsigned long secondArgument) override
    {
        return InvokeDosRootLockedCall(firstArgument, callback, secondArgument);
    }
    int DACOM_API ResolvePath(char* destArg, const char* srcArg,
                         unsigned long destCharsArg) override;

    int DACOM_API GetParentFileSystem(IFileSystem** out) const override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    // A fixed buffer can take less than size and still return 1: check bytesWritten.
    int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                         unsigned long* bytesWritten, const void* positionOverride) override;
    int DACOM_API SetEndOfFile(unsigned long) override;
    int DACOM_API GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) override
    {
        return 0;
    }
    int DACOM_API CreateMapping(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long, unsigned long) override
    {
        return 0;
    }
    void* DACOM_API MapFileView(unsigned long, unsigned long, unsigned long, unsigned long,
                                unsigned long) override
    {
        return nullptr;
    }

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, const OVERLAPPED* overlapped) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;

private:
    CMemDataBuffer m_Inner;
    unsigned long m_AllocSize;
    unsigned long m_MemFlags;
    unsigned long m_Access;
    unsigned long m_LogicalSize;
};

// Ordered child file systems searched for an instance request.
class CSearchPathInstance final : public CCountedComponent<CSearchPathInstance, ISearchPath>
{
public:
    CSearchPathInstance() : m_ChildCount(0)
    {
        std::memset(m_PathText, 0, sizeof(m_PathText));
    }

    ~CSearchPathInstance();

    // ISearchPath, also as IComponentFactory.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

    int DACOM_API SetPath(const char* pathList) override;

    int SplitSearchPath(char* str, int depth);

    void OpenSearchPathSlot(size_t slot, char* segment);

    // Returns the bytes copied, with the terminator.
    int DACOM_API GetPath(char* dest, unsigned long maxChars) override;

    void ReleaseChildren();

private:
    char m_PathText[0x108];
    std::vector<IFileSystem*> m_Children;
    int m_ChildCount;
};
