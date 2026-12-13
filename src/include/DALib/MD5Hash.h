// CMD5Hash: the MD5 digest class (used by CPlayerAccount, among others).
//
// The class is exported by DALib; the macro below keeps per-module exports of the header-defined
// members, as in the original.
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

    // `void* const` (const pointer to mutable data) keeps the exported signature of the
    // original. The body only reads data; callers holding const data cast it.
    bool AddData(void* const data, unsigned long length);
    // Finalize the digest in place by appending padding and the original bit count.
    bool CalcValue();
    // Format four hyphen-separated hexadecimal words in the object's own buffer.
    const char* AsString();
    // Read state words only. A partial conversion leaves the remaining words intact.
    void FromString(const char* text);
    // Compare only the four state words.
    bool Compare(CMD5Hash& other);

    // The four state words as bytes.
    unsigned char* GetStatePtr()
    {
        return (unsigned char*)m_State;
    }

protected:
    void Transform(unsigned char* block);
    void Encode(unsigned char* output, unsigned long* input, unsigned long length);
    void Decode(unsigned long* output, unsigned char* input, unsigned long length);

    unsigned long m_State[4];
    unsigned long m_BitCountLow;
    unsigned long m_BitCountHigh;
    unsigned char m_Buffer[64];
    char m_StringValue[128];
};
