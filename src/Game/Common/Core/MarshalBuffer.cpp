// MarshalBuffer, the reader and writer of network messages. See MarshalBuffer.h.
//
// Retail: Common.dll, class MarshalBuffer.

#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Decomp/BitCast.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <list>

// Also the limit for the length of a text that is read.
constexpr unsigned MARSHAL_DEFAULT_BUFFER_SIZE = 0x4000;

// Constants local to this file.
namespace
{
    constexpr int DWORD_FIELD_BYTES = 4;
    constexpr unsigned int NULL_STRING_LENGTH = 0xFFFFFFFF;
} // namespace

// Retail: 0x063127d0
MarshalBuffer::MarshalBuffer()
    : m_BufferBase(nullptr)
    , m_BufferSize(0)
    , m_Cursor(nullptr)
    , m_Remaining(0)
    , m_NumWritten(0)
    , m_ReadMode(1)
{
}

// Retail: 0x063127f0
void MarshalBuffer::Clear()
{
    m_BufferBase = nullptr;
    m_BufferSize = 0;
    m_Cursor = nullptr;
    m_Remaining = 0;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

// Retail: 0x06312810
void MarshalBuffer::UseDefault()
{
    static unsigned char s_DefaultBuffer[MARSHAL_DEFAULT_BUFFER_SIZE];
    m_BufferBase = s_DefaultBuffer;
    m_BufferSize = MARSHAL_DEFAULT_BUFFER_SIZE;
    m_Cursor = s_DefaultBuffer;
    m_Remaining = MARSHAL_DEFAULT_BUFFER_SIZE;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

// Retail: 0x06312840
void MarshalBuffer::UseReadBuffer(const unsigned char* data, int size)
{
    m_BufferBase = const_cast<unsigned char*>(data);
    m_BufferSize = size;
    m_Cursor = const_cast<unsigned char*>(data);
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

// Retail: 0x06312870
void MarshalBuffer::UseWriteBuffer(unsigned char* data, int size)
{
    m_BufferBase = data;
    m_BufferSize = size;
    m_Cursor = data;
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

// Retail: 0x06312890
void MarshalBuffer::PutVoid(const void* src, int count)
{
    if (count == 0)
        return;

    unsigned char* dst = m_Cursor;
    const unsigned char* s = static_cast<const unsigned char*>(src);

    unsigned int dwords = (unsigned int)count / DWORD_FIELD_BYTES;
    for (unsigned int i = 0; i < dwords; i++)
    {
        memcpy(dst, s, DWORD_FIELD_BYTES);
        s += DWORD_FIELD_BYTES;
        dst += DWORD_FIELD_BYTES;
    }

    unsigned int bytes = (unsigned int)count % DWORD_FIELD_BYTES;
    for (unsigned int i = 0; i < bytes; i++)
    {
        *dst = *s;
        s++;
        dst++;
    }

    m_Cursor = dst;
    m_Remaining -= count;
    m_NumWritten += count;
}

// Retail: 0x063128e0
void MarshalBuffer::GetVoid(void* dst, int count)
{
    if (count <= 0 || count > m_Remaining)
        return;

    unsigned char* d = static_cast<unsigned char*>(dst);
    const unsigned char* s = m_Cursor;

    unsigned int dwords = (unsigned int)count / DWORD_FIELD_BYTES;
    for (unsigned int i = 0; i < dwords; i++)
    {
        memcpy(d, s, DWORD_FIELD_BYTES);
        s += DWORD_FIELD_BYTES;
        d += DWORD_FIELD_BYTES;
    }

    unsigned int bytes = (unsigned int)count % DWORD_FIELD_BYTES;
    for (unsigned int i = 0; i < bytes; i++)
    {
        *d = *s;
        s++;
        d++;
    }

    m_Cursor = const_cast<unsigned char*>(s);
    m_Remaining -= count;
}

// Retail: 0x06312930
void MarshalBuffer::SkipOver(int count)
{
    m_Cursor += count;
    m_Remaining -= count;
}

// Retail: 0x06263a90
void MarshalBuffer::PutU8(unsigned char value)
{
    PutVoid(&value, sizeof(value));
}

// GetU8, GetU16, GetU32, GetFloat and GetBool return a part of the address of the object when the
// data has ended.
// Retail: 0x06263aa0
unsigned char MarshalBuffer::GetU8()
{
    unsigned char v = (unsigned char)((std::uintptr_t)this >> 24);
    GetVoid(&v, sizeof(v));
    return v;
}

// Retail: 0x06263ac0
void MarshalBuffer::PutU16(unsigned short value)
{
    PutVoid(&value, sizeof(value));
}

// Retail: 0x06263ad0
unsigned short MarshalBuffer::GetU16()
{
    unsigned short v = (unsigned short)((std::uintptr_t)this >> 16);
    GetVoid(&v, sizeof(v));
    return v;
}

// Retail: 0x06263b10
void MarshalBuffer::PutU32(unsigned long value)
{
    PutVoid(&value, sizeof(value));
}

// Retail: 0x06263af0
unsigned long MarshalBuffer::GetU32()
{
    unsigned long v = (unsigned long)(std::uintptr_t)this;
    GetVoid(&v, sizeof(v));
    return v;
}

void MarshalBuffer::PutInt(int value)
{
    PutVoid(&value, sizeof(value));
}

int MarshalBuffer::GetInt()
{
    int v = 0;
    GetVoid(&v, sizeof(v));
    return v;
}

void MarshalBuffer::PutFloat(float value)
{
    PutVoid(&value, sizeof(value));
}

// Retail: 0x06263b20
float MarshalBuffer::GetFloat()
{
    unsigned long bits = (unsigned long)(std::uintptr_t)this;
    GetVoid(&bits, sizeof(bits));
    return BitCast<float>(bits);
}

// Retail: 0x06312940
void MarshalBuffer::PutBool(bool value)
{
    *m_Cursor = value ? 1 : 0;
    m_Cursor++;
    m_Remaining--;
    m_NumWritten++;
}

// Retail: 0x06312970
bool MarshalBuffer::GetBool()
{
    if (m_Remaining < 1)
        return (unsigned char)((std::uintptr_t)this >> 24) == 1;

    unsigned char v = *m_Cursor;
    m_Cursor++;
    m_Remaining--;
    return v == 1;
}

// Retail: 0x06312ad0
void MarshalBuffer::PutString(const char* str)
{
    if (str == nullptr)
    {
        unsigned int const sentinel = NULL_STRING_LENGTH;
        memcpy(m_Cursor, &sentinel, DWORD_FIELD_BYTES);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
        m_NumWritten += DWORD_FIELD_BYTES;
        return;
    }

    unsigned int const len = (unsigned int)strlen(str);
    memcpy(m_Cursor, &len, DWORD_FIELD_BYTES);
    m_Cursor += DWORD_FIELD_BYTES;
    m_Remaining -= DWORD_FIELD_BYTES;
    m_NumWritten += DWORD_FIELD_BYTES;

    PutVoid(str, (int)len);
}

// Without a length in the data len is the address of the object. It is at least
// MARSHAL_DEFAULT_BUFFER_SIZE, so the result is null.
// Retail: 0x06312b70
char* MarshalBuffer::GetString()
{
    unsigned int len = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= DWORD_FIELD_BYTES)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
    }

    if (len == NULL_STRING_LENGTH || len >= MARSHAL_DEFAULT_BUFFER_SIZE)
        return nullptr;

    char* result = static_cast<char*>(malloc(len + 1));
    GetVoid(result, (int)len);
    result[len] = '\0';
    return result;
}

// A text that does not fit is cut, and the position still moves to its end.
// Retail: 0x06312bf0
void MarshalBuffer::GetStringToBuffer(char* buf, int maxLen)
{
    unsigned int const cap = (unsigned int)(maxLen - 1);

    // Without a length in the data len is the address of buf, which gives an empty text.
    unsigned int len = (unsigned int)(std::uintptr_t)buf;
    if (m_Remaining >= DWORD_FIELD_BYTES)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
    }

    if (len == NULL_STRING_LENGTH || len >= MARSHAL_DEFAULT_BUFFER_SIZE)
    {
        buf[0] = '\0';
        return;
    }

    if (len > cap)
    {
        GetVoid(buf, (int)cap);
        buf[cap] = '\0';
        m_Cursor += (len - cap);
        m_Remaining -= (int)(len - cap);
    }
    else
    {
        GetVoid(buf, (int)len);
        buf[len] = '\0';
    }
}

// The length counts characters.
// Retail: 0x063129a0
void MarshalBuffer::PutWstring(const wchar_t* str)
{
    if (str == nullptr)
    {
        unsigned int const sentinel = NULL_STRING_LENGTH;
        memcpy(m_Cursor, &sentinel, DWORD_FIELD_BYTES);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
        m_NumWritten += DWORD_FIELD_BYTES;
        return;
    }

    unsigned int const charLen = (unsigned int)wcslen(str);
    memcpy(m_Cursor, &charLen, DWORD_FIELD_BYTES);
    m_Cursor += DWORD_FIELD_BYTES;
    m_Remaining -= DWORD_FIELD_BYTES;
    m_NumWritten += DWORD_FIELD_BYTES;

    unsigned int const byteLen = charLen * sizeof(wchar_t);
    PutVoid(str, (int)byteLen);
}

// Retail: 0x06312a40
wchar_t* MarshalBuffer::GetWstring()
{
    unsigned int charLen = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= DWORD_FIELD_BYTES)
    {
        charLen = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
    }

    if (charLen == NULL_STRING_LENGTH || charLen >= MARSHAL_DEFAULT_BUFFER_SIZE)
        return nullptr;

    wchar_t* result = static_cast<wchar_t*>(malloc((charLen + 1) * sizeof(wchar_t)));
    GetVoid(result, (int)(charLen * sizeof(wchar_t)));
    result[charLen] = 0;
    return result;
}

void MarshalBuffer::PutImage(const unsigned char& v)  { PutVoid(&v, sizeof(v)); }
void MarshalBuffer::GetImage(unsigned char* v)        { GetVoid(v, sizeof(*v)); }
void MarshalBuffer::PutImage(const unsigned short& v) { PutVoid(&v, sizeof(v)); }
void MarshalBuffer::GetImage(unsigned short* v)       { GetVoid(v, sizeof(*v)); }
void MarshalBuffer::PutImage(const int& v)            { PutVoid(&v, sizeof(v)); }
void MarshalBuffer::GetImage(int* v)                  { GetVoid(v, sizeof(*v)); }
void MarshalBuffer::PutImage(const unsigned long& v)  { PutVoid(&v, sizeof(v)); }
void MarshalBuffer::GetImage(unsigned long* v)        { GetVoid(v, sizeof(*v)); }
void MarshalBuffer::PutImage(const float& v)          { PutVoid(&v, sizeof(v)); }
void MarshalBuffer::GetImage(float* v)                { GetVoid(v, sizeof(*v)); }

// Retail: 0x06313540
void MarshalBuffer::PutFLID(unsigned int id)
{
    memcpy(m_Cursor, &id, DWORD_FIELD_BYTES);
    m_Cursor += DWORD_FIELD_BYTES;
    m_Remaining -= DWORD_FIELD_BYTES;
    m_NumWritten += DWORD_FIELD_BYTES;
}

// Returns the address of the object when the data has ended.
// Retail: 0x06313560
unsigned int MarshalBuffer::GetFLID()
{
    if (m_Remaining < DWORD_FIELD_BYTES)
        return (unsigned int)(std::uintptr_t)this;

    unsigned int id = *reinterpret_cast<unsigned int*>(m_Cursor);
    m_Cursor += DWORD_FIELD_BYTES;
    m_Remaining -= DWORD_FIELD_BYTES;
    return id;
}

// Retail: 0x06312ce0
void MarshalBuffer::PutFmtStr(const FmtStr& fmt)
{
    unsigned int totalSize = sizeof(FmtStrFlat);
    for (FmtStr::Val const* node = fmt.GetHead(); node != nullptr; node = node->Next)
        totalSize += node->GetFlattenedSize();

    unsigned char* tempBuf = new unsigned char[totalSize];
    int const written = fmt.Flatten(tempBuf, totalSize);
    PutVoid(tempBuf, written);

    delete[] tempBuf;
}

// A text that is longer than the data gives an empty FmtStr and moves nothing.
// Retail: 0x06312dd0
FmtStr MarshalBuffer::GetFmtStr()
{
    FmtStr result;
    if (m_Remaining <= 0 || FmtStrFlatSize(m_Cursor, (unsigned int)m_Remaining) == 0)
        return result;
    int const consumed = result.Unflatten(m_Cursor, 0);
    m_Remaining -= consumed;
    m_Cursor += consumed;
    return result;
}

// The number of items as int. Each item: ArchID (u32), Hardpoint (string), Count (int), Health
// (float), ID (u32), Equipped and Mission (one byte each, 0 or 1).
// Retail: 0x06312ea0
void MarshalBuffer::PutEquipDescList(const EquipDescList& list)
{
    PutInt((int)list.Count());
    for (EquipDesc const& item : list)
    {
        PutU32(item.ArchID);
        PutString(item.Hardpoint.Value);
        PutInt(item.Count);
        PutFloat(item.Health);
        PutU32((unsigned long)item.ID);
        PutU8(item.Equipped ? 1 : 0);
        PutU8(item.Mission ? 1 : 0);
    }
}

// Only the low 16 bits of the id are used.
// Retail: 0x06312ff0
EquipDescList MarshalBuffer::GetEquipDescList()
{
    EquipDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        EquipDesc item;
        item.ArchID = GetU32();

        // hpText is never freed.
        char* hpText = GetString();
        CacheString hpCache;
        hpCache.Value = StringAlloc(hpText, false);
        item.SetHardpoint(hpCache);

        item.Count = GetInt();
        item.Health = GetFloat();
        item.ID = (unsigned short)GetU32();
        item.Equipped = GetU8() == 1;
        item.Mission = GetU8() == 1;

        result.Add(item);
    }
    return result;
}

// The number of items as int. Each item: GoodID (u32), Count (int), Price and UnusedValue (float).
// Retail: 0x06313250
void MarshalBuffer::PutGoodDescList(const CGoodDescList& list)
{
    PutInt((int)list.Count());
    MetaNode<GoodDesc>* node = nullptr;
    while (list.Traverse(node, true))
    {
        PutU32(node->Data->GoodID);
        PutInt(node->Data->Count);
        PutFloat(node->Data->Price);
        PutFloat(node->Data->UnusedValue);
    }
}

// Retail: 0x06313330
CGoodDescList MarshalBuffer::GetGoodDescList()
{
    CGoodDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        GoodDesc* item = new GoodDesc;
        item->GoodID = GetU32();
        item->Count = GetInt();
        item->Price = GetFloat();
        item->UnusedValue = GetFloat();
        result.Append(item);
    }
    return result;
}

// The ids of the four parts, the number of accessories and their ids.
// Retail: 0x06313590
void MarshalBuffer::PutCostume(const Costume& c)
{
    for (int index = 0; index < COSTUME_PART_COUNT; ++index)
        PutFLID(c.PartIDs[index]);
    PutFLID(c.AccessoryCount);
    for (int index = 0; index < (int)c.AccessoryCount; ++index)
        PutFLID(c.AccessoryIDs[index]);
}

// Values that the data does not have are 0.
// Retail: 0x06313680
Costume MarshalBuffer::GetCostume()
{
    Costume c;
    memset(&c, 0, sizeof(c));
    unsigned int scratch = 0;
    for (int index = 0; index < COSTUME_PART_COUNT; ++index)
    {
        scratch = 0;
        if (m_Remaining >= DWORD_FIELD_BYTES)
        {
            scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
            m_Cursor += DWORD_FIELD_BYTES;
            m_Remaining -= DWORD_FIELD_BYTES;
        }
        c.PartIDs[index] = scratch;
    }
    scratch = 0;
    if (m_Remaining >= DWORD_FIELD_BYTES)
    {
        scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += DWORD_FIELD_BYTES;
        m_Remaining -= DWORD_FIELD_BYTES;
    }
    c.AccessoryCount = scratch;
    // The count comes from the network.
    if ((int)c.AccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        c.AccessoryCount = COSTUME_ACCESSORY_CAPACITY;
    scratch = 0;
    for (int index = 0; index < (int)c.AccessoryCount; ++index)
    {
        if (m_Remaining >= DWORD_FIELD_BYTES)
        {
            scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
            m_Cursor += DWORD_FIELD_BYTES;
            m_Remaining -= DWORD_FIELD_BYTES;
        }
        c.AccessoryIDs[index] = scratch;

    }
    return c;
}

// Retail: 0x06263a80
bool MarshalBuffer::IsEmpty() const
{
    return m_Remaining == 0;
}

// Retail: 0x06263a70
int MarshalBuffer::GetNumWritten() const
{
    return m_NumWritten;
}

// Retail: 0x06261d90
unsigned char const* MarshalBuffer::GetBuffer() const
{
    return m_BufferBase;
}

// Retail: 0x062d1ad0
int MarshalBuffer::GetBufferSize() const
{
    return m_BufferSize;
}
