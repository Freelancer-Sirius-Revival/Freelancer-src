// Reading of UTF nodes for the Deformable2 loaders: a mapped node view and whole-node reads.
//
// Retail: Deformable2.dll.

#pragma once

#include "ReadFile/ReadFile.h"

// The DACOM name of the file system objects.
static const char* const FILE_SYSTEM_NAME = "FileSystem";

// A UTF leaf node of the file system's current node, mapped read-only for the lifetime of the
// object; it holds a reference to the file system. Data() is null when the node is missing or
// cannot be mapped; Size() is the node's size once it is open.
class UtfNodeView
{
public:
    UtfNodeView(IFileSystem* fs, const char* nodeName);
    ~UtfNodeView();
    UtfNodeView(const UtfNodeView&) = delete;
    UtfNodeView& operator=(const UtfNodeView&) = delete;

    template <typename ElementType> const ElementType* Data() const
    {
        return static_cast<const ElementType*>(m_View);
    }
    unsigned long Size() const { return m_Size; }

private:
    IFileSystem* m_Fs;
    unsigned long m_Handle = NO_FILE_HANDLE;
    unsigned long m_Mapping = NO_FILE_HANDLE;
    unsigned long m_Size = 0;
    const void* m_View = nullptr;
};

// Reads size bytes of node nodeName into out. True when the node exists and all of them arrive;
// out may be partly written otherwise.
bool ReadUtfNode(IFileSystem* fs, const char* nodeName, void* out, unsigned long size);

// Reads the whole entries of node nodeName into a new[] array. True when the node exists and the
// read succeeds; otherwise *outData and *outCount are not touched and nothing stays allocated.
template <typename ElementType>
bool ReadUtfArray(IFileSystem* fs, const char* nodeName, ElementType** outData,
                  unsigned long* outCount)
{
    FileSystemDesc desc;
    desc.Init(nodeName, FILE_SYSTEM_NAME);
    const unsigned long handle = (unsigned long)fs->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    const unsigned long count = fs->GetSize(handle, 0) / sizeof(ElementType);
    ElementType* const data = new ElementType[count];
    unsigned long got = 0;
    const bool ok = fs->Read(handle, data, count * sizeof(ElementType), &got, 0) != 0;
    if (ok)
    {
        *outData = data;
        *outCount = count;
    }
    else
    {
        delete[] data;
    }
    fs->CloseFile(handle);
    return ok;
}
