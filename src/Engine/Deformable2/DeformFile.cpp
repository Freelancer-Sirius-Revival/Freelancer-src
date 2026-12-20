// Reading of UTF nodes for the Deformable2 loaders.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformablePartArchetype.cpp and EyeMaterial.

#include "DeformFile.h"

#include <cstdint>

// Retail: 0x065f8390
UtfNodeView::UtfNodeView(IFileSystem* fs, const char* nodeName)
    : m_Fs(fs)
{
    if (m_Fs != nullptr)
        m_Fs->AddRef();
    FileSystemDesc desc;
    desc.Init(nodeName, FILE_SYSTEM_NAME);
    m_Handle = (unsigned long)m_Fs->OpenByDesc(&desc);
    if (m_Handle == NO_FILE_HANDLE)
        return;
    m_Size = m_Fs->GetSize(m_Handle, 0);
    m_Mapping = (unsigned long)m_Fs->CreateMapping(m_Handle, 0, PAGE_READONLY, 0, 0, 0);
    if (m_Mapping == NO_FILE_HANDLE)
        return;
    m_View = (const void*)((uintptr_t)((unsigned int)(
        m_Fs->MapFileView(m_Mapping, FILE_MAP_READ, 0, 0, 0))));
}

// Unmaps the view, then closes the mapping and the node.
// Retail: 0x065f7d10
UtfNodeView::~UtfNodeView()
{
    if (m_Handle != NO_FILE_HANDLE)
    {
        if (m_Mapping != NO_FILE_HANDLE)
        {
            if (m_View != nullptr)
                m_Fs->UnmapFileView((unsigned long)((uintptr_t)m_View));
            m_Fs->CloseFile(m_Mapping);
        }
        m_Fs->CloseFile(m_Handle);
    }
    if (m_Fs != nullptr)
        m_Fs->Release();
}

// Retail: 0x066003a0
bool ReadUtfNode(IFileSystem* fs, const char* nodeName, void* out, unsigned long size)
{
    FileSystemDesc desc;
    desc.Init(nodeName, FILE_SYSTEM_NAME);
    const unsigned long handle = (unsigned long)fs->OpenByDesc(&desc);
    if (handle == NO_FILE_HANDLE)
        return false;
    unsigned long got = 0;
    const bool ok = fs->Read(handle, out, size, &got, 0) != 0 && got == size;
    fs->CloseFile(handle);
    return ok;
}
