// The character files for the plugins of the server (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPluginApi.h"
#include "ServerPlugins.h"

#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Common/AccountLimits.h"
#include "Common/CmnMisc.h"
#include "Common/INIReader.h"
#include "SaveGame.h"
#include "ServerInternal.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cwchar>
#include <io.h>
#include <string>

// Constants and helpers local to this file.
namespace
{
    // With the terminator.
    constexpr size_t CHARACTER_NAME_CHARS = _countof(CreateCharacterInfo::Name);
    constexpr size_t HEX_DIGITS_PER_CHAR = 4;

    // fileName is without ".fl".
    std::string CharacterPath(CAccount const& account, char const* fileName)
    {
        char folder[MAX_PATH];
        Server_AccountDirName(folder, account.Name.c_str());
        return std::string(Server_GetAccountsRoot()) + "\\" + folder + "\\" + fileName + ".fl";
    }

    CAccount* FindAccount(char const* fileName)
    {
        CaseInsensitiveString characterID(fileName);
        characterID += ".fl";
        return g_Players.FindAccountFromCharacterID(characterID);
    }

    // The text is decoded and has "\n" line ends.
    bool ReadSaveText(char const* path, std::string& text)
    {
        SaveFileBuffer file;
        file.File = fopen(path, "rb");
        if (file.File == nullptr)
            return false;
        char magic[SAVE_MAGIC_SIZE] = {};
        fread(magic, 1, sizeof(magic), file.File);
        if (memcmp(magic, "FLSG", sizeof(magic)) == 0)
            return false;
        bool const encoded = memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0;
        file.ReadTail(encoded ? SAVE_MAGIC_SIZE : 0);
        if (encoded)
            file.Encode();
        text = file.Contents;
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        return true;
    }

    // Writes temp.fl first, as a save does, so that a failure leaves the file at path.
    bool WriteSaveText(char const* path, char const* text, bool replace)
    {
        std::string const tempPath = std::string(Server_GetAccountsRoot()) + "\\temp.fl";
        CSaveGameWriter writer;
        if (!writer.Open(tempPath.c_str()))
            return false;
        fputs(text, writer.File);
        if (writer.Close() &&
            MoveFileExA(tempPath.c_str(), path, replace ? MOVEFILE_REPLACE_EXISTING : 0))
        {
            return true;
        }
        _unlink(tempPath.c_str());
        return false;
    }

    // Replaces the first "name" line of [Player]. false without such a line.
    bool ReplaceCharacterName(std::string& text, wchar_t const* name)
    {
        std::string const source = text;
        INIReader reader;
        if (!reader.OpenMemory(source.c_str(), (unsigned int)source.size()) || !reader.FindHeader("Player"))
            return false;
        unsigned int start = reader.Tell();
        while (reader.ReadValue())
        {
            unsigned int const end = reader.Tell();
            if (reader.IsValue("name"))
            {
                char hex[CHARACTER_NAME_CHARS * HEX_DIGITS_PER_CHAR];
                WideToHex(name, hex);
                text.replace(start, end - start, std::string("name = ") + hex + "\n");
                return true;
            }
            start = end;
        }
        return false;
    }

    int __cdecl WriteSaveLine(void* file, char const* line)
    {
        size_t const length = strlen(line);
        if (length > DECOMP_SAVE_LINE_CHARS ||
            std::any_of(line, line + length, [](char ch) { return iscntrl((unsigned char)ch) != 0; }))
        {
            return 0;
        }
        return fprintf(static_cast<FILE*>(file), "%s\n", line) > 0 ? 1 : 0;
    }
} // namespace

int __cdecl ServerPluginSaveCharacter(unsigned int clientID)
{
    GameClientID const id = (GameClientID)clientID;
    return g_Players.IsValid(id) && g_Players[id].AutoSave() ? 1 : 0;
}

unsigned int __cdecl ServerPluginReadCharacterFile(char const* fileName, char* text, unsigned int size)
{
    CAccount const* const account = fileName != nullptr ? FindAccount(fileName) : nullptr;
    std::string contents;
    if (account == nullptr || !ReadSaveText(CharacterPath(*account, fileName).c_str(), contents))
        return 0;
    unsigned int const needed = (unsigned int)contents.size() + 1;
    if (text != nullptr && size >= needed)
        memcpy(text, contents.c_str(), needed);
    return needed;
}

int __cdecl ServerPluginWriteCharacterFile(char const* fileName, char const* text)
{
    CAccount const* const account = fileName != nullptr ? FindAccount(fileName) : nullptr;
    if (account == nullptr || text == nullptr ||
        !WriteSaveText(CharacterPath(*account, fileName).c_str(), text, true))
    {
        return 0;
    }

    // A player who is logged in with another character has the old contents in the list.
    if (account->ClientID != NO_CLIENT_ID)
    {
        PlayerData& player = g_Players[account->ClientID];
        CharacterID key;
        sprintf_s(key.Buffer, "%s.fl", fileName);
        if (player.SystemID == NO_SYSTEM_ID || player.SelectedCharacter != key)
        {
            player.SavedCharacters.erase(key);
            player.ReloadSavedCharacter(key.Buffer);
        }
    }
    return 1;
}

int __cdecl ServerPluginMoveCharacter(wchar_t const* name, wchar_t const* newName, wchar_t const* accountName)
{
    if (name == nullptr || newName == nullptr || newName[0] == L'\0' || wcslen(newName) >= CHARACTER_NAME_CHARS)
        return 0;

    CaseInsensitiveWString characterName(name);
    CaseInsensitiveWString newCharacterName(newName);
    CAccount* const source = g_Players.FindAccountFromCharacterName(characterName);
    CAccount* target = source;
    if (accountName != nullptr)
    {
        CaseInsensitiveWString targetName(accountName);
        target = g_Players.FindAccountFromName(targetName);
    }
    if (source == nullptr || target == nullptr || source->ClientID != NO_CLIENT_ID || target->ClientID != NO_CLIENT_ID)
        return 0;

    bool const sameName = characterName == newCharacterName;
    if (sameName ? source == target : g_Players.FindAccountFromCharacterName(newCharacterName) != nullptr)
        return 0;
    if (source != target && target->Characters.size() >= (size_t)Accounts::g_MaxCharacters)
        return 0;

    char fileName[MAX_PATH];
    Server_AccountDirName(fileName, name);
    char newFileName[MAX_PATH];
    Server_AccountDirName(newFileName, newName);
    std::string const path = CharacterPath(*source, fileName);
    std::string const newPath = CharacterPath(*target, newFileName);

    // The old file goes last, so that a failure leaves the character as it was.
    std::string text;
    if (!ReadSaveText(path.c_str(), text) || !ReplaceCharacterName(text, newName) ||
        !WriteSaveText(newPath.c_str(), text.c_str(), false))
    {
        return 0;
    }
    if (_unlink(path.c_str()) != 0)
    {
        _unlink(newPath.c_str());
        return 0;
    }

    g_Players.DeleteCharacterFromName(characterName);
    g_Players.AddCharacter(target, newName);
    return 1;
}

int __cdecl ServerPluginCreateCharacter(wchar_t const* accountName, void const* info)
{
    if (accountName == nullptr || info == nullptr)
        return 0;
    CreateCharacterInfo const& choices = *static_cast<CreateCharacterInfo const*>(info);

    CaseInsensitiveWString owner(accountName);
    CaseInsensitiveWString characterName(choices.Name);
    CAccount* const account = g_Players.FindAccountFromName(owner);
    if (account == nullptr || account->ClientID != NO_CLIENT_ID || characterName.empty() ||
        g_Players.FindAccountFromCharacterName(characterName) != nullptr ||
        account->Characters.size() >= (size_t)Accounts::g_MaxCharacters)
    {
        return 0;
    }

    // The failed creation below deletes the file.
    char fileName[MAX_PATH];
    Server_AccountDirName(fileName, choices.Name);
    std::string const path = CharacterPath(*account, fileName);
    if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return 0;

    // Only the account name of the slot is used.
    PlayerData creator;
    wcscpy_s(creator.AccountName, account->Name.c_str());
    if (!creator.CreateNewCharacter(choices))
    {
        _unlink(path.c_str());
        return 0;
    }
    g_Players.AddCharacter(account, choices.Name);
    return 1;
}

void ServerPluginsCharacterSave(GameClientID clientID, FILE* file)
{
    DecompServerCharacterSaveArgs args = {sizeof(args), (unsigned int)clientID, file, WriteSaveLine};
    ServerPluginsRunHooks(DECOMP_SERVER_CHARACTER_SAVE, DECOMP_HOOK_BEFORE, &args);
}
