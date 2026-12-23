// Reads the nodes of a UTF file.
//
// Retail: Deformable2.dll.

#pragma once

#include "ReadFile/UtfNode.h"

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

