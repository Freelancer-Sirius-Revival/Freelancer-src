// Star-system name lookup and list filling for the star-system dialogs (declared in
// StarSystemList.h).
//
// Non-MFC translation unit on purpose: SysDB::g_SysMap needs StarSystem.h, whose closure
// declares Freelancer's CObject (clashes with MFC CObject). So no StdAfx.h and no afx headers
// here.
//
// Retail: FLServer.exe (the resource-strings translation unit).

#include "StarSystemList.h"
#include "IFLListBox.h"
#include "ResourceStrings.h"
#include "ServerLock.h"
#include "Server/StarSystem.h"
#include "Server/PlayerDB.h"
#include "Common/Universe.h"

#include <cwchar>

// Retail: 0x00417700
void GetSystemName(unsigned int systemID, wchar_t* buf, int bufChars)
{
	LockServer();
	const Universe::ISystem* system = Universe::GetSystem(systemID);
	if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end())
	{
		LoadIDsString((unsigned int)system->GetStridName(), buf, bufChars);
	}
	else
	{
		wcscpy(buf, L"???");
	}
	UnlockServer();
}

// Retail: 0x004177d0
void FillStarSystemList(unsigned int minPlayers, IFLListBox* list)
{
	LockServer();
	Universe::ISystem* system = Universe::GetFirstSystem();
	while (system != nullptr)
	{
		const unsigned int systemID = system->GetID();
		if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end()
			&& g_Players.CountPlayersInSystem((int)systemID) >= minPlayers)
		{
			wchar_t name[0x400];
			GetSystemName(systemID, name, _countof(name));
			list->AddItem(name, systemID);
		}
		system = Universe::GetNextSystem();
	}
	UnlockServer();
}
