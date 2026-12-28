// CPlayerAccount, the account of a player in the registry and its text key.
//
// Retail: Common.dll, class CPlayerAccount.

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "rpcrt4.lib")

#include "Common/PlayerAccount.h"
#include "DALib/MD5Hash.h"
#include "DACOM/FdumpSeverity.h"
#include "Decomp/TextBuffer.h"

#include <windows.h>
#include <lmcons.h>
#include <mmsystem.h>
#include <rpc.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>

// Helpers local to this file.
namespace
{
    const char ACCOUNT_KEY_PATH[] = "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0";

    // A text key is an MD5 as text, a '-' and the last four characters of the MD5 of that text.
    const int MD5_TEXT_LENGTH = 0x23;
    const int TEXT_KEY_CHECK_OFFSET = MD5_TEXT_LENGTH + 1;
    // With the terminator.
    const DWORD TEXT_KEY_BYTES = TEXT_KEY_CHECK_OFFSET + 4 + 1;
    const int MD5_DIGEST_BYTES = 0x10;

    const char* LastFourChars(const char* str)
    {
        return str + strlen(str) - 4;
    }

    bool IsAllZero(const unsigned char* data, unsigned long size)
    {
        for (unsigned long index = 0; index < size; ++index)
        {
            if (data[index] != 0)
                return false;
        }
        return true;
    }

    // The seed is the product id of Windows, or a new UUID without one, and the name of the user,
    // or the time without one.
    // Retail: 0x06306720
    void SeedMachineHash(CMD5Hash& hash)
    {
        HKEY key9X = nullptr;
        HKEY keyNT = nullptr;
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\",
                      0, KEY_QUERY_VALUE, &key9X);
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows NT\\CurrentVersion\\",
                      0, KEY_QUERY_VALUE, &keyNT);

        bool gotProductID = false;
        unsigned char productID[0x400];
        DWORD productIDSize = sizeof(productID);
        if (key9X != nullptr)
        {
            if (RegQueryValueExA(key9X, "DigitalProductId", nullptr, nullptr, productID,
                                 &productIDSize) == ERROR_SUCCESS)
                gotProductID = true;
            RegCloseKey(key9X);
        }
        if (keyNT != nullptr)
        {
            if (!gotProductID &&
                RegQueryValueExA(keyNT, "DigitalProductId", nullptr, nullptr, productID,
                                 &productIDSize) == ERROR_SUCCESS)
                gotProductID = true;
            RegCloseKey(keyNT);
        }
        // Wine gives a product id of zeros. It counts as missing, because all players with the same
        // user name would get the same account.
        if (gotProductID && IsAllZero(productID, productIDSize))
            gotProductID = false;
        if (!gotProductID)
        {
            UuidCreate(reinterpret_cast<UUID*>(productID));
            productIDSize = sizeof(UUID);
        }
        hash.AddData(productID, productIDSize);

        char userName[0x104];
        DWORD userNameSize = UNLEN + 1;
        if (!GetUserNameA(userName, &userNameSize))
            FormatToBuffer(userName, "%u", timeGetTime());
        hash.AddData(userName, (unsigned long)strlen(userName));
    }

    void AssignWidenedHash(std::wstring& out, const char* source)
    {
        const size_t count = strlen(source) + 1;
        wchar_t* wide = static_cast<wchar_t*>(malloc(count * sizeof(wchar_t)));
        mbstowcs(wide, source, count);
        out.assign(wide, wcslen(wide));
        free(wide);
    }
} // namespace

CPlayerAccount::CPlayerAccount()
    : m_HashName(nullptr)
    , m_HashVerify(nullptr)
{
}

// Retail: 0x06306280
CPlayerAccount::~CPlayerAccount()
{
    TossHashes();
}

// Retail: 0x063065a0
void CPlayerAccount::TossHashes()
{
    if (m_HashName != nullptr)
    {
        delete m_HashName;
        m_HashName = nullptr;
    }
    if (m_HashVerify != nullptr)
    {
        delete m_HashVerify;
        m_HashVerify = nullptr;
    }
}

// Retail: 0x063065d0
void CPlayerAccount::GenerateAccount(const char* name)
{
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();

    SeedMachineHash(*m_HashName);
    if (name != nullptr)
        m_HashName->AddData((void*)name, (unsigned long)strlen(name));
    m_HashName->CalcValue();

    const unsigned long nameLength = (unsigned long)strlen(m_HashName->AsString());
    m_HashVerify->AddData((void*)m_HashName->AsString(), nameLength);
    m_HashVerify->CalcValue();
}

// True when the key exists, also without the values.
// Retail: 0x063063a0
bool CPlayerAccount::LoadAccount()
{
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();

    HKEY key = nullptr;
    if (RegOpenKeyA(HKEY_CURRENT_USER, ACCOUNT_KEY_PATH, &key) != ERROR_SUCCESS)
        return false;

    char buffer[0x400];
    DWORD bufSize = sizeof(buffer);
    if (RegQueryValueExA(key, "MPAccountName", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
        ERROR_SUCCESS)
        m_HashName->FromString(buffer);

    bufSize = sizeof(buffer);
    if (RegQueryValueExA(key, "MPAccountNameSig", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
        ERROR_SUCCESS)
        m_HashVerify->FromString(buffer);

    RegCloseKey(key);
    return true;
}

// Retail: 0x063062c0
bool CPlayerAccount::LoadAccountFromStrings(const char* nameHash, const char* verifyHash)
{
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();
    m_HashName->FromString(nameHash);
    m_HashVerify->FromString(verifyHash);
    return true;
}

// The signature is the MD5 of the account name as text.
// Retail: 0x06306870
bool CPlayerAccount::VerifyAccount()
{
    if (m_HashName == nullptr || m_HashVerify == nullptr)
        return false;

    const char* nameStr = m_HashName->AsString();
    CMD5Hash tempHash;
    tempHash.AddData((void*)nameStr, (unsigned long)strlen(nameStr));
    tempHash.CalcValue();
    return m_HashVerify->Compare(tempHash);
}

// outKey needs room for TEXT_KEY_BYTES (41) characters.
// Retail: 0x06306df0
bool CPlayerAccount::GenerateTextKey(char* outKey)
{
    char debugLine[0x2000];
    CMD5Hash keyHash;
    SeedMachineHash(keyHash);
    keyHash.CalcValue();

    const char* rawKey = keyHash.AsString();
    OutputDebugStringA(FormatFdumpText(debugLine, "Raw key: %s\n", rawKey));

    CMD5Hash verifyHash;
    OutputDebugStringA(FormatFdumpText(debugLine, "Raw key length: %d\n", (int)strlen(rawKey)));
    verifyHash.AddData((void*)rawKey, (unsigned long)strlen(rawKey));
    verifyHash.CalcValue();

    CopyToBuffer(outKey, TEXT_KEY_BYTES, rawKey);
    AppendToBuffer(outKey, TEXT_KEY_BYTES, "-");

    const char* verifyStr = verifyHash.AsString();
    OutputDebugStringA(FormatFdumpText(debugLine, "Verify hash: %s\n", verifyStr));
    AppendToBuffer(outKey, TEXT_KEY_BYTES, LastFourChars(verifyStr));
    return true;
}

// Checks the last four characters of the key and writes the key, the account name (its MD5) and the
// signature to the registry.
// Retail: 0x06307010
bool CPlayerAccount::SetTextKey(char* key)
{
    char debugLine[0x2000];
    CMD5Hash keyHash;
    OutputDebugStringA(FormatFdumpText(debugLine, "Key length: %d\n", MD5_TEXT_LENGTH));
    keyHash.AddData(key, MD5_TEXT_LENGTH);
    keyHash.CalcValue();
    if (strcmp(LastFourChars(keyHash.AsString()), key + TEXT_KEY_CHECK_OFFSET) != 0)
        return false;

    HKEY regKey = nullptr;
    DWORD disposition = 0;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, ACCOUNT_KEY_PATH, 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &regKey, &disposition) !=
        ERROR_SUCCESS)
        return false;

    RegSetValueExA(regKey, "InstallKey", 0, REG_SZ, reinterpret_cast<const BYTE*>(key), (DWORD)strlen(key));

    CMD5Hash nameHash;
    nameHash.AddData(key, (unsigned long)strlen(key));
    nameHash.CalcValue();
    const char* nameHashStr = nameHash.AsString();
    RegSetValueExA(regKey, "MPAccountName", 0, REG_SZ, reinterpret_cast<const BYTE*>(nameHashStr),
                   (DWORD)strlen(nameHashStr));

    CMD5Hash sigHash;
    sigHash.AddData((void*)nameHashStr, (unsigned long)strlen(nameHashStr));
    sigHash.CalcValue();
    const char* sigHashStr = sigHash.AsString();
    RegSetValueExA(regKey, "MPAccountNameSig", 0, REG_SZ, reinterpret_cast<const BYTE*>(sigHashStr),
                   (DWORD)strlen(sigHashStr));

    RegCloseKey(regKey);
    return true;
}

// False when there is no key or its last four characters are wrong. outKey needs room for
// TEXT_KEY_BYTES characters.
// Retail: 0x06307310
bool CPlayerAccount::GetTextKey(char* outKey)
{
    HKEY key = nullptr;
    bool result = false;
    char buffer[0x2c] = {};
    if (RegOpenKeyExA(HKEY_CURRENT_USER, ACCOUNT_KEY_PATH, 0, KEY_QUERY_VALUE, &key) ==
        ERROR_SUCCESS)
    {
        DWORD bufSize = TEXT_KEY_BYTES;
        if (RegQueryValueExA(key, "InstallKey", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
            ERROR_SUCCESS)
        {
            CMD5Hash keyHash;
            keyHash.AddData(buffer, MD5_TEXT_LENGTH);
            keyHash.CalcValue();
            if (strcmp(LastFourChars(keyHash.AsString()), buffer + TEXT_KEY_CHECK_OFFSET) == 0)
            {
                CopyToBuffer(outKey, TEXT_KEY_BYTES, buffer);
                result = true;
            }
        }
    }
    RegCloseKey(key);
    return result;
}

// Retail: 0x06306920
const char* CPlayerAccount::GetAccountNameChar() const
{
    if (m_HashName != nullptr)
        return m_HashName->AsString();
    return "";
}

// Retail: 0x06306ab0
const char* CPlayerAccount::GetAccountNameSigChar() const
{
    if (m_HashVerify != nullptr)
        return m_HashVerify->AsString();
    return "";
}

// Retail: 0x06306940
std::wstring CPlayerAccount::GetAccountName() const
{
    std::wstring result(L"");
    if (m_HashName != nullptr)
        AssignWidenedHash(result, m_HashName->AsString());
    return result;
}

// Retail: 0x06306ad0
std::wstring CPlayerAccount::GetAccountNameSig() const
{
    std::wstring result(L"");
    if (m_HashVerify != nullptr)
        AssignWidenedHash(result, m_HashVerify->AsString());
    return result;
}

// text XOR the bytes of the signature in reverse order.
// Retail: 0x06306c40
std::wstring CPlayerAccount::GetServerSignature(const char* text)
{
    std::wstring result(L"");
    if (m_HashVerify != nullptr)
    {
        CMD5Hash signature;
        signature.FromString(text);
        unsigned char* signatureBytes = signature.GetStatePtr();
        unsigned char const* verifyBytes = m_HashVerify->GetStatePtr();
        for (int index = 0; index < MD5_DIGEST_BYTES; ++index)
            signatureBytes[index] ^= verifyBytes[MD5_DIGEST_BYTES - 1 - index];

        AssignWidenedHash(result, signature.AsString());
    }
    return result;
}
