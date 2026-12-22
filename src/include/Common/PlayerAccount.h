// CPlayerAccount, the player account record with its MD5 name and verification hashes.
//
// Implemented in Core/PlayerAccount.cpp.
//
// Retail: Common.dll, class CPlayerAccount.

#pragma once

#include "Exports.h"
#include "MarshalBuffer.h"

#include <cstddef>

// ---------------------------------------------------------------------------
// CPlayerAccount — player authentication/account hash manager. m_HashName and m_HashVerify
// point to heap-allocated CMD5Hash objects.
// ---------------------------------------------------------------------------

class CMD5Hash; // MD5Hash.h (DALib)

class COMMON_API CPlayerAccount
{
public:
    virtual ~CPlayerAccount();

    CPlayerAccount();
    CPlayerAccount(const CPlayerAccount&) = delete;
    CPlayerAccount& operator=(const CPlayerAccount&) = delete;

    void GenerateAccount(const char* name);
    bool LoadAccount();
    bool LoadAccountFromStrings(const char* nameHash, const char* verifyHash);
    bool VerifyAccount();

    // Text key management (static methods)
    static bool GenerateTextKey(char* outKey);
    static bool GetTextKey(char* outKey);
    static bool SetTextKey(char* key);

    // Account name accessors
    const char* GetAccountNameChar();
    const char* GetAccountNameSigChar();

    std::wstring GetAccountName();
    std::wstring GetAccountNameSig();
    std::wstring GetServerSignature(const char* text);

protected:
    void TossHashes();

    CMD5Hash* m_HashName;      // heap-allocated
    CMD5Hash* m_HashVerify;    // heap-allocated
};
