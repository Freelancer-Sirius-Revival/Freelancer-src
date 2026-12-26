// The random mission generator: loads the vignette tree and its tables, picks a path through
// the tree and builds the offer from it.
//
// Retail: Content.dll.

#include "RandomMissionGen.h"

#include "Comms/Gcs.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionDB.h"
#include "RandomMissionMachine.h"
#include "Encounters/EncounterParameters.h"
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
#include "Decomp/TextOrEmpty.h"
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

// Without a named zone the number of the nav map cell.
// Retail: 0x06f98010
unsigned int __cdecl GetRmZoneAtPosition(const CSystemInfo* system, const Vector& position)
{
    const Vector where = position;
    const unsigned int MAX_ZONES = 20;
    constexpr float ZONE_REACH = 1.0f;
    // Half the width of the nav map at scale 1. It has 8 by 8 cells.
    constexpr float NAV_MAP_HALF_WIDTH = 133333.0f;
    constexpr int NAV_MAP_GRID_CELLS = 8;
    SpaceZoneID zones[MAX_ZONES];
    unsigned int zoneCount = 0;
    pub::System::InZones(system->GetSystemID(), where, ZONE_REACH, zones, MAX_ZONES, zoneCount);

    std::vector<std::pair<SpaceZoneID, float>> named;
    if (zoneCount > 0)
        named.reserve(zoneCount);
    for (unsigned int index = 0; index < zoneCount; ++index)
    {
        unsigned int nameID = 0;
        if (pub::Zone::GetName(zones[index], nameID) == 0 && nameID != 0)
        {
            const float radius = pub::Zone::GetRadius(zones[index]);
            named.push_back(std::pair<SpaceZoneID, float>(zones[index], radius));
        }
    }

    SpaceZoneID bestZone = NO_ZONE_ID;
    float bestRadius = -1.0f;
    for (const auto& [zoneID, radius] : named)
    {
        if (radius < bestRadius || bestRadius == -1.0f)
        {
            bestRadius = radius;
            bestZone = zoneID;
        }
    }
    if (bestZone != NO_ZONE_ID)
        return (unsigned int)bestZone;

    float scale = 0.0f;
    pub::GetNavMapScale(system->GetSystemID(), scale);
    const float size = NAV_MAP_HALF_WIDTH / scale;
    const float cell = size * 0.25f;
    const int column = (int)(
        std::floor(((double)where.x + (double)size) /
                   (double)cell));
    const int row = (int)(
        std::floor(((double)where.z + (double)size) /
                   (double)cell));
    return (unsigned int)(row + column * NAV_MAP_GRID_CELLS + 1);
}

// Variables local to this file. They are built before s_RandomMissionGenerator, whose constructor
// fills them.
namespace
{
    // The reward of each difficulty of Diff2Money.ini.
    std::map<float, int> s_RmDiff2Money;
} // namespace

// Interpolates between the entries of Diff2Money.ini and rounds the result.
// Retail: 0x06f98380
unsigned int __cdecl RmDifficultyToMoney(float difficulty)
{
    std::map<float, int>::iterator hi = s_RmDiff2Money.begin();
    while (hi != s_RmDiff2Money.end() && hi->first <= difficulty)
        ++hi;

    if (hi == s_RmDiff2Money.end())
    {
        // No job is offered at or above the last entry.
        return 0;
    }

    float loKey = 0.0f;
    int loMoney = 0;
    if (hi != s_RmDiff2Money.begin())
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

// Retail: 0x06f9d550
CRandomMissionGenerator::CRandomMissionGenerator()
    : m_Loaded(false)
    , m_Linked(false)
    , m_RootNodeID(NO_NODE_ID)
{
    INIReader reader;
    if (OpenContentDataINI("RandomMissions\\NpcRankToDiff.ini", &reader))
    {
        reader.WarnUnknownNames();
        LoadNpcRankToDifficulty(&reader);
        reader.Close();
    }

    if (OpenContentDataINI("RandomMissions\\Diff2Money.ini", &reader))
    {
        reader.WarnUnknownNames();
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
                    s_RmDiff2Money.insert(std::make_pair(difficulty, money));
                }
            }
        }
        reader.Close();
    }

    if (OpenContentDataINI("RandomMissions\\RMLootInfo.ini", &reader))
    {
        reader.WarnUnknownNames();
        LoadRmLootInfo(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\SolarFormations.ini", &reader))
    {
        reader.WarnUnknownNames();
        LoadSolarFormations(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\KillableSolars.ini", &reader))
    {
        reader.WarnUnknownNames();
        LoadKillableSolars(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteCriticalLoot.ini", &reader))
    {
        reader.WarnUnknownNames();
        LoadVignetteCriticalLoot(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteParams.ini", &reader))
    {
        reader.WarnUnknownNames();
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
    m_RootNodeID = NO_NODE_ID;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// The rank, money and loot tables stay loaded.
// Retail: 0x06f9f600
void CRandomMissionGenerator::Unload()
{
    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = NO_NODE_ID;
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

    for (const auto& [nodeID, parent] : m_Nodes)
    {
        for (unsigned int index = 0; index < parent.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes[parent.Children[index]];
            child.Parents.push_back(parent.NodeID);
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
        const CRmVignetteNode& node = m_Nodes.find(m_RootNodeID)->second;
        if (node.Parents.empty())
            break;
        m_RootNodeID = node.Parents[0];
    }

    for (const auto& [nodeID, node] : m_Nodes)
    {
        if (node.Implemented)
            continue;
        for (unsigned int index = 0; index < node.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes.find(node.Children[index])->second;
            if (child.Implemented)
            {
                child.Implemented = false;
                DisableChildren(child.Children);
            }
        }
    }

    for (const auto& [nodeID, node] : m_Nodes)
    {
        if (node.Implemented && node.Children.empty())
            m_LeafNodeIDs.push_back(node.NodeID);
    }

    PropagateDifficultyWindows(m_RootNodeID);
    m_Linked = true;
}

// Also disables nodes that another, implemented parent shares.
void CRandomMissionGenerator::DisableChildren(const std::vector<unsigned int>& childIDs)
{
    for (unsigned int index = 0; index < childIDs.size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find(childIDs[index])->second;
        if (child.Implemented)
        {
            child.Implemented = false;
            DisableChildren(child.Children);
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
        for (const CRmDifficultyWindow& window : shifted.Windows)
        {
            child.Windows.AddUnique(&window);
        }

        PropagateDifficultyWindows(child.NodeID);
    }
}

namespace
{
    CRandomMissionGenerator s_RandomMissionGenerator;
} // namespace

bool BuildRmOffer(const RmOfferQuery* query, RefHandle<CRmOffer>* outOffer, CRmTreePath* outPath)
{
    return s_RandomMissionGenerator.BuildOffer(query, outOffer, outPath);
}

// Retail: 0x06f9cac0
RmOfferQuery::RmOfferQuery()
    : OfferGroup(NO_AFFILIATION)
    , EnemyGroup(NO_AFFILIATION)
    , Reward(0)
    , RepReward(0.0f)
    , RepHit(0.0f)
    , OfferBase(NO_BASE_ID)
    , Difficulty(0.0f)
    , ObjectiveZone(NO_ZONE_ID)
    , PlayerID(NO_CLIENT_ID)
    , DestSys(NO_SYSTEM_ID)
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
    for (const char* bit = TextOrEmpty(reader->GetValueString(0)); *bit != '\0'; ++bit)
        Bits.push_back(*bit == 'T');
}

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
unsigned int CRandomMissionGenerator::PickOfferNode(const RmOfferQuery* query)
{
    WeightedVector<unsigned int> candidates;
    const ReputationGroupID offerGroup = query->OfferGroup;
    for (unsigned int leafID : m_LeafNodeIDs)
    {
        const CRmVignetteNode& node = m_Nodes.find(leafID)->second;
        const std::vector<ReputationGroupID>& offerGroups = node.Params.OfferGroups;
        if (std::find(offerGroups.begin(), offerGroups.end(), offerGroup) == offerGroups.end())
            continue;
        const std::vector<ReputationGroupID>& hostileGroups = node.Params.HostileGroups;
        if (std::find(hostileGroups.begin(), hostileGroups.end(), query->EnemyGroup) ==
            hostileGroups.end())
            continue;
        const float difficulty = query->Difficulty;
        for (const CRmDifficultyWindow& window : node.Windows.Windows)
        {
            if (!window.IsInRange(difficulty))
                continue;

            candidates.Items.push_back(std::pair<unsigned int, float>(node.NodeID, node.Params.Weight));
            break;
        }
    }

    if (candidates.Items.empty())
        return NO_NODE_ID;

    const std::pair<unsigned int, float>* picked = candidates.Pick();
    if (picked != candidates.Items.data() + candidates.Items.size())
        return picked->first;
    return NO_NODE_ID;
}

// Walks from the leaf to the root and puts each decision in front, so the path reads from the
// root.
// Retail: 0x06f9cd00
void CRandomMissionGenerator::CollectTreePaths(std::vector<CRmTreePath>* outPaths,
                                               unsigned int nodeID, CRmDifficultyWindow window,
                                               ReputationGroupID offerGroup)
{
    static std::list<bool> choices;

    const CRmVignetteNode& node = m_Nodes.find(nodeID)->second;
    if (node.Parents.empty())
    {
        outPaths->push_back(CRmTreePath());
        std::vector<bool>& bits = outPaths->back().Bits;
        for (bool choice : choices)
            bits.push_back(choice);
        return;
    }

    for (unsigned int parentID : node.Parents)
    {
        const CRmVignetteNode& parent = m_Nodes.find(parentID)->second;
        const bool bit = parent.Children.front() == nodeID;

        std::list<CRmDifficultyWindow>::const_iterator parentWindow =
            parent.Windows.Windows.begin();
        while (parentWindow != parent.Windows.Windows.end() && !parentWindow->Overlaps(&window))
            ++parentWindow;
        if (parentWindow == parent.Windows.Windows.end())
            continue;

        const std::vector<ReputationGroupID>& offerGroups = parent.Params.OfferGroups;
        if (!offerGroups.empty() &&
            std::find(offerGroups.begin(), offerGroups.end(),
                      offerGroup) == offerGroups.end())
            continue;

        choices.insert(choices.begin(), bit);
        const CRmDifficultyWindow shifted(window.GetMin() - parent.Params.Difficulty.GetMax(),
                                          window.GetMax() - parent.Params.Difficulty.GetMin());
        CollectTreePaths(outPaths, parent.NodeID, shifted, offerGroup);
        choices.erase(choices.begin());
    }
}

std::vector<const CRmVignetteNode*> CRandomMissionGenerator::NodesOnPath(const CRmTreePath& path) const
{
    std::vector<const CRmVignetteNode*> nodes;
    nodes.push_back(&m_Nodes.find(m_RootNodeID)->second);
    for (bool bit : path.Bits)
    {
        const std::vector<unsigned int>& children = nodes.back()->Children;
        nodes.push_back(&m_Nodes.find(bit ? children[0] : children[1])->second);
    }
    return nodes;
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
        weighted.push_back(entry);
        float& weight = weighted.back().Weight;

        const std::vector<const CRmVignetteNode*> nodes = NodesOnPath(path);
        for (size_t index = 0; index + 1 < nodes.size(); ++index)
        {
            const CRmVignetteNode& node = *nodes[index];
            const bool uniform = (node.FirstChildChance == UNIFORM_CHILD_CHANCE);
            const double chance =
                uniform ? 1.0 / (double)node.Children.size()
                         : (double)node.FirstChildChance;
            weight = (float)((path.Bits[index] ? chance : 1.0 - chance) * weight);
        }
    }

    const std::vector<RmWeightedPath>::iterator picked = PickByWeight(weighted, &RmWeightedPath::Weight);
    return picked != weighted.end() ? picked->Path : nullptr;
}

// Retail: 0x06f9d2b0
bool CRandomMissionGenerator::ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID,
                                             float difficulty, ReputationGroupID offerGroup)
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

namespace
{
    // The difficulty number that the player sees.
    float RemapRmOfferDifficulty(float difficulty)
    {
        const double logThreshold = 0.900376;
        const double logScale = 6.3693;
        const double logOffset = 13.668;
        const double cubeScale = 15.193;
        const double squareScale = 28.236;
        const double linearScale = 28.682;
        const double cubicOffset = 1.0113;

        const double d = (double)difficulty;
        double mapped = 0.0;
        if (d >= logThreshold)
            mapped = std::log(d) * logScale + logOffset;
        else
            mapped = d * linearScale + (d * d * d * cubeScale - d * d * squareScale) - cubicOffset;
        if (mapped < 0.0)
            mapped = 0.0;
        const int rounded = (int)std::floor(mapped + 0.5);
        float rank = (float)rounded;
        if (1.0f > rank)
            rank = 1.0f;
        return rank;
    }
} // namespace

// Releases the old offer first, so *outOffer is null when nothing fits. Picks a leaf, then a
// path that leads to it.
// Retail: 0x06f9f6d0
bool CRandomMissionGenerator::BuildOffer(const RmOfferQuery* query, RefHandle<CRmOffer>* outOffer,
                                         CRmTreePath* outPath)
{
    outOffer->Reset();

    // A saved mission can name a system, a zone or a base that a mod has removed.
    CSystemInfo* const system = FindSystemInfo(query->DestSys);
    if (system != nullptr)
        RegisterRmDestSystem(query->DestSys);
    if (system == nullptr || system->FindZone(query->ObjectiveZone) == nullptr ||
        FindContentBaseInfo(query->OfferBase) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: A random mission names the system 0x%08x, the zone 0x%08x "
                "and the base 0x%08x, and one of them does not exist; the mission is left out\n",
                __FILE__, __LINE__, (unsigned int)query->DestSys, (unsigned int)query->ObjectiveZone,
                (unsigned int)query->OfferBase);
        return false;
    }

    if (query->OfferGroup == NO_AFFILIATION)
        return false;
    if (query->EnemyGroup == NO_AFFILIATION)
        return false;
    // The offer texts and the costume need the [FactionProps] of both factions. A saved mission
    // can name factions that a mod has removed.
    const ReputationGroupID offerGroup = query->OfferGroup;
    if (GetFactionProps(offerGroup) == nullptr || GetFactionProps(query->EnemyGroup) == nullptr)
        return false;
    if (query->Reward <= 0)
        return false;
    if (query->RepReward <= 0.0f)
        return false;
    if (query->RepHit >= 0.0f)
        return false;
    if (query->OfferBase == NO_BASE_ID)
        return false;
    if (query->Difficulty < 0.0f || std::isnan(query->Difficulty))
        return false;
    if (IsAboveRmMaxDifficulty(query->Difficulty))
        return false;
    if (query->ObjectiveZone == NO_ZONE_ID)
        return false;
    {
        const double x = query->ObjectivePos.x;
        const double y = query->ObjectivePos.y;
        const double z = query->ObjectivePos.z;
        if (x * x + y * y + z * z == 0.0)
            return false;
    }
    if (query->PlayerID == NO_CLIENT_ID)
        return false;
    if (query->DestSys == NO_SYSTEM_ID)
        return false;

    const unsigned int offerNodeID = PickOfferNode(query);
    if (offerNodeID == NO_NODE_ID)
        return false;
    if (!ChooseTreePath(outPath, offerNodeID, query->Difficulty, query->OfferGroup))
        return false;
    return BuildOfferFromPath(outPath, query, outOffer);
}

// The offer is created only when the walk reaches the end of the path.
// Retail: 0x06f9e9b0
bool CRandomMissionGenerator::BuildOfferFromPath(const CRmTreePath* path,
                                                 const RmOfferQuery* query,
                                                 RefHandle<CRmOffer>* outOffer)
{
    std::unique_ptr<CRmPathFilter> filter = std::make_unique<CRmPathFilter>();
    CSystemInfo* system = FindSystemInfo(query->DestSys);
    const VignetteZoneType zoneType = system->FindZone(query->ObjectiveZone)->VignetteType;

    const std::vector<const CRmVignetteNode*> nodes = NodesOnPath(*path);
    // The zone type of the last node is not tested.
    for (size_t index = 0; index + 1 < nodes.size(); ++index)
    {
        const CRmVignetteNode* const node = nodes[index];
        if ((node->Params.AllowableZoneTypes & zoneType) == 0)
            return false;
        if (filter->ApplyNode(node, path->Bits[index]) && filter->HasMissionType())
            filter = filter->Specialize();
    }

    if (filter->CreateOffer(query, outOffer) && *outOffer != nullptr)
    {
        CRmOffer* const offer = *outOffer;
        offer->MissionSystem = FindSystemInfo(query->DestSys);
        offer->OfferGroup = query->OfferGroup;
        offer->HostileGroup = query->EnemyGroup;
        offer->Difficulty = RemapRmOfferDifficulty(query->Difficulty);
        offer->Reward = query->Reward;
        offer->RepHit = query->RepHit;
        offer->RepReward = query->RepReward;
        offer->OfferBase = query->OfferBase;
        offer->McCostume = GetFactionProps(query->OfferGroup)->McCostume;
        pub::GetVoiceID(offer->VoiceID, "mc_leg_m01");
        BuildOfferTexts(query, path, filter.get(), *outOffer, outOffer);
        CRmOffer* const built = *outOffer;
        if (built->MachineType > 0 && built->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        {
            RefHandle<CRmOffer> holder(built);
            BuildCommSequences(path, holder);
        }
        return true;
    }
    return false;
}

// For each objective the text of the last node counts. A "replace" offer text drops the texts
// before it.
// Retail: 0x06f9e1f0
void CRandomMissionGenerator::BuildOfferTexts(const RmOfferQuery* query,
                                              const CRmTreePath* path, CRmPathFilter* filter,
                                              CRmOffer* source, RefHandle<CRmOffer>* outOffer)
{
    CRmOffer* const offer = *outOffer;
    FmtStr* const text = &offer->Text;
    const bool offerGroupSingular = GetFactionProps(query->OfferGroup)->SingularNickname;
    const bool hostileGroupSingular = GetFactionProps(query->EnemyGroup)->SingularNickname;

    CRmObjectiveText objectives;
    text->BeginMadLib(0x50001);

    for (const CRmVignetteNode* node : NodesOnPath(*path))
    {
        for (const auto& [key, nodeText] : node->Params.ObjectiveText.Texts)
            objectives.Texts[key] = nodeText;

        const std::vector<CRmOfferText>& offerTexts = node->Params.OfferTexts;
        if (!offerTexts.empty())
        {
            const CRmOfferText& chosen = offerTexts[PickIndex((int)offerTexts.size())];
            if (!chosen.IsAppend())
            {
                text->Reset();
                text->BeginMadLib(0x50001);
            }
            chosen.Build(offerGroupSingular, hostileGroupSingular, text, source);
        }

        if (!node->Params.RewardText.IsEmpty())
            offer->RewardText = node->Params.RewardText;
        if (!node->Params.FailureText.IsEmpty())
            offer->FailureText = node->Params.FailureText;
    }

    BuildObjectives(query, outOffer, &objectives, filter);
}

// The guide objectives get a nav marker, the others mark their targets. The first objective
// with a key counts.
// Retail: 0x06f9dee0
void CRandomMissionGenerator::BuildObjectives(const RmOfferQuery* query, RefHandle<CRmOffer>* outOffer,
                                              const CRmObjectiveText* texts,
                                              CRmPathFilter* /*Filter*/)
{
    RefHandle<CRmOffer> holder(*outOffer);
    CRmVignetteOffer* const offer = static_cast<CRmVignetteOffer*>(holder.Get());
    CRmObjectiveMap* const generalMap = &offer->General.Objectives;
    CRmObjectiveMap* const solarMap = &offer->Solars.Objectives;
    CRmObjectiveMap* const targetMap = &offer->TargetShips.Objectives;
    CRmObjectiveMap* const shipMap = &offer->Ships.Objectives;

    for (const auto& [textKey, text] : texts->Texts)
    {
        int key = textKey;
        std::unique_ptr<CRmObjective> objective;
        if (key == RM_OBJ_GUIDE_TO_MAIN_BATTLE || key == RM_OBJ_GUIDE_TO_PRE_BATTLE ||
            key == RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)
        {
            std::unique_ptr<CRmObjectiveNavMarker> guide = std::make_unique<CRmObjectiveNavMarker>(&text);
            guide->SetMarker(query->DestSys, IDS_TIP_MISSION_WAYPOINT, query->ObjectivePos);
            objective = std::move(guide);
        }
        else
        {
            objective = std::make_unique<CRmObjectiveTargets>(&text);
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

        map->Objectives.try_emplace(key, std::move(objective));
    }
}

// Retail: 0x06f9e770
void CRandomMissionGenerator::BuildCommSequences(const CRmTreePath* path, RefHandle<CRmOffer> offer)
{
    CRmVignetteOffer* const vignette = static_cast<CRmVignetteOffer*>(offer.Get());
    for (const CRmVignetteNode* node : NodesOnPath(*path))
    {
        const std::vector<RmCommSequence>& sequences = node->Params.CommSequences;
        for (const RmCommSequence& sequence : sequences)
        {
            CRmConversation& conversation = vignette->General.Conversations.emplace_back();
            conversation.SetTrigger(sequence.Trigger);
            const double delay =
                ((double)sequence.MaxDelay - (double)sequence.MinDelay) * RandomUnit() +
                (double)sequence.MinDelay;
            conversation.SetDelay((float)delay);
            for (const RmCommLine& commLine : sequence.Lines)
            {
                CRmLine* const line = new CRmLine();
                line->TargetKind = sequence.Target;
                line->SpeakerKind = commLine.Speaker;
                line->SetText(commLine.Text.Data);
                conversation.AppendLine(line);
            }
        }
    }
}
