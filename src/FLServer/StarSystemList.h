// Star-system names and lists for the star-system dialogs.
//
// Retail: FLServer.exe (the resource-strings translation unit).

#pragma once

#include "Common/IDTypes.h"

class IFLListBox;

// Gives L"???" for an unknown system. Takes the server lock.
void GetSystemName(StarSystemID systemID, wchar_t* buf, int bufChars);

// Lists the systems with at least minPlayers players, in Universe order. The item data is the
// system id.
void FillStarSystemList(unsigned int minPlayers, IFLListBox* list);
