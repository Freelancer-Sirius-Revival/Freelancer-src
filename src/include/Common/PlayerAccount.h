// CPlayerAccount, the id of a player account and its signature.
//
// Retail: Common.dll, class CPlayerAccount.

#pragma once

#include "Exports.h"
#include "MarshalBuffer.h"

#include <cstddef>

class CMD5Hash;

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

    // The text key is the account in the registry of the player.
    static bool GenerateTextKey(char* outKey);
    static bool GetTextKey(char* outKey);
    static bool SetTextKey(char* key);

    const char* GetAccountNameChar() const;
    const char* GetAccountNameSigChar() const;

    std::wstring GetAccountName() const;
    std::wstring GetAccountNameSig() const;
    std::wstring GetServerSignature(const char* text);

protected:
    void TossHashes();

    CMD5Hash* m_HashName;      // owned
    CMD5Hash* m_HashVerify;    // owned
};
