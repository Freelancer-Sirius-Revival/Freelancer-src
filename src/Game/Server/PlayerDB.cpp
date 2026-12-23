// The player database: accounts, login and logout, the creation and deletion of characters, and
// the message of the day. Also the paths and checksums of the accounts, and
// PlayerData::ReportCheat.
//
// Retail: Server.dll, Server\PlayerDB.cpp (class PlayerDB and two PlayerData members).

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "CharacterNameIndex.h"
#include "Common/AccountLimits.h"
#include "Common/DecompExtended.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Server/CharacterSet.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cstdlib>
#include <climits>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <utility>
#include <io.h>
#include <direct.h>
#include <wchar.h>
#include "Server/IServerImpl.h"
#include "Server/SpaceObjInfo.h"
#include "Server/Controller.h"
#include "Common/RenderDisplayList.h"
#include <cstddef>

// Constants and variables local to this file.
namespace
{
    constexpr int CHEAT_MESSAGE_CHARS = 80;
    constexpr int DRIVE_BUFFER_SIZE = 4;
    constexpr int MAX_ACCOUNT_ATTEMPTS = 4;
    constexpr int ACCOUNT_HASH_BYTES = 36;
    constexpr int RANDOM_HALF_BITS = sizeof(unsigned short) * CHAR_BIT;

    constexpr unsigned int LAST_C1_CONTROL = 0x9f;
    constexpr wchar_t LINE_SEPARATOR = L'\x2028';
    constexpr wchar_t PARAGRAPH_SEPARATOR = L'\x2029';

    // The first four bytes of a save file.
    constexpr unsigned int FLS1_MAGIC_WORD = 0x31534c46;
    constexpr unsigned int FLSG_MAGIC_WORD = 0x47534c46;

    char s_AccountsRoot[MAX_PATH];

    // Replaced by <exe dir>\CheatMessage.txt on a multiplayer server: raw UTF-16, at most
    // CHEAT_MESSAGE_CHARS characters.
    wchar_t s_CheatMessage[CHEAT_MESSAGE_CHARS] = L"Possible cheating detected: ";

    bool s_UseCharacterNameIndex = true;

    const DecompExtended::Key PLAYER_DB_KEYS[] = {
        DecompExtended::Bool("Accounts", "character_name_index", &s_UseCharacterNameIndex, true,
                             DecompExtended::SIDE_SERVER,
                             "A server keeps the names of all characters in the file "
                             "character_names.txt beside the account folders and opens only the "
                             "character files that are new or have changed since its last start. "
                             "Off, as in the original, it opens all of them at every start."),
    };

    DecompExtended::Registration s_PlayerDBKeysRegistration(PLAYER_DB_KEYS);
} // namespace

char g_ServerLastSavePath[MAX_PATH];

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

// The folder of a multiplayer account is named "%02x-%08x": the length of the account name and
// the CRC of its lower-case UTF-16 characters.
//
// The CRC has width 31, polynomial 0x8005, reflected input, start value and final XOR 0. The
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
void Server_AccountDirName(char* out, wchar_t const* accountName)
{
    unsigned int const length = (unsigned int)wcslen(accountName);

    std::wstring lowered;
    lowered.reserve(length);
    for (unsigned int i = 0; i < length; ++i)
        lowered.push_back((wchar_t)towlower(accountName[i]));

    unsigned int const folded = Server_AccountCRC(
        reinterpret_cast<unsigned char const*>(lowered.c_str()), length * sizeof(wchar_t));

    sprintf(out, "%02x-%08x", length, folded);
}

// Helpers local to this file.
namespace
{
    // Without the file the default text stays.
    // Retail: 0x06d46150
    void LoadCheatMessage()
    {
        if (SinglePlayer())
        {
            return;
        }

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, sizeof(modulePath));

        char drive[DRIVE_BUFFER_SIZE], dir[MAX_PATH];
        _splitpath(modulePath, drive, dir, nullptr, nullptr);

        char messagePath[MAX_PATH];
        _makepath(messagePath, drive, dir, "CheatMessage", "txt");

        FILE* file = fopen(messagePath, "rb");
        if (file == nullptr)
        {
            return;
        }

        wchar_t buffer[CHEAT_MESSAGE_CHARS];
        size_t count = fread(buffer, sizeof(buffer[0]), CHEAT_MESSAGE_CHARS, file);
        if (count != 0)
        {
            memcpy(s_CheatMessage, buffer, count * sizeof(wchar_t));
            if (count < CHEAT_MESSAGE_CHARS - 1)
            {
                s_CheatMessage[count] = 0;
                fclose(file);
                return;
            }
            s_CheatMessage[CHEAT_MESSAGE_CHARS - 1] = 0;
        }
        fclose(file);
    }


    // by CheatReason
    const char* const CHEAT_REASON[] = {
        "None",
        "Ship Related",
        "Ship or Equipment not sold on base",
        "Equipment exceeds ship specs",
        "Ship capacity exceeded"
    };

    unsigned char s_CheatChatBuffer[0x200];

    // Contains no control characters.
    std::string NarrowCopy(const wchar_t* text)
    {
        std::wstring const safe = Server_LogName(text);
        std::string out;
        for (wchar_t const ch : safe)
            out.append(1, (char)ch);
        return out;
    }
} // namespace

// Control characters become '?', also those that appear when the name is narrowed to its low
// bytes. So a name cannot start a new line in the log.
std::wstring Server_LogName(wchar_t const* name)
{
    std::wstring out;
    for (; name != nullptr && *name != L'\0'; ++name)
    {
        wchar_t const ch = *name;
        unsigned int const narrowed = (unsigned int)ch & UCHAR_MAX;
        bool const control = narrowed < ' ' ||
                             (narrowed >= (unsigned int)ASCII_DELETE && narrowed <= LAST_C1_CONTROL) ||
                             ch == LINE_SEPARATOR || ch == PARAGRAPH_SEPARATOR;
        out.append(1, control ? L'?' : ch);
    }
    return out;
}

// Writes to the log and to cheaters.log in the folder of the accounts, and tells all players in
// the universe chat.
// Retail: 0x06d4f570
void PlayerData::ReportCheat(CheatReason reason)
{
    const std::string characterName = NarrowCopy(GetCharacterName());
    const std::string accountName = NarrowCopy(this->AccountName);

    // reason is not tested.
    const char* reasonText = CHEAT_REASON[reason];

    g_Fdump(FDUMP_ERROR, "LOG: Possible cheating detected (%s) by %s (%s)!",
          reasonText,
          characterName.c_str(),
          accountName.c_str());

    RenderDisplayList rdl;
    {
        CStyleNode style(TEXT_STYLE_CHAT_UNIVERSE);
        Server_RdlAppend(rdl, style);
    }
    {
        CTextNode prefix(s_CheatMessage, TEXT_TO_TERMINATOR);
        Server_RdlAppend(rdl, prefix);
    }
    {
        CTextNode name(GetCharacterName(), TEXT_TO_TERMINATOR);
        Server_RdlAppend(rdl, name);
    }

    {
        CBinaryRDLWriter writer;
        unsigned int size = 0;
        if (writer.WriteBuffer(rdl, reinterpret_cast<char*>(s_CheatChatBuffer),
                                sizeof(s_CheatChatBuffer), size))
        {
            IChatServer* chat = static_cast<IChatServer*>(GetChatServerInterface());
            chat->SubmitChat(ChatID(CHAT_ID_CONSOLE), size, s_CheatChatBuffer,
                             ChatID(CHAT_ID_UNIVERSE), NO_CHAT_SYSTEM_ID);
        }
    }

    char userDataPath[MAX_PATH] = {0};
    GetUserDataPath(userDataPath);

    char acctDir[MAX_PATH] = {0};
    _makepath(acctDir, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);

    char logPath[MAX_PATH] = {0};
    _makepath(logPath, nullptr, acctDir, "cheaters.log", nullptr);

    FILE* log = fopen(logPath, "a+");
    if (log == nullptr)
        return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(log, "%d/%d/%d %.2d:%.2d:%.2d Possible cheating detected (",
            (unsigned int)now.wMonth, (unsigned int)now.wDay, (unsigned int)now.wYear,
            (unsigned int)now.wHour, (unsigned int)now.wMinute, (unsigned int)now.wSecond);
    fprintf(log, "%s) by %s(%s)\n", reasonText,
            characterName.c_str(),
            accountName.c_str());
    fclose(log);
}

// Helpers local to this file.
namespace
{
    std::wstring CiToWide(const CaseInsensitiveWString& str)
    {
        return std::wstring(str.c_str(), str.size());
    }
} // namespace

// Retail: 0x06d50b10
PlayerDB::PlayerDB()
{
    m_ServerID = 0;
    m_AllowNewPlayers = false;
}

// The name map owns the accounts; the character map only refers to them.
// Retail: 0x06d50c30
PlayerDB::~PlayerDB()
{
    Free();

    for (auto const& [name, account] : m_AccountNameMap)
        delete account;
    m_AccountNameMap.clear();
    m_CharacterIDMap.clear();
}

// The accounts stay.
// Retail: 0x06d50e40
void PlayerDB::Free()
{
    // One by one from the end: the destructor of a slot reaches the other slots through
    // g_Players.
    while (!m_PlayerSlots.empty())
        m_PlayerSlots.pop_back();
}

// null for an unused slot
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID))
    {
        return nullptr;
    }
    return &g_Players[sessionID];
}

unsigned int __cdecl PlayerDB_GetMaxPlayers()
{
    return g_Players.GetMaxPlayerCount();
}

// The player leaves the room and the base.
// Retail: 0x06d18880
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID)
{
    if (IsSetID(slot.CurrentBase))
    {
        if (IsSetID(slot.CurrentLocation))
        {
            GetBaseDB()->ExitLocation(sessionID, slot.CurrentLocation);
        }
        GetBaseDB()->UnloadBase(slot.CurrentBase);
    }
    slot.CurrentBase = 0;
    slot.CurrentLocation = 0;
    // EnteredBaseID stays.
}

unsigned int PlayerDB::GetMaxPlayerCount()
{
    return (unsigned int)m_PlayerSlots.size();
}

unsigned int PlayerDB::GetServerID()
{
    return m_ServerID;
}

// Retail: 0x06ce1ac0
const char* PlayerDB::GetServerSig()
{
    return m_ServerAccount.GetAccountNameSigChar();
}

// Session ids start at 1. false for an unused slot.
// Retail: 0x06ce1a00
bool PlayerDB::IsValid(const unsigned int& id)
{
    if (id == 0 || id - 1 >= m_PlayerSlots.size()) return false;
    return m_PlayerSlots[id - 1].ClientID != 0;
}

// Retail: 0x06ce1a40
bool PlayerDB::IsValidShipOwner(const unsigned int& playerID, const unsigned int& shipFlid)
{
    if (!IsValid(playerID)) return false;
    return m_PlayerSlots[playerID - 1].ShipObjectID == shipFlid;
}

PlayerData& PlayerDB::operator[](const unsigned int& id)
{
    return m_PlayerSlots[id - 1];
}

unsigned int PlayerDB::ToIndex(unsigned int sessionID)
{
    return (sessionID > 0) ? sessionID - 1 : 0;
}

std::wstring& PlayerDB::GetMOTD()
{
    return m_Motd;
}

// Retail: 0x06d50e90
PlayerData::~PlayerData()
{
    Teardown();
}

// Helpers local to this file.
namespace
{
    char s_AccountRootDir[MAX_PATH] = { 0 };

    // The account of the server is in accounts.cfg of a multiplayer server: two random dwords and
    // the hashes of the name and the signature, ACCOUNT_HASH_BYTES each. A missing or invalid
    // file is written anew. The id of the server is the hexadecimal number at the start of the
    // signature; the first dwords are not used.
    void InitServerAccount(CPlayerAccount& serverAccount, unsigned int& outServerID)
    {
        char userDataPath[MAX_PATH];
        GetUserDataPath(userDataPath);
        bool const multiplayer = IsMPServer();
        const char* subDir = multiplayer ? "Accts\\MultiPlayer" : "Accts";
        _makepath_s(s_AccountRootDir, sizeof(s_AccountRootDir), nullptr, userDataPath, subDir, nullptr);

        if (!multiplayer)
            return;

        BuildDirectory(s_AccountRootDir);

        char cfgPath[MAX_PATH];
        _makepath_s(cfgPath, sizeof(cfgPath), nullptr, s_AccountRootDir, "accounts", "cfg");

        // Freelancer 1.1 tries without a limit.
        for (int attempt = 0; attempt < MAX_ACCOUNT_ATTEMPTS; ++attempt)
        {
            FILE* file = nullptr;
            if (fopen_s(&file, cfgPath, "rb") != 0 || file == nullptr)
            {
                if (fopen_s(&file, cfgPath, "wb") != 0 || file == nullptr)
                {
                    return;
                }
                srand(timeGetTime());
                unsigned int salt = ((unsigned int)rand() << RANDOM_HALF_BITS) |
                                      ((unsigned int)rand() & USHRT_MAX);
                unsigned int idA = ((unsigned int)rand() << RANDOM_HALF_BITS) |
                                      ((unsigned int)rand() & USHRT_MAX);
                unsigned int idB = ((unsigned int)rand() << RANDOM_HALF_BITS) |
                                      ((unsigned int)rand() & USHRT_MAX);
                outServerID = idB ^ idA;
                fwrite(&salt, sizeof(salt), 1, file);
                fwrite(&outServerID, sizeof(outServerID), 1, file);
                serverAccount.GenerateAccount("SERVER");
                const char* nameHash = serverAccount.GetAccountNameChar();
                const char* sigHash = serverAccount.GetAccountNameSigChar();
                fwrite(nameHash, ACCOUNT_HASH_BYTES, 1, file);
                fwrite(sigHash, ACCOUNT_HASH_BYTES, 1, file);
                fclose(file);
                continue;
            }

            unsigned int saltIn;
            unsigned int idIn;
            char nameHash[ACCOUNT_HASH_BYTES + 1];
            char sigHash[ACCOUNT_HASH_BYTES + 1];
            memset(nameHash, 0, sizeof(nameHash));
            memset(sigHash, 0, sizeof(sigHash));
            fread(&saltIn, sizeof(saltIn), 1, file);
            fread(&idIn, sizeof(idIn), 1, file);
            fread(nameHash, ACCOUNT_HASH_BYTES, 1, file);
            fread(sigHash, ACCOUNT_HASH_BYTES, 1, file);
            fclose(file);

            sscanf_s(sigHash, "%x", &outServerID);
            serverAccount.LoadAccountFromStrings(nameHash, sigHash);
            if (serverAccount.VerifyAccount())
            {
                return;
            }
            _unlink(cfgPath);
        }
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Gives account the characters that only the replaced account has.
    void TakeOverCharacters(CAccount* account, CAccount const* replaced,
                            std::map<CaseInsensitiveString, CAccount*>& characterIDs)
    {
        for (std::pair<CaseInsensitiveString const, CAccount*>& character : characterIDs)
        {
            if (character.second == replaced)
                character.second = account;
        }
        std::list<CaseInsensitiveWString>& names = account->Characters;
        for (CaseInsensitiveWString const& name : replaced->Characters)
        {
            if (std::find(names.begin(), names.end(), name) == names.end())
                names.push_back(name);
        }
    }
} // namespace

// Reads the name, the ban and the characters of an account folder. Returns the account that had the
// same name before; the caller frees it.
CAccount* PlayerDB::RegisterAccountFolder(const char* accountDir, CharacterNameIndex* names)
{
    CAccount* const account = new CAccount();
    account->InitFromFolder(accountDir);

    CAccount*& entry = m_AccountNameMap[account->Name];
    CAccount* const replaced = entry;
    entry = account;

    char fileSearch[MAX_PATH];
    _makepath_s(fileSearch, sizeof(fileSearch), nullptr, accountDir, "*", "fl");

    struct _finddata_t fileFind;
    intptr_t fileHandle = _findfirst(fileSearch, &fileFind);
    if (fileHandle == INVALID_FIND_HANDLE)
        return replaced;
    do
    {
        char lowerName[MAX_PATH];
        strcpy_s(lowerName, sizeof(lowerName), fileFind.name);
        _strlwr(lowerName);

        m_CharacterIDMap[CaseInsensitiveString(lowerName)] = account;

        char savePath[MAX_PATH];
        _makepath_s(savePath, sizeof(savePath), nullptr, accountDir,
                    fileFind.name, nullptr);
        auto const readName = [&]
        {
            CaseInsensitiveWString name;
            ReadCharacterName(savePath, name);
            return std::wstring(name.c_str());
        };
        std::wstring const nameInFile =
            names != nullptr ? names->GetName(accountDir, fileFind, readName) : readName();
        CaseInsensitiveWString const characterName(nameInFile.c_str());
        if (!characterName.empty())
        {
            // the name, not the file name
            account->Characters.push_back(characterName);
        }
    } while (_findnext(fileHandle, &fileFind) == 0);
    _findclose(fileHandle);
    return replaced;
}

// A multiplayer server reads all account folders and the names of the characters in their saves.
// Retail: 0x06d510c0
void PlayerDB::Init(unsigned int maxPlayers, bool allowNewPlayers)
{
    Free();
    m_AllowNewPlayers = allowNewPlayers;
    m_PlayerSlots = std::vector<PlayerData>(maxPlayers);
    InitServerAccount(m_ServerAccount, m_ServerID);
    if (IsMPServer() && s_AccountRootDir[0] != 0)
    {
        char searchPath[MAX_PATH];
        _makepath_s(searchPath, sizeof(searchPath), nullptr, s_AccountRootDir, "*", nullptr);

        std::list<std::string> accountDirs;
        struct _finddata_t dirFind;
        intptr_t dirHandle = _findfirst(searchPath, &dirFind);
        if (dirHandle != INVALID_FIND_HANDLE)
        {
            do
            {
                if (dirFind.name[0] == '.') continue;
                if ((dirFind.attrib & _A_SUBDIR) == 0) continue;
                accountDirs.push_back(std::string(dirFind.name));
            } while (_findnext(dirHandle, &dirFind) == 0);
            _findclose(dirHandle);
        }

        unsigned int const startTime = timeGetTime();
        std::unique_ptr<CharacterNameIndex> names;
        if (s_UseCharacterNameIndex)
            names = std::make_unique<CharacterNameIndex>(s_AccountRootDir);

        std::list<CAccount*> replacedAccounts;
        for (std::string const& directory : accountDirs)
        {
            char accountDir[MAX_PATH];
            _makepath_s(accountDir, sizeof(accountDir), nullptr, s_AccountRootDir,
                        directory.c_str(), nullptr);

            CAccount* replaced = RegisterAccountFolder(accountDir, names.get());
            if (replaced == nullptr)
                continue;

            // Two folders have the same account name, for example because one is a copy. The ban and
            // the admin rights come from the folder that the login uses. Its account gets the
            // characters of the other one after the last folder.
            char loginDir[MAX_PATH];
            Server_AccountDirName(loginDir, replaced->Name.c_str());
            if (_stricmp(directory.c_str(), loginDir) != 0)
                std::swap(m_AccountNameMap[replaced->Name], replaced);
            replacedAccounts.push_back(replaced);
        }

        for (CAccount* replaced : replacedAccounts)
        {
            TakeOverCharacters(m_AccountNameMap[replaced->Name], replaced, m_CharacterIDMap);
            delete replaced;
        }

        if (names != nullptr)
            names->Write();
        g_Fdump(FDUMP_NOTICE, "%s(%d) : %u accounts with %u characters in %u ms, %u names from the index",
                __FILE__, __LINE__, (unsigned int)m_AccountNameMap.size(),
                (unsigned int)m_CharacterIDMap.size(), timeGetTime() - startTime,
                (unsigned int)(names != nullptr ? names->GetKnownCount() : 0));
    }

    LoadCheatMessage();
}

// Multiplayer only.
// Retail: 0x06d518f0
void PlayerDB::BuildLocalUserDir()
{
    if (!IsMPServer())
        return;
    BuildDirectory(Server_GetAccountsRoot());
}

// Always returns true.
// Retail: 0x06d51960
bool PlayerDB::MakeLocalUserPath(char* outPath, const char* fileName)
{
    char const* const accountsRoot = Server_GetAccountsRoot();
    sprintf(outPath, "%s\\%s", accountsRoot, fileName);
    return true;
}

// Helpers local to this file.
namespace
{
    // <user data>\Accts\MultiPlayer\<hash>, or Accts\<name> in single player.
    void BuildAccountDir(char* outPath, const wchar_t* accountName)
    {
        char baseDir[MAX_PATH];
        GetUserDataPath(baseDir);
        char acctsDir[MAX_PATH];
        if (!SinglePlayer())
        {
            std::wstring lowered(accountName);
            for (wchar_t& letter : lowered)
            {
                letter = (wchar_t)towlower(letter);
            }
            accountName = lowered.c_str();
            size_t nameLen = wcslen(accountName);
            unsigned int hash = Server_AccountCRC(
                reinterpret_cast<const unsigned char*>(accountName),
                (unsigned int)(nameLen * sizeof(wchar_t)));
            char hashedName[64];
            sprintf_s(hashedName, sizeof(hashedName), "%02x-%08x", (unsigned int)nameLen, hash);
            _makepath(acctsDir, nullptr, baseDir, "Accts\\MultiPlayer", nullptr);
            _makepath(outPath, nullptr, acctsDir, hashedName, nullptr);
        }
        else
        {
            char narrowName[MAX_PATH];
            wcstombs(narrowName, accountName, MAX_PATH);
            _makepath(acctsDir, nullptr, baseDir, "Accts", nullptr);
            _makepath(outPath, nullptr, acctsDir, narrowName, nullptr);
        }
    }

    void XorEncodeWString(unsigned short* out, const wchar_t* in, unsigned short key)
    {
        while (*in != L'\0')
        {
            *out = (unsigned short)(*in ^ key);
            ++in;
            ++out;
        }
    }
} // namespace

// Retail: 0x06d519f0
bool PlayerDB::SetAccountPassword(CaseInsensitiveWString& accountName,
                                  CaseInsensitiveWString& password)
{
    const wchar_t* namePtr = accountName.c_str();

    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir, namePtr);

    // must be readable and writable
    if (_access(accountDir, ACCESS_READ_WRITE) != 0)
    {
        return false;
    }

    char passwordPath[MAX_PATH];
    _makepath(passwordPath, nullptr, accountDir, "password", nullptr);

    FILE* file = fopen(passwordPath, "wb");
    if (file == nullptr)
        return true;
    const wchar_t* passPtr = password.c_str();
    size_t passLen = wcslen(passPtr);

    // The key is the CRC of the password, so the file can only be used to test a password.
    unsigned short xorKey = (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(passPtr),
        (unsigned int)(passLen * sizeof(wchar_t)));

    unsigned short encoded[1024];
    XorEncodeWString(encoded, passPtr, xorKey);
    fwrite(encoded, sizeof(encoded[0]), passLen, file);
    fclose(file);
    return true;
}

// The ban is a file "banned" in the folder of the account.
// Retail: 0x06d51d20
bool PlayerDB::BanAccount(CaseInsensitiveWString& accountName, bool ban)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr)
    {
        return false;
    }
    CAccount* account = it->second;

    const wchar_t* namePtr = accountName.c_str();
    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir, namePtr);

    char bannedPath[MAX_PATH];
    _makepath(bannedPath, nullptr, accountDir, "banned", nullptr);

    if (ban)
    {
        FILE* file = fopen(bannedPath, "wb");
        if (file != nullptr)
        {
            fclose(file);
        }
    }
    else
    {
        _unlink(bannedPath);
    }

    account->NotBanned = !ban;
    return true;
}

// Retail: 0x06d51fd0
bool PlayerDB::GetAccountBanned(CaseInsensitiveWString& accountName)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr)
    {
        return false;
    }
    CAccount* account = it->second;
    return !account->NotBanned;
}

// Disconnects the player first.
// Retail: 0x06d52040
void PlayerDB::DeleteAccount(CaseInsensitiveWString& accountName)
{
    const wchar_t* namePtr = accountName.c_str();

    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    CAccount* account = nullptr;
    if (it != m_AccountNameMap.end())
    {
        account = it->second;
    }

    if (account != nullptr && account->ClientID != 0)
    {
        g_ClientInterface->DisconnectClient(account->ClientID);
    }

    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir, namePtr);

    char searchPath[MAX_PATH];
    _makepath(searchPath, nullptr, accountDir, "*.*", nullptr);

    struct _finddata_t findData;
    intptr_t findHandle = _findfirst(searchPath, &findData);
    if (findHandle != INVALID_FIND_HANDLE)
    {
        do
        {
            if (findData.name[0] == '.' || (findData.attrib & _A_SUBDIR) != 0)
                continue;
            char filePath[MAX_PATH];
            _makepath(filePath, nullptr, accountDir, findData.name, nullptr);
            _unlink(filePath);
        } while (_findnext(findHandle, &findData) == 0);
        _findclose(findHandle);
    }

    _rmdir(accountDir);

    if (!SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete account %S \"%s\"\n", Server_LogName(namePtr).c_str(), accountDir);
    }

    if (account == nullptr)
        return;
    account->ForceLogout();

    std::map<CaseInsensitiveString, CAccount*>::iterator charIt =
        m_CharacterIDMap.begin();
    while (charIt != m_CharacterIDMap.end())
    {
        if (charIt->second == account)
        {
            m_CharacterIDMap.erase(charIt++);
        }
        else
        {
            ++charIt;
        }
    }

    m_AccountNameMap.erase(it);

    delete account;
}

// Constants local to this file.
namespace
{
    // The source of the key for the "name" file, which can be decoded.
    const wchar_t* const ACCOUNT_NAME_FILE_KEY_SOURCE = L"AKL!8167fGBA0712";
} // namespace

unsigned short AccountNameFileXorKey()
{
    return (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(ACCOUNT_NAME_FILE_KEY_SOURCE),
        (unsigned int)(wcslen(ACCOUNT_NAME_FILE_KEY_SOURCE) * sizeof(wchar_t)));
}

// false when the folder exists.
// Retail: 0x06d523e0
bool PlayerDB::CreateAccount(CaseInsensitiveWString& accountName)
{
    const wchar_t* namePtr = accountName.c_str();

    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir, namePtr);

    if (_access(accountDir, ACCESS_READ_WRITE) == 0)
    {
        return false;
    }

    BuildDirectory(accountDir);

    if (_access(accountDir, ACCESS_READ_WRITE) != 0)
    {
        return false;
    }

    char namePath[MAX_PATH];
    _makepath(namePath, nullptr, accountDir, "name", nullptr);

    FILE* nameFile = fopen(namePath, "wb");
    if (nameFile == nullptr)
    {
        DeleteAccount(accountName);
        return false;
    }

    size_t nameLen = wcslen(namePtr);
    unsigned short xorKey = AccountNameFileXorKey();
    unsigned short encoded[ACCOUNT_NAME_FILE_CHARS];
    XorEncodeWString(encoded, namePtr, xorKey);
    fwrite(encoded, sizeof(encoded[0]), nameLen, nameFile);
    fclose(nameFile);

    if (!SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Create account %S \"%s\"\n", Server_LogName(namePtr).c_str(), accountDir);
    }

    // Reads the name from the file written above.
    CAccount* newAccount = new CAccount();
    newAccount->InitFromFolder(accountDir);

    m_AccountNameMap[newAccount->Name] = newAccount;

    return true;
}

// Retail: 0x06d52730
bool PlayerDB::GetAccountAdminRights(CaseInsensitiveWString& name)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end() && it->second != nullptr)
    {
        return it->second->Admin;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    void BuildAccountFolderPath(char* outPath, unsigned int outPathSize)
    {
        char userDataPath[MAX_PATH];
        GetUserDataPath(userDataPath);
        const char* subDir = SinglePlayer() ? "Accts" : "Accts\\MultiPlayer";
        _makepath_s(outPath, outPathSize, nullptr, userDataPath, subDir, nullptr);
    }

    void BuildAccountFilePath(char* outPath, unsigned int outPathSize,
                              const std::wstring& accountName)
    {
        char dirPath[MAX_PATH];
        BuildAccountFolderPath(dirPath, sizeof(dirPath));
        if (!SinglePlayer())
        {
            std::wstring lower = accountName;
            for (std::wstring::size_type i = 0; i < lower.size(); ++i)
            {
                lower[i] = (wchar_t)towlower(lower[i]);
            }
            unsigned int charLen = (unsigned int)lower.size();
            unsigned int hash = Server_AccountCRC(
                reinterpret_cast<const unsigned char*>(lower.c_str()),
                charLen * (unsigned int)sizeof(wchar_t));
            char hashBuf[32];
            sprintf_s(hashBuf, sizeof(hashBuf), "%02x-%08x", charLen, hash);
            _makepath_s(outPath, outPathSize, nullptr, dirPath, hashBuf, nullptr);
        }
        else
        {
            char nameBuf[MAX_PATH];
            wcstombs(nameBuf, accountName.c_str(), sizeof(nameBuf));
            _makepath_s(outPath, outPathSize, nullptr, dirPath, nameBuf, nullptr);
        }
    }
} // namespace

// The right is a file "admin" in the folder of the account.
// Retail: 0x06d52790
bool PlayerDB::SetAccountAdminRights(CaseInsensitiveWString& name, bool admin)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it == m_AccountNameMap.end() || it->second == nullptr)
    {
        return false;
    }

    CAccount* account = it->second;

    char accountPath[MAX_PATH];
    BuildAccountFilePath(accountPath, sizeof(accountPath), CiToWide(name));

    char adminFilePath[MAX_PATH];
    _makepath_s(adminFilePath, sizeof(adminFilePath), nullptr, accountPath, "admin", nullptr);

    if (admin)
    {
        FILE* file = fopen(adminFilePath, "wb");
        if (file != nullptr)
        {
            fclose(file);
            account->Admin = admin;
            return true;
        }
    }
    else
    {
        _unlink(adminFilePath);
    }
    account->Admin = admin;
    return true;
}

// Disconnects the player.
// Retail: 0x06d52a40
void PlayerDB::LockAccountAccess(CaseInsensitiveWString& accountName)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr)
    {
        return;
    }

    CAccount* account = it->second;

    if (account->ClientID != 0)
    {
        g_ClientInterface->DisconnectClient(account->ClientID);
    }

    account->Locked = true;
}

// Retail: 0x06d52a80
void PlayerDB::UnlockAccountAccess(CaseInsensitiveWString& accountName)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(accountName);

    if (it == m_AccountNameMap.end())
    {
        return;
    }

    CAccount* account = it->second;
    if (account != nullptr)
    {
        account->Locked = false;
    }
}

// Helpers local to this file.
namespace
{
    // The name of a save file without its extension: length and CRC as for an account folder.
    std::string ComputeHashedCharacterID(const std::wstring& charName)
    {
        std::wstring lower = charName;
        for (std::wstring::size_type i = 0; i < lower.size(); ++i)
        {
            lower[i] = (wchar_t)towlower(lower[i]);
        }
        unsigned int charLen = (unsigned int)lower.size();
        unsigned int hash = Server_AccountCRC(
            reinterpret_cast<const unsigned char*>(lower.c_str()),
            charLen * (unsigned int)sizeof(wchar_t));
        char buf[32];
        sprintf_s(buf, sizeof(buf), "%02x-%08x", charLen, hash);
        return std::string(buf);
    }

    std::string ComputeHashedCharacterID(const CaseInsensitiveWString& charName)
    {
        return ComputeHashedCharacterID(CiToWide(charName));
    }
} // namespace

// Retail: 0x06d52ae0
CAccount* PlayerDB::FindAccountFromCharacterID(CaseInsensitiveString& charID)
{
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
        m_CharacterIDMap.find(charID);
    if (it != m_CharacterIDMap.end())
    {
        return it->second;
    }
    return nullptr;
}

// Retail: 0x06d52b40
CAccount* PlayerDB::FindAccountFromClientID(unsigned int clientID)
{
    // Freelancer 1.1 does not test clientID.
    if (clientID == 0) return nullptr;
    if (clientID > m_PlayerSlots.size()) return nullptr;
    return m_PlayerSlots[clientID - 1].Account;
}

// Retail: 0x06d52b60
CAccount* PlayerDB::FindAccountFromCharacterName(CaseInsensitiveWString& charName)
{
    std::string charID = ComputeHashedCharacterID(charName);
    char fileName[MAX_PATH];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
        m_CharacterIDMap.find(CaseInsensitiveString(fileName));
    if (it != m_CharacterIDMap.end())
    {
        return it->second;
    }
    return nullptr;
}

// Retail: 0x06d52cd0
CAccount* PlayerDB::FindAccountFromName(CaseInsensitiveWString& name)
{
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end())
    {
        return it->second;
    }
    return nullptr;
}

// Deletes the file too.
// Retail: 0x06d52d30
void PlayerDB::DeleteCharacterFromID(CaseInsensitiveString& charID)
{
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
        m_CharacterIDMap.find(charID);

    if (it == m_CharacterIDMap.end())
    {
        return;
    }

    CAccount* account = it->second;
    if (account != nullptr)
    {
        account->DeleteCharacterFromID(charID);
    }

    m_CharacterIDMap.erase(it);
}

// Retail: 0x06d52d90
bool PlayerDB::DeleteCharacterFromName(CaseInsensitiveWString& charName)
{
    if (charName.empty()) return true;

    std::string charID = ComputeHashedCharacterID(charName);

    char fileName[MAX_PATH];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");

    CaseInsensitiveString charKey(fileName);
    DeleteCharacterFromID(charKey);

    return true;
}

// Reads "name" of the [Player] section; "/*" and "*/" lines nest. outName is empty when the file
// cannot be read (FLSG) or has no name.
// Retail: 0x06d52fe0
void PlayerDB::ReadCharacterName(const char* filePath, CaseInsensitiveWString& outName)
{
    SaveFileBuffer buffer;
    INIReader reader;

    bool loaded = false;
    buffer.File = fopen(filePath, "rt");
    if (buffer.File != nullptr)
    {
        char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
        fread(magic, 1, sizeof(magic), buffer.File);
        if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
        {
            fclose(buffer.File);
            buffer.File = fopen(filePath, "rb");
            if (buffer.File != nullptr)
            {
                buffer.ReadTail(SAVE_MAGIC_SIZE);
                buffer.Encode();
                loaded = true;
            }
        }
        else if (memcmp(magic, "FLSG", sizeof(magic)) != 0)
        {
            buffer.ReadTail(0);
            loaded = true;
        }
    }

    if (loaded)
    {
        reader.OpenMemory(buffer.Contents.c_str(),
                           (unsigned int)buffer.Contents.size());
        while (reader.ReadHeader())
        {
            int commentDepth = 0;
            if (!reader.IsHeader("Player"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("/*"))
                    ++commentDepth;
                else if (reader.IsValue("*/"))
                    --commentDepth;
                if (commentDepth > 0 || !reader.IsValue("name"))
                    continue;
                wchar_t wideBuf[0x400];
                HexToWide(reader.GetValueString(), wideBuf);
                outName.assign(wideBuf, wcslen(wideBuf));
                return;
            }
        }
    }

    outName.clear();
}

// Retail: 0x06d532f0
LoginStatus PlayerDB::Login(const LoginInfo& info, unsigned int sessionID)
{
    const wchar_t* loginName = info.AccountName;
    if (m_PlayerSlots.empty()) return LOGIN_NO_ACCOUNT;

    PlayerData* current = TraverseActive(nullptr);
    while (current != nullptr)
    {
        if (_wcsicmp(current->AccountName, loginName) == 0)
        {
            return LOGIN_ALREADY_LOGGED_IN;
        }
        current = TraverseActive(current);
    }

    return LoadUserData(info, sessionID);
}

// null starts. Only used slots.
// Retail: 0x06d53360
PlayerData* PlayerDB::TraverseActive(PlayerData* current)
{
    PlayerData* const end = m_PlayerSlots.data() + m_PlayerSlots.size();
    PlayerData* start = (current == nullptr) ? m_PlayerSlots.data() : current + 1;
    for (PlayerData* slot = start; slot < end; ++slot)
    {
        if (slot->ClientID != 0) return slot;
    }
    return nullptr;
}

// Creates the account when it does not exist and the client asks for it. In multiplayer the
// account name must be equal to the one in the "name" file. sessionID is not tested.
// Retail: 0x06d533a0
LoginStatus PlayerDB::LoadUserData(const LoginInfo& info, unsigned int sessionID)
{
    char dirName[MAX_PATH];
    char accountDir[MAX_PATH];
    if (IsMPServer())
    {
        Server_AccountDirName(dirName, info.AccountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }
    else
    {
        wcstombs(dirName, info.AccountName, MAX_PATH);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (_access(accountDir, ACCESS_READ_WRITE) != 0)
    {
        if (!info.CreateFlag)
            return LOGIN_NO_ACCOUNT;
        if (!CreateAccount(info))
            return LOGIN_NO_ACCOUNT;
    }

    if (!SinglePlayer())
    {
        char namePath[MAX_PATH];
        _makepath(namePath, nullptr, accountDir, "name", nullptr);
        FILE* nameFile = fopen(namePath, "rb");
        if (nameFile == nullptr)
            return LOGIN_NO_ACCOUNT;
        unsigned short encoded[ACCOUNT_NAME_FILE_CHARS];
        size_t const charsRead = fread(encoded, sizeof(encoded[0]), ACCOUNT_NAME_FILE_CHARS, nameFile);
        fclose(nameFile);
        unsigned short const xorKey = AccountNameFileXorKey();
        unsigned short decoded[ACCOUNT_NAME_FILE_CHARS];
        for (size_t i = 0; i < charsRead; ++i)
            decoded[i] = (unsigned short)(encoded[i] ^ xorKey);
        if (charsRead != wcslen(info.AccountName))
            return LOGIN_NO_ACCOUNT;
        if (memcmp(info.AccountName, decoded, charsRead * sizeof(decoded[0])) != 0)
            return LOGIN_NO_ACCOUNT;

        // The folder was added while the server runs.
        CaseInsensitiveWString accountName(info.AccountName, charsRead);
        if (FindAccountFromName(accountName) == nullptr)
            RegisterAccountFolder(accountDir, nullptr);
    }

    return m_PlayerSlots[sessionID - 1].LoginAccount(accountDir, info,
                                                      sessionID);
}

// Restart.fl consists of NewPlayer.fl from the folder of the exe (plain or FLS1) and the
// initial_world file.

// Retail: 0x06d536d0
bool PlayerDB::CreateRestartFile(const char* accountDir)
{
    bool result = false;
    char restartPath[MAX_PATH];
    _makepath(restartPath, nullptr, accountDir, g_RestartFileName, "fl");

    CSaveGameWriter save;
    if (!save.Open(restartPath))
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to open '%s' for writing.\n",
              __FILE__, __LINE__, restartPath);
        return result;
    }

    char templatePath[MAX_PATH];
    GetModuleFileNameA(nullptr, templatePath, MAX_PATH);
    char drive[DRIVE_BUFFER_SIZE];
    char dir[_MAX_DIR];
    _splitpath(templatePath, drive, dir, nullptr, nullptr);
    _makepath(templatePath, drive, dir, "NewPlayer.fl", nullptr);

    SaveFileBuffer templateObject;
    templateObject.File = fopen(templatePath, "rt");
    if (templateObject.File != nullptr)
    {
        // 0 for a file shorter than four bytes.
        unsigned int magic = 0;
        fread(&magic, 1, sizeof(magic), templateObject.File);
        if (magic == FLS1_MAGIC_WORD)
        {
            templateObject.CloseFile();
            templateObject.File = fopen(templatePath, "rb");
            if (templateObject.File != nullptr)
            {
                templateObject.ReadTail(SAVE_MAGIC_SIZE);
                templateObject.Encode();
            }
        }
        else if (magic == FLSG_MAGIC_WORD)
        {
            goto TemplateFailed;
        }
        else
        {
            templateObject.ReadTail(0);
        }
    }
    if (templateObject.File == nullptr)
        goto TemplateFailed;

    {
        fputs(templateObject.Contents.c_str(), save.File);
        if (templateObject.File != nullptr)
        {
            fclose(templateObject.File);
            templateObject.File = nullptr;
        }

        char dataPath[MAX_PATH];
        DALib::g_DataFileSystem->GetFileSysPath(dataPath, MAX_PATH);
        char worldPath[MAX_PATH];
        _makepath(worldPath, nullptr, dataPath, g_InitialWorldPath, nullptr);

        FILE* world = fopen(worldPath, "rt");
        if (world != nullptr)
        {
            char block[0x200];
            size_t got;
            do
            {
                got = fread(block, 1, sizeof(block), world);
                if (got != 0)
                    fwrite(block, 1, got, save.File);
            } while (got >= sizeof(block));
            fclose(world);
            result = save.Close();
            if (!result)
                remove(restartPath);
            return result;
        }

        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to open '%s' for reading.\n",
              __FILE__, __LINE__, worldPath);
        save.Close();
        remove(restartPath);
        return result;
    }

TemplateFailed:
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Failed to open '%s' for reading.\n",
          __FILE__, __LINE__, templatePath);
    save.Close();
    remove(restartPath);
    return result;
}

// In multiplayer only when new players are allowed.
// Retail: 0x06d53d50
bool PlayerDB::CreateAccount(const LoginInfo& info)
{
    char dirName[MAX_PATH];
    char accountDir[MAX_PATH];
    if (IsMPServer())
    {
        Server_AccountDirName(dirName, info.AccountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }
    else
    {
        wcstombs(dirName, info.AccountName, MAX_PATH);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (SinglePlayer())
    {
        if (_access(accountDir, ACCESS_READ_WRITE) != 0)
            BuildDirectory(accountDir);
        return CreateRestartFile(accountDir);
    }

    if (!m_AllowNewPlayers)
        return false;
    CaseInsensitiveWString name(info.AccountName, wcslen(info.AccountName));
    return CreateAccount(name);
}

// false when the file exists already or the save fails. An account with g_MaxCharacters returns
// true without a new character.
// Retail: 0x06d53fd0
bool PlayerDB::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID)
{
    std::string hashedID = ComputeHashedCharacterID(std::wstring(info.Name));
    char fileName[MAX_PATH];
    _makepath(fileName, nullptr, nullptr, hashedID.c_str(), "fl");

    CaseInsensitiveString charKey(fileName);
    std::map<CaseInsensitiveString, CAccount*>::iterator existingIt =
        m_CharacterIDMap.find(charKey);

    if (existingIt != m_CharacterIDMap.end())
    {
        return false;
    }

    // sessionID is not tested.
    PlayerData* player = &m_PlayerSlots[sessionID - 1];
    CAccount* account = player->Account;
    // A login without an account leaves a used slot.
    if (account == nullptr)
    {
        return false;
    }

    if (account->Characters.size() >= (size_t)Accounts::g_MaxCharacters)
    {
        return true;
    }

    if (!player->CreateNewCharacter(info))
    {
        return false;
    }

    AddCharacter(account, info.Name);
    return true;
}

// Decomp-only.
void PlayerDB::AddCharacter(CAccount* account, const wchar_t* name)
{
    account->Characters.push_back(CaseInsensitiveWString(name));

    std::string const fileName = ComputeHashedCharacterID(std::wstring(name)) + ".fl";
    m_CharacterIDMap[CaseInsensitiveString(fileName.c_str())] = account;
}

// The player leaves the system and the base, and his trade ends.
// Retail: 0x06d54340
void PlayerDB::Cleanup(unsigned int sessionID)
{
    if (sessionID == 0 || sessionID > m_PlayerSlots.size()) return;

    PlayerData& slot = m_PlayerSlots[sessionID - 1];

    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // Never true: SystemID is 0 after leaving the system.
    unsigned int systemField = slot.SystemID;
    if (IsSetID(systemField))
    {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (slot.TradeOffer != nullptr)
    {
        GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);
    }
}

// Saves in multiplayer, then tells the controllers, the group and the other players, and frees
// the slot.
// Retail: 0x06d543c0
void PlayerDB::Logout(unsigned int sessionID)
{
    if (sessionID == 0 || sessionID > m_PlayerSlots.size()) return;
    PlayerData& slot = m_PlayerSlots[sessionID - 1];

    // before the slot loses its data
    if (!SinglePlayer())
    {
        slot.AutoSave();
    }

    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // Never true, as in Cleanup.
    unsigned int systemField = slot.SystemID;
    if (IsSetID(systemField))
    {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (slot.TradeOffer != nullptr)
    {
        GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);
    }

    unsigned int logoutPayload = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &logoutPayload);

    ++g_ServerStats.LogoutCount;

    if (slot.Group != nullptr)
    {
        slot.Group->HandleClientLogout(sessionID);
    }

    // In multiplayer only a player with a character is in the player lists of the others.
    if (!IsMPServer() || slot.SelectedCharacter.IsValid())
    {
        for (unsigned int other = 1; other <= m_PlayerSlots.size(); ++other)
        {
            if (other == sessionID) continue;
            if (m_PlayerSlots[other - 1].ClientID == 0) continue;
            g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
        }
    }

    CaseInsensitiveWString logoutName(slot.AccountName);
    CAccount* account = FindAccountFromName(logoutName);
    if (account != nullptr && !SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Logout on account %S (\"%s\")\n",
              Server_LogName(slot.AccountName).c_str(), account->DirectoryPath.c_str());
    }

    // The slot is free now.
    slot.Teardown();
}

// Retail: 0x06d54600
void PlayerDB::LogoutAll()
{
    PlayerData* current = nullptr;
    while (true)
    {
        current = TraverseActive(current);
        if (current == nullptr) break;

        Logout(current->ClientID);
    }
}

// null for an unused slot and for a multiplayer session without a character. The text belongs to
// the reputation of the player.
// Retail: 0x06d54640
const wchar_t* PlayerDB::GetActiveCharacterName(unsigned int sessionID) const
{
    if (sessionID == 0 || sessionID > m_PlayerSlots.size()) return nullptr;
    const PlayerData& slot = m_PlayerSlots[sessionID - 1];
    if (slot.ClientID == 0) return nullptr;
    if (IsMPServer() && !slot.SelectedCharacter.IsValid()) return nullptr;
    return slot.GetCharacterName();
}

// Retail: 0x06d546b0
unsigned int PlayerDB::CountPlayersInSystem(int systemID)
{
    unsigned int count = 0;
    for (PlayerData const& slot : m_PlayerSlots)
    {
        if (slot.ClientID != 0 && (int)slot.SystemID == systemID)
        {
            count++;
        }
    }
    return count;
}

// Also sends it to the players.
// Retail: 0x06d546e0
void PlayerDB::SetMOTD(std::wstring& message)
{
    m_Motd = message;

    for (unsigned int index = 1; index <= m_PlayerSlots.size(); ++index)
    {
        if (m_PlayerSlots[index - 1].ClientID != 0)
        {
            g_ClientInterface->SendServerMiscObjUpdateMotd(index, message);
        }
    }
}

// Retail: 0x06d54840
unsigned int PlayerDB::GetGroupID(unsigned int playerID)
{
    if (!IsValid(playerID)) return 0;
    CPlayerGroup* groupPtr = m_PlayerSlots[playerID - 1].Group;
    if (groupPtr != nullptr)
    {
        return groupPtr->GetID();
    }
    return 0;
}

// To all players.
// Retail: 0x06d54890
void PlayerDB::SendGroupID(unsigned int playerID, unsigned int groupID)
{
    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    for (unsigned int i = 1; i <= maxPlayers; i++)
    {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(i, playerID, groupID);
    }
}

// To all players.
// Retail: 0x06d54900
void PlayerDB::SendSystemID(unsigned int playerID, unsigned int systemID)
{
    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    for (unsigned int i = 1; i <= maxPlayers; i++)
    {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdateSystem(i, playerID, systemID);
    }
}

// Usable after Init.
SERVER_API PlayerDB g_Players;
