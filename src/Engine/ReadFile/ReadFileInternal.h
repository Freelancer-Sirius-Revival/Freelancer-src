// The file subsystem's internal declarations: the module's constants and globals, the
// helpers more than one of its sources uses, the UTF and DOS records, and the classes
// (UTFWalker, CFileSystemBase with CDosFileSystem, CUTFFileSystem and CMemFileSystem,
// CSearchPathInstance and the factories). Only ReadFile's own sources include it. The
// shared functions are defined in the source of their main user: the path helpers in
// FileSystemBase.cpp, InvokeDosRootLockedCall in MemFileSystem.cpp, ReadUTFDword in
// UTFWalker.cpp; the globals in ReadFile.cpp.
//
// Retail: ReadFile.dll.

#pragma once

#include "ReadFile/ReadFile.h"

#include <cstring>
#include <list>
#include <map>
#include <vector>

// CreateInstance of a file system that could not open the file or archive (the Win32 error,
// where there is one, is in GetFileSystemError), and of a SearchPath without roots.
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
int JoinRoot(const char* root, const char* rel, char* out, long outChars);

// The UTF archive header, the first UTF_HEADER_SIZE bytes of the file. ReadFile reads only
// Magic, Version, TreeOffset, NodeSize, StringOffset and DataOffset.
struct UTFHeader
{
    unsigned long Magic;
    unsigned long Version;
    unsigned long TreeOffset;
    unsigned long TreeSize; // bytes of the node tree (a multiple of NodeSize)
    // Never read.
    unsigned long Field_0x10;
    unsigned long NodeSize;       // UTF_SMALL_NODE_SIZE or UTF_LARGE_NODE_SIZE
    unsigned long StringOffset;
    // Allocated bytes of the name block (DataOffset/TreeOffset - StringOffset).
    unsigned long StringSize;
    unsigned long StringUsedSize; // bytes of the name block in use (ends at the last name's NUL)
    unsigned long DataOffset;     // start of the file data; Read adds it to the view
    unsigned long Field_0x28; // never read
    unsigned long Field_0x2c; // never read
    unsigned long FileTimeLow; // low dword of the FILETIME the exporter stamped
    unsigned long FileTimeHigh; // high dword of that FILETIME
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

// The two node record layouts (UTFHeader::NodeSize). Every stock archive uses the large one.
const unsigned long UTF_SMALL_NODE_SIZE = 0x0C;
const unsigned long UTF_LARGE_NODE_SIZE = 0x2C;

// Byte offsets of the fields of a large node record. Siblings form a list of offsets from the
// tree base, which also ends it; the three times are packed DOS dates and times.
const unsigned long UTF_LARGE_NEXT_SIBLING = 0x00;
const unsigned long UTF_LARGE_NAME = 0x04;          // offset in the string block
const unsigned long UTF_LARGE_FLAGS = 0x08;         // FILE_ATTRIBUTE_* bits
const unsigned long UTF_LARGE_CHILD_OR_DATA = 0x10; // first child (directory) or data offset (leaf)
const unsigned long UTF_LARGE_DATA_SIZE = 0x1C;
const unsigned long UTF_LARGE_CREATION_TIME = 0x20;
const unsigned long UTF_LARGE_ACCESS_TIME = 0x24;
const unsigned long UTF_LARGE_WRITE_TIME = 0x28;

// Byte offsets of the fields of a small node record. Siblings are consecutive records. The first
// dword holds the directory flag in its top bit and the name offset below it; the name starts
// UTF_SMALL_NAME_SKIP bytes after that offset in the string block.
const unsigned long UTF_SMALL_NAME = 0x00;
const unsigned long UTF_SMALL_CHILD_OR_DATA = 0x04; // first child (directory) or data offset (leaf)
const unsigned long UTF_SMALL_COUNT_OR_SIZE = 0x08; // child count (directory) or data size (leaf)
const unsigned long UTF_SMALL_DIRECTORY_SHIFT = 31;
const unsigned long UTF_SMALL_NAME_MASK = 0x7FFFFFFF;
const unsigned long UTF_SMALL_NAME_SKIP = 4;

// The UTF archive map: the file, its mapping, view and size (default {-1, 0, 0, 0}).
struct UTFArchiveMap
{
    HANDLE File;           // -1 when none
    HANDLE Mapping;
    void* View;
    unsigned long Size;
    // The original also keeps a read position here; it is 0 whenever it is read.
};

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset);

// Handle to an in-place archive record; a null Node marks a released handle.
struct UTFHandle
{
    bool LargeNodes;
    const unsigned char* Node;
    unsigned long Position;

    // The directory flag of the node record.
    bool IsDirectory() const
    {
        if (LargeNodes)
            return (Node[UTF_LARGE_FLAGS] & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return (ReadUTFDword(Node, UTF_SMALL_NAME) >> UTF_SMALL_DIRECTORY_SHIFT) != 0;
    }

    // The data size of the node record.
    unsigned long Size() const
    {
        return ReadUTFDword(Node, LargeNodes ? UTF_LARGE_DATA_SIZE : UTF_SMALL_COUNT_OR_SIZE);
    }

    // The data offset of the node record.
    unsigned long DataOffset() const
    {
        return ReadUTFDword(Node, LargeNodes ? UTF_LARGE_CHILD_OR_DATA : UTF_SMALL_CHILD_OR_DATA);
    }
};

// Find cursor, matched record, pattern and remaining record count.
struct UTFFindSlot
{
    const unsigned char* Next;
    const unsigned char* Last;
    char Pattern[0x108];
    unsigned long Remaining;
};

// The find slots of one UTFFindBlock.
const unsigned long UTF_FIND_BLOCK_SLOTS = 4;

// The first block is embedded; the walker owns and zero-initializes appended blocks.
struct UTFFindBlock
{
    UTFFindBlock* Next;
    UTFFindSlot Slots[UTF_FIND_BLOCK_SLOTS];
};

// The archive file times of a small-node walker (UTFWalker::m_ArchiveTimes).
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

// Reads either archive record layout in place. Clones borrow their owner's walker.
class UTFWalker
{
public:
    explicit UTFWalker(bool largeNodes);

    // Destroy owned find blocks; the handle list releases its own nodes.
    ~UTFWalker();

    // The root record's handle.
    UTFHandle* GetRootHandle() const
    {
        return m_RootHandle;
    }

    // The view, i.e. the archive header.
    const unsigned char* GetView() const
    {
        return m_View;
    }

    unsigned long GetLastError() const
    {
        return m_LastError;
    }

    bool InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize);

    // The FILE_ATTRIBUTE_DIRECTORY bit of the record path names, -1 when it is missing.
    int GetAttributes(const char* path, const UTFHandle* base) const;

    // -1 -> false; true when value is the address of a handle in the
    // list (released handles included).
    bool IsValidHandle(unsigned long value) const;

    // The handle an IFileSystem handle value names: -1 -> null, anything else is taken as a
    // handle address as is. The one place a handle value becomes a pointer.
    static UTFHandle* HandleFromValue(unsigned long value);

    // A find id other than NO_FILE_HANDLE opens that find's last match; otherwise path is
    // walked from base.
    UTFHandle* Open(const char* path, const UTFHandle* base, unsigned long findID);

    // A handle's record = 0 and the free count + 1 (no list or
    // double-release test).
    void CloseHandle(UTFHandle* handle);

    // Null base: the root.
    int FindFirst(const char* pattern, WIN32_FIND_DATAA* out, const UTFHandle* base);

    int FindNext(unsigned long id, WIN32_FIND_DATAA* out);

    // No slot or a free one -> ERROR_INVALID_HANDLE, 0; else free it, 1.
    int FindClose(unsigned long id);

    bool GetFileTimes(const UTFHandle* handle, FILETIME* creation, FILETIME* access,
                      FILETIME* write) const;

private:
    bool IsDirectoryRecord(const unsigned char* record) const;

    // The record's name in the string block: large records store its offset directly, small
    // ones in the low 31 bits of their first dword (plus 4).
    const char* RecordName(const unsigned char* record) const;

    // GetAttributes and Open start at the root for a null or released handle.
    const unsigned char* ResolveBase(const UTFHandle* base) const;

    const unsigned char* FindChild(const char* name, const unsigned char* directory) const;

    const unsigned char* WalkPath(const unsigned char* node, const char* path) const;

    UTFHandle* AllocHandle(const unsigned char* node);

    // id - 1 (unsigned) walks one block per UTF_FIND_BLOCK_SLOTS; a chain that ends first gives
    // null (id 0 runs off the chain).
    UTFFindSlot* SlotFromID(unsigned long id);

    void AdvanceSlot(UTFFindSlot* slot) const;

    bool m_LargeNodes;
    const unsigned char* m_View;
    UTFHandle* m_RootHandle;
    const char* m_Strings;
    std::list<UTFHandle> m_Handles;
    unsigned long m_FreeCount;
    UTFFindBlock m_FirstBlock;
    unsigned long m_LastError;
    FILETIME m_ArchiveTimes[ARCHIVE_TIME_COUNT]; // small-node walker only
};

class CNamedFactory : public IComponentFactory
{
public:
    explicit CNamedFactory(const char* registeredName)
        : m_Name(registeredName), m_RefCount(1)
    {
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    virtual ~CNamedFactory() {}

protected:
    const char* m_Name;

private:
    unsigned long m_RefCount;
};

class CFileSystemBase : public IFileSystem
{
public:
    CFileSystemBase();

    virtual ~CFileSystemBase();

    void AttachNestedChild(IFileSystem* child);

    unsigned long NestedHandle(unsigned long handle) const;

    void CopyNestedLastError();

    // Knows only "1.11_IFileSystem"; hit -> AddRef + *out = this; miss -> *out = 0, -3.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, const OVERLAPPED* overlapped) override;

    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API Write(unsigned long, const void*, unsigned long, unsigned long*,
                         const void*) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;
    // ERROR_ACCESS_DENIED, return 0 (UTF and MEM override).
    int DACOM_API SetEndOfFile(unsigned long) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long security, unsigned long protect, unsigned long maxSizeHigh,
                         unsigned long maxSizeLow, unsigned long name) override;
    void* DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long offHigh,
                                unsigned long offLow, unsigned long byteCount) override;

    // Always 1; does not call UnmapViewOfFile.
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
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API CreateNode(const char*, unsigned long) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API RemoveNode(unsigned long) override;

    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    int DACOM_API OpenNode(const char* name) override;

    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API RemoveFile(unsigned long) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API MoveFileTo(unsigned long, unsigned long) override;
    int DACOM_API GetPathAttributes(const char* relPath) override;
    // ERROR_ACCESS_DENIED, return 0.
    int DACOM_API SetPathAttributes(unsigned long, unsigned long) override;
    int DACOM_API GetFileSystemError() override
    {
        return (int)m_LastError;
    }
    int DACOM_API OpenByDesc(FileSystemDesc* desc) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;
    int DACOM_API GetAccessFlags() override
    {
        return (int)m_AccessFlags;
    }
    // *out = m_NestedChild (no out check), AddRef it when set, return 0.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API FailOperation90(unsigned long, unsigned long) override
    {
        // Always fails.
        return -1;
    }
    int DACOM_API FailOperation94(unsigned long, unsigned long) override
    {
        // Always fails.
        return -1;
    }
    int DACOM_API FailOperation98(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // Always fails.
        return -1;
    }
    int DACOM_API FailOperation9C(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // Always fails.
        return -1;
    }
    int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                       unsigned long secondArgument) override;
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    void CloseMappedFile();

    HANDLE InsertWin32File(const char* path, const FileSystemDesc* desc);

    bool OpenWin32File(const char* path, const FileSystemDesc* desc);

    DosOpenFile* FindOpenFile(unsigned long handle);

    int DropMapToken(unsigned long token);

    void ReleaseOpenFile(DosOpenFile* open);

    void DetachTokensFromOpen(const DosOpenFile* open);

    // The hit path of CloseFile, which has already rejected the current file handle, so the
    // entry is never the current file.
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
    // Copies the path into the root path, and the root has no sealed prefix.
    void SetRootFromPath(const char* path)
    {
        std::strncpy(m_RootPath, path, sizeof(m_RootPath));
        m_PathPrefix = 0;
    }

protected:
    unsigned long m_RefCount;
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
    // 1 once this instance is bound to one file (or to a nested
    // parent file); CDosFileSystem::CreateInstance refuses to run on such an instance.
    unsigned long m_FileInstance;
    std::map<unsigned long, DosOpenFile*> m_OpenFiles;
    std::vector<DosMapToken*> m_MapTokens;
};

class CDosFileSystem final : public CFileSystemBase
{
public:
    // A fresh instance's root is "\".
    CDosFileSystem();

    // Single exit: *instance = created; every early failure leaves created = 0.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void AdoptDirectoryRoot(const char* path);

    Genresult CreateOnSingleton(FileSystemDesc* fsDesc, void** created);

    Genresult CreateRelative(FileSystemDesc* fsDesc, void** created);
public:
    // OpenNode is CFileSystemBase::OpenNode.

    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;
};

class CUTFFileSystem final : public CFileSystemBase
{
public:
    CUTFFileSystem();

    ~CUTFFileSystem() override;

    // The walker every walker-backed method uses: m_ArchiveOwner's m_Walker, else the own
    // m_Walker.
    UTFWalker* ActiveWalker() const;

    // This object's root handle: the own walker's root handle, else m_OwnRootHandle (a
    // clone's node).
    UTFHandle* RootHandle() const;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void SetOwnPath(const char* path, UTFHandle* handle);

    static Genresult OpenArchiveFromDesc(FileSystemDesc* desc, const char* openPath,
                                         IDataBuffer* dataBuffer, void** created);

    static Genresult OpenArchive(FileSystemDesc* desc, UTFArchiveMap* map, void** out);

    Genresult CloneAtNode(FileSystemDesc* desc, void** created);

public:
    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    // Signed clamp. No terminator fix-up when maxChars cuts the path.
    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;

    // CFileSystemBase::ResolvePath's body with m_CurrentPath as the root.
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    int DACOM_API OpenNode(const char* name) override;

    UTFHandle* ResolveHandle(unsigned long handle) const;

    // No handle -> ERROR_ACCESS_DENIED, -1; else the handle's size.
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

    // The m_MapTokens entry whose payload address is value.
    std::list<UTFHandle*>::iterator FindMapToken(unsigned long value);

    // 1 if there is an m_ArchiveOwner, else ERROR_ACCESS_DENIED / 0.
    int DACOM_API UnmapFileView(const void*) override;

    int DACOM_API OpenByDesc(FileSystemDesc* desc) override;

    // *out = m_ParentFileSystem (no out check), AddRef it when set, return 0.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    // Each UTF child forwards to its parent. The root has no parent, so it must not get here.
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
    // m_OwnPath: the path this object was created from (desc->Path, "\" for the factory),
    // m_OwnPathPrefix: its length / the clone's prefix, m_CurrentPath: the current path
    // OpenNode keeps.
    char m_OwnPath[264];
    unsigned long m_OwnPathPrefix;
    char m_CurrentPath[264];
    UTFHandle* m_OpenNodeHandle;       // the handle OpenNode last opened
    CUTFFileSystem* m_ArchiveOwner;     // AddRef'd
    CUTFFileSystem* m_ParentFileSystem; // AddRef'd
    UTFWalker* m_Walker;               // archives only
    UTFHandle* m_OwnRootHandle;        // a clone's node handle (owner's walker)
    std::list<UTFHandle*> m_MapTokens; // MapFileView tokens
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
        // The owner's view and allocation size. No argument checks.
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

    // "1.11_IFileSystem" resolves to this, "1.11_IDataBuffer" to m_Inner.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    Genresult DACOM_API CreateInstance(ComponentDesc*, void** instance) override;
    int DACOM_API GetAccessFlags() override
    {
        return (int)m_Access;
    }
    Genresult InitializeFromDescriptor(FileSystemDesc* desc);

    // An owned view (MEM_FILE_OWNS_VIEW) -> VirtualFree(MEM_RELEASE) with MEM_FILE_VIRTUAL_ALLOC,
    // else free(). Called only by the destructor.
    void ReleaseMemBuffer();

    // The stubs below return 0 and leave m_LastError alone.
    int DACOM_API CloseFile(unsigned long) override { return 0; }
    int DACOM_API UnmapFileView(const void*) override { return 0; }
    int DACOM_API RemoveNode(unsigned long) override { return 0; }

    int DACOM_API OpenNode(const char*) override { return 0; }
    int DACOM_API RemoveFile(unsigned long) override { return 0; }
    int DACOM_API GetPathAttributes(const char*) override { return 0; }
    int DACOM_API CreateNode(const char*, unsigned long) override { return 0; }

    int DACOM_API GetCurrentPath(unsigned long, char*) override { return 0; }
    int DACOM_API MoveFileTo(unsigned long, unsigned long) override { return 0; }
    int DACOM_API SetPathAttributes(unsigned long, unsigned long) override { return 0; }
    int DACOM_API GetFileSystemError() override { return 0; }

    int DACOM_API OpenByDesc(FileSystemDesc*) override { return -1; }
    int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                       unsigned long secondArgument) override
    {
        return InvokeDosRootLockedCall(firstArgument, callback, secondArgument);
    }
    int DACOM_API ResolvePath(char* destArg, const char* srcArg,
                         unsigned long destCharsArg) override;

    // *out = 0 (no out check), return -1.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    // A short write can succeed. Check the returned byte count.
    int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                         unsigned long* bytesWritten, const void* positionOverride) override;
    int DACOM_API SetEndOfFile(unsigned long) override;
    int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override
    {
        return 0;
    }
    int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        return 1;
    }
    int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        return 1;
    }
    int DACOM_API GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) override
    {
        return 0;
    }
    int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override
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
    int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override
    {
        return 0;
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

class CMemFactory final : public CNamedFactory
{
public:
    CMemFactory() : CNamedFactory("FileSystem") {}

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

// Ordered child file systems searched for an instance request.
class CSearchPathInstance final : public ISearchPath
{
public:
    CSearchPathInstance() : m_RefCount(1), m_ChildCount(0)
    {
        std::memset(m_PathText, 0, sizeof(m_PathText));
    }

    // Release the child file systems in reverse search order.
    ~CSearchPathInstance();

    // "1.11_ISearchPath" and "1.11_IComponentFactory" both resolve to this.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

    int DACOM_API SetPath(const char* pathList) override;

    int SplitSearchPath(char* str, int depth);

    void OpenSearchPathSlot(size_t slot, char* segment);

    // The byte count includes the terminator when nonzero.
    int DACOM_API GetPath(char* dest, unsigned long maxChars) override;

    // Slots are released from the last to the first.
    void ReleaseChildren();

private:
    unsigned long m_RefCount;
    char m_PathText[0x108];
    std::vector<IFileSystem*> m_Children; // slot count = size()
    int m_ChildCount;
};

class CSearchPathFactory final : public CNamedFactory
{
public:
    CSearchPathFactory() : CNamedFactory("SearchPath") {}

    // Case-sensitive name compare.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};
