// MarshalBuffer, the reader and writer of network messages, and the critical section MPCritSec.
//
// Retail: Common.dll, classes MPCritSec and MarshalBuffer.

#pragma once

#include "Common/Costume.h"

#include "Exports.h"
#include "Reputation.h"

#include <cstddef>
#include <cstring>
#include <windows.h>

struct FmtStr;
class EquipDescList;
struct CGoodDescList;
class INIReader;

// Created with the first Lock. Does nothing in single player.

struct COMMON_API MPCritSec
{
public:
    MPCritSec();
    ~MPCritSec();

    MPCritSec(MPCritSec const&) = delete;
    MPCritSec& operator=(MPCritSec const&) = delete;

    void Lock();  // retail: lock
    void Unlock();  // retail: unlock

private:
    CRITICAL_SECTION m_CriticalSection;
    bool m_Initialized;
};

// Numbers are little-endian and not aligned.

class COMMON_API MarshalBuffer
{
public:
    MarshalBuffer();

    void Clear();  // retail: clear

    // Writes to a buffer that all objects share.
    void UseDefault();  // retail: use_default
    // The storage belongs to the caller. size is in bytes.
    void UseReadBuffer(const unsigned char* data, int size);  // retail: use_read_buffer
    void UseWriteBuffer(unsigned char* data, int size);  // retail: use_write_buffer

    // A value that does not fit, and all values after it, are left out.
    void PutVoid(const void* src, int count);  // retail: put_void
    // When fewer than count bytes are left, dst and the position stay as they are.
    void GetVoid(void* dst, int count);  // retail: get_void
    void SkipOver(int count);  // retail: skip_over

    void PutU8(unsigned char value);  // retail: put_U8
    unsigned char GetU8();  // retail: get_U8

    void PutU16(unsigned short value);  // retail: put_U16
    unsigned short GetU16();  // retail: get_U16

    void PutU32(unsigned long value);  // retail: put_U32
    unsigned long GetU32();  // retail: get_U32

    void PutInt(int value);  // retail: put_int
    int GetInt();  // retail: get_int

    void PutFloat(float value);  // retail: put_float
    float GetFloat();  // retail: get_float

    void PutBool(bool value);  // retail: put_bool
    bool GetBool();  // retail: get_bool

    // A 32-bit length, -1 for null, then the characters.
    void PutString(const char* str);  // retail: put_string
    char* GetString();                              // free with free; retail: get_string
    void GetStringToBuffer(char* buf, int maxLen);  // retail: get_string_to_buffer

    // Two bytes per character.
    void PutWstring(const wchar_t* str);  // retail: put_wstring
    wchar_t* GetWstring();                          // free with free; retail: get_wstring

    void PutImage(const unsigned char& v);  // retail: put_image
    void GetImage(unsigned char* v);  // retail: get_image
    void PutImage(const unsigned short& v);  // retail: put_image
    void GetImage(unsigned short* v);  // retail: get_image
    void PutImage(const int& v);  // retail: put_image
    void GetImage(int* v);  // retail: get_image
    void PutImage(const unsigned long& v);  // retail: put_image
    void GetImage(unsigned long* v);  // retail: get_image
    void PutImage(const float& v);  // retail: put_image
    void GetImage(float* v);  // retail: get_image

    void PutFLID(unsigned int id);  // retail: put_FL_ID
    unsigned int GetFLID();  // retail: get_FL_ID

    void PutFmtStr(const FmtStr& fmt);  // retail: put_FmtStr
    FmtStr GetFmtStr();  // retail: get_FmtStr

    void PutEquipDescList(const EquipDescList& list);  // retail: put_EquipDescList
    EquipDescList GetEquipDescList();  // retail: get_EquipDescList

    void PutGoodDescList(const CGoodDescList& list);  // retail: put_GoodDescList
    CGoodDescList GetGoodDescList();  // retail: get_GoodDescList

    void PutCostume(const Costume& c);  // retail: put_Costume
    Costume GetCostume();  // retail: get_Costume

    bool IsEmpty() const;  // retail: is_empty
    int  GetNumWritten() const;  // retail: get_num_written
    // retail: get_buffer
    unsigned char const* GetBuffer() const;
    // retail: get_buffer_size
    int  GetBufferSize() const;

private:
    void WriteDword(unsigned int value);
    // valueIfMissing when the data has ended.
    unsigned int ReadDword(unsigned int valueIfMissing);

    unsigned char* m_BufferBase;
    int            m_BufferSize;
    unsigned char* m_Cursor;
    int            m_Remaining;
    int            m_NumWritten;
    bool           m_Cut = false;  // a value did not fit
};
