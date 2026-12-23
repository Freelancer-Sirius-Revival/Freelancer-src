// Reads the leaves of a UTF node, or the files of a folder, with one call each.
//
// Retail: each engine DLL has its own copies of these functions.

#pragma once

#include "ReadFile/ReadFile.h"

#include <vector>

// False when the leaf is missing or shorter than size. out can be changed then.
// Retail: Deformable2.dll 0x066003a0
inline bool ReadUtfNode(IFileSystem* fs, const char* name, void* out, unsigned long size)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const unsigned long handle = (unsigned long)fs->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    unsigned long got = 0;
    const bool ok = fs->Read(handle, out, size, &got, 0) != 0 && got == size;
    fs->CloseFile(handle);
    return ok;
}

// False when the leaf is missing or shorter than the value. out is unchanged then.
template <typename ValueType>
bool ReadUtfValue(IFileSystem* fs, const char* name, ValueType* out)
{
    ValueType value = ValueType();
    if (!ReadUtfNode(fs, name, &value, sizeof(value)))
        return false;
    *out = value;
    return true;
}

// Adds a terminator; a longer text is cut to bufferSize - 1 characters.
inline bool ReadUtfText(IFileSystem* fs, const char* name, char* buffer, unsigned long bufferSize)
{
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const unsigned long handle = (unsigned long)fs->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    unsigned long length = fs->GetSize(handle, 0);
    if (length > bufferSize - 1)
        length = bufferSize - 1;
    unsigned long got = 0;
    const bool ok = fs->Read(handle, buffer, length, &got, 0) != 0 && got == length;
    if (ok)
        buffer[length] = '\0';
    fs->CloseFile(handle);
    return ok;
}

// out is empty when the leaf is missing, empty or cannot be read. An incomplete last element is
// ignored.
template <typename ElementType>
void ReadUtfArray(IFileSystem* fs, const char* name, std::vector<ElementType>* out)
{
    out->clear();
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const unsigned long handle = (unsigned long)fs->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return;
    out->resize(fs->GetSize(handle, 0) / sizeof(ElementType));
    unsigned long got = 0;
    if (fs->Read(handle, out->data(), (unsigned long)(out->size() * sizeof(ElementType)), &got, 0) == 0)
        out->clear();
    fs->CloseFile(handle);
}
