// ALEChunk, the cursor over an ALE effect library file: opening and creating nodes, and
// reading and writing the chunk's values. Declared in AlchemyInternal.h.
//
// Retail: alchemy.dll.

#include "AlchemyInternal.h"

#include "Shared.h"
#include "ReadFile/ReadFile.h"

#include <cstdio>
#include <cstring>

namespace AlchemyImpl
{
    static const char ALE_FILE_SYSTEM_NAME[] = "FileSystem";

    // Constants local to this file.
    namespace
    {
        // The transferred byte count before the file system sets it. No request is this
        // size, so a count left unset fails the size test.
        constexpr unsigned long NO_BYTE_COUNT = 0xFFFFFFFF;
    } // namespace

    int ALEChunk::OpenNode(const char* name)
    {
        return m_Filesys->OpenNode(name);
    }

    // IFileSystem::CreateNode(name, 0): the savers create the directory before entering it
    // (for example CFXEffectLibrary::SaveALE).
    void ALEChunk::CreateNode(const char* name)
    {
        m_Filesys->CreateNode(name, 0);
    }

    // Writing replaces the chunk and opens it for exclusive access.
    bool ALEChunk::OpenChunk(IFileSystem* fs, const char* name, unsigned char write)
    {
        m_Filesys = fs;
        m_Handle = NO_FILE_HANDLE;
        FileSystemDesc desc;
        desc.Init(name, ALE_FILE_SYSTEM_NAME);
        if (write != 0)
        {
            desc.Access = GENERIC_READ | GENERIC_WRITE;
            desc.ShareMode = 0;
            desc.Creation = CREATE_ALWAYS;
        }
        m_Handle = (unsigned long)m_Filesys->OpenByDesc(&desc);
        if (m_Handle == NO_FILE_HANDLE)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  __FILE__, __LINE__,
                  "Couldn't create write chunk\n");
            return false;
        }
        return true;
    }

    void ALEChunk::CloseChunk()
    {
        if (m_Handle == NO_FILE_HANDLE)
            return;
        m_Filesys->CloseFile(m_Handle);
        m_Handle = NO_FILE_HANDLE;
    }

    int ALEChunk::ReadBytes(void* buffer, unsigned long size)
    {
        unsigned long bytes = NO_BYTE_COUNT;
        const int ok = m_Filesys->Read(m_Handle, buffer, size, &bytes, 0);
        if (ok == 0)
            return -1;
        return bytes == size ? 0 : -1;
    }

    int ALEChunk::WriteBytes(const void* buffer, unsigned long size)
    {
        unsigned long bytes = NO_BYTE_COUNT;
        const int ok = m_Filesys->Write(
            m_Handle, buffer, size, &bytes, nullptr);
        if (ok == 0)
            return -1;
        return bytes == size ? 0 : -1;
    }

    // For odd lengths the pad read supplies the result even if the string read failed.
    // Retail: 0x06223070
    int ALEChunk::ReadString(char* buffer, unsigned long maxChars)
    {
        unsigned short length = 0;
        if (ReadBytes(&length, sizeof(length)) < 0)
            return -1;
        if (length == 0)
        {
            buffer[0] = '\0';
            return 0;
        }
        if ((unsigned long)length > maxChars)
            return -1;
        int result = ReadBytes(buffer, length);
        if ((length & 1) != 0)
        {
            result = ReadBytes(&maxChars, 1);
        }
        return result;
    }

    // The length includes the terminator. For odd lengths the pad write supplies the result.
    // Retail: 0x06222f80
    int ALEChunk::WriteString(const char* text)
    {
        unsigned short length = 0;
        if (text != nullptr)
            length = (unsigned short)(std::strlen(text) + 1);
        WriteBytes(&length, sizeof(length));
        if (length == 0)
            return 0;
        int result = WriteBytes(text, length);
        if ((length & 1) != 0)
        {
            const unsigned long pad = 0;
            result = WriteBytes(&pad, 1);
        }
        return result;
    }
} // namespace AlchemyImpl
