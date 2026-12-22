// Reads the nodes of a UTF file.
//
// Retail: Deformable2.dll.

#pragma once

#include "ReadFile/ReadFile.h"

static const char* const FILE_SYSTEM_NAME = "FileSystem";

// A node, mapped into memory while the object lives. Data() is null when the node is missing.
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

// False when the node is missing or shorter than size. out can be changed then.
bool ReadUtfNode(IFileSystem* fs, const char* nodeName, void* out, unsigned long size);

// The caller owns the array. False, without writing the outputs, when the node cannot be read.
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
