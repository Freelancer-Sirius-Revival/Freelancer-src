// The random mission generator: the vignette tree of VignetteParams.ini, the difficulty and
// money tables, the path through the tree and the building of the offer.
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionDB.h"
#include "RandomMissionOffer.h"
#include "RandomMissionRuntime.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"

#include <cstdio>
#include <list>
#include <map>
#include <memory>
#include <vector>

class INIReader;
struct FmtStr;
struct RmSolarFormation;
struct CSystemInfo;

// A random formation whose mandatory slot types are all in spawnTypes and that has a slot for
// each type of spawnTypes. Null for none.
RmSolarFormation* __cdecl PickSolarFormation(std::vector<RmSolarType> const& spawnTypes);

// The smallest named zone at the position. Without one the number of the nav map cell (row +
// column * 8 + 1).
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const& position);

void __cdecl LoadNpcRankToDifficulty(INIReader* reader);

unsigned int __cdecl RmDifficultyToMoney(float difficulty);

// Above 100 the amount keeps two digits, and with a first digit below 5 also a third digit of 0
// or 5.
unsigned int __cdecl RoundRmMoney(unsigned int amount);

struct CRmAllGroupsEnumerator : public pub::Reputation::CEnumerator
{
    bool Enumerated = false;
private:
    std::vector<ReputationGroupID> m_Groups;

public:
    bool Execute(ReputationGroupID groupID) override;

    std::vector<ReputationGroupID> const& GetGroups() const { return m_Groups; }
};

struct CRmDifficultyWindow
{
private:
    float m_Min;
    float m_Max;

public:
    CRmDifficultyWindow();
    CRmDifficultyWindow(float minValue, float maxValue);
    virtual ~CRmDifficultyWindow();
    virtual bool IsInRange(float difficulty) const;
    virtual bool Overlaps(CRmDifficultyWindow const* other) const;
    virtual void Parse(INIReader* reader);
    virtual void Set(float minValue, float maxValue);

    float GetMin() const { return m_Min; }
    float GetMax() const { return m_Max; }

    bool Equals(CRmDifficultyWindow const* other) const;
    void Add(CRmDifficultyWindow const* other);
};

struct CRmDifficultyWindowList
{
    std::list<CRmDifficultyWindow> Windows;

    virtual ~CRmDifficultyWindowList();
    void AddUnique(CRmDifficultyWindow const* window);
    void PushBack(CRmDifficultyWindow const* window);

};

// The "singular" and "plural" words of an offer_text entry.
enum RmOfferTextForm
{
    RM_OFFER_TEXT_SINGULAR = 1,
    RM_OFFER_TEXT_PLURAL = 2,
    RM_OFFER_TEXT_DEFAULT = 3
};

struct RmOfferTextEntry
{
    int StrID;
    RmOfferTextForm Form;
    std::vector<RmTextParam> Params;

    RmOfferTextEntry();
};

// An "offer_text" line.
class IRmTextParamSource;
struct CRmOfferText
{
private:
    bool m_Append;                               // "append" or "replace"
    std::vector<RmOfferTextEntry> m_Entries;

public:
    CRmOfferText();
    virtual void Parse(INIReader* reader);
    virtual bool IsEmpty() const;
    // Appends every entry whose form fits. The flags say whether the names of the two factions
    // are singular ([FactionProps]).
    virtual void Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                       IRmTextParamSource* source) const;

    bool IsAppend() const { return m_Append; }
};

// The "objective_text" lines, with an RmObjectiveKey as key.
struct CRmObjectiveText
{
    std::map<int, CRmParamText> Texts;

    virtual void Parse(INIReader* reader, unsigned int index);
};

struct RmCommLine
{
    RmCommTarget Speaker;
    FixedString<0x40> Text;

    RmCommLine();
};

// A "comm_sequence" line.
struct RmCommSequence
{
    RmCommTrigger Trigger;
    RmCommTarget Target;
    // Seconds; the delay is a random value between the two.
    float MinDelay;
    float MaxDelay;
    std::vector<RmCommLine> Lines;

    RmCommSequence();
    void Parse(INIReader* reader);
};

// The keys that decide about the mission.
struct CRmVignetteParams
{
    float Weight;
    std::vector<CRmOfferText> OfferTexts;
    CRmObjectiveText ObjectiveText;
    CRmParamText FailureText;
    CRmParamText RewardText;
    CRmDifficultyWindow Difficulty;
    std::vector<ReputationGroupID> OfferGroups;
    std::vector<ReputationGroupID> HostileGroups;
    std::vector<RmCommSequence> CommSequences;
    // VIGNETTE_ZONE_* bits; all three without the key.
    unsigned int AllowableZoneTypes;

    CRmVignetteParams();
    virtual ~CRmVignetteParams();
    virtual bool ParseKey(INIReader* reader);

};

// FirstChildChance of a node whose children are equally likely.
constexpr float UNIFORM_CHILD_CHANCE = -1.0f;

unsigned int const NO_NODE_ID = 0xffffffff;

// One [DecisionNode], [DocumentationNode] or [DataNode].
struct CRmVignetteNode
{
    IDString Nickname;                         // "nickname" or "documentation"
    unsigned int NodeID;
    std::vector<unsigned int> Parents;          // filled by CRandomMissionGenerator::Link
    std::vector<unsigned int> Children;
    bool Implemented;
    // The sums of the difficulty windows along the paths to this node.
    CRmDifficultyWindowList Windows;
    CRmVignetteParams Params;
    // The chance of the first child on a path; -1 makes the children equally likely. No key
    // sets it.
    float FirstChildChance;

    CRmVignetteNode();
    virtual void Load(INIReader* reader);
    bool ParseCommonKey(INIReader* reader);
};

// What BuildOffer builds an offer from.
struct RmOfferQuery
{
    ReputationGroupID OfferGroup;
    ReputationGroupID EnemyGroup;
    int Reward;
    float RepReward;
    float RepHit;
    UniverseBaseID OfferBase;
    float Difficulty;
    SpaceZoneID ObjectiveZone;
    Vector ObjectivePos;
    GameClientID PlayerID;
    StarSystemID DestSys;

    RmOfferQuery();
};

struct CRmTreePath;

class CRmOffer;
class CRmVignetteOffer;
class CRmSolarComponent;
class CRmShipComponent;
class CRmTargetShipComponent;
struct RmKillableSolar;
struct RmSolarSpawn;

struct RmShipSize
{
    float Difficulty = 0.0f;                    // of the whole formation
    int Level = 0;                              // NPC level
    int Count = 0;                              // 0 when nothing fits
};

// What BuildRmShipGroup builds a group from.
struct RmShipBlock
{
    bool Required = false;                     // must spawn before the mission can succeed
    // The first ship is the target and gets the target's name.
    bool FirstShipIsTarget = false;
    // Every ship is a target.
    bool KillAllShips = false;
    bool ClearPriorTargets = false;            // the targets before it need not be killed any more
    // The first ship carries critical loot. Without it the group can have bonus loot.
    bool DropsCriticalLoot = false;
    RmShipSize Size;
    RmCriticalLootMode CriticalLootMode = RM_CRITICAL_LOOT_NONE;
    RmSpawnTriggerMode SpawnTriggerMode = RM_SPAWN_DEFAULT;
    int SpawnTriggerParam = -1;                 // seconds or number of ships
};

// A weighted pick from the formation sizes that come closest to the difficulty. Sets out->Count
// to 0 when none fits.
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, ReputationGroupID faction);

struct RmShipGroup;
struct RmLootSpawn;
struct NpcNameParams;

// Adds the ships to the group, at most as many as the faction's "fighters" formation has
// places. The first ship gets the loot and the values named first. With matchLevel the level of
// the ships must not differ by more than one.
bool __cdecl BuildRmShips(RmShipGroup* group, ReputationGroupID groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, RmShipKind firstShipKind,
                          RmShipKind otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel);

// Adds a group of the offering faction when friendly is set, else of the hostile faction.
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const& position,
                              bool friendly, NpcNameParams* targetName);

// A path filter collects what the nodes of a path ask for and creates the offer.
// BuildOfferFromPath replaces it by the object of Specialize once the mission type is known.
struct CRmPathFilter
{
private:
    bool m_RandomMission = false;
    bool m_DestroySolars = false;
    bool m_Assassinate = false;
    bool m_DestroyShips = false;
    bool m_LootItem = false;

public:
    virtual ~CRmPathFilter() = default;
    virtual bool HasMissionType() const;
    virtual bool ApplyNode(CRmVignetteNode const* node, bool bit);
    // The filter for the mission type, null when there is none.
    virtual std::unique_ptr<CRmPathFilter> Specialize() const;
    virtual bool CreateOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer);
    virtual bool SupportsTextParam(int param) const;
};

// Each flag is set by the node of that name.
struct CRmDestroySolarsFilter : CRmPathFilter
{
private:
    bool m_BigSolar = false;
    bool m_PkBigSolar = false;
    bool m_DefensiveSolars = false;
    bool m_PkDefensiveSolars = false;
    bool m_Cavalry = false;
    bool m_HostileShips = false;
    bool m_PkHostileShips = false;
    bool m_HostileShipsAtInstallation = false;
    bool m_HostileShipsAfter30S = false;
    bool m_HostileWaves = false;
    bool m_FriendlyShips = false;
    bool m_FriendlyShipsAtInstallation = false;
    bool m_FriendlyShipsAfter30S = false;
    bool m_FriendlyWaves = false;

public:
    CRmDestroySolarsFilter() = default;
    explicit CRmDestroySolarsFilter(CRmPathFilter const& base);
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, bool bit) override;
    std::unique_ptr<CRmPathFilter> Specialize() const override;
    bool CreateOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer) override;
    bool SupportsTextParam(int param) const override;

    // False without a fitting formation or solar.
    bool FillSolarSpawns(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    // Fills the formation's slots until the difficulty is used up.
    void SpawnSolars(RmOfferQuery const* query, ReputationGroupID enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const& entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

// The filter after a "cavalry" node. No later node changes it, and all its flags are off.
struct CRmCavalryFilter : CRmDestroySolarsFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, bool bit) override;
};

// The index of a flag, named after the node that sets it.
enum RmAssassinateNode
{
    RM_ASN_ASSASSINATE_SHIP = 0,
    RM_ASN_ASSASSINATE_SOLAR,
    RM_ASN_TARGET_DROPS_CRITICAL_LOOT,
    RM_ASN_BRING_BACK_LOOT,
    RM_ASN_TRACTOR_IN_LOOT,
    RM_ASN_DESTROY_LOOT,
    RM_ASN_TARGET_SPAWNS_WITH_WAVE,
    RM_ASN_PRE_BATTLE,
    RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE,
    RM_ASN_PRE_BATTLE_NON_TARGET_WAVE,
    RM_ASN_PRE_BATTLE_WAVE_RUNS,
    RM_ASN_PK_PRE_BATTLE_WAVE,
    RM_ASN_TARGET_RUNS_TO_MAIN_BATTLE,
    RM_ASN_MAIN_BATTLE,
    RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE,
    RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE,
    RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE,
    RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS,
    RM_ASN_CONTINUOUS_REENFORCEMENTS,
    RM_ASN_PK_ALL_SHIPS,
    RM_ASN_PRE_BATTLE_WAVE1,
    RM_ASN_PRE_BATTLE_WAVE2,
    RM_ASN_MAIN_BATTLE_WAVE1,
    RM_ASN_MAIN_BATTLE_WAVE2,
    RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE,
    RM_ASN_FRIENDLY_SHIPS_AFTER30S,
    RM_ASN_FRIENDLY_SHIPS_COME_IN_TO_WHOOP_UP,
    RM_ASN_NODE_COUNT
};

struct CRmAssassinateFilter : CRmPathFilter
{
private:
    bool m_Flags[RM_ASN_NODE_COUNT] = {};

public:
    explicit CRmAssassinateFilter(CRmPathFilter const& base);
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, bool bit) override;
    std::unique_ptr<CRmPathFilter> Specialize() const override;
    bool CreateOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer) override;
    bool SupportsTextParam(int param) const override;

    // Places the target's ships in a ring around the objective.
    bool FillTargetShips(RmOfferQuery const* query, CRmTargetShipComponent* targetShips,
                         float share, NpcNameParams* targetName) const;
    // The solars and ships of the main battle.
    bool FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships, float share,
                        CRmSolarComponent* solars, NpcNameParams* targetName) const;
    // The waves of a main battle in which all hostile ships are targets.
    bool FillKillAllShipGroups(RmOfferQuery const* query, CRmShipComponent* ships,
                               float share) const;
    // False without a fitting formation or solar.
    bool FillDefensiveSolars(RmOfferQuery const* query, CRmSolarComponent* solars) const;
    void SpawnSolars(RmOfferQuery const* query, ReputationGroupID enemyGroup, float difficulty,
                     RmSolarFormation* formation,
                     std::vector<std::pair<RmKillableSolar*, float>> const& entries,
                     std::list<RmSolarSpawn>* outSolars) const;
};

extern char const* const RM_ASSASSINATE_NODE_NAMES[RM_ASN_NODE_COUNT];

// These two mission types never get an offer.
struct CRmDestroyShipsFilter : CRmPathFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, bool bit) override;
};

struct CRmLootItemFilter : CRmPathFilter
{
    bool HasMissionType() const override;
    bool ApplyNode(CRmVignetteNode const* node, bool bit) override;
};

struct CRandomMissionGenerator
{
private:
    bool m_Loaded;
    bool m_Linked;
    unsigned int m_RootNodeID;
    std::vector<unsigned int> m_LeafNodeIDs;      // the nodes with an offer
    std::map<unsigned int, CRmVignetteNode> m_Nodes; // by node id

public:
    CRandomMissionGenerator();
    virtual ~CRandomMissionGenerator();
    virtual void Load(INIReader* reader);
    virtual void Unload();
    virtual bool BuildOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer,
                            CRmTreePath* outPath);

    void Link();
    void DisableChildren(std::vector<unsigned int> const& childIDs);
    void PropagateDifficultyWindows(unsigned int nodeID);

    unsigned int PickOfferNode(RmOfferQuery const* query);
    bool ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID, float difficulty,
                        ReputationGroupID offerGroup);
    void CollectTreePaths(std::vector<CRmTreePath>* outPaths, unsigned int nodeID,
                          CRmDifficultyWindow window, ReputationGroupID offerGroup);
    // From the root to the last node of the path.
    std::vector<CRmVignetteNode const*> NodesOnPath(CRmTreePath const& path) const;
    CRmTreePath* PickTreePath(std::vector<CRmTreePath>* paths);
    bool BuildOfferFromPath(CRmTreePath const* path, RmOfferQuery const* query,
                            RefHandle<CRmOffer>* outOffer);
    // Adds the comm sequences of the nodes on the path to the offer.
    void BuildCommSequences(CRmTreePath const* path, RefHandle<CRmOffer> offer);
    // Adds the texts and objectives of the nodes on the path to the offer. source gives the
    // values of the text parameters.
    void BuildOfferTexts(RmOfferQuery const* query, CRmTreePath const* path,
                         CRmPathFilter* filter, CRmOffer* source, RefHandle<CRmOffer>* outOffer);
    // Adds one objective per text to the offer.
    void BuildObjectives(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer,
                         CRmObjectiveText const* texts, CRmPathFilter* filter);
};

// Picks a path through the vignette tree and builds the offer from it. False when no offer fits
// the query.
bool BuildRmOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer, CRmTreePath* outPath);
