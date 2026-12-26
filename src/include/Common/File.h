// File, a file opened for reading in binary mode.
//
// Retail: Common.dll, class File.

#pragma once

#include "Common/Exports.h"

class COMMON_API File
{
public:
    File();
    ~File();

    File(const File&) = delete;
    File& operator=(const File&) = delete;

    // A path of 128 or more characters is cut. A file that is already open is not closed. False
    // when the file could not be opened.
    bool Open(const char* path);  // retail: open
    void Close();                                         // retail: close
    // retail: read
    int Read(void* buffer, int bytes);                    // does not move m_Offset
    int Read(void* buffer, int offsetFromStart, int bytes);  // retail: read
    int ReadLine(char* line, int maxLen);                // retail: read_line
    bool IsOpen() const;                                       // retail: is_open
    int Eof();                                            // retail: eof
    int Tell() const;                                     // retail: tell
    // -1 only asks for the position. An offset outside the file does not move it. Returns the
    // position, or 0 on failure.
    int Seek(int newOffset);  // retail: seek
    int GetLength() const;                                     // retail: get_length
    void GetInfo();                                      // retail: get_info
    // retail: set_name
    void SetName(const char* newName);
    int SetOffset(int newOffset);                        // retail: set_offset
    // retail: get_name
    const char* GetName() const;

    FILE* GetHandle() const { return m_Handle; }
    void SetHandle(FILE* value) { m_Handle = value; }

private:
    char m_Name[0x80];
    FILE* m_Handle;
    int m_Offset;
    int m_Length;
};
