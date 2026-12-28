// CMD5Hash: the MD5 digest class. Feed data with AddData, finish with CalcValue, then read the
// result.
//
// Retail: DALib.dll, class MD5Hash.

#pragma once

#if defined(DALIB_EXPORTS) || defined(COMMON_EXPORTS) || defined(SERVER_EXPORTS) || defined(FREELANCER_EXPORTS)
#define MD5HASH_API __declspec(dllexport)
#else
#define MD5HASH_API __declspec(dllimport)
#endif

class MD5HASH_API CMD5Hash  // retail: MD5Hash
{
public:
    CMD5Hash();
    virtual ~CMD5Hash();

    // Only reads data; a const buffer needs a cast.
    bool AddData(void* const data, unsigned long length);
    // Finishes the digest; AddData must not be called after it.
    bool CalcValue();
    // Four hexadecimal words with hyphens between them, in the object's own buffer.
    const char* AsString();
    // Reads what AsString writes. Words missing in the text keep their value.
    void FromString(const char* text);
    bool Compare(CMD5Hash const& other);

    // The four state words as bytes.
    unsigned char* GetStatePtr()
    {
        return (unsigned char*)m_State;
    }

protected:
    void Transform(unsigned char const* block);
    void Encode(unsigned char* output, unsigned long const* input, unsigned long length);
    void Decode(unsigned long* output, unsigned char const* input, unsigned long length);

    unsigned long m_State[4];
    unsigned long m_BitCountLow;
    unsigned long m_BitCountHigh;
    unsigned char m_Buffer[64] = {};
    char m_StringValue[128];
};
