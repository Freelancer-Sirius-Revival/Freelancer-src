// A file of a file system that is mapped into memory for reading.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "ReadFile/ReadFile.h"

// Closes the file at the end of the scope. Holds a reference to the file system while the file is
// open.
class MappedFile
{
public:
    MappedFile() = default;
    ~MappedFile() { Close(); }
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    // False when the file cannot be opened or mapped. IsOpen tells the two cases apart.
    bool Open(IFileSystem* fileSystem, const char* name, unsigned long findHandle = NO_FILE_HANDLE)
    {
        Close();
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        desc.FindHandle = findHandle;
        m_File = (unsigned long)fileSystem->OpenByDesc(&desc);
        if (m_File == NO_FILE_HANDLE)
            return false;

        m_FileSystem = fileSystem;
        m_FileSystem->AddRef();
        m_Size = m_FileSystem->GetSize(m_File, nullptr);
        m_Mapping = (unsigned long)m_FileSystem->CreateMapping(m_File, 0, PAGE_READONLY, 0, 0, 0);
        if (m_Mapping != NO_FILE_HANDLE)
            m_Data = static_cast<unsigned char*>(m_FileSystem->MapFileView(m_Mapping, FILE_MAP_READ, 0, 0, 0));
        return m_Data != nullptr;
    }

    void Close()
    {
        if (m_File == NO_FILE_HANDLE)
            return;
        if (m_Data != nullptr)
            m_FileSystem->UnmapFileView(m_Data);
        if (m_Mapping != NO_FILE_HANDLE)
            m_FileSystem->CloseFile(m_Mapping);
        m_FileSystem->CloseFile(m_File);
        m_FileSystem->Release();
        m_FileSystem = nullptr;
        m_File = NO_FILE_HANDLE;
        m_Mapping = NO_FILE_HANDLE;
        m_Size = 0;
        m_Data = nullptr;
    }

    bool IsOpen() const { return m_File != NO_FILE_HANDLE; }
    // Null when the file is not mapped.
    const unsigned char* GetData() const { return m_Data; }
    unsigned long GetSize() const { return m_Size; }

private:
    IFileSystem* m_FileSystem = nullptr;
    unsigned long m_File = NO_FILE_HANDLE;
    unsigned long m_Mapping = NO_FILE_HANDLE;
    unsigned long m_Size = 0;
    unsigned char* m_Data = nullptr;
};
