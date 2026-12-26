// File, a file opened for reading in binary mode.
//
// Retail: Common.dll.

#include "Common/CmnMisc.h"
#include "Common/File.h"

#include <cstdio>

// Constants local to this file.
namespace
{
    constexpr int QUERY_OFFSET = -1;
} // namespace

// Retail: 0x0630b270
File::File()
{
    m_Name[0] = '\0';
    m_Handle = nullptr;
    m_Length = 0;
    m_Offset = 0;
}

// Retail: 0x0630b290
File::~File()
{
    Close();
}

// Retail: 0x0630cdc0
bool File::Open(const char* path)
{
    if (path != nullptr && path[0] != '\0')
    {
        size_t index = 0;
        for (; index < sizeof(m_Name) - 1 && path[index] != '\0'; ++index)
            m_Name[index] = path[index];
        m_Name[index] = '\0';

        m_Handle = fopen(m_Name, "rb");
        if (m_Handle != nullptr)
        {
            fseek(m_Handle, 0, SEEK_END);
            m_Length = (int)ftell(m_Handle);
            m_Offset = 0;
            fseek(m_Handle, 0, SEEK_SET);
        }
    }
    return m_Handle != nullptr;
}

// Retail: 0x0630cd40
void File::Close()
{
    if (m_Handle != nullptr)
    {
        fclose(m_Handle);
        m_Handle = nullptr;
    }
}

// Retail: 0x0630cec0
int File::Read(void* buffer, int bytes)
{
    if (m_Handle == nullptr)
        return 0;
    return (int)fread(buffer, 1, bytes, m_Handle);
}

// Retail: 0x06262de0
int File::Read(void* buffer, int offsetFromStart, int bytes)
{
    Seek(offsetFromStart);
    return Read(buffer, bytes);
}

// The line without its end. Returns its length with the terminator, 0 at the end of the file. A
// line that is too long goes on with the next call.
// Retail: 0x0630cef0
int File::ReadLine(char* line, int maxLen)
{
    int count = 0;
    if (m_Handle == nullptr || line == nullptr || maxLen <= 0)
        return 0;

    const int limit = maxLen - 1;
    int last = 0;
    if (limit > 0)
    {
        for (;;)
        {
            last = fgetc(m_Handle);
            if (last == EOF || last == '\r' || last == '\n')
                break;
            line[count] = (char)last;
            ++count;
            if (count >= limit)
                break;
        }
    }

    if (last == EOF && count == 0)
        return 0;

    line[count] = '\0';
    ++count;
    if (last == '\r')
    {
        if (fgetc(m_Handle) != '\n')
            fseek(m_Handle, -1, SEEK_CUR);
    }
    m_Offset = (int)ftell(m_Handle);
    return count;
}

// Retail: 0x06262d80
bool File::IsOpen() const
{
    return m_Handle != nullptr;
}

// Retail: 0x06262d60
int File::Eof()
{
    return m_Offset >= m_Length ? 1 : 0;
}

// Retail: 0x06262dd0
int File::Tell() const
{
    return m_Offset;
}

// Retail: 0x0630ce50
int File::Seek(int newOffset)
{
    if (newOffset == QUERY_OFFSET)
        return m_Offset;
    if (newOffset != m_Offset && newOffset >= 0 && newOffset <= m_Length)
        m_Offset = newOffset;
    if (m_Handle != nullptr)
    {
        if (fseek(m_Handle, m_Offset, SEEK_SET) == 0)
            return m_Offset;
    }
    return 0;
}

// Retail: 0x06262d50
int File::GetLength() const
{
    return m_Length;
}

// Moves to the start of the file.
// Retail: 0x0630cd70
void File::GetInfo()
{
    fseek(m_Handle, 0, SEEK_END);
    m_Length = (int)ftell(m_Handle);
    m_Offset = 0;
    fseek(m_Handle, 0, SEEK_SET);
}

// Retail: 0x06262d90
void File::SetName(const char* newName)
{
    size_t index = 0;
    for (; index < sizeof(m_Name) - 1 && newName[index] != '\0'; ++index)
        m_Name[index] = newName[index];
    m_Name[index] = '\0';
}

// Does not move the file.
// Retail: 0x06262db0
int File::SetOffset(int newOffset)
{
    if (newOffset >= 0 && newOffset <= m_Length)
        m_Offset = newOffset;
    return m_Offset;
}

// Retail: 0x06261260
const char* File::GetName() const
{
    return m_Name;
}
