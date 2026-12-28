// The folders of the accounts and the names of the files in them.
//
// Retail: Server.dll, Server\PlayerDB.cpp.

#include "AccountFiles.h"
#include "Common/CmnMisc.h"
#include "Decomp/TextBuffer.h"
#include "ReadFile/ReadFile.h"
#include "ServerInternal.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <wctype.h>
#include <windows.h>

// Variables local to this file.
namespace
{
    char s_AccountsRoot[MAX_PATH];
} // namespace

// The result is a static buffer.
// Retail: 0x06d460f0
char const* Server_GetAccountsRoot()
{
    char userDataPath[MAX_PATH];
    GetUserDataPath(userDataPath);
    _makepath(s_AccountsRoot, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);
    return s_AccountsRoot;
}

// The checksum of a name: CRC of its lower-case UTF-16 characters.
//
// It has width 31, polynomial 0x8005, reflected input, start value and final XOR 0. The
// result is byte-swapped. CreateID uses the same table but ends differently.

// Helpers local to this file.
namespace
{

    const unsigned int ACCOUNT_CRC_WIDTH = 31;

    unsigned int s_AccountCRCTable[UCHAR_MAX + 1];

    unsigned int AccountCRCReflect(unsigned int value, unsigned int bitCount)
    {
        unsigned int result = value;
        unsigned int source = value;
        for (unsigned int bitIndex = 0; bitIndex < bitCount; ++bitIndex)
        {
            unsigned int mask = 1u << ((bitCount - bitIndex) - 1);
            if ((source & 1) == 0)
                result &= ~mask;
            else
                result |= mask;
            source >>= 1;
        }
        return result;
    }

    const unsigned int ACCOUNT_CRC_POLY = 0x8005;

    bool s_AccountCRCTableReady = false;

    void AccountCRCBuildTable()
    {
        if (s_AccountCRCTableReady)
            return;
        unsigned int const topBit = 1u << (ACCOUNT_CRC_WIDTH - 1);
        unsigned int const mask = ((topBit - 1) * 2u + 1u) | 1u;
        for (unsigned int index = 0; index < UCHAR_MAX + 1; ++index)
        {
            unsigned int work = AccountCRCReflect(index, CHAR_BIT) & UCHAR_MAX;
            work <<= (ACCOUNT_CRC_WIDTH - CHAR_BIT);
            for (int bit = 0; bit < CHAR_BIT; ++bit)
            {
                if ((work & topBit) != 0)
                    work = (work << 1) ^ ACCOUNT_CRC_POLY;
                else
                    work <<= 1;
            }
            work = AccountCRCReflect(work, ACCOUNT_CRC_WIDTH);
            s_AccountCRCTable[index] = work & mask;
        }
        s_AccountCRCTableReady = true;
    }

    const unsigned int ACCOUNT_CRC_REGISTER_WIDTH = 32;

} // namespace

unsigned int Server_AccountCRC(unsigned char const* bytes, unsigned int byteCount)
{
    AccountCRCBuildTable();

    unsigned int crc = 0;
    for (unsigned int i = 0; i < byteCount; ++i)
        crc = s_AccountCRCTable[(crc & UCHAR_MAX) ^ bytes[i]] ^ (crc >> CHAR_BIT);

    // Swaps the bytes.
    unsigned int const topBit = 1u << (ACCOUNT_CRC_WIDTH - 1);
    unsigned int const mask = ((topBit - 1) * 2u + 1u) | 1u;
    unsigned int remain = crc & mask;
    unsigned int folded = 0;
    for (unsigned int shift = CHAR_BIT; shift <= ACCOUNT_CRC_REGISTER_WIDTH; shift += CHAR_BIT)
    {
        folded |= (remain & UCHAR_MAX) << (ACCOUNT_CRC_REGISTER_WIDTH - shift);
        remain >>= CHAR_BIT;
    }
    return folded;
}

// Retail: 0x06d46370
std::string Server_HashedName(wchar_t const* name)
{
    unsigned int const length = (unsigned int)wcslen(name);

    std::wstring lowered;
    lowered.reserve(length);
    for (unsigned int i = 0; i < length; ++i)
        lowered.push_back((wchar_t)towlower(name[i]));

    unsigned int const folded = Server_AccountCRC(
        reinterpret_cast<unsigned char const*>(lowered.c_str()), length * sizeof(wchar_t));

    char hashed[0x20];
    FormatToBuffer(hashed, "%02x-%08x", length, folded);
    return hashed;
}

// Retail: 0x06d464f0
void Server_BuildAccountDir(char* out, wchar_t const* accountName)
{
    char folderName[MAX_PATH] = "";
    if (IsMPServer())
        CopyToBuffer(folderName, Server_HashedName(accountName).c_str());
    else
        wcstombs(folderName, accountName, MAX_PATH);
    _makepath(out, nullptr, Server_GetAccountsRoot(), folderName, nullptr);
}

std::string Server_CharacterFileName(wchar_t const* characterName)
{
    return Server_HashedName(characterName) + ".fl";
}

// Constants local to this file.
namespace
{
    constexpr int ACCOUNT_NAME_FILE_CHARS = 1024;
    // The source of the key for the "name" file, which can be decoded.
    const wchar_t* const ACCOUNT_NAME_FILE_KEY_SOURCE = L"AKL!8167fGBA0712";
} // namespace

unsigned short Server_AccountNameFileXorKey()
{
    return (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(ACCOUNT_NAME_FILE_KEY_SOURCE),
        (unsigned int)(wcslen(ACCOUNT_NAME_FILE_KEY_SOURCE) * sizeof(wchar_t)));
}

bool Server_ReadAccountNameFile(char const* accountDir, std::wstring& outName)
{
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, "name", nullptr);
    FILE* const file = fopen(path, "rb");
    if (file == nullptr)
        return false;
    wchar_t text[ACCOUNT_NAME_FILE_CHARS];
    size_t const count = fread(text, sizeof(text[0]), ACCOUNT_NAME_FILE_CHARS, file);
    fclose(file);

    outName.assign(text, count);
    unsigned short const xorKey = Server_AccountNameFileXorKey();
    for (wchar_t& character : outName)
        character ^= xorKey;
    return true;
}
