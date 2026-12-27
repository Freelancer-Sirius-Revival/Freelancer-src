// The object ids of the player's group. The server sends the whole list.
//
// Retail: freelancer.exe, the formation member list.

#pragma once

enum class WorldObjectID : unsigned int;  // Common/IDTypes.h

void ClearFormationMembers();
void AddFormationMember(WorldObjectID objectID);
// 0 for an index out of range.
unsigned GetFormationMemberCount();
WorldObjectID GetFormationMemberID(unsigned index);
