// Star-system names and lists for the star-system dialogs.
//
// This file must not include StdAfx.h or MFC headers: StarSystem.h declares a CObject that
// clashes with MFC's.
//
// Retail: FLServer.exe (the resource-strings translation unit).

#include "StarSystemList.h"
#include "IFLListBox.h"
#include "ResourceStrings.h"
#include "ServerLock.h"
#include "Server/StarSystem.h"
#include "Server/PlayerDB.h"
#include "Common/Universe.h"
#include "Decomp/TextBuffer.h"

// Retail: 0x00417700
void GetSystemName(StarSystemID systemID, wchar_t* buf, int bufChars)
{
    LockServer();
    const Universe::ISystem* system = Universe::GetSystem(systemID);
    if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end())
    {
        LoadIDsString((unsigned int)system->GetStridName(), buf, bufChars);
    }
    else
    {
        CopyToBuffer(buf, (std::size_t)bufChars, L"???");
    }
    UnlockServer();
}

// Retail: 0x004177d0
void FillStarSystemList(unsigned int minPlayers, IFLListBox* list)
{
    LockServer();
    Universe::ISystem const* system = Universe::GetFirstSystem();
    while (system != nullptr)
    {
        const StarSystemID systemID = system->GetID();
        if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end()
            && g_Players.CountPlayersInSystem(systemID) >= minPlayers)
        {
            wchar_t name[0x400];
            GetSystemName(systemID, name, _countof(name));
            list->AddItem(name, (unsigned int)systemID);
        }
        system = Universe::GetNextSystem();
    }
    UnlockServer();
}
