// The player database: PlayerDB (accounts, login and logout, character creation and deletion,
// lookups, the message of the day, local user paths), the account CRC and paths, and the two
// PlayerData members that share its statics: the cheat report and the destructor.
//
// The other PlayerData members are in PlayerData.cpp; saving and loading characters is in
// CharacterFile.cpp.
//
// Retail: Server.dll, Server\PlayerDB.cpp (class PlayerDB and two PlayerData members).

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/AccountLimits.h"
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
#include <cstdlib>
#include <climits>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <list>
#include <map>
#include <new>          // placement new: Observer is constructed into a raw
                        // player-list node, as std::list's _Construct does
#include <io.h>
#include <direct.h>
#include <wchar.h>
#include "Server/IServerImpl.h"
#include "Server/SpaceObjInfo.h"
#include "Server/Controller.h"
#include "Common/RenderDisplayList.h"
#include <cstddef>

// ===========================================================================
// The account-path helpers the save-file writer uses: Server_GetAccountsRoot and
// Server_AccountDirName. The writer is in CharacterFile.cpp.
// ===========================================================================

// Variables local to this file.
namespace
{
    constexpr int CHEAT_MESSAGE_CHARS = 80;
    constexpr int DRIVE_BUFFER_SIZE = 4;
    constexpr int MAX_ACCOUNT_ATTEMPTS = 4;
    constexpr int ACCOUNT_HASH_BYTES = 36;
    constexpr int RANDOM_HALF_BITS = sizeof(unsigned short) * CHAR_BIT;

    // NewPlayer.fl magic as one little-endian word.
    constexpr unsigned int FLS1_MAGIC_WORD = 0x31534c46;
    constexpr unsigned int FLSG_MAGIC_WORD = 0x47534c46;

    // Server_GetAccountsRoot's result buffer: one static buffer, so a caller can pass the
    // result as _makepath's `dir` and reuse its own locals.
    char s_AccountsRoot[MAX_PATH];

    // s_CheatMessage / LoadCheatMessage -- the last thing PlayerDB::Init does. MP only:
    // <exe dir>\CheatMessage.txt is read as raw UTF-16 (at most 0x50 wchar) over the default
    // L"Possible cheating detected: ". The consumer is PlayerData::ReportCheat below.
    wchar_t s_CheatMessage[CHEAT_MESSAGE_CHARS] = L"Possible cheating detected: ";
} // namespace

// See SaveGame.h.
char g_ServerLastSavePath[MAX_PATH];

// Returns the accounts root in s_AccountsRoot. Declared in SaveGame.h (also used by
// CharacterFile.cpp).
// Retail: 0x06d460f0
char const* Server_GetAccountsRoot()
{
    char userDataPath[MAX_PATH];
    GetUserDataPath(userDataPath);
    _makepath(s_AccountsRoot, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);
    return s_AccountsRoot;
}

// Server_AccountDirName builds the MP account-directory name "%02x-%08x" (wcslen(name),
// crc).
//
// The CRC is the Rocksoft-model engine Common.dll's FLIDMaker uses, but a separate
// instance in Server.dll: register width 32, crc width 31, poly 0x8005,
// XorIn = XorOut = 0, reflect-in and table path both on. The finalize differs from
// CreateID and must not be copied from it: no `>> (32 - width)` fold-back and no
// 0x80000000 top bit, so the account hash is byteswap32(crc & 0x7fffffff). The input is
// the lowercased wide name, 2 * wcslen bytes.

// Helpers local to this file.
namespace
{

    const unsigned int ACCOUNT_CRC_WIDTH = 31;

    unsigned int s_AccountCRCTable[UCHAR_MAX + 1];

    // The bit-overlay reflect FLIDMaker uses; Server.dll has its own copy.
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
            // Reflect-in reflects the table index byte first.
            unsigned int work = AccountCRCReflect(index, CHAR_BIT) & UCHAR_MAX;
            work <<= (ACCOUNT_CRC_WIDTH - CHAR_BIT);
            for (int bit = 0; bit < CHAR_BIT; ++bit)
            {
                if ((work & topBit) != 0)
                    work = (work << 1) ^ ACCOUNT_CRC_POLY;
                else
                    work <<= 1;
            }
            // Reflect-out folds the entry back.
            work = AccountCRCReflect(work, ACCOUNT_CRC_WIDTH);
            s_AccountCRCTable[index] = work & mask;
        }
        s_AccountCRCTableReady = true;
    }

    const unsigned int ACCOUNT_CRC_REGISTER_WIDTH = 32;

} // namespace

// Server_AccountCRC -- reset to XorIn, the table-driven reflect-in block update, then the
// finalize. Declared in SaveGame.h.
unsigned int Server_AccountCRC(unsigned char const* bytes, unsigned int byteCount)
{
    AccountCRCBuildTable();

    unsigned int crc = 0; // XorIn
    for (unsigned int i = 0; i < byteCount; ++i)
        crc = s_AccountCRCTable[(crc & UCHAR_MAX) ^ bytes[i]] ^ (crc >> CHAR_BIT);

    // Finalize, reflect path: mask with XorOut (0), then the byte-gather loop.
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

// Formats the character count and the CRC of the lower-case wide name.
// Retail: 0x06d46370
void Server_AccountDirName(char* out, wchar_t const* accountName)
{
    unsigned int const length = (unsigned int)wcslen(accountName);

    std::wstring lowered;
    lowered.reserve(length);
    for (unsigned int i = 0; i < length; ++i)
        lowered.push_back((wchar_t)towlower(accountName[i]));

    unsigned int const folded = Server_AccountCRC(
        reinterpret_cast<unsigned char const*>(lowered.c_str()), length * 2);

    sprintf(out, "%02x-%08x", length, folded);
}

// ===========================================================================
// PlayerDB class implementation
// ===========================================================================

// The one PlayerDB, g_Players, is defined near the bottom of this file and declared in
// Pub.h.

// Helpers local to this file.
namespace
{
    // Keeps the default chat prefix when the multiplayer message file is missing or empty.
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


    // Five entries, indexed by CheatReason.
    const char* const CHEAT_REASON[] = {
        "None",
        "Ship Related",
        "Ship or Equipment not sold on base",
        "Equipment exceeds ship specs",
        "Ship capacity exceeded"
    };

    // The 0x200-byte scratch the writer fills and SubmitChat sends.
    unsigned char s_CheatChatBuffer[0x200];

    // The narrow-copy loop: `append(1, (char)wideChar)` per character of the name as
    // Server_LogName passes it, so the copy holds no control character.
    std::string NarrowCopy(const wchar_t* text)
    {
        std::wstring const safe = Server_LogName(text);
        std::string out;
        for (wchar_t const ch : safe)
            out.append(1, (char)ch);
        return out;
    }

    constexpr unsigned int ASCII_DELETE = 0x7f;
    constexpr unsigned int LAST_C1_CONTROL = 0x9f;
    constexpr wchar_t LINE_SEPARATOR = L'\x2028';
    constexpr wchar_t PARAGRAPH_SEPARATOR = L'\x2029';

    const wchar_t CHEAT_BAD_NAME[] = L">>>BAD   NAME<<<";

} // namespace

// Keeps names on one log line even when each wide character is narrowed to its low byte.
std::wstring Server_LogName(wchar_t const* name)
{
    std::wstring out;
    for (; name != nullptr && *name != L'\0'; ++name)
    {
        wchar_t const ch = *name;
        unsigned int const narrowed = (unsigned int)ch & UCHAR_MAX;
        bool const control = narrowed < ' ' ||
                             (narrowed >= ASCII_DELETE && narrowed <= LAST_C1_CONTROL) ||
                             ch == LINE_SEPARATOR || ch == PARAGRAPH_SEPARATOR;
        out.append(1, control ? L'?' : ch);
    }
    return out;
}

// PlayerData::ReportCheat -- four steps:
//  (1) FDUMP "LOG: Possible cheating detected (%s) by %s (%s)!" with the reason, the
//      character name (from the vibe, fallback L">>>BAD   NAME<<<", three spaces) and the
//      slot's AccountName, both as NARROW copies built with a truncating (char) cast, with
//      control characters written as '?' (Server_LogName).
//  (2) CStyleNode(TEXT_STYLE_CHAT_UNIVERSE) + CTextNode(s_CheatMessage) + CTextNode(characterName).
//  (3) On a successful encode, IServerImpl::SubmitChat(ChatID(CHAT_ID_CONSOLE), size, buffer,
//      CHAT_ID_UNIVERSE, NO_CHAT_SYSTEM_ID); the `unsigned long` is the BYTE COUNT.
//  (4) A line appended to <UserDataPath>\Accts[\MultiPlayer]\cheaters.log.
// Retail: 0x06d4f570
void PlayerData::ReportCheat(CheatReason reason)
{
    // (1) resolve the character name off the reputation vibe.
    const wchar_t* characterNameWide = CHEAT_BAD_NAME;
    {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* resolved = CHEAT_BAD_NAME;
        int result = ::Reputation::Vibe::GetName(RepVibe, nameA, nameB, resolved);
        // Only -2 re-forces the fallback; any other failure code leaves whatever GetName
        // wrote into the out-parameter in place.
        characterNameWide = (result == -2) ? CHEAT_BAD_NAME : resolved;
    }

    const std::string characterName = NarrowCopy(characterNameWide);
    const std::string accountName = NarrowCopy(this->AccountName);

    // The reason table is indexed with no range clamp.
    const char* reasonText = CHEAT_REASON[reason];

    g_Fdump(FDUMP_ERROR, "LOG: Possible cheating detected (%s) by %s (%s)!",
          reasonText,
          characterName.empty() ? "" : characterName.c_str(),
          accountName.empty() ? "" : accountName.c_str());

    // (2) build the rich-text message.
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
        // The name from (1) is NOT reused: GetName is called again.
        wchar_t const* nodeName = CHEAT_BAD_NAME;
        {
            FmtStr nameC;
            FmtStr nameD;
            int const result = ::Reputation::Vibe::GetName(RepVibe, nameC, nameD, nodeName);
            if (result == -2)
                nodeName = CHEAT_BAD_NAME;
        }
        CTextNode name(nodeName, TEXT_TO_TERMINATOR);
        Server_RdlAppend(rdl, name);
    }

    // (3) serialize and submit.
    {
        CBinaryRDLWriter writer;
        unsigned int size = 0;
        if (writer.WriteBuffer(rdl, reinterpret_cast<char*>(s_CheatChatBuffer),
                                sizeof(s_CheatChatBuffer), size))
        {
            // g_Server's IChatServer subobject, a static object.
            IChatServer* chat = static_cast<IChatServer*>(GetChatServerInterface());
            chat->SubmitChat(ChatID(CHAT_ID_CONSOLE), size, s_CheatChatBuffer,
                             ChatID(CHAT_ID_UNIVERSE), NO_CHAT_SYSTEM_ID);
        }
    }

    // (4) append to cheaters.log.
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
            characterName.empty() ? "" : characterName.c_str(),
            accountName.empty() ? "" : accountName.c_str());
    fclose(log);
}

// Helpers local to this file.
namespace
{
    // CaseInsensitiveWString and std::wstring differ only in their traits type, so the few helpers that
    // take a std::wstring get a copy.
    std::wstring CiToWide(const CaseInsensitiveWString& str)
    {
        return std::wstring(str.c_str(), str.size());
    }
} // namespace

// Retail: 0x06d50b10
PlayerDB::PlayerDB()
{
    m_PlayerArray = nullptr;
    m_MaxPlayers = 0;
    m_ServerID = 0;
    m_AllowNewPlayers = false;
    m_PlayerArrayEnd = nullptr;
}

// The account name map owns the accounts. The character ID map only borrows them.
// Retail: 0x06d50c30
PlayerDB::~PlayerDB()
{
    Free();

    // The name map owns its CAccount objects.
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.begin();
    for (; it != m_AccountNameMap.end(); ++it)
    {
        delete it->second;
        it->second = nullptr;
    }
    m_AccountNameMap.clear();
    // The character-id map only borrows the same pointers.
    m_CharacterIDMap.clear();
}

// Releases the player slots and leaves both account indexes intact.
// Retail: 0x06d50e40
void PlayerDB::Free()
{
    if (m_PlayerArray)
    {
        // delete[]: ~PlayerData from the last slot to the first, then the array is freed.
        delete[] m_PlayerArray;
        m_PlayerArray = nullptr;
    }
    m_PlayerArrayEnd = nullptr;
    m_MaxPlayers = 0;
}

// The lookup helpers the rest of Server.dll calls. PlayerDB_GetPlayer is null for an
// out-of-range session AND for a slot that is not logged in (PlayerDB::IsValid:
// ClientID != 0).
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

// PlayerDB::PlayerDB(const PlayerDB&) -- exported but never called inside Server.dll. A
// SHALLOW copy of the slot array; the CPlayerAccount's hash pointers are shared (its own
// copy ctor does that); MOTD and both containers deep-copied.
// Retail: 0x06ce1ae0
PlayerDB::PlayerDB(const PlayerDB& other)
    : m_ServerAccount(other.m_ServerAccount)
{
    m_PlayerArray = other.m_PlayerArray;
    m_MaxPlayers = other.m_MaxPlayers;
    m_ServerID = other.m_ServerID;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_PlayerArrayEnd = other.m_PlayerArrayEnd;
    m_Motd = other.m_Motd;
    m_CharacterIDMap = other.m_CharacterIDMap;
    m_AccountNameMap = other.m_AccountNameMap;
}

// PlayerDB::operator= -- exported but never called internally. It does NOT free the
// existing slot array; it overwrites the pointers, then assigns the rest under a
// self-assignment check.
// Retail: 0x06ce1c50
PlayerDB& PlayerDB::operator=(const PlayerDB& other)
{
    m_PlayerArray = other.m_PlayerArray;
    m_MaxPlayers = other.m_MaxPlayers;
    m_ServerID = other.m_ServerID;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_PlayerArrayEnd = other.m_PlayerArrayEnd;
    if (this != &other)
    {
        // Copies the two hash pointers, never the vtable pointer.
        m_ServerAccount = other.m_ServerAccount;
        m_Motd = other.m_Motd;
        m_CharacterIDMap = other.m_CharacterIDMap;
        m_AccountNameMap = other.m_AccountNameMap;
    }
    return *this;
}

// The UNDOCK: BaseDB::ExitLocation / UnloadBase, then CurrentBase and
// CurrentLocation zeroed on both paths.
// Retail: 0x06d18880
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID)
{
    if ((slot.CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        if ((slot.CurrentLocation & FLIDMaker::ID_VALUE_MASK) != 0)
        {
            GetBaseDB()->ExitLocation(sessionID, slot.CurrentLocation);
        }
        GetBaseDB()->UnloadBase(sessionID, slot.CurrentBase);
    }
    slot.CurrentBase = 0;
    slot.CurrentLocation = 0;
    // EnteredBaseID is NOT touched here.
}

unsigned int PlayerDB::GetMaxPlayerCount()
{
    return m_MaxPlayers;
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

// Session IDs start at one. Only occupied slots are valid.
// Retail: 0x06ce1a00
bool PlayerDB::IsValid(const unsigned int& id)
{
    if (id == 0 || id - 1 >= m_MaxPlayers) return false;
    // The client-id field doubles as the slot-occupied flag.
    return m_PlayerArray[id - 1].ClientID != 0;
}

// Retail: 0x06ce1a40
bool PlayerDB::IsValidShipOwner(const unsigned int& playerID, const unsigned int& shipFlid)
{
    if (!IsValid(playerID)) return false;
    return m_PlayerArray[playerID - 1].ShipObjectID == shipFlid;
}

PlayerData& PlayerDB::operator[](const unsigned int& id)
{
    return m_PlayerArray[id - 1];
}

unsigned int PlayerDB::ToIndex(unsigned int sessionID)
{
    return (sessionID > 0) ? sessionID - 1 : 0;
}

std::wstring& PlayerDB::GetMOTD()
{
    return m_Motd;
}

// PlayerData::~PlayerData -- the slot teardown, then the member destruction.
// Retail: 0x06d50e90
PlayerData::~PlayerData()
{
    Teardown();
}

// Helpers local to this file.
namespace
{
    // The accounts root, kept in a global char buffer.
    char s_AccountRootDir[MAX_PATH] = { 0 };

    // Server-account bootstrap, part of PlayerDB::Init. Builds
    // <UserData>\Accts[\MultiPlayer], then for an MP server opens <root>\accounts.cfg,
    // creating it when missing: two random dwords, then the 0x24-byte account-name and
    // account-signature hashes of a fresh "SERVER" account. On read-back the server id is
    // re-derived by sscanf("%x") from the *signature* string (the dword written is
    // discarded); a failing verify unlinks the file and retries.
    void InitServerAccount(CPlayerAccount& serverAccount, unsigned int& outServerID)
    {
        char userDataPath[MAX_PATH];
        GetUserDataPath(userDataPath);
        const char* subDir = IsMPServer() ? "Accts\\MultiPlayer" : "Accts";
        _makepath_s(s_AccountRootDir, sizeof(s_AccountRootDir), nullptr, userDataPath, subDir, nullptr);

        if (!IsMPServer())
        {
            return;
        }

        BuildDirectory(s_AccountRootDir);

        char cfgPath[MAX_PATH];
        _makepath_s(cfgPath, sizeof(cfgPath), nullptr, s_AccountRootDir, "accounts", "cfg");

        // The retry count is bounded. The original loops forever here.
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

            unsigned int saltIn = 0;
            unsigned int idIn = 0;
            char nameHash[ACCOUNT_HASH_BYTES + 1];
            char sigHash[ACCOUNT_HASH_BYTES + 1];
            memset(nameHash, 0, sizeof(nameHash));
            memset(sigHash, 0, sizeof(sigHash));
            fread(&saltIn, sizeof(saltIn), 1, file);
            fread(&idIn, sizeof(idIn), 1, file);
            fread(nameHash, ACCOUNT_HASH_BYTES, 1, file);
            fread(sigHash, ACCOUNT_HASH_BYTES, 1, file);
            fclose(file);

            // The server id is the leading hex run of the signature hash, not the dword
            // stored above.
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

// In multiplayer, index account folders by account name and saves by lowercase filename.
// Each account also keeps the character names read from its saves.
// Retail: 0x06d510c0
void PlayerDB::Init(unsigned int maxPlayers, bool allowNewPlayers)
{
    Free();
    m_AllowNewPlayers = allowNewPlayers;
    m_MaxPlayers = maxPlayers;
    if (maxPlayers > 0)
    {
        // PlayerData::PlayerData runs over every slot; no per-slot wipe follows.
        m_PlayerArray = new PlayerData[maxPlayers];
    }
    m_PlayerArrayEnd = m_PlayerArray ? (m_PlayerArray + maxPlayers) : nullptr;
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
                // The '.' test is on the FIRST CHARACTER only.
                if (dirFind.name[0] == '.') continue;
                if ((dirFind.attrib & _A_SUBDIR) == 0) continue;
                accountDirs.push_back(std::string(dirFind.name));
            } while (_findnext(dirHandle, &dirFind) == 0);
            _findclose(dirHandle);
        }

        std::list<std::string>::const_iterator dirIt = accountDirs.begin();
        for (; dirIt != accountDirs.end(); ++dirIt)
        {
            char accountDir[MAX_PATH];
            _makepath_s(accountDir, sizeof(accountDir), nullptr, s_AccountRootDir,
                        dirIt->c_str(), nullptr);

            CAccount* account = new CAccount();
            account->InitFromFolder(accountDir);

            // PlayerDB owns these CAccount objects. operator[] is used without testing the
            // insert, so a second directory with the same account name
            // REPLACES the first entry (the first CAccount is orphaned) and its *.fl files
            // are still registered below.
            m_AccountNameMap[account->Name] = account;

            // Every "<dir>\*.fl" save file.
            char fileSearch[MAX_PATH];
            _makepath_s(fileSearch, sizeof(fileSearch), nullptr, accountDir, "*", "fl");

            struct _finddata_t fileFind;
            intptr_t fileHandle = _findfirst(fileSearch, &fileFind);
            if (fileHandle == INVALID_FIND_HANDLE)
            {
                continue;
            }
            do
            {
                char lowerName[MAX_PATH];
                strcpy_s(lowerName, sizeof(lowerName), fileFind.name);
                _strlwr(lowerName);

                m_CharacterIDMap[CaseInsensitiveString(lowerName)] = account;

                char savePath[MAX_PATH];
                _makepath_s(savePath, sizeof(savePath), nullptr, accountDir,
                            fileFind.name, nullptr);
                CaseInsensitiveWString characterName;
                ReadCharacterName(savePath, characterName);
                if (!characterName.empty())
                {
                    // The NAME, not the file name (CAccount::DeleteCharacterFromID
                    // hashes each entry back into "<hash>.fl").
                    account->Characters.push_back(characterName);
                }
            } while (_findnext(fileHandle, &fileFind) == 0);
            _findclose(fileHandle);
        }
    }

    // The last call in PlayerDB::Init; outside the IsMPServer() gate because it does its
    // own SinglePlayer() check.
    LoadCheatMessage();
}

// Only multiplayer needs the accounts directory.
// Retail: 0x06d518f0
void PlayerDB::BuildLocalUserDir()
{
    if (!IsMPServer())
        return;
    BuildDirectory(Server_GetAccountsRoot());
}

// Append the filename to the accounts root. This always reports success.
// Retail: 0x06d51960
bool PlayerDB::MakeLocalUserPath(char* outPath, const char* fileName)
{
    char const* const accountsRoot = Server_GetAccountsRoot();
    sprintf(outPath, "%s\\%s", accountsRoot, fileName);
    return true;
}

// ===========================================================================
// Account management helpers (static, file-local)
// ===========================================================================

// Helpers local to this file.
namespace
{
    // <UserData>\Accts[\MultiPlayer]\<DirName>: in MP the "%02x-%08x" account-CRC hash of the
    // LOWER-CASED name, in SP wcstombs(name).
    void BuildAccountDir(char* outPath, const wchar_t* accountName)
    {
        char baseDir[MAX_PATH];
        GetUserDataPath(baseDir);
        char acctsDir[MAX_PATH];
        if (!SinglePlayer())
        {
            std::wstring lowered(accountName);
            for (unsigned int i = 0; i < lowered.size(); ++i)
            {
                lowered[i] = (wchar_t)towlower(lowered[i]);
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

// Returns true without filling the list.
// Retail: 0x06d519e0
bool PlayerDB::GetCharactersForAccount(CaseInsensitiveWString& accountName,
                                       std::list<CaseInsensitiveWString>& outCharacters)
{
    (void)accountName;
    (void)outCharacters;
    return true;
}

// Retail: 0x06d519f0
bool PlayerDB::SetAccountPassword(CaseInsensitiveWString& accountName,
                                  CaseInsensitiveWString& password)
{
    const wchar_t* namePtr = accountName.c_str();

    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir, namePtr);

    // Read AND write permission, not mere existence.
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

    // The XOR key is the low 16 bits of the account CRC of the password itself, so the
    // file is a verification token, not reversible storage.
    unsigned short xorKey = (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(passPtr),
        (unsigned int)(passLen * sizeof(wchar_t)));

    unsigned short encoded[1024];
    XorEncodeWString(encoded, passPtr, xorKey);
    fwrite(encoded, sizeof(encoded[0]), passLen, file);
    fclose(file);
    return true;
}

// ===========================================================================
// PlayerDB::BanAccount
// Looks up account in map; if found, creates or deletes "banned" marker file
// and sets the account's banned flag.
// ===========================================================================
// Retail: 0x06d51d20
bool PlayerDB::BanAccount(CaseInsensitiveWString& accountName, bool ban)
{
    // Look up account in our map
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr)
    {
        return false;
    }
    CAccount* account = it->second;

    // Build account directory and "banned" file path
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

// Disconnects the client before removing files, then removes the account from both indexes.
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

    // The account's live client is disconnected before the disk is touched.
    if (account != nullptr && account->ClientID != 0)
    {
        extern IClient* g_ClientInterface;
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

// Account/character hashes use Server_AccountCRC (PlayerDB.cpp, SaveGame.h):
// width 31, poly 0x8005, reflected, XorIn/XorOut 0 -- NOT the standard CRC-32, formatted
// "%02x-%08x" (length, hash).

// Constants local to this file.
namespace
{
    // The account "name" file is obfuscated with a CONSTANT key: the low 16 bits of the CRC of
    // this wide marker (PlayerDB::CreateAccount, LoadUserData, CAccount::InitFromFolder).
    // Unlike the password file, it is reversible.
    const wchar_t* const ACCOUNT_NAME_FILE_KEY_SOURCE = L"AKL!8167fGBA0712";
} // namespace

unsigned short AccountNameFileXorKey()
{
    return (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(ACCOUNT_NAME_FILE_KEY_SOURCE),
        (unsigned int)(wcslen(ACCOUNT_NAME_FILE_KEY_SOURCE) * sizeof(wchar_t)));
}

// Fail if the directory is already accessible or cannot be read and written after creation.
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

    // The constant marker-string key.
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

    // InitFromFolder fills the name from the "name" file just written.
    CAccount* newAccount = new CAccount();
    newAccount->InitFromFolder(accountDir);

    // Keyed by the ACCOUNT's own name.
    m_AccountNameMap[newAccount->Name] = newAccount;

    return true;
}

// GetAccountAdminRights -- the account's Admin flag.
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
    // <UserDataPath>\Accts or \Accts\MultiPlayer.
    void BuildAccountFolderPath(char* outPath, unsigned int outPathSize)
    {
        char userDataPath[MAX_PATH];
        GetUserDataPath(userDataPath);
        const char* subDir = SinglePlayer() ? "Accts" : "Accts\\MultiPlayer";
        _makepath_s(outPath, outPathSize, nullptr, userDataPath, subDir, nullptr);
    }

    // The account's directory: the hashed lower-case name in MP, the plain name in SP.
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

// SetAccountAdminRights -- creates or unlinks the account's "admin" marker file and sets
// CAccount::Admin.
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

    // Build the account file path
    char accountPath[MAX_PATH];
    BuildAccountFilePath(accountPath, sizeof(accountPath), CiToWide(name));

    // Build the "admin" file path
    char adminFilePath[MAX_PATH];
    _makepath_s(adminFilePath, sizeof(adminFilePath), nullptr, accountPath, "admin", nullptr);

    if (admin)
    {
        // Create the admin marker file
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

// Disconnect any current player before locking the account.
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
        extern IClient* g_ClientInterface;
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
    // The lower-cased wide name's raw bytes, account-CRC'd, as "%02x-%08x" (length, hash).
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
    // clientID is range-tested. The original indexes the slot with no bounds check.
    if (clientID == 0) return nullptr;
    if (clientID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    return m_PlayerArray[clientID - 1].Account;
}

// FindAccountFromCharacterName -- the hashed character id "XX-XXXXXXXX.fl" looked up in
// the character-id map.
// Retail: 0x06d52b60
CAccount* PlayerDB::FindAccountFromCharacterName(CaseInsensitiveWString& charName)
{
    std::string charID = ComputeHashedCharacterID(charName);
    char fileName[MAX_PATH];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);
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

// PlayerDB::DeleteCharacterFromID -- the account (when non-null) deletes the .fl file and
// its list entry, then the map entry is erased.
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

// The name hashed to its character id, then DeleteCharacterFromID.
// Retail: 0x06d52d90
bool PlayerDB::DeleteCharacterFromName(CaseInsensitiveWString& charName)
{
    if (charName.empty()) return true;

    std::string charID = ComputeHashedCharacterID(charName);

    char fileName[MAX_PATH];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);

    CaseInsensitiveString charKey(fileName);
    DeleteCharacterFromID(charKey);

    return true;
}

// PlayerDB::ReadCharacterName -- the save is read as FLS1 (decoded), plain, or rejected
// (FLSG). Only "Player" headers are walked; "/*" and "*/" values nest a comment counter,
// and "name" counts only while it is <= 0; the value is hex-decoded. The out-string is
// written only on the hit and the fail exits (L""); it is never cleared on entry.
// Retail: 0x06d52fe0
void PlayerDB::ReadCharacterName(const char* filePath, CaseInsensitiveWString& outName)
{
    CSaveFileBuffer buffer;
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
            if (!reader.IsHeader("Player") || !reader.ReadValue())
                continue;
            do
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
            } while (reader.ReadValue());
        }
    }

    outName.assign(L"", wcslen(L""));
}

// PlayerDB::Login -- LOGIN_ALREADY_LOGGED_IN when the account is already logged in
// (wcsicmp on the slots' AccountName), else LoadUserData.
// Retail: 0x06d532f0
LoginStatus PlayerDB::Login(const LoginInfo& info, unsigned int sessionID)
{
    const wchar_t* loginName = info.AccountName;
    if (!m_PlayerArray) return LOGIN_NO_ACCOUNT;

    PlayerData* current = TraverseActive(nullptr);
    while (current != nullptr)
    {
        if (_wcsicmp(current->AccountName, loginName) == 0)
        {
            return LOGIN_ALREADY_LOGGED_IN;
        }
        current = TraverseActive(current);
    }

    // Not already logged in — proceed with LoadUserData
    return LoadUserData(info, sessionID);
}

// Starts at the first slot for a null cursor, otherwise just after the previous slot.
// Retail: 0x06d53360
PlayerData* PlayerDB::TraverseActive(PlayerData* current) const
{
    if (!m_PlayerArray) return nullptr;
    // Walks to m_PlayerArrayEnd, the end pointer Init stores, not to a bound
    // recomputed from m_MaxPlayers.
    PlayerData* start = (current == nullptr) ? m_PlayerArray : current + 1;
    for (PlayerData* slot = start; slot < m_PlayerArrayEnd; ++slot)
    {
        if (slot->ClientID != 0) return slot;
    }
    return nullptr;
}

// PlayerDB::LoadUserData -- the account directory is the hashed name in MP
// (Server_AccountDirName), the plain name in SP. A missing directory is created when the
// login asks for it. Outside single player the "name" file is XOR-decoded with the constant
// key and must match the login name. The slot is indexed raw.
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
        // Only the low BYTE is tested.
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
    }

    return m_PlayerArray[sessionID - 1].LoginAccount(accountDir, info,
                                                      sessionID);
}

// PlayerDB::CreateRestartFile builds <accountDir>\Restart.fl through the ini writer
// (CSaveGameWriter) from <exe dir>\NewPlayer.fl (FLS1-encoded or plain; FLSG fails)
// followed by the initial_world file, copied in 0x200-byte blocks; then the FLS1 rewrite.
// A missing world file still rewrites, then removes Restart.fl and fails.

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

    CSaveFileBuffer templateObject;
    templateObject.File = fopen(templatePath, "rt");
    if (templateObject.File != nullptr)
    {
        // Zero, so that a file shorter than four bytes compares as neither magic.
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
        // The template text is written as text; a '%' in an edited template stays a '%'.
        fputs(templateObject.Contents.c_str(), save.File);
        if (templateObject.File != nullptr)
        {
            fclose(templateObject.File);
            templateObject.File = nullptr;
        }

        char dataPath[MAX_PATH];
        DALib::g_DataFileSystem->GetFileSysPath(dataPath, MAX_PATH);
        extern char g_InitialWorldPath[MAX_PATH];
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

// PlayerDB::CreateAccount(LoginInfo) -- SP: build the directory and Restart.fl. MP:
// refused unless new players are allowed (m_AllowNewPlayers), else CreateAccount(name).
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

    // FLServer's "Allow New Players" gates account creation.
    if (!m_AllowNewPlayers)
        return false;
    CaseInsensitiveWString name(info.AccountName, wcslen(info.AccountName));
    return CreateAccount(name);
}

// Reject a duplicate save filename. A full account reports success without creating a character.
// Register the character only after the save succeeds.
// Retail: 0x06d53fd0
bool PlayerDB::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID)
{
    std::string hashedID = ComputeHashedCharacterID(std::wstring(info.Name));
    char fileName[MAX_PATH];
    _makepath(fileName, nullptr, nullptr, hashedID.c_str(), "fl");

    char lowerFileName[MAX_PATH];
    strcpy_s(lowerFileName, sizeof(lowerFileName), fileName);
    _strlwr(lowerFileName);

    CaseInsensitiveString charKey(lowerFileName);
    std::map<CaseInsensitiveString, CAccount*>::iterator existingIt =
        m_CharacterIDMap.find(charKey);

    if (existingIt != m_CharacterIDMap.end())
    {
        return false;
    }

    // The slot is indexed directly. sessionID must already pass IsValid.
    PlayerData* player = &m_PlayerArray[sessionID - 1];
    CAccount* account = player->Account;
    // A slot whose login found no account (LoginAccount sets ClientID before the outcome is
    // known) has nowhere to put the character; the request fails.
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

    // The NAME, onto the account's list.
    account->Characters.push_back(std::move(CaseInsensitiveWString(info.Name)));

    m_CharacterIDMap[charKey] = account;

    return true;
}

// PlayerDB::Cleanup -- leave the system, leave the base, SYSTEM_EXIT, cancel any trade with
// TRADE_END_INTERRUPTED. Not a wrapper around Logout(), which starts with the same steps and
// then does much more.
// Retail: 0x06d54340
void PlayerDB::Cleanup(unsigned int sessionID)
{
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;

    PlayerData& slot = m_PlayerArray[sessionID - 1];

    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // Vestigial: leaving the system has already zeroed SystemID, so
    // this guard cannot pass in a normal teardown.
    unsigned int systemField = slot.SystemID;
    if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (slot.TradeOffer != nullptr)
    {
        GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);
    }
}

// Attempts a multiplayer save before notifying controllers and peers and freeing the slot.
// Retail: 0x06d543c0
void PlayerDB::Logout(unsigned int sessionID)
{
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;
    PlayerData& slot = m_PlayerArray[sessionID - 1];

    // (1) MP only: the save-game writer (PlayerData::AutoSave, CharacterFile.cpp) --
    //     flush this session's character to disk before tearing the slot down. Its own
    //     gates decide whether anything is written.
    if (!SinglePlayer())
    {
        slot.AutoSave();
    }

    // (2) The same two teardown steps Cleanup() runs, in the same order.
    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // (3) SYSTEM_EXIT, vestigial as in Cleanup.
    unsigned int systemField = slot.SystemID;
    if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    // (4)
    if (slot.TradeOffer != nullptr)
    {
        GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);
    }

    // (5) The logout event, a ONE-dword payload.
    unsigned int logoutPayload = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &logoutPayload);

    // (6)
    ++g_ServerStats.LogoutCount;

    // (7) Tell the player's group, if any.
    if (slot.Group != nullptr)
    {
        slot.Group->HandleClientLogout(sessionID);
    }

    // (8) Every OTHER occupied session drops this player from its player list
    //     (FLPACKET_SERVER_PLAYERLIST), when this session actually picked a character.
    if ((!IsMPServer() || slot.SelectedCharacter.IsValid())
        && m_MaxPlayers != 0)
    {
        for (unsigned int other = 1; other <= m_MaxPlayers; ++other)
        {
            if (other == sessionID) continue;
            if (m_PlayerArray[other - 1].ClientID == 0) continue;
            g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
        }
    }

    // (9) On an MP server, log the logout. The second field is the account DIRECTORY PATH
    //     (CAccount::DirectoryPath, filled at login by PlayerData::LoginAccount).
    CaseInsensitiveWString logoutName(slot.AccountName);
    CAccount* account = FindAccountFromName(logoutName);
    if (account != nullptr && !SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Logout on account %S (\"%s\")\n",
              Server_LogName(slot.AccountName).c_str(), account->DirectoryPath.c_str());
    }

    // (10) The slot teardown; clearing ClientID is what frees the slot for reuse.
    slot.Teardown();
}

// Retail: 0x06d54600
void PlayerDB::LogoutAll()
{
    if (!m_PlayerArray) return;

    PlayerData* current = nullptr;
    while (true)
    {
        current = TraverseActive(current);
        if (current == nullptr) break;

        // The session id is the slot's ClientID.
        unsigned int sessionID = current->ClientID;
        if (sessionID != 0)
        {
            Logout(sessionID);
        }
    }
}

// On an MP server a session that has not selected a character has no active name. The
// name is PlayerData::GetCharacterName's: resolved through the reputation vibe, aliasing
// the vibe's own buffer (or the static fallback).
// Retail: 0x06d54640
const wchar_t* PlayerDB::GetActiveCharacterName(unsigned int sessionID) const
{
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    const PlayerData& slot = m_PlayerArray[sessionID - 1];
    if (slot.ClientID == 0) return nullptr;
    if (IsMPServer() && !slot.SelectedCharacter.IsValid()) return nullptr;
    return slot.GetCharacterName();
}

// Retail: 0x06d546b0
unsigned int PlayerDB::CountPlayersInSystem(int systemID)
{
    unsigned int count = 0;
    if (!m_PlayerArray) return 0;
    for (unsigned int index = 0; index < m_MaxPlayers; ++index)
    {
        const PlayerData& slot = m_PlayerArray[index];
        if (slot.ClientID != 0 && (int)slot.SystemID == systemID)
        {
            count++;
        }
    }
    return count;
}

// Send the new message to everyone already connected.
// Retail: 0x06d546e0
void PlayerDB::SetMOTD(std::wstring& message)
{
    m_Motd = message;

    extern IClient* g_ClientInterface;

    for (unsigned int index = 1; index <= m_MaxPlayers; ++index)
    {
        if (m_PlayerArray[index - 1].ClientID != 0)
        {
            g_ClientInterface->SendServerMiscObjUpdateMotd(index, message);
        }
    }
}

// Retail: 0x06d54840
unsigned int PlayerDB::GetGroupID(unsigned int playerID)
{
    if (!IsValid(playerID)) return 0;
    CPlayerGroup* groupPtr = m_PlayerArray[playerID - 1].Group;
    if (groupPtr != nullptr)
    {
        CPlayerGroup* group = groupPtr;
        return group->GetID();
    }
    return 0;
}

// Broadcasts the player's group to every occupied slot.
// Retail: 0x06d54890
void PlayerDB::SendGroupID(unsigned int playerID, unsigned int groupID)
{
    // To every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++)
    {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(i, playerID, groupID);
    }
}

// Broadcasts the player's system to every occupied slot.
// Retail: 0x06d54900
void PlayerDB::SendSystemID(unsigned int playerID, unsigned int systemID)
{
    // To every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++)
    {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdateSystem(i, playerID, systemID);
    }
}

// g_Players -- the only player table. The ctor only nulls pointers and default-constructs
// containers, and nothing touches the table before IServerImpl::Startup calls
// g_Players.Init().
SERVER_API PlayerDB g_Players;
