// Decomp-only: the reputation of the player with the factions.
//
// In single player it comes from the player's vibe. In multiplayer only the server knows it, and
// the client keeps the table of the server's latest answer to RequestPlayerStats. The original
// client uses its own vibe there, whose feelings are all 0.

#pragma once

#include "Common/Reputation.h"

// Does nothing in single player. The answer comes later.
void RequestPlayerReputations();

// For windows that show or test reputations, once per frame: asks again when the last request is
// older than ten seconds, or than one second before the first answer.
void RefreshPlayerReputations();

// table has count entries. Does nothing in single player.
void StorePlayerReputations(const Reputation::Relation* table, int count);

// For the next character and on entering a base.
void ForgetPlayerReputations();

// False and 0 for an unknown faction. 0 in multiplayer before the server has answered.
bool GetPlayerGroupFeeling(ReputationGroupID groupID, float* outFeeling);

// Always true in single player. False in multiplayer until the server has answered.
bool ArePlayerReputationsKnown();

// Changes whenever the table changes and with the first answer.
unsigned GetPlayerReputationRevision();
