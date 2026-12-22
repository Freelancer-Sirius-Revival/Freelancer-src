// The base table, filled from missions\mbases.ini: for each base its factions ([BaseFaction]),
// bar characters ([GF_NPC]), rooms with their fixtures ([mRoom]) and mission vendor
// ([MVendor]).
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/Watchable.h"
#include "Common/FixedString.h"
#include "Core/ContentRef.h"
#include "NPCs/NpcArchetypes.h"
#include "BarCharacters.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct CContentBase;
struct IDString;
struct CContentPlayerStateBase;
struct CContentPlayerState;
struct BarOffer;
struct CharacterEncounter;
struct CSystemInfo;

// "bribe = group, cost, text ids" of a [GF_NPC].
struct BaseNpcBribe
{
    int Cost;
    unsigned int Group;
    // Mad-lib id of the offer text.
    int TextIDs;

    // False for an unknown group or a cost of 0.
    bool Parse(INIReader* reader);
    // The player's reputation with Group is below g_BarBribeTargetReputation.
    bool IsOffered(CContentPlayerStateBase const* player) const;
};

constexpr unsigned int BASE_NPC_REP_LEVEL_COUNT = 4;

// "know = offer ids, info ids, price, level" of a [GF_NPC].
struct BaseNpcKnow
{
    int Price;
    // The text the player buys, and its key among the rumors the player has heard.
    int InfoIDs;
    int OfferIDs;
    // Index into g_BaseNpcRepThresholds; also picks the script.
    unsigned int RepLevel;

    // False for an unknown level.
    bool Parse(INIReader* reader);
    // The feeling is high enough and the player has not heard InfoIDs yet.
    bool IsOffered(CContentPlayerState const* player, float feeling) const;
};

// "rumor" or "rumor_type2 = from stage, to stage, level, ids..." of a [GF_NPC].
struct BaseNpcRumor
{
    static constexpr int MAX_IDS = 8;

    int FromStage;              // a StoryChapter value
    int ToStage;                // a StoryChapter value
    int RepLevel;               // index into g_BaseNpcRepThresholds
    int IDs[MAX_IDS];           // 0 after the last one, when there are fewer than MAX_IDS

    // False when the first stage name or the reputation level does not exist.
    bool Parse(INIReader* reader);
    // The chance of the rumor against others; 0 when the player's story stage or feeling does
    // not fit or the player has heard it. A rumor bound to a part of the story weighs most.
    int GetWeight(CContentPlayerState const* player, float feeling) const;
};

// The feeling each know or rumor level needs ([Bar] rumor_reputation_level_0 to _3 of
// decomp_extended.ini).
extern float g_BaseNpcRepThresholds[BASE_NPC_REP_LEVEL_COUNT];

// A bribe raises the reputation to this value and is offered only below it ([Bar]
// bribe_target_reputation).
extern float g_BarBribeTargetReputation;

// "misn = type, min, max" of a [GF_NPC].
struct BaseNpcMission
{
    float MinDifficulty;
    float MaxDifficulty;
    FixedString<24> Type;
};

// One [GF_NPC] block.
struct BaseNpc
{
    NpcCharacterDesc Desc;
    std::vector<BaseNpcMission> Missions;
    std::vector<BaseNpcBribe> Bribes;
    std::vector<BaseNpcKnow> Knows;
    std::vector<BaseNpcRumor> Rumors;          // "rumor" and "rumor_type2"
    std::vector<unsigned int> Rooms;            // location ids; empty for every room

    // Picks what the character offers the player. out->Kind is BAR_OFFER_NONE when there is
    // nothing.
    void ChooseOffer(BarOffer* out, CContentPlayerState* player) const;
};

// Reads the rest of the [GF_NPC] section. False when the nickname or a needed value of the
// description is missing.
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         unsigned int baseID);

// "fixture = npc, placement, fidget, role" of an [mRoom].
struct CBaseFixture : public CContentRefObject
{
    CBaseFixture();

    BaseNpc* Npc;
    int Placement;
    FixedString<64> Fidget;
    FixedString<32> Role;               // "bartender", "trader", ...
};

// The fixtures of a room, with one reference on each.
class BaseFixtureList
{
public:
    BaseFixtureList() = default;
    BaseFixtureList(BaseFixtureList const& other);
    BaseFixtureList& operator=(BaseFixtureList const& other);
    ~BaseFixtureList();

    void Add(CBaseFixture* fixture);
    void Clear();

    std::list<CBaseFixture*> Fixtures;
};

// One [mRoom].
struct BaseRoom
{
    unsigned int RoomID = 0;
    int CharacterDensity = 0;
    BaseFixtureList Fixtures;
};

// "mission_type = type, min, max, weight" of a [BaseFaction]. The type is not read; it is
// always "DestroyMission".
struct BaseMissionType
{
    float MinDifficulty;
    float MaxDifficulty;
    FixedString<24> Type;
    float Weight;               // 1.0 when not given
};

// One [BaseFaction].
struct BaseFaction
{
    unsigned int Group = NO_AFFILIATION;            // "faction"
    std::vector<unsigned int> Npcs;                 // nickname ids, each once
    std::vector<BaseMissionType> MissionTypes;
    float Weight = 0.0f;                            // -1.0 when not given
};

// Whether the bar characters and factions of bases offer missions in each game mode.
extern bool g_BaseMissionTypesInSinglePlayer;
extern bool g_BaseMissionTypesInMultiplayer;

// One good of a market list.
struct BaseCommodity
{
    unsigned int GoodID;
    // 1 for a good for sale, the market's minimum inventory for a good in demand.
    unsigned int Count;
};

// One base: its mbases.ini data, bar rooms and bar scenes.
struct CContentBase : public CCommReferrable
{
    explicit CContentBase(unsigned int const* baseID);


    unsigned int BaseID;
    int Diff = 10;
    int LoadCount = 0;                                  // players on the base
    unsigned int LocalFaction = NO_AFFILIATION;
    std::vector<BaseFaction> Factions;
    int VendorOffersMin = 0;                            // [MVendor] num_offers
    int VendorOffersMax = 0;                            // [MVendor] num_offers
    std::map<unsigned int, BaseRoomState> RoomStates;  // key: room id
    std::map<unsigned int, BaseNpc> Npcs;              // key: nickname id
    std::list<BarScene> BarScenes;
    std::vector<BaseRoom> Rooms;

    // Reads the [MVendor], [GF_NPC] and [mRoom] sections of the base at the first call.
    void Load(INIReader* reader);
    // The last call drops the rooms, their state and the bar characters.
    void Unload();
    // Reads the [mBase] values and the [BaseFaction] sections.
    void LoadFactions(INIReader* reader);
    // Null when no player has used the room yet.
    BaseRoomState* FindRoomState(unsigned int const* roomID);

    BarCharacterList::iterator AddBarCharacter(BarCharacterDesc const* desc);
    // Drops one use. An unused character is destroyed unless keepRoles has its role.
    void RemoveBarCharacter(int sceneID, BarCharacterList::iterator character,
                            std::vector<RTCScriptRole> const* keepRoles);
    // Puts the characters of the script into its room and starts it. A role already played in
    // the room for this player is reused. Returns the scene id.
    int CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                       unsigned int controllerID);
    // Does nothing for an unknown scene.
    void RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles);
    bool FindBarCharacter(BarCharacterList::iterator* outCharacter,
                          BaseRoomState** outRoomState, unsigned int characterID);
    CSystemInfo* GetSystemInfo() const;
    // Creates one character per room fixture for the player.
    void OnPlayerEnter(unsigned int playerID);
    // Gives the player's characters back.
    void OnPlayerExit(unsigned int playerID);
    // The first object of the base's system that docks with this base. 0 for none.
    unsigned int FindDockObject(Vector* outPosition) const;
    // "character_density", 0 for an unknown room.
    int GetRoomDensity(unsigned int roomID) const;
    // Appends to out; empties it when there are no goods.
    void GetCommoditiesForSale(std::vector<BaseCommodity>* out) const;
    // Appends to out; empties it when there are no goods.
    void GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const;
    // Null for a group without a [BaseFaction].
    BaseFaction* FindFaction(unsigned int group);

private:
    void FindBaseSection(INIReader* reader) const;
    void LoadRoom(INIReader* reader);
    void AssignNpcFactions();
};

// Null for an unknown base.
CContentBase* FindContentBaseInfo(unsigned int const* baseID);
// One record per base of the universe, then missions\mBases.ini.
void __cdecl BuildContentBases();
// Rebuilds the table. The [DynBaseInfo] sections of the save hold no state.
void __cdecl LoadDynBaseInfo(INIReader* reader);
void __cdecl UnloadContentBases();
// Writes nothing.
void __cdecl SaveContentBases(FILE* file);
