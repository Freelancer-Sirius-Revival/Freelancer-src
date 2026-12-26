// The account database of Server.dll: CAccount, PlayerDB and its instance g_Players.
//
// Separate from Pub.h, because the MFC code of FLServer.exe cannot include Object.h (both have a
// CObject). Nothing with Object.h may be included here.
//
// Retail: Server.dll, classes CAccount and PlayerDB.

#pragma once

#include "Exports.h"
#include "IServerTypes.h"
#include "Common/PlayerAccount.h"
#include "PlayerData.h"
#include <cstring>
#include <cwchar>
#include <list>
#include <map>
#include <string>
#include <vector>

// String traits that ignore the case. They replace only compare.
struct CaseInsensitiveCharTraits : public std::char_traits<char>  // retail: ci_char_traits
{
    static int compare(const char* lhs, const char* rhs, size_t count)
    {
        return _strnicmp(lhs, rhs, count);
    }
};

struct CaseInsensitiveWcharTraits : public std::char_traits<wchar_t>  // retail: ci_wchar_traits
{
    static int compare(const wchar_t* lhs, const wchar_t* rhs, size_t count)
    {
        return _wcsnicmp(lhs, rhs, count);
    }
};

typedef std::basic_string<wchar_t, CaseInsensitiveWcharTraits> CaseInsensitiveWString;
// The file names of characters, "<hash>.fl".
typedef std::basic_string<char, CaseInsensitiveCharTraits> CaseInsensitiveString;

class CharacterNameIndex;

// One account: a folder with character files.
class SERVER_API CAccount
{
public:
    CAccount();
    virtual ~CAccount();

    void DeleteCharacterFromID(const CaseInsensitiveString& charID);
    // Disconnects the client of the account, if there is one.
    void ForceLogout();
    void InitFromFolder(const char* folderPath);

    void SetDirectoryPath(const char* value) { DirectoryPath = value; }

    // The account name.
    CaseInsensitiveWString Name;
    // The folder of the account.
    std::string DirectoryPath;
    // The names of the characters, not their file names.
    std::list<CaseInsensitiveWString> Characters;
    // A login is refused with LOGIN_ACCOUNT_LOCKED.
    bool Locked;
    // false when the folder has a file "banned"; a login is then refused with LOGIN_BANNED.
    bool NotBanned;
    // The folder has a file "admin".
    bool Admin;
    // The client that is logged in, 0 for none.
    GameClientID ClientID;
};

// PlayerData is in PlayerData.h.

class SERVER_API PlayerDB
{
public:
    PlayerDB();
    PlayerDB(const PlayerDB&) = delete;
    ~PlayerDB();
    PlayerDB& operator=(const PlayerDB&) = delete;

    void Init(unsigned int maxPlayers, bool allowNewPlayers);  // retail: init
    void Free();  // retail: free
    void Cleanup(GameClientID sessionID);  // retail: cleanup
    unsigned int GetMaxPlayerCount() const;
    unsigned int GetServerID() const;
    const char* GetServerSig() const;
    bool IsValid(const GameClientID& id) const;  // retail: is_valid
    // shipFlid is the ship of the player.
    // retail: is_valid_ship_owner
    bool IsValidShipOwner(const GameClientID& playerID, const WorldObjectID& shipFlid) const;
    // id must be a valid session id; it is not tested.
    PlayerData& operator[](const GameClientID& id);
    // null for a number that is no slot. The slot can be unused.
    PlayerData* FindSlot(GameClientID sessionID);
    const PlayerData* FindSlot(GameClientID sessionID) const;
    // null starts. Returns only used slots, null at the end.
    PlayerData* TraverseActive(PlayerData* current);  // retail: traverse_active

    // The used slots for a range-for. A player can log in or out during the loop.
    class CActivePlayers
    {
    public:
        class CIterator
        {
        public:
            CIterator(PlayerDB& players, PlayerData* current) : m_Players(players), m_Current(current) {}
            PlayerData& operator*() const { return *m_Current; }
            CIterator& operator++()
            {
                m_Current = m_Players.TraverseActive(m_Current);
                return *this;
            }
            bool operator!=(const CIterator& other) const { return m_Current != other.m_Current; }

        private:
            PlayerDB& m_Players;
            PlayerData* m_Current;
        };

        explicit CActivePlayers(PlayerDB& players) : m_Players(players) {}
        CIterator begin() const { return CIterator(m_Players, m_Players.TraverseActive(nullptr)); }
        CIterator end() const { return CIterator(m_Players, nullptr); }

    private:
        PlayerDB& m_Players;
    };
    CActivePlayers ActivePlayers() { return CActivePlayers(*this); }

    LoginStatus Login(const LoginInfo& info, GameClientID sessionID);  // retail: login
    void Logout(GameClientID sessionID);  // retail: logout
    void LogoutAll();  // retail: logout_all
    const wchar_t* GetActiveCharacterName(GameClientID sessionID) const;
    unsigned int CountPlayersInSystem(StarSystemID systemID) const;
    PlayerGroupID GetGroupID(GameClientID playerID);
    void SendGroupID(GameClientID playerID, PlayerGroupID groupID);
    void SendSystemID(GameClientID playerID, StarSystemID systemID);
    void BuildLocalUserDir();
    // The path of a file in the folder of the accounts.
    std::string GetLocalUserPath(const char* fileName) const;
    CAccount* FindAccountFromClientID(GameClientID clientID) const;
    bool CreateRestartFile(const char* accountDir);  // retail: create_restart_file
    // retail: create_new_character
    bool CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID);
    // Adds a character whose file is in the folder of the account.
    void AddCharacter(CAccount* account, const wchar_t* name);

    void UnlockAccountAccess(const CaseInsensitiveWString& accountName);
    void ReadCharacterName(const char* filePath, CaseInsensitiveWString& outName);
    void SetMOTD(const std::wstring& message);
    std::wstring& GetMOTD();
    void DeleteCharacterFromID(const CaseInsensitiveString& charID);
    bool DeleteCharacterFromName(const CaseInsensitiveWString& charName);

    bool CreateAccount(const CaseInsensitiveWString& accountName);
    void DeleteAccount(const CaseInsensitiveWString& accountName);
    bool BanAccount(const CaseInsensitiveWString& accountName, bool ban);
    bool GetAccountBanned(const CaseInsensitiveWString& accountName);
    bool SetAccountPassword(const CaseInsensitiveWString& accountName, const CaseInsensitiveWString& password);

    CAccount* FindAccountFromName(const CaseInsensitiveWString& name);
    CAccount* FindAccountFromCharacterName(const CaseInsensitiveWString& charName);
    CAccount* FindAccountFromCharacterID(const CaseInsensitiveString& charID);
    bool GetAccountAdminRights(const CaseInsensitiveWString& name);
    bool SetAccountAdminRights(const CaseInsensitiveWString& name, bool admin);
    // Disconnects the client of the account first.
    void LockAccountAccess(const CaseInsensitiveWString& accountName);

    const std::map<CaseInsensitiveWString, CAccount*>& GetAccountNameMap() const { return m_AccountNameMap; }

private:
    // names is null after the start of the server.
    CAccount* RegisterAccountFolder(const char* accountDir, CharacterNameIndex* names);
    bool CreateAccount(const LoginInfo& info);  // retail: create_account
    // retail: load_user_data
    LoginStatus LoadUserData(const LoginInfo& info, GameClientID sessionID);
    unsigned int ToIndex(GameClientID sessionID);  // retail: to_index

    // Session id n uses the slot n - 1.
    std::vector<PlayerData> m_PlayerSlots;
    // The start of the signature of the server account, read as a hexadecimal number.
    unsigned int m_ServerID;
    // A login can create a new account.
    bool m_AllowNewPlayers;
    CPlayerAccount m_ServerAccount;
    std::wstring m_Motd;
    // Accounts by the file name of a character. m_AccountNameMap owns the accounts.
    std::map<CaseInsensitiveString, CAccount*> m_CharacterIDMap;
    // Accounts by name. FLServer.exe reads this map directly.
    std::map<CaseInsensitiveWString, CAccount*> m_AccountNameMap;
};

extern SERVER_API PlayerDB g_Players;  // retail: Players
