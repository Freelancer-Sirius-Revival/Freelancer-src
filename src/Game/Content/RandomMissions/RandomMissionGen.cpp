// The random mission generator: loads the vignette tree and its tables, picks a path through
// the tree and builds the offer from it.
//
// Retail: Content.dll.

#include "RandomMissionGen.h"

#include "Comms/Gcs.h"
#include "Comms/Voices.h"
#include "Core/ContentInternal.h"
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
#include "RandomMission.h"
#include "RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"
#include "Common/WeightedVector.h"
#include "Common/DecompExtended.h"
#include "Decomp/MsvcrtCompat.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <memory>
#include <set>
#include <utility>
#include <stdlib.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // FirstChildChance of a node whose children are equally likely.
    constexpr float UNIFORM_CHILD_CHANCE = -1.0f;

    // SpawnTriggerParam of a follow-up group: it spawns when this many ships of the groups
    // before it are left.
    constexpr int FOLLOW_UP_SHIPS_LEFT = 1;
    // Seconds.
    constexpr int HOSTILE_WAVE_DELAY = 240;
    // The target's group gets this much more difficulty than the other groups.
    constexpr float TARGET_GROUP_SHARE_FACTOR = 1.5f;
} // namespace

// A random one of the first 64 formations that fit: each mandatory slot type is requested, and
// each requested type has a slot.
// Retail: 0x06f97d90
RmSolarFormation* __cdecl PickSolarFormation(std::vector<RmSolarType> const* spawnTypes)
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
            if (std::find(spawnTypes->begin(), spawnTypes->end(), type) == spawnTypes->end())
            {
                matches = false;
                break;
            }
        }
        if (matches)
        {
            for (RmSolarType type : *spawnTypes)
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

// Without a named zone the number of the nav map cell.
// Retail: 0x06f98010
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const* position)
{
    Vector const where = *position;
    unsigned int const MAX_ZONES = 20;
    constexpr float ZONE_REACH = 1.0f;
    // Half the width of the nav map at scale 1. It has 8 by 8 cells.
    constexpr float NAV_MAP_HALF_WIDTH = 133333.0f;
    constexpr int NAV_MAP_GRID_CELLS = 8;
    unsigned int zones[MAX_ZONES];
    unsigned int zoneCount = 0;
    pub::System::InZones(system->GetSystemID(), where, ZONE_REACH, zones, MAX_ZONES, zoneCount);

    std::vector<std::pair<unsigned int, float>> named;
    if (zoneCount > 0)
        named.reserve(zoneCount);
    for (unsigned int index = 0; index < zoneCount; ++index)
    {
        unsigned int nameID = 0;
        if (pub::Zone::GetName(zones[index], nameID) == 0 && nameID != 0)
        {
            float const radius = pub::Zone::GetRadius(zones[index]);
            named.insert(named.end(), 1, std::pair<unsigned int, float>(zones[index], radius));
        }
    }

    unsigned int bestZone = 0;
    float bestRadius = -1.0f;
    for (auto const& [zoneID, radius] : named)
    {
        if (radius < bestRadius || bestRadius == -1.0f)
        {
            bestRadius = radius;
            bestZone = zoneID;
        }
    }
    if (bestZone != 0)
        return bestZone;

    float scale = 0.0f;
    pub::GetNavMapScale(system->GetSystemID(), scale);
    float const size = NAV_MAP_HALF_WIDTH / scale;
    float const cell = size * 0.25f;
    int const column = (int)(
        std::floor(((double)where.x + (double)size) /
                   (double)cell));
    int const row = (int)(
        std::floor(((double)where.z + (double)size) /
                   (double)cell));
    return (unsigned int)(row + column * NAV_MAP_GRID_CELLS + 1);
}

std::map<int, std::vector<float>> g_RmNpcRankToDifficulty;
std::map<float, int> g_RmDiff2Money;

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
            g_RmNpcRankToDifficulty.insert(std::make_pair(rank, std::vector<float>()));
            std::vector<float>& difficulties = g_RmNpcRankToDifficulty[rank];
            for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                difficulties.insert(difficulties.end(), reader->GetValueFloat(index));
        }
    }
}

// Interpolates between the entries of Diff2Money.ini and rounds the result.
// Retail: 0x06f98380
unsigned int __cdecl RmDifficultyToMoney(float difficulty)
{
    std::map<float, int>::iterator hi = g_RmDiff2Money.begin();
    while (hi != g_RmDiff2Money.end() && !(hi->first > difficulty))
        ++hi;

    if (hi == g_RmDiff2Money.end())
    {
        // No job is offered at or above the last entry.
        return 0;
    }

    float loKey = 0.0f;
    int loMoney = 0;
    if (hi != g_RmDiff2Money.begin())
    {
        std::map<float, int>::iterator lo = hi;
        --lo;
        loKey = lo->first;
        loMoney = lo->second;
    }

    double fraction = ((double)difficulty - (double)loKey) /
                      ((double)hi->first - (double)loKey);
    int money = (int)(fraction * (double)(hi->second - loMoney) +
                                 (double)loMoney);
    return RoundRmMoney((unsigned int)money);
}

// Above 100 the amount keeps two digits, and with a first digit below 5 also a third digit of 0
// or 5.
// Retail: 0x06f35b50
unsigned int __cdecl RoundRmMoney(unsigned int amount)
{
    if (amount <= 100)
        return amount;

    unsigned int digits[16];
    unsigned int power = 1;
    int count = 0;
    for (; amount != 0; amount = amount / 10)
    {
        power = power * 10;
        digits[count] = amount % 10;
        ++count;
    }
    unsigned int second = (power / 10) / 10;
    amount = digits[count - 1] * (power / 10) + digits[count - 2] * second;
    if (digits[count - 1] < 5)
    {
        unsigned int third = digits[count - 3] < 5 ? 0u : 5u;
        amount = amount + third * (second / 10);
    }
    return amount;
}

CRmAllGroupsEnumerator* g_RmAllGroups = nullptr;

// Retail: 0x06f98bf0
CRmAllGroupsEnumerator::CRmAllGroupsEnumerator()
    : Enumerated(false)
{
    g_RmAllGroups = this;
}

// Retail: 0x06f98c90
CRmAllGroupsEnumerator::~CRmAllGroupsEnumerator()
{
    g_RmAllGroups = nullptr;
}

// Adds each group once.
bool CRmAllGroupsEnumerator::Execute(unsigned int groupID)
{
    std::vector<unsigned int>::iterator it = m_Groups.begin();
    for (; it != m_Groups.end(); ++it)
    {
        if (*it == groupID)
            break;
    }
    if (it == m_Groups.end())
        m_Groups.insert(m_Groups.end(), groupID);
    return true;
}

// Variables local to this file.
namespace
{
    CRmAllGroupsEnumerator s_RmAllGroupsInstance;
} // namespace

CRandomMissionGenerator* g_RandomMissionGenerator = nullptr;

RmGeneratorRegistration::RmGeneratorRegistration(CRandomMissionGenerator* generator)
{
    g_RandomMissionGenerator = generator;
}

// Retail: 0x06f9fc10
RmGeneratorRegistration::~RmGeneratorRegistration()
{
    g_RandomMissionGenerator = nullptr;
}

// Retail: 0x06f9d550
CRandomMissionGenerator::CRandomMissionGenerator()
    : RmGeneratorRegistration(this)
    , m_Loaded(false)
    , m_Linked(false)
    , m_RootNodeID(0xffffffff)
{
    INIReader reader;
    if (OpenContentDataINI("RandomMissions\\NpcRankToDiff.ini", &reader))
    {
        LoadNpcRankToDifficulty(&reader);
        reader.Close();
    }

    if (OpenContentDataINI("RandomMissions\\Diff2Money.ini", &reader))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Diff2Money"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("Diff2Money"))
                {
                    float difficulty = reader.GetValueFloat(0);
                    int money = reader.GetValueInt(1);
                    g_RmDiff2Money.insert(std::make_pair(difficulty, money));
                }
            }
        }
        reader.Close();
    }

    if (OpenContentDataINI("RandomMissions\\RMLootInfo.ini", &reader))
    {
        LoadRmLootInfo(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\SolarFormations.ini", &reader))
    {
        LoadSolarFormations(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\KillableSolars.ini", &reader))
    {
        LoadKillableSolars(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteCriticalLoot.ini", &reader))
    {
        LoadVignetteCriticalLoot(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteParams.ini", &reader))
    {
        Load(&reader);
        reader.Close();
    }
}

// Retail: 0x06f9d970
CRandomMissionGenerator::~CRandomMissionGenerator()
{
    if (!m_Loaded)
        return;

    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = 0xffffffff;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// The rank, money and loot tables stay loaded.
// Retail: 0x06f9f600
void CRandomMissionGenerator::Unload()
{
    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = 0xffffffff;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// A section with another name adds an empty node. The first node of an id counts.
// Retail: 0x06f9ecb0
void CRandomMissionGenerator::Load(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        CRmVignetteNode node;
        if (reader->IsHeader("DecisionNode") || reader->IsHeader("DocumentationNode") ||
            reader->IsHeader("DataNode"))
        {
            node.Load(reader);
        }
        m_Nodes.insert(std::make_pair(node.NodeID, node));
    }
    Link();
    m_Loaded = true;
}

// A child id without a node of its own gets an empty node, so every child id can be looked up
// afterwards.
// Retail: 0x06f9dd50
void CRandomMissionGenerator::Link()
{
    if (m_Linked)
        return;

    for (auto const& [nodeID, parent] : m_Nodes)
    {
        for (unsigned int index = 0; index < parent.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes[parent.Children[index]];
            child.Parents.insert(child.Parents.end(), parent.NodeID);
        }
    }

    if (m_Nodes.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: VignetteParams.ini has no nodes; there are no random missions\n",
                __FILE__, __LINE__);
        return;
    }
    m_RootNodeID = m_Nodes.begin()->first;
    for (;;)
    {
        CRmVignetteNode& node = m_Nodes.find(m_RootNodeID)->second;
        if (node.Parents.empty())
            break;
        m_RootNodeID = node.Parents[0];
    }

    for (auto const& [nodeID, node] : m_Nodes)
    {
        if (node.Implemented)
            continue;
        for (unsigned int index = 0; index < node.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes.find(node.Children[index])->second;
            if (child.Implemented)
            {
                child.Implemented = false;
                DisableChildren(&child.Children);
            }
        }
    }

    for (auto const& [nodeID, node] : m_Nodes)
    {
        if (node.Implemented && node.Children.empty())
            m_LeafNodeIDs.insert(m_LeafNodeIDs.end(), node.NodeID);
    }

    PropagateDifficultyWindows(m_RootNodeID);
    m_Linked = true;
}

// Also disables nodes that another, implemented parent shares.
void CRandomMissionGenerator::DisableChildren(std::vector<unsigned int> const* childIDs)
{
    for (unsigned int index = 0; index < childIDs->size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find((*childIDs)[index])->second;
        if (child.Implemented)
        {
            child.Implemented = false;
            DisableChildren(&child.Children);
        }
    }
}

// An empty node made by Link has the id -1, which no lookup finds, so the recursion ends there.
// Retail: 0x06f9dad0
void CRandomMissionGenerator::PropagateDifficultyWindows(unsigned int nodeID)
{
    std::map<unsigned int, CRmVignetteNode>::iterator nodeIt = m_Nodes.find(nodeID);
    if (nodeIt == m_Nodes.end())
        return;
    CRmVignetteNode& node = nodeIt->second;
    if (node.Windows.Windows.empty())
        node.Windows.PushBack(&node.Params.Difficulty);

    for (unsigned int index = 0; index < node.Children.size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find(node.Children[index])->second;

        CRmDifficultyWindowList shifted;
        shifted.Windows = node.Windows.Windows;
        if (shifted.Windows.empty())
        {
            shifted.AddUnique(&child.Params.Difficulty);
        }
        else
        {
            for (CRmDifficultyWindow& window : shifted.Windows)
            {
                window.Add(&child.Params.Difficulty);
            }
        }
        for (CRmDifficultyWindow const& window : shifted.Windows)
        {
            child.Windows.AddUnique(&window);
        }

        PropagateDifficultyWindows(child.NodeID);
    }
}

CRmDifficultyWindow::CRmDifficultyWindow()
    : m_Min(0.0f)
    , m_Max(0.0f)
{
}

// Retail: 0x06f9d500
CRmDifficultyWindow::CRmDifficultyWindow(float minValue, float maxValue)
    : m_Min(minValue)
    , m_Max(maxValue)
{
}

CRmDifficultyWindow::~CRmDifficultyWindow()
{
}

// Retail: 0x06f9cfa0
bool CRmDifficultyWindow::IsInRange(float difficulty) const
{
    return m_Min <= difficulty && difficulty <= m_Max;
}

// Retail: 0x06f98cc0
bool CRmDifficultyWindow::Overlaps(CRmDifficultyWindow const* other) const
{
    if (IsInRange(other->m_Min))
        return true;
    if (IsInRange(other->m_Max))
        return true;
    if (other->IsInRange(m_Min))
        return true;
    return false;
}

// Retail: 0x06f98d10
void CRmDifficultyWindow::Parse(INIReader* reader)
{
    m_Min = reader->GetValueFloat(0);
    m_Max = reader->GetValueFloat(1);
}

// Retail: 0x06f9cfd0
void CRmDifficultyWindow::Set(float minValue, float maxValue)
{
    m_Min = minValue;
    m_Max = maxValue;
}

// Retail: 0x06f98dc0
bool CRmDifficultyWindow::Equals(CRmDifficultyWindow const* other) const
{
    return other->m_Min == m_Min && other->m_Max == m_Max;
}

void CRmDifficultyWindow::Add(CRmDifficultyWindow const* other)
{
    m_Min = other->m_Min + m_Min;
    m_Max = other->m_Max + m_Max;
}

// Retail: 0x06f9dcd0
CRmDifficultyWindowList::~CRmDifficultyWindowList()
{
}

void CRmDifficultyWindowList::AddUnique(CRmDifficultyWindow const* window)
{
    for (CRmDifficultyWindow const& known : Windows)
    {
        if (window->GetMin() == known.GetMin() && window->GetMax() == known.GetMax())
            return;
    }
    Windows.push_back(*window);
}

void CRmDifficultyWindowList::PushBack(CRmDifficultyWindow const* window)
{
    Windows.push_back(*window);
}

RmOfferTextEntry::RmOfferTextEntry()
    : StrID(0)
    , Form(RM_OFFER_TEXT_DEFAULT)
{
}

CRmOfferText::CRmOfferText()
    : m_Append(false)
{
}

// The values are entries of an optional "singular" or "plural", a string id and the names of
// its parameters.
// Retail: 0x06f99010
void CRmOfferText::Parse(INIReader* reader)
{
    char const* mode = reader->GetValueString(0);
    if (_stricmp(mode, "append") == 0)
        m_Append = true;
    else if (_stricmp(mode, "replace") == 0)
        m_Append = false;

    unsigned int index = 1;
    bool newEntry = true;
    RmOfferTextEntry* entry = nullptr;
    while (!reader->IsValueEmpty(index))
    {
        if (newEntry)
        {
            newEntry = false;
            m_Entries.insert(m_Entries.end(), RmOfferTextEntry());
            entry = &m_Entries.back();
        }

        char const* token = reader->GetValueString(index);
        if (MsvcrtAtoi(token) != 0)
        {
            entry->StrID = reader->GetValueInt(index);
            ++index;
            while (!reader->IsValueEmpty(index))
            {
                char const* name = reader->GetValueString(index);
                int row = 0;
                for (; row < RM_TEXT_PARAM_NAME_COUNT; ++row)
                {
                    if (RM_TEXT_PARAM_NAMES[row].Name != nullptr &&
                        _stricmp(name, RM_TEXT_PARAM_NAMES[row].Name) == 0)
                        break;
                }
                if (row == RM_TEXT_PARAM_NAME_COUNT)
                    break;
                entry->Params.push_back((RmTextParam)RM_TEXT_PARAM_NAMES[row].Value);
                ++index;
            }
            newEntry = true;
        }
        else
        {
            if (_stricmp(token, "singular") == 0)
                entry->Form = RM_OFFER_TEXT_SINGULAR;
            else if (_stricmp(token, "plural") == 0)
                entry->Form = RM_OFFER_TEXT_PLURAL;
            ++index;
        }
    }
}

// Retail: 0x06f99390
bool CRmOfferText::IsEmpty() const
{
    return m_Entries.empty();
}

// An entry with a form is added when the offering or the hostile faction it names has that
// form; an entry without one always.
// Retail: 0x06f993c0
void CRmOfferText::Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                         IRmTextParamSource* source)
{
    for (RmOfferTextEntry const& entry : m_Entries)
    {
        bool const hasOfferGroup = Contains(entry.Params, RM_TEXT_PARAM_OFFER_GROUP);
        bool build = false;
        if (entry.Form == RM_OFFER_TEXT_SINGULAR)
        {
            if (hasOfferGroup && offerGroupSingular)
                build = true;
            else if (Contains(entry.Params, RM_TEXT_PARAM_HOSTILE_GROUP))
                build = hostileGroupSingular;
        }
        else if (entry.Form == RM_OFFER_TEXT_PLURAL)
        {
            if (hasOfferGroup && !offerGroupSingular)
                build = true;
            else if (Contains(entry.Params, RM_TEXT_PARAM_HOSTILE_GROUP))
                build = !hostileGroupSingular;
        }
        else if (entry.Form == RM_OFFER_TEXT_DEFAULT)
        {
            build = true;
        }
        if (!build)
            continue;

        FmtStr part;
        part.BeginMadLib((unsigned int)entry.StrID);
        for (RmTextParam param : entry.Params)
            source->GetTextParam(param, &part);
        out->AppendFmtStr(part);
    }
}

// A second line for an objective replaces the values of the first. An unknown name makes an
// entry that BuildObjectives drops.
// Retail: 0x06f99560
void CRmObjectiveText::Parse(INIReader* reader, unsigned int index)
{
    char const* name = reader->GetValueString(index);
    int objective = 0;
    if (_stricmp(name, "guide_to_main_battle") == 0)
        objective = RM_OBJ_GUIDE_TO_MAIN_BATTLE;
    else if (_stricmp(name, "guide_to_pre_battle") == 0)
        objective = RM_OBJ_GUIDE_TO_PRE_BATTLE;
    else if (_stricmp(name, "guide_to_main_from_pre") == 0)
        objective = RM_OBJ_GUIDE_TO_MAIN_FROM_PRE;
    else if (_stricmp(name, "kill_big_solar") == 0)
        objective = RM_OBJ_KILL_BIG_SOLAR;
    else if (_stricmp(name, "kill_other_solars") == 0)
        objective = RM_OBJ_KILL_OTHER_SOLARS;
    else if (_stricmp(name, "pb_kill_ships") == 0)
        objective = RM_OBJ_PB_KILL_SHIPS;
    else if (_stricmp(name, "pb_kill_big_ships") == 0)
        objective = RM_OBJ_PB_KILL_BIG_SHIPS;
    else if (_stricmp(name, "pb_dont_kill_ships") == 0)
        objective = RM_OBJ_PB_DONT_KILL_SHIPS;
    else if (_stricmp(name, "mb_kill_ships") == 0)
        objective = RM_OBJ_MB_KILL_SHIPS;
    else if (_stricmp(name, "mb_kill_big_ships") == 0)
        objective = RM_OBJ_MB_KILL_BIG_SHIPS;
    else if (_stricmp(name, "mb_dont_kill_ships") == 0)
        objective = RM_OBJ_MB_DONT_KILL_SHIPS;
    else if (_stricmp(name, "return_to_battle") == 0)
        objective = RM_OBJ_RETURN_TO_BATTLE;
    else if (_stricmp(name, "destroy_loot") == 0)
        objective = RM_OBJ_DESTROY_LOOT;
    else if (_stricmp(name, "tractor_loot") == 0)
        objective = RM_OBJ_TRACTOR_LOOT;
    else if (_stricmp(name, "return_loot") == 0)
        objective = RM_OBJ_RETURN_LOOT;
    else if (_stricmp(name, "jettison_loot") == 0)
        objective = RM_OBJ_JETTISON_LOOT;
    else
        objective = (int)reinterpret_cast<intptr_t>(this);

    std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
        Texts.insert(std::make_pair(objective, CRmParamText()));
    inserted.first->second.Parse(reader, index + 1);
}

RmCommLine::RmCommLine()
    : Speaker(RM_TARGET_BASE)
    , Length(0)
{
    Text[0] = '\0';
}

RmCommSequence::RmCommSequence()
    : Trigger(RM_COMM_NONE)
    , Target(RM_TARGET_BASE)
    , MinDelay(0.0f)
    , MaxDelay(0.0f)
{
}

// "comm_sequence = trigger, target, unused, min delay, max delay, speaker, text, speaker, text,
// ...". An unknown name keeps the default.
// Retail: 0x06f98df0
void RmCommSequence::Parse(INIReader* reader)
{
    // The longest delay of the RM_COMM_GLOBAL_* triggers, in seconds.
    constexpr float MAX_GLOBAL_DELAY = 5.0f;

    char const* triggerName = reader->GetValueString(0);
    for (int row = 0; row < RM_COMM_TRIGGER_NAME_COUNT; ++row)
    {
        if (RM_COMM_TRIGGER_NAMES[row].Name != nullptr &&
            _stricmp(triggerName, RM_COMM_TRIGGER_NAMES[row].Name) == 0)
        {
            Trigger = (RmCommTrigger)RM_COMM_TRIGGER_NAMES[row].Value;
            break;
        }
    }
    char const* targetName = reader->GetValueString(1);
    for (int row = 0; row < RM_COMM_TARGET_NAME_COUNT; ++row)
    {
        if (RM_COMM_TARGET_NAMES[row].Name != nullptr &&
            _stricmp(targetName, RM_COMM_TARGET_NAMES[row].Name) == 0)
        {
            Target = (RmCommTarget)RM_COMM_TARGET_NAMES[row].Value;
            break;
        }
    }
    reader->GetValueFloat(2); // the call reports a missing value
    MinDelay = reader->GetValueFloat(3);
    MaxDelay = reader->GetValueFloat(4);
    if (Trigger == RM_COMM_GLOBAL_SUCCESS || Trigger == RM_COMM_GLOBAL_FAIL_COMBAT_RANGE ||
        Trigger == RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT || Trigger == RM_COMM_GLOBAL_FAIL_OTHER)
    {
        if (MaxDelay > MAX_GLOBAL_DELAY)
        {
            MaxDelay = MAX_GLOBAL_DELAY;
            if (!(MinDelay < MAX_GLOBAL_DELAY))
                MinDelay = MAX_GLOBAL_DELAY;
        }
    }

    unsigned int index = 5;
    while (!reader->IsValueEmpty(index))
    {
        Lines.insert(Lines.end(), RmCommLine());
        RmCommLine& line = Lines.back();
        char const* speakerName = reader->GetValueString(index);
        ++index;
        for (int row = 0; row < RM_COMM_TARGET_NAME_COUNT; ++row)
        {
            if (RM_COMM_TARGET_NAMES[row].Name != nullptr &&
                _stricmp(speakerName, RM_COMM_TARGET_NAMES[row].Name) == 0)
            {
                line.Speaker = (RmCommTarget)RM_COMM_TARGET_NAMES[row].Value;
                break;
            }
        }
        char const* lineText = reader->GetValueString(index);
        ++index;
        if (lineText == nullptr)
        {
            line.Length = 0;
            line.Text[0] = '\0';
        }
        else
        {
            unsigned int length = (unsigned int)strlen(lineText);
            if (length >= sizeof(line.Text))
                length = sizeof(line.Text) - 1;
            memcpy(line.Text, lineText, length);
            line.Text[length] = '\0';
            line.Length = length;
        }
    }
}

// Retail: 0x06f9efb0
CRmVignetteParams::CRmVignetteParams()
    : Weight(0.0f)
    , AllowableZoneTypes(VIGNETTE_ZONE_OPEN | VIGNETTE_ZONE_FIELD | VIGNETTE_ZONE_EXCLUSION)
{
}

// Retail: 0x06f9f100
CRmVignetteParams::~CRmVignetteParams()
{
}

// Helpers local to this file.
namespace
{
    // "all" adds every faction.
    void ParseRmReputationGroups(INIReader* reader, std::vector<unsigned int>* groups)
    {
        if (_stricmp(reader->GetValueString(0), "all") == 0)
        {
            CRmAllGroupsEnumerator* allGroups = g_RmAllGroups;
            if (!allGroups->Enumerated)
            {
                pub::Reputation::EnumerateGroups(*allGroups);
                allGroups->Enumerated = true;
            }
            *groups = allGroups->GetGroups();
            return;
        }
        unsigned int groupID = 0;
        for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
        {
            pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
            AppendUnique(groups, groupID);
        }
    }
} // namespace

// False for a key that is not a mission parameter.
// Retail: 0x06f998c0
bool CRmVignetteParams::ParseKey(INIReader* reader)
{
    if (reader->IsValue("weight"))
    {
        Weight = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("offer_text"))
    {
        OfferTexts.insert(OfferTexts.end(), CRmOfferText());
        OfferTexts.back().Parse(reader);
        return true;
    }
    if (reader->IsValue("objective_text"))
    {
        ObjectiveText.Parse(reader, 0);
        return true;
    }
    if (reader->IsValue("failure_text"))
    {
        FailureText.Parse(reader, 0);
        return true;
    }
    if (reader->IsValue("reward_text"))
    {
        RewardText.Parse(reader, 0);
        return true;
    }
    if (reader->IsValue("difficulty"))
    {
        Difficulty.Parse(reader);
        return true;
    }
    if (reader->IsValue("offer_group"))
    {
        ParseRmReputationGroups(reader, &OfferGroups);
        return true;
    }
    if (reader->IsValue("hostile_group"))
    {
        ParseRmReputationGroups(reader, &HostileGroups);
        return true;
    }
    if (reader->IsValue("comm_sequence"))
    {
        CommSequences.insert(CommSequences.end(), RmCommSequence());
        CommSequences.back().Parse(reader);
        return true;
    }
    if (!reader->IsValue("allowable_zone_types"))
        return false;

    AllowableZoneTypes = 0;
    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
    {
        if (_stricmp(reader->GetValueString(index), "open") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_OPEN;
        else if (_stricmp(reader->GetValueString(index), "field") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_FIELD;
        else if (_stricmp(reader->GetValueString(index), "exclusion") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_EXCLUSION;
    }
    return true;
}

CRmVignetteNode::CRmVignetteNode()
    : NodeID(0xffffffff)
    , Implemented(true)
    , FirstChildChance(UNIFORM_CHILD_CHANCE)
{
    Nickname.Clear();
}

// A weight of 0 counts as 1.
// Retail: 0x06f99e40
void CRmVignetteNode::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!ParseCommonKey(reader))
            Params.ParseKey(reader);
    }
    if (Params.Weight == 0.0f)
        Params.Weight = 1.0f;
}

bool CRmVignetteNode::ParseCommonKey(INIReader* reader)
{
    if (reader->IsValue("node_id"))
    {
        NodeID = (unsigned int)reader->GetValueInt(0);
        return true;
    }
    if (reader->IsValue("child_node"))
    {
        unsigned int childID = (unsigned int)reader->GetValueInt(0);
        Children.insert(Children.end(), childID);
        return true;
    }
    if (reader->IsValue("implemented"))
    {
        Implemented = reader->GetValueBool(0);
        return true;
    }
    if (reader->IsValue("nickname") || reader->IsValue("documentation"))
    {
        Nickname.ID = CreateID(reader->GetValueString());
        return true;
    }
    return false;
}

// Variables local to this file.
namespace
{
    CRandomMissionGenerator s_RandomMissionGeneratorInstance;
} // namespace

// Retail: 0x06f9cac0
RmOfferQuery::RmOfferQuery()
    : OfferGroup(-1)
    , EnemyGroup(NO_AFFILIATION)
    , Reward(0)
    , RepReward(0.0f)
    , RepHit(0.0f)
    , OfferBase(0)
    , Difficulty(0.0f)
    , ObjectiveZone(0)
    , PlayerID(0)
    , DestSys(0)
{
    ObjectivePos = {0.0f, 0.0f, 0.0f};
}

// Cut to the length that Load can read.
// Retail: 0x06f99ea0
void CRmTreePath::Save(FILE* file)
{
    char text[0x400];
    unsigned int length = 0;
    for (bool bit : Bits)
    {
        if (length == sizeof(text) - 1)
            break;
        text[length] = bit ? 'T' : 'F';
        ++length;
    }
    text[length] = '\0';
    fprintf(file, "tree_path = %s\n", text);
}

// Retail: 0x06f99f10
void CRmTreePath::Load(INIReader* reader)
{
    if (!reader->IsValue("tree_path"))
        return;
    Bits.clear();

    char text[0x400];
    unsigned int length = 0;
    if (reader->IsValue("tree_path"))
    {
        char const* value = reader->GetValueString(0);
        if (value != nullptr)
        {
            length = (unsigned int)strlen(value);
            if (length >= sizeof(text))
                length = sizeof(text) - 1;
            memcpy(text, value, length);
            text[length] = '\0';
        }
    }
    for (unsigned int index = 0; index < length; ++index)
        Bits.push_back(text[index] == 'T');
}

CRmPathFilter::CRmPathFilter()
    : m_RandomMission(false)
    , m_DestroySolars(false)
    , m_Assassinate(false)
    , m_DestroyShips(false)
    , m_LootItem(false)
{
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
    nickname.IsEmpty();
    return false;
}

// Retail: 0x06f9a270
CRmPathFilter* CRmPathFilter::Specialize() const
{
    if (m_DestroySolars)
    {
        CRmDestroySolarsFilter* filter = new CRmDestroySolarsFilter();
        filter->m_RandomMission = m_RandomMission;
        filter->m_DestroySolars = m_DestroySolars;
        filter->m_Assassinate = m_Assassinate;
        filter->m_DestroyShips = m_DestroyShips;
        filter->m_LootItem = m_LootItem;
        return filter;
    }
    if (m_Assassinate)
    {
        CRmAssassinateFilter* filter = new CRmAssassinateFilter();
        filter->m_RandomMission = m_RandomMission;
        filter->m_DestroySolars = m_DestroySolars;
        filter->m_Assassinate = m_Assassinate;
        filter->m_DestroyShips = m_DestroyShips;
        filter->m_LootItem = m_LootItem;
        return filter;
    }
    if (m_DestroyShips)
        return new CRmDestroyShipsFilter();
    if (m_LootItem)
        return new CRmLootItemFilter();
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

CRmDestroySolarsFilter::CRmDestroySolarsFilter()
    : m_BigSolar(false)
    , m_PkBigSolar(false)
    , m_DefensiveSolars(false)
    , m_PkDefensiveSolars(false)
    , m_Cavalry(false)
    , m_HostileShips(false)
    , m_PkHostileShips(false)
    , m_HostileShipsAtInstallation(false)
    , m_HostileShipsAfter30S(false)
    , m_HostileWaves(false)
    , m_FriendlyShips(false)
    , m_FriendlyShipsAtInstallation(false)
    , m_FriendlyShipsAfter30S(false)
    , m_FriendlyWaves(false)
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
    nickname.IsEmpty();
    return false;
}

// Retail: 0x06f9a690
CRmPathFilter* CRmDestroySolarsFilter::Specialize() const
{
    if (!m_Cavalry)
        return nullptr;
    return new CRmCavalryFilter();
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
CRmAssassinateFilter::CRmAssassinateFilter()
{
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
        m_Flags[index] = false;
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
    nickname.IsEmpty();
    return false;
}

// Retail: 0x06ea1450
CRmPathFilter* CRmAssassinateFilter::Specialize() const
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
    struct RmWeightedPath
    {
        CRmTreePath* Path;
        float Weight;
    };
} // namespace

// The weighted pick counts each leaf once, however many paths lead to it.
// Retail: 0x06f9cb00
unsigned int CRandomMissionGenerator::PickOfferNode(RmOfferQuery const* query)
{
    WeightedVector<unsigned int> candidates;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;
    for (unsigned int leafID : m_LeafNodeIDs)
    {
        CRmVignetteNode const& node = m_Nodes.find(leafID)->second;
        std::vector<unsigned int> const& offerGroups = node.Params.OfferGroups;
        if (std::find(offerGroups.begin(), offerGroups.end(), offerGroup) == offerGroups.end())
            continue;
        std::vector<unsigned int> const& hostileGroups = node.Params.HostileGroups;
        if (std::find(hostileGroups.begin(), hostileGroups.end(), query->EnemyGroup) ==
            hostileGroups.end())
            continue;
        float const difficulty = query->Difficulty;
        for (CRmDifficultyWindow const& window : node.Windows.Windows)
        {
            if (!window.IsInRange(difficulty))
                continue;

            candidates.Items.insert(candidates.Items.end(), 1,
                                    std::pair<unsigned int, float>(node.NodeID,
                                                                   node.Params.Weight));
            break;
        }
    }

    if (candidates.Items.empty())
        return 0xffffffff;

    std::pair<unsigned int, float> const* picked = candidates.Pick();
    if (picked != candidates.Items.data() + candidates.Items.size())
        return picked->first;
    return 0xffffffff;
}

// Walks from the leaf to the root and puts each decision in front, so the path reads from the
// root.
// Retail: 0x06f9cd00
void CRandomMissionGenerator::CollectTreePaths(std::vector<CRmTreePath>* outPaths,
                                               unsigned int nodeID, CRmDifficultyWindow window,
                                               int offerGroup)
{
    static std::list<bool> choices;

    CRmVignetteNode const& node = m_Nodes.find(nodeID)->second;
    if (node.Parents.empty())
    {
        outPaths->insert(outPaths->end(), CRmTreePath());
        std::vector<bool>& bits = outPaths->back().Bits;
        for (bool choice : choices)
            bits.push_back(choice);
        return;
    }

    for (unsigned int parentID : node.Parents)
    {
        CRmVignetteNode const& parent = m_Nodes.find(parentID)->second;
        bool const bit = parent.Children.front() == nodeID;

        std::list<CRmDifficultyWindow>::const_iterator parentWindow =
            parent.Windows.Windows.begin();
        while (parentWindow != parent.Windows.Windows.end() && !parentWindow->Overlaps(&window))
            ++parentWindow;
        if (parentWindow == parent.Windows.Windows.end())
            continue;

        std::vector<unsigned int> const& offerGroups = parent.Params.OfferGroups;
        if (!offerGroups.empty() &&
            std::find(offerGroups.begin(), offerGroups.end(),
                      (unsigned int)offerGroup) == offerGroups.end())
            continue;

        choices.insert(choices.begin(), bit);
        CRmDifficultyWindow const shifted(window.GetMin() - parent.Params.Difficulty.GetMax(),
                                          window.GetMax() - parent.Params.Difficulty.GetMin());
        CollectTreePaths(outPaths, parent.NodeID, shifted, offerGroup);
        choices.erase(choices.begin());
    }
}

// Null when every path has the weight 0.
// Retail: 0x06f9d070
CRmTreePath* CRandomMissionGenerator::PickTreePath(std::vector<CRmTreePath>* paths)
{
    std::vector<RmWeightedPath> weighted;
    for (CRmTreePath& path : *paths)
    {
        RmWeightedPath entry;
        entry.Path = &path;
        entry.Weight = 1.0f;
        weighted.insert(weighted.end(), entry);
        float& weight = weighted.back().Weight;

        unsigned int currentID = m_RootNodeID;
        for (bool bit : path.Bits)
        {
            CRmVignetteNode const& node = m_Nodes.find(currentID)->second;
            bool const uniform = (node.FirstChildChance == UNIFORM_CHILD_CHANCE);
            double const chance =
                uniform ? 1.0 / (double)node.Children.size()
                         : (double)node.FirstChildChance;
            if (bit)
            {
                weight = (float)(chance * weight);
                currentID = node.Children[0];
            }
            else
            {
                weight = (float)((1.0 - chance) * weight);
                currentID = node.Children[1];
            }
        }
    }

    double sum = 0.0;
    for (RmWeightedPath const& weightedPath : weighted)
        sum += weightedPath.Weight;
    float const total = (float)sum;
    if (sum == 0.0)
        return nullptr;

    float const target = (float)(
        (double)rand() * (double)(3.0517578e-05f) * total);
    double accum = 0.0;
    for (RmWeightedPath const& weightedPath : weighted)
    {
        accum += weightedPath.Weight;
        if ((double)target <= accum)
            return weightedPath.Path;
    }
    return nullptr;
}

// Retail: 0x06f9d2b0
bool CRandomMissionGenerator::ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID,
                                             float difficulty, int offerGroup)
{
    bool chosen = false;
    std::vector<CRmTreePath> paths;
    CollectTreePaths(&paths, offerNodeID, CRmDifficultyWindow(difficulty, difficulty),
                     offerGroup);
    if (paths.empty())
        return chosen;

    CRmTreePath* picked = PickTreePath(&paths);
    if (picked == nullptr)
        return chosen;
    chosen = true;
    if (&outPath->Bits != &picked->Bits)
        outPath->Bits = picked->Bits;
    return chosen;
}

// Declared in Comms/Voices.h. It is defined here because of the order in which the static
// objects of this file are built.
std::vector<VoiceProperties> g_VoiceProperties;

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
    char s_RmVignetteSolarName[0x20];

    // From easy to hard; pilot_choices of KillableSolars.ini says how many of them a solar
    // uses.
    char const* const RM_SOLAR_PILOT_NAMES[RM_SOLAR_PILOT_COUNT] = {
        "pilot_rm_solar_easiest",
        "pilot_rm_solar_easy",
        "pilot_rm_solar_hard",
        "pilot_rm_solar_hardest",
    };

    // The difficulty number that the player sees.
    float RemapRmOfferDifficulty(float difficulty)
    {
        double const logThreshold = 0.900376;
        double const logScale = 6.3693;
        double const logOffset = 13.668;
        double const cubeScale = 15.193;
        double const squareScale = 28.236;
        double const linearScale = 28.682;
        double const cubicOffset = 1.0113;

        double const d = (double)difficulty;
        double mapped = 0.0;
        if (!(d < logThreshold))
            mapped = std::log(d) * logScale + logOffset;
        else
            mapped = d * linearScale + (d * d * d * cubeScale - d * d * squareScale) - cubicOffset;
        if (mapped < 0.0)
            mapped = 0.0;
        int const rounded = (int)std::floor(mapped + 0.5);
        float rank = (float)rounded;
        if (1.0f > rank)
            rank = 1.0f;
        return rank;
    }
} // namespace

// The size is a weighted pick from the sizes that come closest to the difficulty, one for each
// NPC level the faction has. Count is 0 when none fits.
// Retail: 0x06f98780
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, unsigned int faction)
{
    EncounterShip line;
    line.ShipClasses.push_back(CreateID(s_RmNpcShipClass));
    std::list<NpcShipArch*> archs;
    GetFactionShipLineArchs(faction, &line, &archs);

    int const MAX_NPC_LEVEL = 25;
    bool levels[MAX_NPC_LEVEL + 1] = {};
    for (NpcShipArch* arch : archs)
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
        std::vector<float> const& diffs = g_RmNpcRankToDifficulty[level];
        for (unsigned int index = 0; index < diffs.size(); ++index)
        {
            if (!(diffs[index] > difficulty))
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
        choice.Size.Difficulty = g_RmNpcRankToDifficulty[level][count - 1];
        choice.Size.Level = level;
        choice.Size.Count = count;
        choice.Weight = (unsigned int)count < weightCount ? (float)weights[count] : 0.0f;
        choices.insert(choices.end(), 1, choice);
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
    char s_RmVignetteShipName[0x20];

    std::set<unsigned int> s_ReportedShipGroupFactions;

    // Logs once per faction.
    void LogShipGroupFaction(int line, unsigned int faction, unsigned int formationID,
                             char const* problem)
    {
        if (!s_ReportedShipGroupFactions.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Faction 0x%08x (formation 0x%08x) %s; random missions with "
                "its ships are not offered\n",
                __FILE__, line, faction, formationID, problem);
    }
} // namespace

// The group gets the faction's "fighters" formation, else its default one. No ships without
// [FactionProps] or without the formation.
// Retail: 0x06f97580
bool __cdecl BuildRmShips(RmShipGroup* group, unsigned int groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, RmShipKind firstShipKind,
                          RmShipKind otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel)
{
    if (size.Count == 0)
        return false;

    unsigned int formationType = CreateID("fighters");
    CFactionProps* const props = GetFactionProps(&groupID);
    if (props == nullptr)
    {
        LogShipGroupFaction(__LINE__, groupID, group->Formation.ID,
                            "has no [FactionProps] in faction_prop.ini");
        return false;
    }
    props->GetFormation(&formationType, &group->Formation.ID);
    Formation const* const formation = FindFormation(&group->Formation.ID);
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

    char levelClass[8];
    if (size.Level == 0)
        std::strcpy(levelClass, "D1");
    else
        std::sprintf(levelClass, "D%d", size.Level);
    classID = CreateID(levelClass);
    AppendUnique(&classIDs, classID);

    NpcShipArch* const arch = PickFactionShipLineArch(groupID, &classes, -1);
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
                ship.Loot.insert(ship.Loot.end(), 1, *loot);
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

        std::sprintf(s_RmVignetteShipName, "Vignette_ship_%X", s_RmVignetteShipCounter);
        ++s_RmVignetteShipCounter;
        ship.Nickname = s_RmVignetteShipName;
        group->Ships.insert(group->Ships.end(), 1, ship);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // What the two functions below have reported.
    std::set<std::pair<unsigned int, int>> s_ReportedCriticalLoot;
    std::set<unsigned int> s_ReportedBonusLoot;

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
    void LogMissingCriticalLoot(unsigned int faction, RmCriticalLootMode mode)
    {
        if (!s_ReportedCriticalLoot.insert(std::make_pair(faction, mode)).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: VignetteCriticalLoot.ini has no [critical_loot] for faction "
                "0x%08x with type %s; random missions that need it are not offered\n",
                __FILE__, __LINE__, faction, CriticalLootModeName(mode));
    }

    // Logs once per faction.
    void LogMissingBonusLoot(unsigned int faction, float difficulty)
    {
        if (!s_ReportedBonusLoot.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: RMLootInfo.ini has no [RMBonusLoot] with a weight for "
                "faction 0x%08x at difficulty %g; its random mission ships drop no bonus loot\n",
                __FILE__, __LINE__, faction, (double)difficulty);
    }
} // namespace

// Without fitting critical loot there is no offer; without bonus loot the group has no loot.
// Retail: 0x06f979b0
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const* position,
                              bool friendly, NpcNameParams* targetName)
{
    component->Active = true;
    unsigned int const groupID =
        friendly ? (unsigned int)query->OfferGroup : query->EnemyGroup;

    component->Groups.insert(component->Groups.end(), 1, RmShipGroup());
    RmShipGroup* const group = &component->Groups.back();
    group->Required = block->Required;
    group->ClearPriorTargets = block->ClearPriorTargets;
    group->SpawnTriggerMode = block->SpawnTriggerMode;
    group->SpawnTriggerParam = block->SpawnTriggerParam;
    group->Position = *position;
    group->Attitude = friendly ? RM_ATTITUDE_FRIENDLY : RM_ATTITUDE_HOSTILE;
    group->System = FindSystemInfo(&query->DestSys);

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
            RmCriticalLoot* const critical =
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
bool CRmPathFilter::CreateOffer(RmOfferQuery const* /*Query*/, CRmOffer** outOffer)
{
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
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
                          Vector const* position, float share, int delay)
    {
        RmShipBlock block = {};
        block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.SpawnTriggerParam = delay;
        PickRmShipFormationSize(&block.Size, share, (unsigned int)query->OfferGroup);
        RmShipBlock const friendly = CopyFriendlyRmShipBlock(&block);
        return BuildRmShipGroup(query, ships, &friendly, position, true, nullptr);
    }
} // namespace

// *outOffer gets the offer even when a part of it failed.
// Retail: 0x06f9a700
bool CRmDestroySolarsFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    constexpr float HOSTILE_SHIPS_DIFFICULTY_SHARE = 0.6f;
    // Seconds after the start of the phase.
    constexpr int FRIENDLY_AT_INSTALLATION_DELAY = 1;
    constexpr int HOSTILE_AFTER_30_S_DELAY = 8;
    constexpr int FRIENDLY_AFTER_30_S_DELAY = 9;

    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(RM_MACHINE_DESTROY_SOLARS);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

    offer->General.Active = true;
    offer->Type = RM_MISSION_TYPE_DESTROY_SOLARS;
    bool success = FillSolarSpawns(query, &offer->Solars);
    Vector const position = query->ObjectivePos;
    offer->Ships.Position = position;

    double divisor =
        (double)((int)m_HostileShipsAfter30S +
                            (int)m_HostileShipsAtInstallation) +
        (double)(int)m_HostileWaves * 0.5;
    if (!(1.0 <= divisor))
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
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAtInstallation)
    {
        bool const built = AddFriendlyShips(query, &offer->Ships, &position, friendlyShare,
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
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAfter30S)
    {
        bool const built = AddFriendlyShips(query, &offer->Ships, &position, friendlyShare,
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
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (*outOffer == offer)
        return success;

    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    *outOffer = offer;
    offer->AddRef();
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

    RmSolarFormation* const formation = PickSolarFormation(&types);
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
        entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, scaled));
    }

    SpawnSolars(query, query->EnemyGroup, query->Difficulty, formation, &entries,
                &solars->Solars);
    return true;
}

// Helpers local to this file.
namespace
{
    // Fills the formation's slots of each solar type until the difficulty is used up. The flags
    // make big or defensive solars mission targets.
    void SpawnFormationSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                              RmSolarFormation* formation,
                              std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                              std::list<RmSolarSpawn>* outSolars, bool pkBigSolar,
                              bool pkDefensiveSolars)
    {
        int const slotCount = formation->GetSlotCount();
        float committed = 0.0f;
        for (auto const& [arch, scaled] : *entries)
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

                    std::sprintf(s_RmVignetteSolarName, "Vignette_solar_%X", s_RmVignetteSolarCounter);
                    ++s_RmVignetteSolarCounter;
                    unsigned int length = (unsigned int)std::strlen(s_RmVignetteSolarName);
                    if (length > sizeof(solar.Nickname.Data) - 1)
                        length = sizeof(solar.Nickname.Data) - 1;
                    std::memcpy(solar.Nickname.Data, s_RmVignetteSolarName, length);
                    solar.Nickname.Data[length] = '\0';
                    solar.Nickname.Length = length;

                    solar.Faction = enemyGroup;
                    solar.Orientation = slot->Orientation;
                    solar.Position.x = slot->Position.x + query->ObjectivePos.x;
                    solar.Position.y = slot->Position.y + query->ObjectivePos.y;
                    solar.Position.z = slot->Position.z + query->ObjectivePos.z;
                    solar.ArchetypeID = arch->ArchetypeID;
                    solar.LoadoutID = arch->LoadoutID;

                    float const fractionCap = 0.999f;
                    float fraction = (scaled - arch->DifficultyMin) /
                                     (arch->DifficultyMax - arch->DifficultyMin);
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
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, m_PkBigSolar,
                         m_PkDefensiveSolars);
}

// Splits the difficulty between the waves. *outOffer gets the offer even when a part of it
// failed.
// Retail: 0x06f9b790
bool CRmAssassinateFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(
        m_Flags[RM_ASN_ASSASSINATE_SHIP] ? RM_MACHINE_ASSASSINATE_SHIP : RM_MACHINE_ASSASSINATE_SOLAR);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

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
        FactionNames* const names = GetFactionNames(&scaled.EnemyGroup);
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

    if (*outOffer == offer)
        return success;

    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    *outOffer = offer;
    offer->AddRef();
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
    Vector position;
    position.x = query->ObjectivePos.x + offset.x;
    position.y = query->ObjectivePos.y + offset.y;
    position.z = query->ObjectivePos.z + offset.z;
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
        success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE2])
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = FOLLOW_UP_SHIPS_LEFT;
            PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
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
            success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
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
                BuildRmShipGroup(query, targetShips, &block, &position, false, targetName);
            success = success && built;
        }
    }

    targetShips->EndTriggerMode = endTriggerMode;
    targetShips->EndTriggerParam = endTriggerParam;
    return success;
}

// Retail: 0x06f9c410
bool CRmAssassinateFilter::FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships,
                                          float share, CRmSolarComponent* solars,
                                          NpcNameParams* targetName) const
{
    // Seconds.
    constexpr int FRIENDLY_AT_MAIN_BATTLE_DELAY = 1;
    constexpr int SECOND_WAVE_DELAY = 8;
    constexpr int FRIENDLY_AFTER_30_S_DELAY = 60;
    constexpr int FIRST_WHOOP_UP_DELAY = 9;
    constexpr int LATER_WHOOP_UP_DELAY = 25;
    constexpr int TARGET_AFTER_NON_TARGET_WAVE_DELAY = 45;
    constexpr int REINFORCEMENT_DELAY = 120;
    // The waves of friendly ships that arrive after the battle.
    constexpr int WHOOP_UP_WAVES = 3;
    // The target's group gets this much more difficulty when no other wave is at the main
    // battle.
    constexpr float LONE_TARGET_SHARE_FACTOR = 1.3f;

    Vector const position = query->ObjectivePos;
    bool success = true;
    if (m_Flags[RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE])
        success = FillDefensiveSolars(query, solars);
    ships->Position = query->ObjectivePos;
    float friendlyShare = share * 0.5f;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;

    RmShipBlock hostile;
    RmShipBlock friendly;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        ResetRmShipBlock(&hostile, true, false, true, false, false, RM_SPAWN_DEFAULT, -1);
        ResetRmShipBlock(&friendly, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                         FRIENDLY_AT_MAIN_BATTLE_DELAY);
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
        {
            PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE])
        {
            PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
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
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AFTER30S])
        {
            friendly.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            friendly.SpawnTriggerParam = FRIENDLY_AFTER_30_S_DELAY;
            PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        {
            hostile.Required = false;
            hostile.KillAllShips = true;
            hostile.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.SpawnTriggerParam = HOSTILE_WAVE_DELAY;
            PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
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
            bool const built =
                BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        return success;
    }

    if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
    {
        bool const target = m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
        ResetRmShipBlock(&hostile, target, false, target, false, false, RM_SPAWN_DEFAULT, -1);
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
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
        friendlyShare = share * TARGET_GROUP_SHARE_FACTOR;
        if (!m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
            friendlyShare = friendlyShare * LONE_TARGET_SHARE_FACTOR;
        PickRmShipFormationSize(&hostile.Size, friendlyShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, ships, &hostile, &position, false, targetName);
        success = success && built;
    }
    if (m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS])
    {
        ResetRmShipBlock(&hostile, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                         HOSTILE_WAVE_DELAY);
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
        success = success && built;
    }
    if (!m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        return success;

    ResetRmShipBlock(&hostile, false, false, false, false, false, RM_SPAWN_WAVE_DELAY,
                     REINFORCEMENT_DELAY);
    PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
    bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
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

    RmSolarFormation* const formation = PickSolarFormation(&types);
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
    entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, perSolar));

    SpawnSolars(query, query->EnemyGroup, total, formation, &entries, &solars->Solars);
    return true;
}

// None of the solars is a mission target.
// Retail: 0x06f9bb00
void CRmAssassinateFilter::SpawnSolars(
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, false, false);
}

// Releases the old offer first, so *outOffer is null when nothing fits. Picks a leaf, then a
// path that leads to it.
// Retail: 0x06f9f6d0
bool CRandomMissionGenerator::BuildOffer(RmOfferQuery const* query, CRmOffer** outOffer,
                                         CRmTreePath* outPath)
{
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }

    // A saved mission can name a system, a zone or a base that a mod has removed.
    CSystemInfo* const system = FindSystemInfo(&query->DestSys);
    if (system != nullptr)
        RegisterRmDestSystem(query->DestSys);
    if (system == nullptr || system->FindZone(query->ObjectiveZone) == nullptr ||
        FindContentBaseInfo(&query->OfferBase) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: A random mission names the system 0x%08x, the zone 0x%08x "
                "and the base 0x%08x, and one of them does not exist; the mission is left out\n",
                __FILE__, __LINE__, query->DestSys, query->ObjectiveZone, query->OfferBase);
        return false;
    }

    if (query->OfferGroup == -1)
        return false;
    if (query->EnemyGroup == NO_AFFILIATION)
        return false;
    // The offer texts and the costume need the [FactionProps] of both factions. A saved mission
    // can name factions that a mod has removed.
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;
    if (GetFactionProps(&offerGroup) == nullptr || GetFactionProps(&query->EnemyGroup) == nullptr)
        return false;
    if (query->Reward <= 0)
        return false;
    if (!(query->RepReward > 0.0f))
        return false;
    if (!(query->RepHit < 0.0f))
        return false;
    if (query->OfferBase == 0)
        return false;
    if (query->Difficulty < 0.0f || std::isnan(query->Difficulty))
        return false;
    if (query->Difficulty > g_RmMaxDifficulty)
        return false;
    if (query->ObjectiveZone == 0)
        return false;
    {
        double const x = query->ObjectivePos.x;
        double const y = query->ObjectivePos.y;
        double const z = query->ObjectivePos.z;
        if (x * x + y * y + z * z == 0.0)
            return false;
    }
    if (query->PlayerID == 0)
        return false;
    if (query->DestSys == 0)
        return false;

    unsigned int const offerNodeID = PickOfferNode(query);
    if (offerNodeID == 0xffffffff)
        return false;
    if (!ChooseTreePath(outPath, offerNodeID, query->Difficulty, query->OfferGroup))
        return false;
    return BuildOfferFromPath(outPath, query, outOffer);
}

// The filters have no virtual destructor and are freed without one. The offer is created only
// when the walk reaches the end of the path.
// Retail: 0x06f9e9b0
bool CRandomMissionGenerator::BuildOfferFromPath(CRmTreePath const* path,
                                                 RmOfferQuery const* query,
                                                 CRmOffer** outOffer)
{
    CRmPathFilter* filter = new CRmPathFilter();
    CSystemInfo* system = FindSystemInfo(&query->DestSys);
    VignetteZoneType const zoneType = system->FindZone(query->ObjectiveZone)->VignetteType;

    bool builtFlag = false;
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<bool>::const_iterator bitIt = path->Bits.begin();
    for (; bitIt != path->Bits.end(); ++bitIt)
    {
        if ((node->Params.AllowableZoneTypes & zoneType) == 0)
            break;
        bool const bit = *bitIt;
        if (filter->ApplyNode(node, bit) && filter->HasMissionType())
        {
            CRmPathFilter* specialized = filter->Specialize();
            ::operator delete(static_cast<void*>(filter));
            filter = specialized;
        }
        unsigned int const nextID = bit ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
    }

    if (bitIt == path->Bits.end() && filter->CreateOffer(query, outOffer) &&
        *outOffer != nullptr)
    {
        CRmOffer* const offer = *outOffer;
        offer->MissionSystem = FindSystemInfo(&query->DestSys);
        offer->OfferGroup = query->OfferGroup;
        offer->HostileGroup = query->EnemyGroup;
        offer->Difficulty = RemapRmOfferDifficulty(query->Difficulty);
        offer->Reward = query->Reward;
        offer->RepHit = query->RepHit;
        offer->RepReward = query->RepReward;
        offer->OfferBase = query->OfferBase;
        unsigned int const offerGroup = (unsigned int)query->OfferGroup;
        offer->McCostume = GetFactionProps(&offerGroup)->McCostume;
        pub::GetVoiceID(offer->VoiceID, "mc_leg_m01");
        BuildOfferTexts(query, path, filter, *outOffer, outOffer);
        CRmOffer* const built = *outOffer;
        if (built->MachineType > 0 && built->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        {
            RmRef<CRmOffer> holder(built);
            BuildCommSequences(path, holder);
        }
        builtFlag = true;
    }

    ::operator delete(static_cast<void*>(filter));
    return builtFlag;
}

// For each objective the text of the last node counts. A "replace" offer text drops the texts
// before it.
// Retail: 0x06f9e1f0
void CRandomMissionGenerator::BuildOfferTexts(RmOfferQuery const* query,
                                              CRmTreePath const* path, CRmPathFilter* filter,
                                              CRmOffer* source, CRmOffer** outOffer)
{
    CRmOffer* const offer = *outOffer;
    FmtStr* const text = &offer->Text;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;
    bool const offerGroupSingular = GetFactionProps(&offerGroup)->SingularNickname;
    bool const hostileGroupSingular = GetFactionProps(&query->EnemyGroup)->SingularNickname;

    CRmVignetteNode* node = &m_Nodes.find(m_RootNodeID)->second;
    CRmObjectiveText objectives;
    text->BeginMadLib(0x50001);

    std::vector<bool>::const_iterator bitIt = path->Bits.begin();
    for (;;)
    {
        std::map<int, CRmParamText> const& nodeTexts = node->Params.ObjectiveText.Texts;
        for (auto const& [key, nodeText] : nodeTexts)
        {
            std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
                objectives.Texts.insert(std::make_pair(key, CRmParamText()));
            inserted.first->second = nodeText;
        }

        std::vector<CRmOfferText>& offerTexts = node->Params.OfferTexts;
        if (!offerTexts.empty())
        {
            int const count = (int)offerTexts.size();
            int index = 0;
            if (count - 1 != 0)
                index = RandomIndex(count);
            CRmOfferText* const chosen = &offerTexts[0] + (unsigned int)index;
            if (!chosen->IsAppend())
            {
                text->Reset();
                text->BeginMadLib(0x50001);
            }
            chosen->Build(offerGroupSingular, hostileGroupSingular, text, source);
        }

        if (!node->Params.RewardText.IsEmpty())
            offer->RewardText = node->Params.RewardText;
        if (!node->Params.FailureText.IsEmpty())
            offer->FailureText = node->Params.FailureText;

        if (node->Children.empty())
            break;
        unsigned int const nextID = *bitIt ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }

    BuildObjectives(query, outOffer, &objectives, filter);
}

// The guide objectives get a nav marker, the others mark their targets. The first objective
// with a key counts.
// Retail: 0x06f9dee0
void CRandomMissionGenerator::BuildObjectives(RmOfferQuery const* query, CRmOffer** outOffer,
                                              CRmObjectiveText const* texts,
                                              CRmPathFilter* /*Filter*/)
{
    RmRef<CRmOffer> holder(*outOffer);
    CRmVignetteOffer* const offer = static_cast<CRmVignetteOffer*>(holder.Get());
    CRmObjectiveMap* const generalMap = &offer->General.Objectives;
    CRmObjectiveMap* const solarMap = &offer->Solars.Objectives;
    CRmObjectiveMap* const targetMap = &offer->TargetShips.Objectives;
    CRmObjectiveMap* const shipMap = &offer->Ships.Objectives;

    for (auto const& [textKey, text] : texts->Texts)
    {
        int key = textKey;
        CRmParamText* objective = nullptr;
        if (key == RM_OBJ_GUIDE_TO_MAIN_BATTLE || key == RM_OBJ_GUIDE_TO_PRE_BATTLE ||
            key == RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)
        {
            CRmObjectiveNavMarker* const guide = new CRmObjectiveNavMarker(&text);
            guide->SetMarker(query->DestSys, IDS_TIP_MISSION_WAYPOINT, query->ObjectivePos);
            objective = guide;
        }
        else
        {
            objective = new CRmObjectiveTargets(&text);
        }

        CRmObjectiveMap* map = nullptr;
        switch (key)
        {
        case RM_OBJ_GUIDE_TO_PRE_BATTLE:
        case RM_OBJ_GUIDE_TO_MAIN_BATTLE:
        case RM_OBJ_RETURN_TO_BATTLE:
        case RM_OBJ_DESTROY_LOOT:
        case RM_OBJ_TRACTOR_LOOT:
        case RM_OBJ_RETURN_LOOT:
        case RM_OBJ_JETTISON_LOOT:
            map = generalMap;
            break;
        case RM_OBJ_KILL_BIG_SOLAR:
        case RM_OBJ_KILL_OTHER_SOLARS:
            map = solarMap;
            break;
        case RM_OBJ_GUIDE_TO_MAIN_FROM_PRE:
        case RM_OBJ_PB_KILL_SHIPS:
        case RM_OBJ_PB_KILL_BIG_SHIPS:
        case RM_OBJ_PB_DONT_KILL_SHIPS:
            map = targetMap;
            break;
        case RM_OBJ_MB_KILL_SHIPS:
        case RM_OBJ_MB_KILL_BIG_SHIPS:
        case RM_OBJ_MB_DONT_KILL_SHIPS:
            map = shipMap;
            break;
        default:
            break;
        }

        switch (key)
        {
        case RM_OBJ_PB_KILL_SHIPS:
        case RM_OBJ_MB_KILL_SHIPS:
            key = RM_OBJ_KILL_SHIPS;
            break;
        case RM_OBJ_PB_KILL_BIG_SHIPS:
        case RM_OBJ_MB_KILL_BIG_SHIPS:
            key = RM_OBJ_KILL_BIG_SHIPS;
            break;
        case RM_OBJ_PB_DONT_KILL_SHIPS:
        case RM_OBJ_MB_DONT_KILL_SHIPS:
            key = RM_OBJ_DONT_KILL_SHIPS;
            break;
        default:
            break;
        }

        // The objective has an unknown name in VignetteParams.ini.
        if (map == nullptr)
        {
            delete objective;
            continue;
        }
        if (!map->Objectives.insert(std::make_pair(key, objective)).second)
            delete objective;
    }
}

// Retail: 0x06f9e770
void CRandomMissionGenerator::BuildCommSequences(CRmTreePath const* path, RmRef<CRmOffer> offer)
{
    CRmVignetteOffer* const vignette = static_cast<CRmVignetteOffer*>(offer.Get());
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<bool>::const_iterator bitIt = path->Bits.begin();
    for (;;)
    {
        std::vector<RmCommSequence> const& sequences = node->Params.CommSequences;
        for (RmCommSequence const& sequence : sequences)
        {
            {
                CRmConversation local;
                vignette->General.Conversations.insert(vignette->General.Conversations.end(),
                                                       local);
            }
            CRmConversation& conversation = vignette->General.Conversations.back();
            conversation.SetTrigger(sequence.Trigger);
            double const fraction =
                (double)std::rand() * (double)(3.0517578125e-05f);
            double const delay =
                ((double)sequence.MaxDelay - (double)sequence.MinDelay) *
                    fraction +
                (double)sequence.MinDelay;
            conversation.SetDelay((float)delay);
            for (RmCommLine const& commLine : sequence.Lines)
            {
                CRmLine* const line = new CRmLine();
                line->TargetKind = sequence.Target;
                line->SpeakerKind = commLine.Speaker;
                line->SetText(commLine.Text);
                CGcsLine* const appended = line;
                conversation.AppendLine(appended);
            }
        }
        if (node->Children.empty())
            break;
        unsigned int const nextID = *bitIt ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }
}
