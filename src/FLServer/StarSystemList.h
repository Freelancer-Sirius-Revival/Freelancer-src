// Star-system name and list helpers for the star-system dialogs. Implemented in
// StarSystemList.cpp, a non-MFC translation unit (see the note there).
//
// Retail: FLServer.exe (the resource-strings translation unit).

#pragma once

class IFLListBox;

// The system's display name (strid_name through the resource DLLs)
// into buf, or L"???" when Server.dll's SysDB has no such system. Under the server lock.
void GetSystemName(unsigned int systemID, wchar_t* buf, int bufChars);

// List systems known to SysDB with at least minPlayers players, in Universe order.
// Each row carries the system ID.
void FillStarSystemList(unsigned int minPlayers, IFLListBox* list);
