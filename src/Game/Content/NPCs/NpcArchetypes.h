// NPC ships (missions\npcships.ini, [NPCShipArch] of missions), NPC characters
// (missions\specific_npc.ini [NPC], mbases.ini [GF_NPC]) and the [NPC] sections of missions.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

#include <map>
#include <vector>

class INIReader;

struct NpcShipArch
{
    IDString Nickname;
    GameArchetypeID ShipArchetype;
    unsigned int Loadout;
    IDString Pilot;
    int StateGraph;
    std::vector<unsigned int> NpcClasses;
    int Level;

    NpcShipArch();

    int GetLevel() const;
};

typedef std::map<unsigned int, NpcShipArch> NpcShipArchMap;

// The functions without a map use the archetypes of missions\npcships.ini.

// Reads all [NPCShipArch] sections. The first one with a nickname counts.
void LoadNpcShipArchs(INIReader* reader);
void __cdecl LoadNpcShipArchs(INIReader* reader, NpcShipArchMap* map);

void __cdecl ClearNpcShipArchs();

NpcShipArch* FindNpcShipArch(unsigned int id);
NpcShipArch* __cdecl FindNpcShipArch(unsigned int id, NpcShipArchMap* map);

// The first archetype with this ship, by nickname id. Null when there is none.
NpcShipArch* __cdecl FindNpcShipArchByShip(GameArchetypeID shipArchetype);

// Adds the accessories to those the costume has. True when head and body are known.
bool __cdecl ParseSpaceCostume(Costume* outCostume, INIReader* reader);

// A character in a base or a story mission.
struct NpcCharacterDesc
{
    Costume Appearance;
    VoiceProfileID Voice;
    int IndividualName;
    ReputationGroupID Affiliation;
    IDString Nickname;

    NpcCharacterDesc();

    // False for an unknown key.
    bool ParseValue(INIReader* reader, IDString* outNickname);

    bool IsComplete() const;
};

// The characters of missions\specific_npc.ini. Of two with one nickname the first is kept.
void LoadSpecificNpcs();
void ClearSpecificNpcs();
// Null when no such character is loaded.
NpcCharacterDesc const* FindSpecificNpc(char const* nickname);

bool __cdecl LoadNpcCharacterDesc(IDString* outNickname, NpcCharacterDesc* desc, INIReader* reader);

// An [NPC] section of a mission.
struct MsnNpc
{
    ReputationGroupID Affiliation;
    int IndividualName;
    IDString NpcShipArch;
    Costume Appearance;
    VoiceProfileID Voice;
    IDString Nickname;

    MsnNpc();
};

// The patterns of NPC names in the resource strings, with their parameters. "Lone" is a ship
// without a formation. Fighters and freighters are named after their pilot, all others are large
// ships. The patterns with FIRST give the name of the formation.
enum NpcNamePattern
{
    NPC_NAME_LONE_FIGHTER_FIRST = 0x3f17,      // group, name word, designation, number
    NPC_NAME_LONE_FIGHTER = 0x3f18,            // rank, first name, last name
    NPC_NAME_LONE_LARGE_SHIP_FIRST = 0x3f19,   // group, name word, designation, number
    NPC_NAME_LONE_LARGE_SHIP = 0x3f1a,         // ship name, large ship designation, name
    NPC_NAME_LARGE_SHIP_FIRST = 0x3f1b,        // group, name word, designation, number
    NPC_NAME_LARGE_SHIP = 0x3f1c,              // ship name, large ship designation, name
    NPC_NAME_ESCORT_FIRST = 0x3f1d,            // group, name word, designation, number
    NPC_NAME_ESCORT = 0x3f1e,                  // NPC_NAME_ESCORT_WORD, escort number, rank, last name
    NPC_NAME_ESCORT_WORD = 0x3f1f,
    NPC_NAME_LEADER_FIRST = 0x3f20,            // group, name word, designation, number
    NPC_NAME_LEADER = 0x3f21,                  // rank, first name, last name
    NPC_NAME_RANKED_PILOT = 0x3f22,            // rank, first name, last name
    NPC_NAME_PILOT = 0x3f23,                   // first name, last name
    NPC_NAME_NAMED_LEADER_FIRST = 0x3f24,      // group, designation, number
};

// Each of these reads a value from the two parts of a name. Without a value they return false.
struct FmtStr;

bool __cdecl GetSecondNameValues(FmtStr const* first, FmtStr const* second,
                                 int* outFirst, int* outLast);

bool __cdecl GetSecondNameThirdValue(FmtStr const* first, FmtStr const* second, int* out);

bool __cdecl GetFirstNameValue(FmtStr const* first, FmtStr const* second, int* out);

bool __cdecl GetFirstNameLastValue(FmtStr const* first, FmtStr const* second, int* out);

// Draws 1 to 5 and returns false.
bool __cdecl RollNpcNameValue(FmtStr const* first, FmtStr const* second, int* out);

// True when the section has a nickname.
bool __cdecl LoadMsnNpc(IDString* outNickname, MsnNpc* npc, INIReader* reader);
