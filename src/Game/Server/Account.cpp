// CAccount: the account folder, the names of its characters and the forced logout.
//
// Retail: Server.dll, class CAccount.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Server/PlayerData.h"
#include "AccountFiles.h"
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
    , ClientID(NO_CLIENT_ID)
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
    std::wstring name;
    if (Server_ReadAccountNameFile(folderPath, name))
        Name = name.c_str();

    char path[MAX_PATH];
    _makepath(path, nullptr, folderPath, "banned", nullptr);
    FILE* file = fopen(path, "rb");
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
    if (ClientID == NO_CLIENT_ID)
    {
        return;
    }
    g_ClientInterface->DisconnectClient(ClientID);
}

// Deletes the file of the character and removes its name.
// Retail: 0x06d56bd0
void CAccount::DeleteCharacterFromID(CaseInsensitiveString const& charID)
{
    std::list<CaseInsensitiveWString>::iterator it = Characters.begin();
    for (; it != Characters.end(); ++it)
    {
        std::string const fileName = Server_CharacterFileName(it->c_str());
        if (charID.compare(0, charID.size(), fileName.c_str()) != 0)
            continue;

        char accountPath[MAX_PATH];
        Server_BuildAccountDir(accountPath, Name.c_str());
        char filePath[MAX_PATH];
        _makepath(filePath, nullptr, accountPath, fileName.c_str(), nullptr);
        _unlink(filePath);
        Characters.erase(it);
        return;
    }
}
