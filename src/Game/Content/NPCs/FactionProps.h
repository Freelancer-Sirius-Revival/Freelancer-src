// What Content knows about each faction: properties and names (missions\faction_prop.ini), goods
// (equipment\commodities_per_faction.ini) and how its reputation changes affect others
// (missions\empathy.ini).
//
// Retail: Content.dll.

#pragma once

#include "Common/Costume.h"
#include "Common/Watchable.h"
#include "Common/Reputation.h"

#include <list>
#include <map>
#include <vector>

class INIReader;

namespace pub
{
namespace Controller
{
struct TimerExpired;
}
}

enum FactionScanLevel
{
    SCAN_LEVEL_LOW = 0,
    SCAN_LEVEL_MEDIUM = 1,
    SCAN_LEVEL_HIGH = 2
};

struct FactionScanCargo
{
    GameArchetypeID Archetype;
    FactionScanLevel Level;
};

// jump_preference
enum FactionJumpPreference
{
    FACTION_JUMP_ANY = 0,
    FACTION_JUMP_GATE = 1,
    FACTION_JUMP_HOLE = 2
};

// legality
enum FactionLegality
{
    FACTION_LEGALITY_UNSET = 0,
    FACTION_LEGALITY_LAWFUL = 1,
    FACTION_LEGALITY_UNLAWFUL = 2
};

// A [FactionProps] section.
struct CFactionProps : public CCommReferrable
{
    CFactionProps();

    // Also fills g_FactionGroups with the groups that have a section.
    static void __cdecl LoadFactionProps(INIReader* reader);

    static void __cdecl LoadFactionGoods(INIReader* reader);

    std::vector<unsigned int> NpcShips;             // npc_ship
    FactionJumpPreference JumpPreference;
    std::vector<FactionScanCargo> ScanForCargo;    // scan_for_cargo
    float ScanChance;
    bool ScanAnnounce;
    std::vector<TradeGoodID> MarketGoods;
    std::vector<unsigned int> AssassinateTargets;
    FactionLegality Legality;
    // nickname_plurality
    bool SingularNickname;
    // formation: name in the encounter files, then the formation. The first line for a name
    // counts.
    std::map<unsigned int, unsigned int> Formations;
    std::vector<Costume> SpaceCostumes;
    std::vector<unsigned int> Voices;
    int McCostume;

    bool GetFormation(unsigned int key, unsigned int* out) const;

    // Draws a costume of this gender. False when there is none.
    bool PickSpaceCostume(int gender, Costume* out) const;

    // Draws a voice that has all bits of roles. False when there is none.
    bool PickVoice(unsigned int roles, unsigned int* out) const;

    // Draws by the number of male and female voices. False without a voice.
    bool PickGender(CostumeGender* out) const;
};

// Resource ids, both ends included.
struct FactionNameRange
{
    int First;
    int Last;
};

// All ranges of one key.
struct FactionNameList
{
    FactionNameList();

    // Without a second value the range has one name.
    void AddRange(INIReader const* reader);

    // index must be below Count.
    int GetName(unsigned int index) const;

    bool IsEmpty() const;

    int Count;
    bool MissingReported;
    std::vector<FactionNameRange> Ranges;
};

struct FactionNameUse
{
    int Name;
    int UseCount;
};

// A pair of names that ships use at the moment.
struct FactionNamePairUse
{
    int First;
    int Second;
    int UseCount;
};

struct FactionNamePair
{
    int First;
    int Second;
};

// The names a faction gives its pilots, large ships and formations.
struct FactionNames
{
    FactionNames();

    // Returns false also for the keys affiliation, large_ship_desig and rank_desig, which it
    // reads.
    bool ReadINIValue(INIReader* reader);

    int GetLargeShipDesig() const;
    unsigned int GetShortGroupName() const;
    unsigned int GetNameID(int index) const;
    unsigned int GetRankDesig(int level) const;

    // outFirst can be null; 1 then stands for the first name. False, with a random name, when
    // all are in use. With reserve the name counts as used until it is released.
    bool PickPilotName(int* outFirst, int* outLast, CostumeGender gender, bool reserve);

    // The number is 0 to 19. False, with a random pair, when all are in use.
    bool PickFormationDesig(int* outDesig, int* outNumber, bool reserve);

    // False, with a random name, when all are in use.
    bool PickLargeShipName(int* outName, bool reserve);
    bool HasLargeShipNames() const { return !m_LargeShipNames.IsEmpty(); }

    void AddFormationDesigUse(int desig, int number);

    // Without immediate the name is released after 30 seconds.
    void ReleasePilotName(int first, int last, bool immediate);
    void ReleaseLargeShipName(int name, bool immediate);
    void ReleaseFormationDesig(int desig, int number, bool immediate);

    // Release the name that waits the longest.
    void ReleaseFirstPendingPilotName();
    void ReleaseFirstPendingLargeShipName();
    void ReleaseFirstPendingFormationDesig();

    FactionNameList const& GetMaleFirstNames() const { return m_MaleFirstNames; }
    void SetNameID(int index, unsigned int value) { m_NameIDs[index] = value; }

private:
    // Draws from all names, used or not. key is the name of the list in [FactionProps].
    int DrawName(FactionNameList& names, char const* key);

    ReputationGroupID m_Group;                       // affiliation
    FactionNameList m_FemaleFirstNames;
    FactionNameList m_MaleFirstNames;
    FactionNameList m_LastNames;
    FactionNameList m_FormationDesigs;
    FactionNameList m_LargeShipNames;
    int m_LargeShipDesig;
    unsigned int m_ShortGroupName;
    unsigned int m_RankDesig[3];
    // By GuideType: "Convoy", "Patrol" or "Raiders", 0 for none.
    unsigned int m_NameIDs[8];
    int m_RankThreshold[2];                           // first level of the next designation
    std::vector<FactionNameUse> m_LargeShipNameUses;
    std::vector<FactionNamePairUse> m_PilotNameUses;
    std::vector<FactionNamePairUse> m_FormationDesigUses;
    std::list<FactionNamePair> m_PendingPilotNames;
    std::list<int> m_PendingLargeShipNames;
    std::list<FactionNamePair> m_PendingFormationDesigs;
};

typedef std::map<ReputationGroupID, CFactionProps> FactionPropsMap;
typedef std::map<ReputationGroupID, FactionNames> FactionNamesMap;

// empathy_rate: how much of a reputation change also applies to another group.
struct FactionEmpathyRate
{
    ReputationGroupID Group;
    float Rate;
};

enum FactionEmpathyEvent
{
    FACTION_EVENT_OBJECT_DESTRUCTION = 0,
    FACTION_EVENT_RANDOM_MISSION_SUCCESS = 1,
    FACTION_EVENT_RANDOM_MISSION_FAILURE = 2,
    FACTION_EVENT_RANDOM_MISSION_ABORTION = 3
};

struct FactionEmpathy
{
    std::vector<FactionEmpathyRate> EmpathyRates;  // lowest rate first
    float EventRates[4];                            // by FactionEmpathyEvent
};

typedef std::map<ReputationGroupID, FactionEmpathy> FactionEmpathyMap;

extern FactionPropsMap g_FactionProps;
extern FactionNamesMap g_FactionNames;
extern FactionEmpathyMap g_FactionEmpathy;
extern std::vector<ReputationGroupID> g_FactionGroups;

void __cdecl LoadFactionEmpathy(char const* relativePath);

void __cdecl UnloadFactionProps();

void __cdecl UnloadFactionEmpathy();

CFactionProps* __cdecl GetFactionProps(ReputationGroupID group);

FactionNames* __cdecl GetFactionNames(ReputationGroupID group);

// Releases the name for which the timer was set.
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer);

std::vector<ReputationGroupID>* __cdecl GetFactionGroups();

// The new reputation is limited (by default to -0.9 .. 0.9). With empathy, the groups in the
// empathy list of group change too.
void __cdecl ApplyFactionReputationChange(int vibeHandle, float delta, ReputationGroupID group,
                                          bool empathy);

// Groups with a negative rate, lowest first; -1 fills the rest. out stays as it is when group has
// no list.
void __cdecl GetFactionHostileGroups(ReputationGroupID group, ReputationGroupID* out, unsigned int count);

// 0 when group has no list.
float __cdecl GetFactionEventRate(ReputationGroupID group, FactionEmpathyEvent event);
