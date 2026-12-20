// Public ABI of ReadFile.dll: the DACOM FileSystem component (DOS, UTF and MEM file systems) and
// SearchPath.
//
// Every module that touches game data calls through it; it is declared here and nowhere else
// (docs/cross_dll_protocol.md). FileSystemDesc is the creation descriptor (size 0x30 or 0x34) that
// DALib::OpenData and ReadFile.dll take.
//
// Retail: ReadFile.dll.

#pragma once


#include "DACOM/DACOM.h"

#include <cstddef>
#include <cstring>

// FileSystemDesc::MemFlags of a "MEM" file system descriptor.
enum MemFileDescFlag
{
    MEM_DESC_USE_BUFFER = 0x1,    // wrap MemBuffer in place instead of allocating a buffer of MemSize
    MEM_DESC_OWN_BUFFER = 0x2,    // with MEM_DESC_USE_BUFFER: the file object frees MemBuffer on release
};

// An IFileSystem handle (an open file, a mapping, a find, a UTF node) that names nothing: what
// OpenByDesc and CreateMapping answer on failure, and an unset handle.
static const unsigned int NO_FILE_HANDLE = 0xffffffff;

// Size is 0x30 or 0x34 (0x40 for MEM); InterfaceName is "FileSystem".
struct FileSystemDesc : ComponentDesc
{
    const char* Implementation;      // "DOS" / "UTF" / "MEM"
    const char* Path;
    unsigned long Access;            // GENERIC_READ 0x80000000
    unsigned long ShareMode;         // FILE_SHARE_READ
    void* Security;
    unsigned long Creation;          // OPEN_EXISTING 3
    unsigned long Flags;             // 0x08000080
    void* TemplateFile;
    IDAComponent* Parent;
    unsigned long Extra;
    unsigned long FindHandle;           // 0xFFFFFFFF when Size==0x34
    void* MemBuffer;                 // MEM size 0x40 only
    unsigned long MemSize;
    unsigned long MemFlags;          // MemFileDescFlag bits

    // Each module compiles its own copy. The 0x34 descriptor for newPath with the interface
    // name ("FileSystem"): GENERIC_READ, share 1, OPEN_EXISTING, 0x8000080, FindHandle = -1;
    // returns this. The whole record is zeroed.
    FileSystemDesc* Init(const char* newPath, const char* newInterfaceName)
    {
        *this = FileSystemDesc{};
        InterfaceName = newInterfaceName;
        Access = GENERIC_READ;
        ShareMode = FILE_SHARE_READ;
        Creation = OPEN_EXISTING;
        Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        Path = newPath;
        Size = 0x34;
        FindHandle = NO_FILE_HANDLE;
        return this;
    }
};

// Callers fill `Size` (0x30 / 0x34 for DOS and UTF, 0x40 for MEM) and the callee reads
// only that much, so the DOS-sized prefix layout is the invariant that matters.
static_assert(offsetof(FileSystemDesc, FindHandle) == 0x30, "DOS/UTF desc prefix is 0x34");
static_assert(sizeof(FileSystemDesc) == 0x40, "MEM tail extends the desc to 0x40");

// File-system instances also expose their component factory. The methods from CloseFile to
// GetFileSystemError follow the Win32 file API one for one, in winbase.h order and with its
// argument counts: CloseHandle, ReadFile, WriteFile, GetOverlappedResult,
// SetFilePointer, SetEndOfFile, GetFileSize, LockFile, UnlockFile, Get/SetFileTime, the mapping
// trio, FindFirst/Next/Close, Create/RemoveDirectory, Get/SetCurrentDirectory (OpenNode),
// DeleteFile, CopyFile, MoveFile, Get/SetFileAttributes, GetLastError. The names avoid the
// Win32 A/W macros.
struct IFileSystem : IComponentFactory
{
    virtual int DACOM_API CloseFile(unsigned long handle) = 0;
    // A non-null overlapped sets the position to its Offset first (MEM file system only).
    virtual int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                               unsigned long* bytesRead, const OVERLAPPED* overlapped) = 0;
    virtual int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                                 unsigned long* bytesWritten, const void* positionOverride) = 0;
    virtual int DACOM_API GetOverlappedResult(unsigned long handle, unsigned long overlapped,
                                 unsigned long bytesTransferredOut, unsigned long wait) = 0;
    virtual int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                                  unsigned long origin) = 0;
    virtual int DACOM_API SetEndOfFile(unsigned long handle) = 0;
    virtual unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) = 0;
    virtual int DACOM_API LockFileRegion(unsigned long handle, unsigned long offLow, unsigned long offHigh,
                                 unsigned long countLow, unsigned long countHigh) = 0;
    virtual int DACOM_API UnlockFileRegion(unsigned long handle, unsigned long offLow, unsigned long offHigh,
                                 unsigned long countLow, unsigned long countHigh) = 0;
    virtual int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                                  FILETIME* writeOut) = 0;
    virtual int DACOM_API SetFileTimes(unsigned long handle, unsigned long creation, unsigned long access,
                                 unsigned long write) = 0;
    virtual int DACOM_API CreateMapping(unsigned long handle, unsigned long security, unsigned long protect,
                                 unsigned long maxSizeHigh, unsigned long maxSizeLow,
                                 unsigned long name) = 0;
    // The address of the mapped bytes, null on failure.
    virtual void* DACOM_API MapFileView(unsigned long mapping, unsigned long access, unsigned long offHigh,
                                        unsigned long offLow, unsigned long byteCount) = 0;
    virtual int DACOM_API UnmapFileView(const void* view) = 0;
    virtual int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) = 0;
    virtual int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) = 0;
    virtual int DACOM_API FindClose(unsigned long handle) = 0;
    // Alchemy's library savers call it with (name, 0) before OpenNode on that name.
    virtual int DACOM_API CreateNode(const char* name, unsigned long security) = 0;
    virtual int DACOM_API RemoveNode(unsigned long name) = 0;
    virtual int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) = 0;
    // Change the current directory or UTF node for subsequent relative opens.
    virtual int DACOM_API OpenNode(const char* name) = 0;
    virtual int DACOM_API RemoveFile(unsigned long name) = 0;
    virtual int DACOM_API CopyFileTo(unsigned long existingName, unsigned long newName,
                                 unsigned long failIfExists) = 0;
    virtual int DACOM_API MoveFileTo(unsigned long existingName, unsigned long newName) = 0;
    virtual int DACOM_API GetPathAttributes(const char* path) = 0;
    virtual int DACOM_API SetPathAttributes(unsigned long name, unsigned long attributes) = 0;
    virtual int DACOM_API GetFileSystemError() = 0;
    virtual int DACOM_API OpenByDesc(FileSystemDesc* desc) = 0;
    virtual int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) = 0;
    virtual void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) = 0;
    virtual int DACOM_API GetAccessFlags() = 0;
    // A non-null result in out carries a reference for the caller.
    virtual int DACOM_API GetParentFileSystem(IFileSystem** out) = 0;
    // The four FailOperation methods have no known contract; every implementation returns -1
    // and nothing in the tree calls them.
    virtual int DACOM_API FailOperation90(unsigned long param1, unsigned long param2) = 0;
    virtual int DACOM_API FailOperation94(unsigned long param1, unsigned long param2) = 0;
    virtual int DACOM_API FailOperation98(unsigned long param1, unsigned long param2,
                                          unsigned long param3, unsigned long param4,
                                          unsigned long param5) = 0;
    virtual int DACOM_API FailOperation9C(unsigned long param1, unsigned long param2,
                                          unsigned long param3, unsigned long param4,
                                          unsigned long param5) = 0;
    // callback(firstArgument, secondArgument) under the instance lock (DOS: its critical section).
    virtual int DACOM_API InvokeLockedCallback(unsigned long firstArgument, unsigned long callback,
                                 unsigned long secondArgument) = 0;
    virtual int DACOM_API ResolvePath(char* dest, const char* src,
                                 unsigned long destChars) = 0;
};

// Access to a memory file system's underlying buffer.
struct IDataBuffer : IDAComponent
{
    virtual Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) = 0;
};

struct ISearchPath : IComponentFactory
{
    // Replace the search roots while keeping the original path text for GetPath.
    virtual int DACOM_API SetPath(const char* pathList) = 0;
    virtual int DACOM_API GetPath(char* dest, unsigned long maxChars) = 0;
};
