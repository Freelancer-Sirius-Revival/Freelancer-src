// Pilot personalities from missions\pilots_population.ini and missions\pilots_story.ini.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/PubAI.h"

class INIReader;

// [Fixes] npc_loot_preference.
extern bool g_FixNpcLootPreference;

// Reads all sections. Always true.
bool __cdecl LoadPilotPersonalities(INIReader* reader);

void __cdecl ClearPilotPersonalities();

// False for an empty or unknown job.
bool __cdecl ApplyPilotJob(const IDString* jobID, pub::AI::Personality* outPersonality);

// False for an unknown pilot, with *outPersonality unchanged.
bool __cdecl GetPilotPersonality(const unsigned int* pilotID, pub::AI::Personality* outPersonality);

// False when the pilot is unknown, or a job that is not empty.
bool __cdecl GetPilotPersonalityWithJob(const unsigned int* pilotID, const IDString* jobID,
                                        pub::AI::Personality* outPersonality);
