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
bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, WorldObjectID const& id);

void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass, Archetype::CRootArchetype* arch);

// True for a request of this client. A request without a source client (NO_SOURCE_CLIENT) also
// counts as one.
bool IsLocalRequest(GameClientID sourceClient);

// The explosion with a reference. For an unknown one a warning names the archetype and the ini
// key, and the result is null.
Archetype::Explosion* AcquireExplosion(IDString const& explosionID,
                                       Archetype::CRootArchetype const& owner, char const* key);
