// The object ids of the player's group. The server sends the whole list.
//
// Retail: freelancer.exe, the formation member list.

#pragma once

void ClearFormationMembers();
void AddFormationMember(unsigned objectID);
// 0 for an index out of range.
unsigned GetFormationMemberCount();
unsigned GetFormationMemberID(unsigned index);
