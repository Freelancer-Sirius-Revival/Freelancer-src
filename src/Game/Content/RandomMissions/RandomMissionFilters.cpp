// The path filters of the random mission generator, one per mission type, and the ship groups and
// solars of the offers they create. Declared in RandomMissionGen.h.
//
// Retail: Content.dll.

#include "RandomMissionGen.h"

#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionDB.h"
#include "RandomMissionMachine.h"
#include "NPCs/Cargo.h"
#include "Encounters/EncounterParameters.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "NPCs/NpcNames.h"
#include "NPCs/NpcArchetypes.h"
#include "NPCs/PilotPersonalities.h"
#include "RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Common/DecompExtended.h"
#include "Decomp/TextBuffer.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <stdlib.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // SpawnTriggerParam of a follow-up group: it spawns when this many ships of the groups
    // before it are left.
    constexpr int FOLLOW_UP_SHIPS_LEFT = 1;
    // Seconds.
    constexpr int HOSTILE_WAVE_DELAY = 240;
    // The target's group gets this much more difficulty than the other groups.
    constexpr float TARGET_GROUP_SHARE_FACTOR = 1.5f;
} // namespace

// Variables local to this file. They are built before the generator in RandomMissionGen.cpp, whose
// constructor fills them.
namespace
{
    // The difficulty of one ship, of two ships and so on, by the rank of the pilots.
    std::map<int, std::vector<float>> s_RmNpcRankToDifficulty;
} // namespace

// A random one of the first 64 formations that fit: each mandatory slot type is requested, and
// each requested type has a slot.
// Retail: 0x06f97d90
RmSolarFormation* __cdecl PickSolarFormation(std::vector<RmSolarType> const& spawnTypes)
{
    int const MAX_CANDIDATES = 64;
    RmSolarFormation* candidates[MAX_CANDIDATES];
    int candidateCount = 0;

    std::map<unsigned int, RmSolarFormation>* formations = GetSolarFormations();
    std::map<unsigned int, RmSolarFormation>::iterator it = formations->begin();
    if (it == formations->end())
        return nullptr;

    for (; it != formations->end(); ++it)
    {
        RmSolarFormation* formation = &it->second;
        std::vector<RmSolarType> mandatory;
        std::vector<RmSolarType> optional;
        formation->CollectMandatorySlotTypes(&mandatory);
        formation->CollectOptionalSlotTypes(&optional);

        bool matches = true;
        for (RmSolarType type : mandatory)
        {
            if (std::find(spawnTypes.begin(), spawnTypes.end(), type) == spawnTypes.end())
            {
                matches = false;
                break;
            }
        }
        if (matches)
        {
            for (RmSolarType type : spawnTypes)
            {
                if (std::find(mandatory.begin(), mandatory.end(), type) != mandatory.end())
                    continue;
                if (std::find(optional.begin(), optional.end(), type) == optional.end())
                {
                    matches = false;
                    break;
                }
            }
        }
        if (!matches)
            continue;

        candidates[candidateCount] = formation;
        ++candidateCount;
        if (candidateCount == MAX_CANDIDATES)
            break;
    }

    if (candidateCount <= 0)
        return nullptr;

    return candidates[RandomIndex(candidateCount)];
}

// "NPCRank = rank, difficulty of one ship, of two ships, ...". A second line for a rank adds to
// the first.
// Retail: 0x06f98540
void __cdecl LoadNpcRankToDifficulty(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RankAndFormationSizeToDifficulty"))
            continue;
        while (reader->ReadValue())
        {
            if (!reader->IsValue("NPCRank"))
                continue;

            int rank = reader->GetValueInt(0);
            s_RmNpcRankToDifficulty.insert(std::make_pair(rank, std::vector<float>()));
            std::vector<float>& difficulties = s_RmNpcRankToDifficulty[rank];
            for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                difficulties.push_back(reader->GetValueFloat(index));
        }
    }
}

// random_mission is no mission type of its own.
// Retail: 0x06f9a170
bool CRmPathFilter::HasMissionType() const
{
    return m_DestroySolars || m_Assassinate || m_DestroyShips || m_LootItem;
}

// Only the first child of a node sets its flag.
// Retail: 0x06f9a1a0
bool CRmPathFilter::ApplyNode(CRmVignetteNode const* node, bool bit)
{
    if (!bit)
        return false;
    IDString const& nickname = node->Nickname;
    if (nickname.ID == CreateID("random_mission"))
    {
        m_RandomMission = true;
        return true;
    }
    if (nickname.ID == CreateID("destroy_solars_mission"))
    {
        m_DestroySolars = true;
        return true;
    }
    if (nickname.ID == CreateID("assassinate_mission"))
    {
        m_Assassinate = true;
        return true;
    }
    if (nickname.ID == CreateID("destroy_ships_mission"))
    {
        m_DestroyShips = true;
        return true;
    }
    if (nickname.ID == CreateID("loot_item_mission"))
    {
        m_LootItem = true;
        return true;
    }
    return false;
}

// Retail: 0x06f9a270
std::unique_ptr<CRmPathFilter> CRmPathFilter::Specialize() const
{
    if (m_DestroySolars)
        return std::make_unique<CRmDestroySolarsFilter>(*this);
    if (m_Assassinate)
        return std::make_unique<CRmAssassinateFilter>(*this);
    if (m_DestroyShips)
        return std::make_unique<CRmDestroyShipsFilter>();
    if (m_LootItem)
        return std::make_unique<CRmLootItemFilter>();
    return nullptr;
}

// Retail: 0x06f9a430
bool CRmPathFilter::SupportsTextParam(int param) const
{
    unsigned int const index = (unsigned int)param - RM_TEXT_PARAM_OFFER_GROUP;
    if (index > RM_TEXT_PARAM_TARGET_ZONE - RM_TEXT_PARAM_OFFER_GROUP)
        return false;
    return index <= RM_TEXT_PARAM_BIG_SOLAR - RM_TEXT_PARAM_OFFER_GROUP ||
           index >= RM_TEXT_PARAM_FACTION_HIT - RM_TEXT_PARAM_OFFER_GROUP;
}

CRmDestroySolarsFilter::CRmDestroySolarsFilter(CRmPathFilter const& base)
    : CRmPathFilter(base)
{
}

// Retail: 0x06f06190
bool CRmDestroySolarsFilter::HasMissionType() const
{
    return m_Cavalry;
}

// Retail: 0x06f9a470
bool CRmDestroySolarsFilter::ApplyNode(CRmVignetteNode const* node, bool bit)
{
    constexpr int NODE_COUNT = 14;
    static char const* const names[NODE_COUNT] = {
        "big_solar", "pk_big_solar", "defensive_solars", "pk_defensive_solars", "cavalry",
        "hostile_ships", "pk_hostile_ships", "hostile_ships_at_installation",
        "hostile_ships_after_30_s", "hostile_waves", "friendly_ships",
        "friendly_ships_at_installation", "friendly_ships_after_30_s", "friendly_waves",
    };
    bool* const flags[NODE_COUNT] = {
        &m_BigSolar, &m_PkBigSolar, &m_DefensiveSolars, &m_PkDefensiveSolars, &m_Cavalry,
        &m_HostileShips, &m_PkHostileShips, &m_HostileShipsAtInstallation,
        &m_HostileShipsAfter30S, &m_HostileWaves, &m_FriendlyShips,
        &m_FriendlyShipsAtInstallation, &m_FriendlyShipsAfter30S, &m_FriendlyWaves,
    };

    if (!bit)
        return false;
    IDString const& nickname = node->Nickname;
    for (int index = 0; index < NODE_COUNT; ++index)
    {
        if (nickname.ID == CreateID(names[index]))
        {
            *flags[index] = true;
            return true;
        }
    }
    if (nickname.ID == CreateID("branch"))
        return true;
    return false;
}

// Retail: 0x06f9a690
std::unique_ptr<CRmPathFilter> CRmDestroySolarsFilter::Specialize() const
{
    if (!m_Cavalry)
        return nullptr;
    return std::make_unique<CRmCavalryFilter>();
}

// Retail: 0x06f9abe0
bool CRmDestroySolarsFilter::SupportsTextParam(int param) const
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
        return false;
    case RM_TEXT_PARAM_OTHER_SOLAR:
        return m_PkBigSolar;
    case RM_TEXT_PARAM_CRITICAL_LOOT:
        return m_PkDefensiveSolars;
    case 22:
        return m_PkHostileShips;
    case 24:
        return !m_PkHostileShips;
    default:
        return CRmPathFilter::SupportsTextParam(param);
    }
}

// Retail: 0x06ea1480
bool CRmCavalryFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmCavalryFilter::ApplyNode(CRmVignetteNode const* /*Node*/, bool /*Bit*/)
{
    return false;
}

// Retail: 0x06ea1480
bool CRmDestroyShipsFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmDestroyShipsFilter::ApplyNode(CRmVignetteNode const* /*Node*/, bool /*Bit*/)
{
    return false;
}

// Retail: 0x06ea1480
bool CRmLootItemFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmLootItemFilter::ApplyNode(CRmVignetteNode const* /*Node*/, bool /*Bit*/)
{
    return false;
}

// In the order of RmAssassinateNode.
char const* const RM_ASSASSINATE_NODE_NAMES[RM_ASN_NODE_COUNT] = {
    "assassinate_ship", "assassinate_solar", "target_drops_critical_loot", "bring_back_loot",
    "tractor_in_loot", "destroy_loot", "target_spawns_with_wave", "pre_battle",
    "target_spawns_at_pre_battle", "pre_battle_non_target_wave", "pre_battle_wave_runs",
    "pk_pre_battle_wave", "target_runs_to_main_battle", "main_battle",
    "defensive_solars_at_main_battle", "target_spawns_at_main_battle",
    "main_battle_non_target_wave", "wave_just_after_main_battle_starts",
    "continuous_reenforcements", "pk_all_ships", "pre_battle_wave_1", "pre_battle_wave_2",
    "main_battle_wave_1", "main_battle_wave_2", "friendly_ships_at_main_battle",
    "friendly_ships_after_30_s", "friendly_ships_come_in_to_whoop_up",
};

// Retail: 0x06f9b390
CRmAssassinateFilter::CRmAssassinateFilter(CRmPathFilter const& base)
    : CRmPathFilter(base)
{
}

// Retail: 0x06ea1480
bool CRmAssassinateFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9b3f0
bool CRmAssassinateFilter::ApplyNode(CRmVignetteNode const* node, bool bit)
{
    if (!bit)
        return false;
    IDString const& nickname = node->Nickname;
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
    {
        if (nickname.ID == CreateID(RM_ASSASSINATE_NODE_NAMES[index]))
        {
            m_Flags[index] = true;
            return true;
        }
    }
    if (nickname.ID == CreateID("branch"))
        return true;
    return false;
}

// Retail: 0x06ea1450
std::unique_ptr<CRmPathFilter> CRmAssassinateFilter::Specialize() const
{
    return nullptr;
}

// Retail: 0x06f9ba50
bool CRmAssassinateFilter::SupportsTextParam(int param) const
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
    case RM_TEXT_PARAM_BIG_SOLAR:
    case 19:
        return m_Flags[RM_ASN_PRE_BATTLE];
    case 20:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE];
    case RM_TEXT_PARAM_OTHER_SOLAR:
    case RM_TEXT_PARAM_CRITICAL_LOOT:
    case 21:
    case 24:
        return false;
    case 22:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE] && m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE];
    case 23:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
    default:
        return CRmPathFilter::SupportsTextParam(param);
    }
}

// Types and helpers local to this file.
namespace
{
    constexpr int RM_FORMATION_SIZE_WEIGHTS = 32;

    // The weight of each formation size, indexed by the number of ships. A larger formation has
    // the weight 0.
    int s_RmFormationSizeWeightsSp[RM_FORMATION_SIZE_WEIGHTS] = {0, 0, 3, 9, 6, 2, 1, 1, 1};
    unsigned int s_RmFormationSizeWeightCountSp = 9;
    int s_RmFormationSizeWeightsMp[RM_FORMATION_SIZE_WEIGHTS] = {0, 0, 2, 3, 9, 6, 4, 2, 1};
    unsigned int s_RmFormationSizeWeightCountMp = 9;

    // The largest distance of the assassination target's ships from the objective.
    float s_RmAssassinateTargetDistance = 6000.0f;

    // The class of the ships ([RandomMission] npc_ship_class).
    char s_RmNpcShipClass[0x40] = "class_fighter";

    const DecompExtended::Key RANDOM_MISSION_GEN_KEYS[] = {
        DecompExtended::IntList("RandomMission", "formation_size_weights_sp",
                              s_RmFormationSizeWeightsSp, &s_RmFormationSizeWeightCountSp,
                              "0, 0, 3, 9, 6, 2, 1, 1, 1", DecompExtended::SIDE_SERVER,
                              "weight per ship count",
                              "Relative weights for single-player formation sizes, starting "
                              "at zero ships. Larger sizes than the list covers are excluded. "
                              "npcranktodiff.ini limits the available sizes by rank.")
            .Range(0.0, 1000000.0),
        DecompExtended::IntList("RandomMission", "formation_size_weights_mp",
                              s_RmFormationSizeWeightsMp, &s_RmFormationSizeWeightCountMp,
                              "0, 0, 2, 3, 9, 6, 4, 2, 1", DecompExtended::SIDE_SERVER,
                              "weight per ship count",
                              "Relative weights for multiplayer formation sizes, starting "
                              "at zero ships. The server excludes sizes beyond the list.")
            .Range(0.0, 1000000.0),
        DecompExtended::Float("RandomMission", "assassinate_target_distance",
                            &s_RmAssassinateTargetDistance, 6000.0f, DecompExtended::SIDE_SERVER,
                            "m",
                            "Greatest distance from the objective at which an assassination "
                            "mission's target ships are placed; the least is 500 m less.")
            .AtLeast(500.0),
        DecompExtended::Text("RandomMission", "npc_ship_class", s_RmNpcShipClass, "class_fighter",
                           DecompExtended::SIDE_SERVER,
                           "NPC ship class (npcships.ini) of the ships random missions spawn; its "
                           "ships need levels in npcranktodiff.ini."),
    };

    DecompExtended::Registration s_RandomMissionGenKeysRegistration(RANDOM_MISSION_GEN_KEYS);

    struct RmFormationSizeChoice
    {
        RmShipSize Size;
        float Weight;
    };

    // Makes the "Vignette_solar_%X" nicknames unique.
    unsigned int s_RmVignetteSolarCounter = 0;

    // From easy to hard; pilot_choices of KillableSolars.ini says how many of them a solar
    // uses.
    char const* const RM_SOLAR_PILOT_NAMES[RM_SOLAR_PILOT_COUNT] = {
        "pilot_rm_solar_easiest",
        "pilot_rm_solar_easy",
        "pilot_rm_solar_hard",
        "pilot_rm_solar_hardest",
    };
} // namespace

// The size is a weighted pick from the sizes that come closest to the difficulty, one for each
// NPC level the faction has. Count is 0 when none fits.
// Retail: 0x06f98780
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, ReputationGroupID faction)
{
    EncounterShip line;
    line.ShipClasses.push_back(CreateID(s_RmNpcShipClass));
    std::list<NpcShipArch*> archs;
    GetFactionShipLineArchs(faction, &line, &archs);

    int const MAX_NPC_LEVEL = 25;
    bool levels[MAX_NPC_LEVEL + 1] = {};
    for (NpcShipArch const* arch : archs)
    {
        int const level = arch->Level;
        if (level > 0 && level <= MAX_NPC_LEVEL)
            levels[level] = true;
    }

    int counts[MAX_NPC_LEVEL + 1];
    for (int level = 1; level <= MAX_NPC_LEVEL; ++level)
    {
        counts[level] = -1;
        if (!levels[level])
            continue;
        std::vector<float> const& diffs = s_RmNpcRankToDifficulty[level];
        for (unsigned int index = 0; index < diffs.size(); ++index)
        {
            if (diffs[index] <= difficulty)
                continue;

            if (index == 0)
                break;

            double const below = (double)difficulty - diffs[index - 1];
            double const above = (double)diffs[index] - difficulty;
            unsigned int const picked = (above < below) ? index : index - 1;
            counts[level] = (int)picked + 1;
            break;
        }
    }

    std::vector<RmFormationSizeChoice> choices;
    bool const singlePlayer = pub::SinglePlayer();
    int const* const weights =
        singlePlayer ? s_RmFormationSizeWeightsSp : s_RmFormationSizeWeightsMp;
    unsigned int const weightCount =
        singlePlayer ? s_RmFormationSizeWeightCountSp : s_RmFormationSizeWeightCountMp;
    for (int level = 1; level <= MAX_NPC_LEVEL; ++level)
    {
        int const count = counts[level];
        if (count < 1)
            continue;
        RmFormationSizeChoice choice;
        choice.Size.Difficulty = s_RmNpcRankToDifficulty[level][count - 1];
        choice.Size.Level = level;
        choice.Size.Count = count;
        choice.Weight = (unsigned int)count < weightCount ? (float)weights[count] : 0.0f;
        choices.push_back(choice);
    }

    if (!choices.empty())
    {
        float sum = 0.0f;
        for (unsigned int index = 0; index < choices.size(); ++index)
            sum += choices[index].Weight;
        if (sum != 0.0f)
        {
            float const target = (float)rand() * (1.0f / 32768.0f) * sum;
            float running = 0.0f;
            for (unsigned int index = 0; index < choices.size(); ++index)
            {
                running += choices[index].Weight;
                if (target <= running)
                {
                    *out = choices[index].Size;
                    return;
                }
            }
        }
    }
    out->Count = 0;
}

// Variables local to this file.
namespace
{
    // Makes the "Vignette_ship_%X" nicknames unique.
    unsigned int s_RmVignetteShipCounter = 0;

    std::set<ReputationGroupID> s_ReportedShipGroupFactions;

    // Logs once per faction.
    void LogShipGroupFaction(int line, ReputationGroupID faction, unsigned int formationID,
                             char const* problem)
    {
        if (!s_ReportedShipGroupFactions.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Faction 0x%08x (formation 0x%08x) %s; random missions with "
                "its ships are not offered\n",
                __FILE__, line, (unsigned int)faction, formationID, problem);
    }
} // namespace

// The group gets the faction's "fighters" formation, else its default one. No ships without
// [FactionProps] or without the formation.
// Retail: 0x06f97580
bool __cdecl BuildRmShips(RmShipGroup* group, ReputationGroupID groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, RmShipKind firstShipKind,
                          RmShipKind otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel)
{
    if (size.Count == 0)
        return false;

    unsigned int formationType = CreateID("fighters");
    CFactionProps const* const props = GetFactionProps(groupID);
    if (props == nullptr)
    {
        LogShipGroupFaction(__LINE__, groupID, group->Formation.ID,
                            "has no [FactionProps] in faction_prop.ini");
        return false;
    }
    props->GetFormation(formationType, &group->Formation.ID);
    Formation const* const formation = FindFormation(group->Formation.ID);
    if (formation == nullptr)
    {
        LogShipGroupFaction(__LINE__, groupID, group->Formation.ID,
                            "has a fighters formation, or without one the default "
                            "transport_liberty, that formations.ini does not define");
        return false;
    }
    int slotsLeft = (int)formation->Slots.size();

    EncounterShip classes;
    std::vector<unsigned int>& classIDs = classes.ShipClasses;
    unsigned int classID = CreateID(s_RmNpcShipClass);
    AppendUnique(&classIDs, classID);

    std::string const levelClass = "D" + std::to_string(size.Level == 0 ? 1 : size.Level);
    classID = CreateID(levelClass.c_str());
    AppendUnique(&classIDs, classID);

    NpcShipArch const* const arch = PickFactionShipLineArch(groupID, &classes, -1);
    if (arch == nullptr)
        return false;
    if (matchLevel)
    {
        if (size.Level == 0)
            return false;
        constexpr int MAX_LEVEL_OFFSET = 1;
        if (std::abs(arch->Level - size.Level) > MAX_LEVEL_OFFSET)
            return false;
    }

    CRmShipSpawn ship;
    bool const hasLoot = (loot != nullptr);
    ship.RandomName = true;
    ship.Npc.Affiliation = groupID;
    ship.Npc.NpcShipArch.ID = arch->Nickname.ID;
    bool first = true;
    for (int index = 0; index < size.Count; ++index)
    {
        int const slots = slotsLeft;
        --slotsLeft;
        if (slots <= 0)
            break;

        if (first)
        {
            first = false;
            if (hasLoot)
                ship.Loot.push_back(*loot);
            ship.TargetFlags = firstTargetFlags;
            ship.ShipKind = firstShipKind;
            if (firstShipKind == RM_SHIP_KIND_BIG)
            {
                ship.RandomName = false;
                ship.TargetName = targetName;
            }
        }
        else
        {
            ship.Loot.clear();
            ship.TargetFlags = otherTargetFlags;
            ship.ShipKind = otherShipKind;
            ship.RandomName = true;
            ship.TargetName = nullptr;
        }

        char nickname[0x20];
        FormatToBuffer(nickname, "Vignette_ship_%X", s_RmVignetteShipCounter);
        ++s_RmVignetteShipCounter;
        ship.Nickname = nickname;
        group->Ships.push_back(ship);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // What the two functions below have reported.
    std::set<std::pair<ReputationGroupID, int>> s_ReportedCriticalLoot;
    std::set<ReputationGroupID> s_ReportedBonusLoot;

    // The "type" word in VignetteCriticalLoot.ini.
    char const* CriticalLootModeName(RmCriticalLootMode mode)
    {
        switch (mode)
        {
        case RM_CRITICAL_LOOT_DESTROY:
            return "destroy";
        case RM_CRITICAL_LOOT_TRACTOR:
            return "tractor";
        case RM_CRITICAL_LOOT_RETURN:
            return "return";
        default:
            return "none";
        }
    }

    // Logs once per faction and mode.
    void LogMissingCriticalLoot(ReputationGroupID faction, RmCriticalLootMode mode)
    {
        if (!s_ReportedCriticalLoot.insert(std::make_pair(faction, mode)).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: VignetteCriticalLoot.ini has no [critical_loot] for faction "
                "0x%08x with type %s; random missions that need it are not offered\n",
                __FILE__, __LINE__, (unsigned int)faction, CriticalLootModeName(mode));
    }

    // Logs once per faction.
    void LogMissingBonusLoot(ReputationGroupID faction, float difficulty)
    {
        if (!s_ReportedBonusLoot.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: RMLootInfo.ini has no [RMBonusLoot] with a weight for "
                "faction 0x%08x at difficulty %g; its random mission ships drop no bonus loot\n",
                __FILE__, __LINE__, (unsigned int)faction, (double)difficulty);
    }
} // namespace

// Without fitting critical loot there is no offer; without bonus loot the group has no loot.
// Retail: 0x06f979b0
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const& position,
                              bool friendly, NpcNameParams* targetName)
{
    component->Active = true;
    ReputationGroupID const groupID =
        friendly ? query->OfferGroup : query->EnemyGroup;

    component->Groups.push_back(RmShipGroup());
    RmShipGroup* const group = &component->Groups.back();
    group->Required = block->Required;
    group->ClearPriorTargets = block->ClearPriorTargets;
    group->SpawnTriggerMode = block->SpawnTriggerMode;
    group->SpawnTriggerParam = block->SpawnTriggerParam;
    group->Position = position;
    group->Attitude = friendly ? RM_ATTITUDE_FRIENDLY : RM_ATTITUDE_HOSTILE;
    group->System = FindSystemInfo(query->DestSys);

    int firstTargetFlags = 0;
    int otherTargetFlags = 0;
    if (block->KillAllShips)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = RM_RECORD_FLAG_TARGET;
    }
    if (block->FirstShipIsTarget)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = 0;
    }

    bool lootFlag = true;
    if (!block->DropsCriticalLoot)
    {
        float const roll = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f));
        lootFlag = GetRmBonusLootDropChance() > roll;
    }

    RmLootSpawn loot;
    bool hasLoot = lootFlag;
    if (hasLoot)
    {
        loot.Info.CanAITractor = false;
        if (block->DropsCriticalLoot)
        {
            RmCriticalLoot const* const critical =
                PickCriticalLoot(groupID, block->CriticalLootMode);
            if (critical == nullptr)
            {
                LogMissingCriticalLoot(groupID, block->CriticalLootMode);
                return false;
            }
            loot.Kind = RM_LOOT_CRITICAL;
            loot.CriticalLoot = critical;
            loot.CriticalLootMode = block->CriticalLootMode;
            loot.Info.EquipArchID = critical->ArchetypeID;
            loot.Info.Units = 1;
        }
        else
        {
            RmBonusLootEntry const* const bonus =
                PickRmBonusLoot(query->EnemyGroup, query->Difficulty);
            if (bonus == nullptr)
            {
                LogMissingBonusLoot(query->EnemyGroup, query->Difficulty);
                hasLoot = false;
            }
            else
            {
                loot.Kind = RM_LOOT_BONUS;
                loot.CriticalLoot = nullptr;
                loot.CriticalLootMode = RM_CRITICAL_LOOT_NONE;
                loot.Info.EquipArchID = bonus->Archetype;
                int const minimum = bonus->NumToDropMin;
                loot.Info.Units = (unsigned int)(
                    RandomIndex(bonus->NumToDropMax - minimum + 1) + minimum);
            }
        }
    }
    if (hasLoot)
    {
        // The loot has 30 to 100 percent of its hit points.
        constexpr float MIN_LOOT_HIT_POINTS_SCALE = 0.3f;
        constexpr float LOOT_HIT_POINTS_SCALE_SPREAD = 0.7f;
        loot.RelPos = true;
        loot.Info.SystemID = query->DestSys;
        loot.RelPosOffset = {0.0f, 0.0f, 0.0f};
        loot.Info.HitPtsScale = (float)(
            (double)rand() * (double)(1.0f / 32768.0f) *
                (double)LOOT_HIT_POINTS_SCALE_SPREAD +
            (double)MIN_LOOT_HIT_POINTS_SCALE);
    }

    RmShipKind const firstShipKind = block->FirstShipIsTarget ? RM_SHIP_KIND_BIG : RM_SHIP_KIND_DEFENSIVE;
    return BuildRmShips(group, groupID, block->Size, firstTargetFlags, otherTargetFlags,
                        firstShipKind, RM_SHIP_KIND_DEFENSIVE, hasLoot ? &loot : nullptr,
                        targetName, !friendly);
}

// Retail: 0x06f9a410
bool CRmPathFilter::CreateOffer(RmOfferQuery const* /*Query*/, RefHandle<CRmOffer>* outOffer)
{
    outOffer->Reset();
    return false;
}

// Helpers local to this file.
namespace
{
    // At least one ship of level 1.
    RmShipBlock CopyFriendlyRmShipBlock(RmShipBlock const* block)
    {
        RmShipBlock copy = *block;
        if (block->Size.Count == 0)
        {
            if (block->Size.Level == 0)
                copy.Size.Level = 1;
            copy.Size.Count = 1;
        }
        return copy;
    }

    // delay is in seconds after the start of the phase.
    bool AddFriendlyShips(RmOfferQuery const* query, CRmShipComponent* ships,
                          Vector const& position, float share, int delay)
    {
        RmShipBlock block = {};
        block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.SpawnTriggerParam = delay;
        PickRmShipFormationSize(&block.Size, share, query->OfferGroup);
        RmShipBlock const friendly = CopyFriendlyRmShipBlock(&block);
        return BuildRmShipGroup(query, ships, &friendly, position, true, nullptr);
    }
} // namespace

// *outOffer gets the offer even when a part of it failed.
// Retail: 0x06f9a700
bool CRmDestroySolarsFilter::CreateOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer)
{
    constexpr float HOSTILE_SHIPS_DIFFICULTY_SHARE = 0.6f;
    // Seconds after the start of the phase.
    constexpr int FRIENDLY_AT_INSTALLATION_DELAY = 1;
    constexpr int HOSTILE_AFTER_30_S_DELAY = 8;
    constexpr int FRIENDLY_AFTER_30_S_DELAY = 9;

    RefHandle<CRmVignetteOffer> const offer = MakeRef<CRmVignetteOffer>(RM_MACHINE_DESTROY_SOLARS);

    offer->General.Active = true;
    offer->Type = RM_MISSION_TYPE_DESTROY_SOLARS;
    bool success = FillSolarSpawns(query, &offer->Solars);
    Vector const position = query->ObjectivePos;
    offer->Ships.Position = position;

    double divisor =
        (double)((int)m_HostileShipsAfter30S +
                            (int)m_HostileShipsAtInstallation) +
        (double)(int)m_HostileWaves * 0.5;
    if (divisor < 1.0)
        divisor = 1.0;
    float const hostileShare =
        (float)((double)HOSTILE_SHIPS_DIFFICULTY_SHARE / divisor * query->Difficulty);
    float const friendlyShare = hostileShare * 0.5f;

    if (m_HostileShipsAtInstallation)
    {
        RmShipBlock block = {};
        block.Required = m_PkHostileShips;
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        block.SpawnTriggerParam = -1;
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAtInstallation)
    {
        bool const built = AddFriendlyShips(query, &offer->Ships, position, friendlyShare,
                                            FRIENDLY_AT_INSTALLATION_DELAY);
        success = success && built;
    }

    if (m_HostileShipsAfter30S)
    {
        RmShipBlock block = {};
        block.Required = m_PkHostileShips;
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        if (m_HostileShipsAtInstallation)
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
        }
        else
        {
            block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.SpawnTriggerParam = HOSTILE_AFTER_30_S_DELAY;
        }
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAfter30S)
    {
        bool const built = AddFriendlyShips(query, &offer->Ships, position, friendlyShare,
                                            FRIENDLY_AFTER_30_S_DELAY);
        success = success && built;
    }

    if (m_HostileWaves)
    {
        RmShipBlock block = {};
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        if ((m_HostileShipsAtInstallation || m_HostileShipsAfter30S) && (rand() % 2) != 0)
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
        }
        else
        {
            block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.SpawnTriggerParam = HOSTILE_WAVE_DELAY;
        }
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, position, false, nullptr);
        success = success && built;
    }

    *outOffer = RefHandle<CRmOffer>(offer);
    return success;
}

// Splits the difficulty between the solar types and the hostile ships.
// Retail: 0x06f9ac80
bool CRmDestroySolarsFilter::FillSolarSpawns(RmOfferQuery const* query,
                                             CRmSolarComponent* solars) const
{
    solars->Position = query->ObjectivePos;
    solars->Active = true;

    std::vector<RmSolarType> types;
    if (m_BigSolar)
    {
        AppendUnique(&types, RM_SOLAR_BIG);
    }
    if (m_DefensiveSolars)
    {
        AppendUnique(&types, RM_SOLAR_DEFENSIVE);
    }

    RmSolarFormation* const formation = PickSolarFormation(types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->DestSys, query->ObjectivePos, nestedProps);

    // The share of the difficulty a solar type keeps when hostile ships or the other solar type
    // take part.
    constexpr float SOLAR_SHARE_WITH_HOSTILE_SHIPS = 0.4f;
    constexpr float BIG_SOLAR_SHARE_WITH_DEFENSIVE_SOLARS = 0.6f;
    constexpr float DEFENSIVE_SOLAR_SHARE_WITH_BIG_SOLAR = 0.39999998f;

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    for (RmSolarType type : types)
    {
        float scaled = query->Difficulty;
        if (type == RM_SOLAR_BIG)
        {
            if (m_HostileShipsAtInstallation)
                scaled = scaled * SOLAR_SHARE_WITH_HOSTILE_SHIPS;
            if (m_DefensiveSolars)
                scaled = scaled * BIG_SOLAR_SHARE_WITH_DEFENSIVE_SOLARS;
        }
        else if (type == RM_SOLAR_DEFENSIVE)
        {
            if (m_HostileShipsAtInstallation)
                scaled = scaled * SOLAR_SHARE_WITH_HOSTILE_SHIPS;
            if (m_BigSolar)
                scaled = scaled * DEFENSIVE_SOLAR_SHARE_WITH_BIG_SOLAR;
        }
        RmKillableSolar* const entry = PickKillableSolar(
            query->EnemyGroup, type, (unsigned int)nestedProps, scaled);
        if (entry == nullptr)
            return false;
        entries.push_back(std::pair<RmKillableSolar*, float>(entry, scaled));
    }

    SpawnSolars(query, query->EnemyGroup, query->Difficulty, formation, entries, &solars->Solars);
    return true;
}

// Helpers local to this file.
namespace
{
    // Fills the formation's slots of each solar type until the difficulty is used up. The flags
    // make big or defensive solars mission targets.
    void SpawnFormationSolars(RmOfferQuery const* query, ReputationGroupID enemyGroup, float difficulty,
                              RmSolarFormation* formation,
                              std::vector<std::pair<RmKillableSolar*, float>> const& entries,
                              std::list<RmSolarSpawn>* outSolars, bool pkBigSolar,
                              bool pkDefensiveSolars)
    {
        int const slotCount = formation->GetSlotCount();
        float committed = 0.0f;
        for (auto const& [arch, scaled] : entries)
        {
            int mode = 0;
            if (arch->SolarType == RM_SOLAR_BIG)
            {
                if (pkBigSolar)
                    mode = RM_RECORD_FLAG_TARGET;
            }
            else if (arch->SolarType == RM_SOLAR_DEFENSIVE)
            {
                if (pkDefensiveSolars)
                    mode = RM_RECORD_FLAG_TARGET;
            }

            float used = 0.0f;
            for (int slotIndex = 0; slotIndex < slotCount; ++slotIndex)
            {
                RmSolarFormationSlot const* const slot =
                    formation->GetSlot((unsigned int)slotIndex);
                if (slot->SolarType == arch->SolarType && (used == 0.0f || committed < difficulty))
                {
                    RmSolarSpawn solar;

                    char nickname[0x20];
                    FormatToBuffer(nickname, "Vignette_solar_%X", s_RmVignetteSolarCounter);
                    ++s_RmVignetteSolarCounter;
                    solar.Nickname = nickname;

                    solar.Faction = enemyGroup;
                    solar.Orientation = slot->Orientation;
                    solar.Position = slot->Position + query->ObjectivePos;
                    solar.ArchetypeID = arch->ArchetypeID;
                    solar.LoadoutID = arch->LoadoutID;

                    float const fractionCap = 0.999f;
                    float fraction = (scaled - arch->DifficultyMin) /
                                     (arch->DifficultyMax - arch->DifficultyMin);
                    // Also true for NaN, from equal difficulty limits.
                    if (!(fraction < fractionCap))
                        fraction = fractionCap;
                    int const pilotIndex = (int)(
                        (double)arch->PilotChoices * fraction);
                    unsigned int pilotID = CreateID(RM_SOLAR_PILOT_NAMES[pilotIndex]);
                    GetPilotPersonality(&pilotID, &solar.PilotPersonality);

                    solar.Attitude = RM_ATTITUDE_HOSTILE;
                    solar.Pilot = true;
                    solar.DestSys = query->DestSys;
                    solar.ModeFlag = mode;
                    solar.Hitpoints = (int)(
                        ((double)arch->HitpointsMax - arch->HitpointsMin) * fraction +
                        arch->HitpointsMin);
                    solar.Loot.clear();
                    solar.SolarType = arch->SolarType;
                    solar.Arch = arch;
                    used = scaled + used;
                    outSolars->push_back(solar);
                }
                if (used + committed >= difficulty)
                    break;
            }
            committed = used + committed;
        }
    }
} // namespace

// Retail: 0x06f9af40
void CRmDestroySolarsFilter::SpawnSolars(
    RmOfferQuery const* query, ReputationGroupID enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const& entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, m_PkBigSolar,
                         m_PkDefensiveSolars);
}

// Splits the difficulty between the waves. *outOffer gets the offer even when a part of it
// failed.
// Retail: 0x06f9b790
bool CRmAssassinateFilter::CreateOffer(RmOfferQuery const* query, RefHandle<CRmOffer>* outOffer)
{
    RefHandle<CRmVignetteOffer> const offer = MakeRef<CRmVignetteOffer>(
        m_Flags[RM_ASN_ASSASSINATE_SHIP] ? RM_MACHINE_ASSASSINATE_SHIP : RM_MACHINE_ASSASSINATE_SOLAR);

    offer->General.Active = true;
    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        if (m_Flags[RM_ASN_BRING_BACK_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_BRING_BACK_LOOT;
        else if (m_Flags[RM_ASN_TRACTOR_IN_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_TRACTOR_IN_LOOT;
        else if (m_Flags[RM_ASN_DESTROY_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_DESTROY_LOOT;
        else
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP;
    }
    else
    {
        offer->Type = RM_MISSION_TYPE_ASSASSINATE_SOLAR;
    }

    constexpr float BRING_BACK_LOOT_DIFFICULTY_FACTOR = 0.9f;
    RmOfferQuery scaled = *query;
    if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] && m_Flags[RM_ASN_BRING_BACK_LOOT])
        scaled.Difficulty = scaled.Difficulty * BRING_BACK_LOOT_DIFFICULTY_FACTOR;

    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        FactionNames const* const names = GetFactionNames(scaled.EnemyGroup);
        if (names->GetMaleFirstNames().IsEmpty())
            return false;
        offer->TargetName.Gender = GENDER_MALE;
        NpcNameRequest request;
        if (!BuildNpcName(scaled.EnemyGroup, &request, &offer->TargetName, true))
            return false;
    }

    int count = 0;
    if (m_Flags[RM_ASN_PRE_BATTLE])
        count = m_Flags[RM_ASN_PK_ALL_SHIPS]
                    ? (int)m_Flags[RM_ASN_PRE_BATTLE_WAVE2] + 1
                    : (int)m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE] +
                          (int)m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE];
    int const mainBattle =
        m_Flags[RM_ASN_PK_ALL_SHIPS]
            ? (int)m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS] +
                  (int)m_Flags[RM_ASN_MAIN_BATTLE_WAVE2] * 2
            : (int)m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS] +
                  (int)m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS] +
                  (int)m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE] +
                  (int)m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
    count = count + mainBattle;
    float share = 0.0f;
    if (count != 0)
        share = (float)((double)scaled.Difficulty /
                                   (((double)count + 1.0) * 0.5));

    bool success = true;
    if (m_Flags[RM_ASN_PRE_BATTLE])
        success = FillTargetShips(&scaled, &offer->TargetShips, share, &offer->TargetName);
    bool const ships =
        FillShipGroups(&scaled, &offer->Ships, share, &offer->Solars, &offer->TargetName);
    success = success && ships;

    *outOffer = RefHandle<CRmOffer>(offer);
    return success;
}

// Helpers local to this file.
namespace
{
    void ResetRmShipBlock(RmShipBlock* block, bool required, bool hasTargetShip,
                          bool killAllShips, bool clearPriorTargets, bool dropsCriticalLoot,
                          RmSpawnTriggerMode spawnTriggerMode, int spawnTriggerParam)
    {
        block->Required = required;
        block->FirstShipIsTarget = hasTargetShip;
        block->KillAllShips = killAllShips;
        block->ClearPriorTargets = clearPriorTargets;
        block->DropsCriticalLoot = dropsCriticalLoot;
        block->Size.Difficulty = 0.0f;
        block->Size.Level = 0;
        block->Size.Count = 0;
        block->CriticalLootMode = RM_CRITICAL_LOOT_NONE;
        block->SpawnTriggerMode = spawnTriggerMode;
        block->SpawnTriggerParam = spawnTriggerParam;
    }

    RmCriticalLootMode GetRmCriticalLootKind(bool const* flags)
    {
        if (flags[RM_ASN_BRING_BACK_LOOT])
            return RM_CRITICAL_LOOT_RETURN;
        if (flags[RM_ASN_TRACTOR_IN_LOOT])
            return RM_CRITICAL_LOOT_TRACTOR;
        return flags[RM_ASN_DESTROY_LOOT] ? RM_CRITICAL_LOOT_DESTROY : RM_CRITICAL_LOOT_NONE;
    }
} // namespace

// Retail: 0x06f9c100
bool CRmAssassinateFilter::FillTargetShips(RmOfferQuery const* query,
                                           CRmTargetShipComponent* targetShips, float share,
                                           NpcNameParams* targetName) const
{
    // The ships are placed in a ring around the objective, between
    // s_RmAssassinateTargetDistance and this much less.
    constexpr float TARGET_RING_WIDTH = 500.0f;
    constexpr float TARGET_RING_HALF_HEIGHT = 300.0f;
    // The pre-battle ends when this many ships of a wave are left, or when the target's health
    // falls below this percentage.
    constexpr int WAVE_RUN_SHIPS_LEFT = 1;
    constexpr int TARGET_RUN_HEALTH_PERCENT = 99;
    // Seconds after the wave before it.
    constexpr int TARGET_AFTER_WAVE_DELAY = 8;

    RmEndTriggerMode endTriggerMode = RM_END_NONE;
    int endTriggerParam = -1;
    bool success = true;

    Vector const offset = RandomInsideRing(s_RmAssassinateTargetDistance,
                                           s_RmAssassinateTargetDistance - TARGET_RING_WIDTH,
                                           TARGET_RING_HALF_HEIGHT);
    Vector position = query->ObjectivePos + offset;
    targetShips->Position = position;

    RmShipBlock block;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE_RUNS])
        {
            endTriggerMode = RM_END_SHIP_COUNT;
            endTriggerParam = WAVE_RUN_SHIPS_LEFT;
        }
        ResetRmShipBlock(&block, true, false, true, false, false, RM_SPAWN_DEFAULT, -1);
        PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
        success = BuildRmShipGroup(query, targetShips, &block, position, false, nullptr);
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE2])
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
            PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, position, false, nullptr);
            success = success && built;
        }
    }
    else
    {
        if (m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE])
        {
            ResetRmShipBlock(&block, true, false, true, false, false, RM_SPAWN_DEFAULT, -1);
            if (!m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE])
            {
                if (m_Flags[RM_ASN_PRE_BATTLE_WAVE_RUNS])
                {
                    endTriggerMode = RM_END_SHIP_COUNT;
                    endTriggerParam = WAVE_RUN_SHIPS_LEFT;
                }
                else
                {
                    endTriggerMode = RM_END_NONE;
                }
            }
            PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
            success = BuildRmShipGroup(query, targetShips, &block, position, false, nullptr);
        }
        if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE])
        {
            ResetRmShipBlock(&block, true, true, false, true, m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT],
                             RM_SPAWN_DEFAULT, -1);
            if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
                block.CriticalLootMode = GetRmCriticalLootKind(m_Flags);
            if (m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE])
            {
                std::vector<CRmShipSpawn> const& ships = targetShips->Groups.back().Ships;
                if (ships.size() > 1)
                {
                    block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
                    block.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
                }
                else
                {
                    block.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
                    block.SpawnTriggerParam = TARGET_AFTER_WAVE_DELAY;
                }
            }
            else
            {
                block.SpawnTriggerMode = RM_SPAWN_DEFAULT;
            }
            endTriggerMode = RM_END_SHIP_HEALTH;
            endTriggerParam = TARGET_RUN_HEALTH_PERCENT;
            PickRmShipFormationSize(&block.Size, share * TARGET_GROUP_SHARE_FACTOR,
                                    query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, position, false, targetName);
            success = success && built;
        }
    }

    targetShips->EndTriggerMode = endTriggerMode;
    targetShips->EndTriggerParam = endTriggerParam;
    return success;
}

bool CRmAssassinateFilter::FillKillAllShipGroups(RmOfferQuery const* query,
                                                 CRmShipComponent* ships, float share) const
{
    // Seconds.
    constexpr int FRIENDLY_AT_MAIN_BATTLE_DELAY = 1;
    constexpr int SECOND_WAVE_DELAY = 8;
    constexpr int FRIENDLY_AFTER_30_S_DELAY = 60;
    constexpr int FIRST_WHOOP_UP_DELAY = 9;
    constexpr int LATER_WHOOP_UP_DELAY = 25;
    // The waves of friendly ships that arrive after the battle.
    constexpr int WHOOP_UP_WAVES = 3;

    Vector const position = query->ObjectivePos;
    float const friendlyShare = share * 0.5f;
    ReputationGroupID const offerGroup = query->OfferGroup;
    bool success = true;

    RmShipBlock hostile;
    RmShipBlock friendly;
    ResetRmShipBlock(&hostile, true, false, true, false, false, RM_SPAWN_DEFAULT, -1);
    ResetRmShipBlock(&friendly, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                     FRIENDLY_AT_MAIN_BATTLE_DELAY);
    if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
    {
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE])
    {
        PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
        RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
        bool const built = BuildRmShipGroup(query, ships, &copy, position, true, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE2])
    {
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
        {
            hostile.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            hostile.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
        }
        else
        {
            hostile.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            hostile.SpawnTriggerParam = SECOND_WAVE_DELAY;
        }
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AFTER30S])
    {
        friendly.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        friendly.SpawnTriggerParam = FRIENDLY_AFTER_30_S_DELAY;
        PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
        RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
        bool const built = BuildRmShipGroup(query, ships, &copy, position, true, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
    {
        hostile.Required = false;
        hostile.KillAllShips = true;
        hostile.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
        hostile.SpawnTriggerParam = HOSTILE_WAVE_DELAY;
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
        return success && built;
    }
    if (!m_Flags[RM_ASN_FRIENDLY_SHIPS_COME_IN_TO_WHOOP_UP])
        return success;

    friendly.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
    friendly.SpawnTriggerParam = FIRST_WHOOP_UP_DELAY;
    PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
    for (int wave = 0; wave < WHOOP_UP_WAVES; ++wave)
    {
        if (wave != 0)
            friendly.SpawnTriggerParam = LATER_WHOOP_UP_DELAY;
        RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
        bool const built = BuildRmShipGroup(query, ships, &copy, position, true, nullptr);
        success = success && built;
    }
    return success;
}

// Retail: 0x06f9c410
bool CRmAssassinateFilter::FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships,
                                          float share, CRmSolarComponent* solars,
                                          NpcNameParams* targetName) const
{
    // Seconds.
    constexpr int TARGET_AFTER_NON_TARGET_WAVE_DELAY = 45;
    constexpr int REINFORCEMENT_DELAY = 120;
    // The target's group gets this much more difficulty when no other wave is at the main
    // battle.
    constexpr float LONE_TARGET_SHARE_FACTOR = 1.3f;

    Vector const position = query->ObjectivePos;
    bool success = true;
    if (m_Flags[RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE])
        success = FillDefensiveSolars(query, solars);
    ships->Position = query->ObjectivePos;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
        return FillKillAllShipGroups(query, ships, share) && success;

    RmShipBlock hostile;
    if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
    {
        bool const target = m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
        ResetRmShipBlock(&hostile, target, false, target, false, false, RM_SPAWN_DEFAULT, -1);
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE])
    {
        ResetRmShipBlock(&hostile, true, true, false, true, false, RM_SPAWN_DEFAULT, -1);
        if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
        {
            hostile.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.SpawnTriggerParam = TARGET_AFTER_NON_TARGET_WAVE_DELAY;
        }
        else
        {
            hostile.SpawnTriggerMode = RM_SPAWN_DEFAULT;
        }
        hostile.DropsCriticalLoot = m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT];
        if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
            hostile.CriticalLootMode = GetRmCriticalLootKind(m_Flags);
        float targetShare = share * TARGET_GROUP_SHARE_FACTOR;
        if (!m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
            targetShare = targetShare * LONE_TARGET_SHARE_FACTOR;
        PickRmShipFormationSize(&hostile.Size, targetShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, ships, &hostile, position, false, targetName);
        success = success && built;
    }
    if (m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS])
    {
        ResetRmShipBlock(&hostile, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                         HOSTILE_WAVE_DELAY);
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
        success = success && built;
    }
    if (!m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        return success;

    ResetRmShipBlock(&hostile, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                     REINFORCEMENT_DELAY);
    PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
    bool const built = BuildRmShipGroup(query, ships, &hostile, position, false, nullptr);
    success = success && built;
    return success;
}

// Uses a quarter of the difficulty for the solars.
// Retail: 0x06f9bee0
bool CRmAssassinateFilter::FillDefensiveSolars(RmOfferQuery const* query,
                                               CRmSolarComponent* solars) const
{
    constexpr int MAX_DEFENSIVE_SOLARS = 3;
    constexpr float DEFENSIVE_SOLARS_DIFFICULTY_SHARE = 0.25f;

    int const count = RandomIndex(MAX_DEFENSIVE_SOLARS) + 1;
    solars->Active = true;
    solars->Position = query->ObjectivePos;

    std::vector<RmSolarType> types;
    RmSolarType const type = RM_SOLAR_DEFENSIVE;
    AppendUnique(&types, type);

    RmSolarFormation* const formation = PickSolarFormation(types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->DestSys, query->ObjectivePos, nestedProps);

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    float const total = query->Difficulty * DEFENSIVE_SOLARS_DIFFICULTY_SHARE;
    float const perSolar =
        (float)((double)total / (double)count);
    RmKillableSolar* const entry = PickKillableSolar(
        query->EnemyGroup, type, (unsigned int)nestedProps, perSolar);
    if (entry == nullptr)
        return false;
    entries.push_back(std::pair<RmKillableSolar*, float>(entry, perSolar));

    SpawnSolars(query, query->EnemyGroup, total, formation, entries, &solars->Solars);
    return true;
}

// None of the solars is a mission target.
// Retail: 0x06f9bb00
void CRmAssassinateFilter::SpawnSolars(
    RmOfferQuery const* query, ReputationGroupID enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const& entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, false, false);
}
