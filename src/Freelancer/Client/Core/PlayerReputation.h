// Decomp-only: the reputation of the player with the factions.
//
// In single player it comes from the player's vibe. In multiplayer only the server knows it, and
// the client keeps the table of the server's latest answer to RequestPlayerStats. The original
// client uses its own vibe there, whose feelings are all 0.

#pragma once

#include "Common/Reputation.h"

// Does nothing in single player. The answer comes later.
void RequestPlayerReputations();

// table has count entries. Does nothing in single player.
void StorePlayerReputations(Reputation::Relation const* table, int count);

// For the next character.
void ForgetPlayerReputations();

// False and 0 for an unknown faction. 0 in multiplayer before the server has answered.
bool GetPlayerGroupFeeling(ReputationGroupID groupID, float* outFeeling);

// Changes whenever the table changes.
unsigned GetPlayerReputationRevision();
