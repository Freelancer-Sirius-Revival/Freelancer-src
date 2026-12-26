// The interfaces of ReadFile.dll: the FileSystem component, which opens DOS files, UTF archives and
// memory buffers, and SearchPath.
//
// Retail: ReadFile.dll.

#pragma once

#include "DACOM/DACOM.h"

#include <cstddef>
#include <cstring>

// FileSystemDesc::MemFlags.
enum MemFileDescFlag
{
    MEM_DESC_USE_BUFFER = 0x1,    // use MemBuffer itself instead of a copy
    MEM_DESC_OWN_BUFFER = 0x2,    // with MEM_DESC_USE_BUFFER: free MemBuffer with the file object
};

// A handle (of a file, a mapping, a find or a UTF node) that names nothing.
static const unsigned int NO_FILE_HANDLE = 0xffffffff;

// A factory reads only the first Size bytes: 0x30 or 0x34 for DOS and UTF, 0x40 for MEM.
struct FileSystemDesc : ComponentDesc
{
    const char* Implementation;      // "DOS" / "UTF" / "MEM"
    const char* Path;
    unsigned long Access;
    unsigned long ShareMode;
    void* Security;
    unsigned long Creation;
    unsigned long Flags;
    void* TemplateFile;
    IDAComponent* Parent;
    unsigned long Extra;             // not used
    unsigned long FindHandle;
    void* MemBuffer;                 // MEM only, as the two below
    unsigned long MemSize;
    unsigned long MemFlags;          // MemFileDescFlag bits

    // A descriptor of 0x34 bytes that opens an existing file for reading. Returns this.
    FileSystemDesc* Init(const char* newPath, const char* newInterfaceName)
    {
        *this = FileSystemDesc{};
        InterfaceName = newInterfaceName;
        Access = GENERIC_READ;
        ShareMode = FILE_SHARE_READ;
        Creation = OPEN_EXISTING;
        Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        Path = newPath;
        Size = offsetof(FileSystemDesc, MemBuffer);
        FindHandle = NO_FILE_HANDLE;
        return this;
    }
};

static_assert(offsetof(FileSystemDesc, FindHandle) == 0x30, "DOS/UTF desc prefix is 0x34");
static_assert(sizeof(FileSystemDesc) == 0x40, "MEM tail extends the desc to 0x40");

// An open file system: a DOS folder or file, a UTF archive or a memory buffer. CreateInstance opens
// the files in it. A handle of 0 is the file system's own file.
struct IFileSystem : IComponentFactory
{
    virtual int DACOM_API CloseFile(unsigned long handle) = 0;
    // With overlapped, the position is set to its Offset first (memory files only).
    virtual int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                               unsigned long* bytesRead, const OVERLAPPED* overlapped) = 0;
    virtual int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                                 unsigned long* bytesWritten, const void* positionOverride) = 0;
    virtual int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                                  unsigned long origin) = 0;
    virtual int DACOM_API SetEndOfFile(unsigned long handle) = 0;
    virtual unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) = 0;
    virtual int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                                  FILETIME* writeOut) = 0;
    virtual int DACOM_API CreateMapping(unsigned long handle, unsigned long security, unsigned long protect,
                                 unsigned long maxSizeHigh, unsigned long maxSizeLow,
                                 unsigned long name) = 0;
    // Null on failure.
    virtual void* DACOM_API MapFileView(unsigned long mapping, unsigned long access, unsigned long offHigh,
                                        unsigned long offLow, unsigned long byteCount) = 0;
    virtual int DACOM_API UnmapFileView(const void* view) = 0;
    virtual int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) = 0;
    virtual int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) = 0;
    virtual int DACOM_API FindClose(unsigned long handle) = 0;
    virtual int DACOM_API CreateNode(const char* name, unsigned long security) = 0;
    virtual int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) = 0;
    // Changes the current folder or UTF node, from which relative paths start.
    virtual int DACOM_API OpenNode(const char* name) = 0;
    virtual int DACOM_API GetPathAttributes(const char* path) = 0;
    virtual int DACOM_API GetFileSystemError() const = 0;
    virtual int DACOM_API OpenByDesc(const FileSystemDesc* desc) = 0;
    virtual int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) = 0;
    virtual void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) = 0;
    virtual int DACOM_API GetAccessFlags() const = 0;
    // The caller must release out.
    virtual int DACOM_API GetParentFileSystem(IFileSystem** out) const = 0;
    // Calls callback(firstArgument, secondArgument) while the lock of the file system is held.
    virtual int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                 unsigned long secondArgument) = 0;
    virtual int DACOM_API ResolvePath(char* dest, const char* src,
                                 unsigned long destChars) = 0;
};

// The buffer of a memory file system.
struct IDataBuffer : IDAComponent
{
    virtual Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) = 0;
};

struct ISearchPath : IComponentFactory
{
    // Replaces the folders to search, separated by ';'.
    virtual int DACOM_API SetPath(const char* pathList) = 0;
    virtual int DACOM_API GetPath(char* dest, unsigned long maxChars) = 0;
};
