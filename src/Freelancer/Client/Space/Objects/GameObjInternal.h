// Helpers for the source files of the game objects.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "EquippedObj.h"

#include "Common/Object.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Network/ServerConnect.h"

// False when there is no such object.
bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id);

void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass, Archetype::CRootArchetype* arch);
