// CAccount: the account folder, the names of its characters and the forced logout.
//
// Retail: Server.dll, class CAccount.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "DALib/MD5Hash.h"      // MD5HASH_API: Server.dll exports the members of the class.
#include "ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <list>
#include <set>
#include <io.h>
#include <wchar.h>
#include <stdarg.h>

#pragma comment(lib, "winmm.lib")

class IClient;

// Retail: 0x06d567d0
CAccount::CAccount()
    : Name()
    , DirectoryPath()
    , Characters()
    , Locked(false)
    , NotBanned(true)
    , Admin(false)
    , ClientID(0)
{
}

// Retail: 0x06d56860
CAccount::~CAccount()
{
}

// The file "name" holds the name, encoded with XOR; the files "banned" and "admin" only have to
// exist. Does not store the folder: the login sets DirectoryPath.
// Retail: 0x06d56940
void CAccount::InitFromFolder(const char* folderPath)
{
    char path[MAX_PATH];
    _makepath(path, nullptr, folderPath, "name", nullptr);
    FILE* file = fopen(path, "rb");
    if (file != nullptr)
    {
        unsigned short raw[ACCOUNT_NAME_FILE_CHARS];
        wchar_t decoded[ACCOUNT_NAME_FILE_CHARS + 1];
        size_t const count = fread(raw, sizeof(raw[0]), ACCOUNT_NAME_FILE_CHARS, file);
        decoded[count] = L'\0';
        fclose(file);
        unsigned short const xorKey = AccountNameFileXorKey();
        for (size_t i = 0; i < count; ++i)
            decoded[i] = (wchar_t)(raw[i] ^ xorKey);
        Name.assign(decoded, wcslen(decoded));
    }

    _makepath(path, nullptr, folderPath, "banned", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr)
    {
        NotBanned = false;
        fclose(file);
    }

    _makepath(path, nullptr, folderPath, "admin", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr)
    {
        Admin = true;
        fclose(file);
    }
}

// ClientID stays set until the client has gone.
// Retail: 0x06d56dd0
void CAccount::ForceLogout()
{
    if (ClientID == 0)
    {
        return;
    }
    g_ClientInterface->DisconnectClient(ClientID);
}

// Deletes the file of the character and removes its name.
// Retail: 0x06d56bd0
void CAccount::DeleteCharacterFromID(CaseInsensitiveString& charID)
{
    std::list<CaseInsensitiveWString>::iterator it = Characters.begin();
    for (; it != Characters.end(); ++it)
    {
        char hash[MAX_PATH];
        char fileName[MAX_PATH];
        Server_AccountDirName(hash, it->c_str());
        _makepath(fileName, nullptr, "", hash, "fl");
        if (charID.compare(0, charID.size(), fileName, strlen(fileName)) != 0)
            continue;

        char dirName[MAX_PATH];
        if (IsMPServer())
            Server_AccountDirName(dirName, Name.c_str());
        else
            wcstombs(dirName, Name.c_str(), MAX_PATH);
        char accountPath[MAX_PATH];
        _makepath(accountPath, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
        char filePath[MAX_PATH];
        _makepath(filePath, nullptr, accountPath, hash, "fl");
        _unlink(filePath);
        Characters.erase(it);
        return;
    }
}
