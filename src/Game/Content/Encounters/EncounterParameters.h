// The encounter parameter files named by [EncounterParameters] in a system ini. Each encounter
// line of a zone has its own copy.
//
// Retail: Content.dll.

#pragma once

#include "Guides/Guides.h"
#include "Common/FLIDMaker.h"
#include "Common/WeightedVector.h"

#include <array>
#include <list>
#include <vector>

class INIReader;
class CContentPlayerShip;
struct ContentNpcShipParams;
struct DensityRestriction;
struct CGuideDesc;
struct NpcShipArch;
struct SpaceObjPlacement;
struct SpawnPlan;
struct SpawnRequest;
struct SystemZone;

// [Creation] permutation = 1 + 2* 3 gives {1, false}, {2, true}, {3, false}.
struct EncounterPermutationEntry
{
    int FormationIndex;
    bool Star;                 // the number is followed by a '*'
};

// A permutation line: formations that are spawned together.
struct EncounterPermutation
{
    std::vector<EncounterPermutationEntry> Entries;
    float Weight = 0.0f;
};

struct EncounterShip
{
    // From ship_by_class, and the difficulty classes "diff<n>".
    std::vector<unsigned int> ShipClasses;
    IDString NpcArch;
    // Null until Spawn picks one.
    NpcShipArch* Arch;
    IDString PilotJob;
    int MinCount;
    int MaxCount;
    std::vector<unsigned int> MakeClasses;   // make_class
    int DifficultyOffset;               // added to the difficulty of the encounter

    EncounterShip();
};

// The values of "arrival". "all" also sets ARRIVAL_DOCK_ROLL, which makes docks more likely in
// the draw. The object_* values say which kinds of docks are used.
enum ArrivalMethod
{
    ARRIVAL_TRADELANE = 1,
    ARRIVAL_DOCK_ROLL = 2,
    ARRIVAL_OBJECT_DOCKING_RING = 3,   // "object_all" sets all four
    ARRIVAL_OBJECT_JUMP_GATE = 4,
    ARRIVAL_OBJECT_STATION = 5,
    ARRIVAL_OBJECT_CAPITAL = 6,
    ARRIVAL_CRUISE = 7,
    ARRIVAL_BUZZ = 8,
};

using ArrivalFlags = std::array<bool, ARRIVAL_BUZZ + 1>;

// reroll_frequency: when a new faction is picked.
enum EncounterReroll
{
    ENCOUNTER_REROLL_ONCE = 0,    // at the first refresh only
    ENCOUNTER_REROLL_SYNCH = 1,   // when the reroll interval is over
    ENCOUNTER_REROLL_EVERY = 2    // at every refresh
};

// feeling_to_formation: the feeling between two factions. ENCOUNTER_FEELING_SAME means that both
// are the same faction.
enum EncounterFeeling
{
    ENCOUNTER_FEELING_FRIENDLY = 1,
    ENCOUNTER_FEELING_HOSTILE = 4,
    ENCOUNTER_FEELING_ANY = 7,
    ENCOUNTER_FEELING_SAME = 8
};

// An [EncounterFormation] section.
struct EncounterFormation
{
    // The faction depends on that of formation FeelingValue.
    bool FeelingToFormation;
    EncounterReroll RerollFrequency;
    unsigned int FeelingMask;           // EncounterFeeling
    int FeelingValue;                   // a formation index, -1 without one
    // The factions that have ships for all ship lines.
    WeightedVector<ReputationGroupID> Factions;
    ReputationGroupID Faction;
    std::vector<EncounterShip> Ships;
    IDString Formation;                // Only the first of formation and formation_by_class is set.
    IDString FormationByClass;
    GuideType Behavior;
    // By ArrivalMethod. Entry 0 is not used.
    ArrivalFlags Arrival;
    double ZoneCreationDistance;
    // Space object ids of the ships that still exist.
    std::vector<WorldObjectID> CreatedObjects;
    int TimesToCreate;                  // -1 for any number
    bool AllowSimultaneousCreation;    // also while ships of an earlier spawn exist
    int TimesCreated;                     // since the last reroll
    int Longevity;                      // seconds

    explicit EncounterFormation(INIReader* reader);

    // True when the section has a ship line.
    bool ParseSection(INIReader* reader);
    void ParseFeeling(INIReader* reader);
    // arrival = all, -tradelane, ...
    void ParseArrival(INIReader* reader);
};

// An encounter parameters file. CSystemInfo owns the loaded files while it reads its zones.
struct EncounterParameters
{
private:
    IDString m_Nickname;                 // CreateID of the nickname
    StarSystemID m_SystemID;
    SpaceZoneID m_ZoneID;
    float m_RerollInterval;               // seconds
    float m_LastRefreshTime;              // game time, -1 before the first Refresh
    int m_Difficulty;                     // -1 before ApplyDifficulty
    std::vector<EncounterPermutation> m_Permutations;
    // Null when none is picked. A copy points into the list of its
    // source until its first Refresh.
    EncounterPermutation* m_CurrentPermutation;
    std::vector<EncounterFormation> m_Formations;
public:
    // From the faction lines that follow the encounter line of the zone.
    WeightedVector<ReputationGroupID> Factions;

private:
    int CreateFormationShips(SpawnRequest const* request, EncounterFormation* formation);
    // Whether the player and their fights leave room for a formation of this faction now.
    bool IsFactionWelcome(CContentPlayerShip const* playerShip, ReputationGroupID faction) const;

public:
    unsigned int GetNicknameID() const { return m_Nickname.ID; }
    void SetZoneID(SpaceZoneID value) { m_ZoneID = value; }
    std::vector<EncounterFormation> const& GetFormations() const { return m_Formations; }

    // CSystemInfo::GetEncounterParameters fills the object.
    EncounterParameters();
    EncounterParameters(INIReader* reader, unsigned int id, StarSystemID systemID);

    // True when the first formation has a ship line. Without a permutation line all formations
    // are spawned together.
    bool Load(INIReader* reader);
    void ParseCreation(INIReader* reader);
    // Remove the names of formations that the file does not have, and report them.
    void CheckPermutations(char const* fileName);
    void CheckFormations(char const* fileName);
    // Only the first call has an effect. It adds the class "diff<n>" to the ship lines, where n
    // is level plus the DifficultyOffset of the line, at least 1.
    void ApplyDifficulty(int level);

    // Removes objects that are gone, and picks new factions and a new permutation when it is time
    // for that. False when a formation finds no faction.
    bool Refresh(float time);
    // True when a faction is left that has ships for all ship lines.
    bool BuildFormationFactions(EncounterFormation* formation);
    // Log the first ship that no faction of the zone has, and a class without a formation.
    void ReportShipWithoutFaction(std::vector<unsigned int> const& npcArchs) const;
    void ReportMissingFormationClass(EncounterFormation const& formation) const;
    // False when no faction fits.
    bool PickFaction(EncounterFormation* formation);

    // Spawns the formations of the current permutation whose star is starred, as far as the
    // player, the zone and the limits of the formation allow it. The result is the number of
    // ships of the last formation that was tried. Without a star the first formation with ships
    // ends the call.
    int Spawn(SpawnRequest const* request, bool starred,
              std::list<DensityRestriction> const& restrictions);
    // False when one of the restrictions leaves no room for the formation.
    bool CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                  std::list<DensityRestriction> const& restrictions,
                                  EncounterFormation const* formation);
    // Creates and places the parameters of all ships of a formation. blocks is empty when there
    // is no place for it.
    void SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                        EncounterFormation const* formation,
                        std::list<ContentNpcShipParams>* blocks);
    // Appends the parameters of each ship. The number of ships of a line is drawn between its
    // MinCount and MaxCount.
    void BuildFormationBlocks(EncounterFormation const* formation,
                              std::list<ContentNpcShipParams>* blocks, SystemZone const* zone,
                              ContentControllerID controllerID);
};
// All ships get a name and a reputation of the formation's faction.
void __cdecl NameFormationBlocks(std::list<ContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation);

// An encounter line of a zone.
struct ZoneEncounter : public EncounterParameters
{
    float Chance;                       // value 2 of the line

    ZoneEncounter(EncounterParameters const& parameters, float chance)
        : EncounterParameters(parameters)
        , Chance(chance)
    {
    }
};
