// Reads the encounter parameters of a system, picks their factions and permutations, and spawns
// their formations.
//
// Retail: Content.dll.

#include "EncounterParameters.h"

#include "NPCs/Cargo.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "Formations.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"
#include "SpaceSupport/SpawnPlacement.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "Decomp/TextBuffer.h"
#include "X86Math/X86Math.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>

// Variables local to this file.
namespace
{
    // Formations that an error line has named, by id.
    std::set<unsigned int> s_ReportedFormations;
    // A zone and a ship_by_npc_arch.
    std::set<std::pair<SpaceZoneID, unsigned int>> s_ReportedShips;
    // An encounter and a formation_by_class.
    std::set<std::pair<unsigned int, unsigned int>> s_ReportedClasses;
} // namespace

// Constants local to this file.
namespace
{
    // times_to_create = infinite
    constexpr int TIMES_TO_CREATE_INFINITE = -1;
    // Before the first Refresh.
    constexpr float NEVER_REROLLED = -1.0f;
    constexpr int DIFFICULTY_UNSET = -1;
    // The start of the calm of a player who has not fought.
    constexpr double NEVER_IN_COMBAT = -1.0;
    // Lifetime of the leader of an arriving formation in single player, in seconds.
    constexpr float SP_ARRIVAL_LIFETIME = 76.0f;
} // namespace

EncounterShip::EncounterShip()
    : Arch(nullptr)
    , MinCount(1)
    , MaxCount(1)
    , DifficultyOffset(0)
{
    NpcArch.Clear();
    PilotJob.Clear();
}

// Retail: 0x06ef5b50
EncounterFormation::EncounterFormation(INIReader* reader)
    : FeelingToFormation(false)
    , RerollFrequency(ENCOUNTER_REROLL_EVERY)
    , FeelingMask(ENCOUNTER_FEELING_ANY)
    , FeelingValue(-1)
    , Faction(NO_AFFILIATION)
    , Behavior(GUIDE_TYPE_NONE)
    , ZoneCreationDistance(1500.0)
    , TimesToCreate(TIMES_TO_CREATE_INFINITE)
    , AllowSimultaneousCreation(true)
    , TimesCreated(0)
    , Longevity(24)
{
    Formation.Clear();
    FormationByClass.Clear();
    Arrival.fill(true);
    ParseSection(reader);
}

// The first formation or formation_by_class line counts. pilot_job belongs to the ship line
// before it.
// Retail: 0x06ef5ca0
bool EncounterFormation::ParseSection(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("ship_by_class"))
        {
            EncounterShip ship;
            ship.MinCount = reader->GetValueInt(0);
            ship.MaxCount = reader->GetValueInt(1);
            AppendUnique(&ship.ShipClasses, CreateID(reader->GetValueString(2)));
            if (!reader->IsValueEmpty(3))
                ship.DifficultyOffset = reader->GetValueInt(3);
            Ships.push_back(ship);
        }
        else if (reader->IsValue("ship_by_npc_arch"))
        {
            EncounterShip ship;
            ship.MinCount = reader->GetValueInt(0);
            ship.MaxCount = reader->GetValueInt(1);
            ship.NpcArch.ID = CreateNicknameID(reader->GetValueString(2));
            Ships.push_back(ship);
        }
        else if (reader->IsValue("make_class"))
        {
            // All values go to the last ship line.
            if (Ships.empty())
                continue;
            EncounterShip& ship = Ships.back();
            unsigned int index = 0;
            if (reader->IsValueEmpty(0))
                continue;
            do
            {
                AppendUnique(&ship.MakeClasses, CreateID(reader->GetValueString(index)));
                ++index;
            } while (!reader->IsValueEmpty(index));
        }
        else if (reader->IsValue("pilot"))
        {
        }
        else if (reader->IsValue("pilot_job"))
        {
            if (Ships.empty())
                continue;
            Ships.back().PilotJob.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation"))
        {
            if (Formation.IsEmpty() && FormationByClass.IsEmpty())
                Formation.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("formation_by_class"))
        {
            if (FormationByClass.IsEmpty() && Formation.IsEmpty())
                FormationByClass.ID = CreateNicknameID(reader->GetValueString());
        }
        else if (reader->IsValue("behavior"))
        {
            Behavior = ParseGuideBehavior(reader->GetValueString());
        }
        else if (reader->IsValue("arrival"))
        {
            ParseArrival(reader);
        }
        else if (reader->IsValue("longevity"))
        {
            Longevity = reader->GetValueInt(0);
        }
        else if (reader->IsValue("allow_simultaneous_creation"))
        {
            if (strcmp(reader->GetValueString(), "yes") == 0 ||
                strcmp(reader->GetValueString(), "true") == 0)
                AllowSimultaneousCreation = true;
            else if (strcmp(reader->GetValueString(), "no") == 0 ||
                     strcmp(reader->GetValueString(), "false") == 0)
                AllowSimultaneousCreation = false;
        }
        else if (reader->IsValue("zone_creation_distance"))
        {
            ZoneCreationDistance = (double)reader->GetValueInt(0);
        }
        else if (reader->IsValue("times_to_create"))
        {
            if (strcmp(reader->GetValueString(), "infinite") == 0)
                TimesToCreate = TIMES_TO_CREATE_INFINITE;
            else
                TimesToCreate = reader->GetValueInt(0);
        }
        else if (reader->IsValue("feeling_to_local") || reader->IsValue("feeling_to_group") ||
                 reader->IsValue("feeling_to_formation") || reader->IsValue("explicit_group"))
        {
            if (!FeelingToFormation)
                ParseFeeling(reader);
        }
    }

    return !Ships.empty();
}

// group_reroll_frequency does not get here: ParseSection passes only the feeling_* and
// explicit_group keys.
// Retail: 0x06ef3cf0
void EncounterFormation::ParseFeeling(INIReader* reader)
{
    FeelingValue = -1;
    if (reader->IsValue("group_reroll_frequency"))
    {
        char const* value = reader->GetValueString(0);
        if (value == nullptr)
            RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "synch") == 0)
            RerollFrequency = ENCOUNTER_REROLL_SYNCH;
        else if (strcmp(value, "every") == 0)
            RerollFrequency = ENCOUNTER_REROLL_EVERY;
        else if (strcmp(value, "once") == 0)
            RerollFrequency = ENCOUNTER_REROLL_ONCE;
        return;
    }
    if (!reader->IsValue("feeling_to_formation"))
        return;

    FeelingToFormation = true;
    char const* feeling = reader->GetValueString(0);
    if (strcmp(feeling, "friendly") == 0)
        FeelingMask = ENCOUNTER_FEELING_FRIENDLY;
    else if (strcmp(feeling, "hostile") == 0)
        FeelingMask = ENCOUNTER_FEELING_HOSTILE;
    else if (strcmp(feeling, "same") == 0)
        FeelingMask = ENCOUNTER_FEELING_SAME;
    else if (strcmp(feeling, "any") == 0)
        FeelingMask = ENCOUNTER_FEELING_ANY;
    RerollFrequency = ENCOUNTER_REROLL_EVERY;
    FeelingValue = reader->GetValueInt(1);
}

// Replaces the flags of the arrival lines before it. The values apply in their order.
// Retail: 0x06ef6360
void EncounterFormation::ParseArrival(INIReader* reader)
{
    Arrival.fill(false);

    unsigned int index = 0;
    if (reader->IsValueEmpty(0))
        return;
    char name[50];
    do
    {
        // A leading '-' clears the flag. A name is cut to 49 characters.
        char const* value = reader->GetValueString(index);
        ++index;
        bool set = true;
        if (value[0] == '-')
        {
            set = false;
            ++value;
        }
        CopyToBuffer(name, value);

        if (_stricmp(name, "all") == 0)
        {
            Arrival[ARRIVAL_TRADELANE] = set;
            Arrival[ARRIVAL_DOCK_ROLL] = set;
            Arrival[ARRIVAL_OBJECT_STATION] = set;
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
            Arrival[ARRIVAL_CRUISE] = set;
            Arrival[ARRIVAL_BUZZ] = set;
        }
        else if (_stricmp(name, "tradelane") == 0)
        {
            Arrival[ARRIVAL_TRADELANE] = set;
        }
        else if (_stricmp(name, "object_all") == 0)
        {
            Arrival[ARRIVAL_OBJECT_STATION] = set;
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_docking_ring") == 0)
        {
            Arrival[ARRIVAL_OBJECT_DOCKING_RING] = set;
        }
        else if (_stricmp(name, "object_capital") == 0)
        {
            Arrival[ARRIVAL_OBJECT_CAPITAL] = set;
        }
        else if (_stricmp(name, "object_jump_gate") == 0)
        {
            Arrival[ARRIVAL_OBJECT_JUMP_GATE] = set;
        }
        else if (_stricmp(name, "object_station") == 0)
        {
            Arrival[ARRIVAL_OBJECT_STATION] = set;
        }
        else if (_stricmp(name, "cruise") == 0)
        {
            Arrival[ARRIVAL_CRUISE] = set;
        }
        else if (_stricmp(name, "buzz") == 0)
        {
            Arrival[ARRIVAL_BUZZ] = set;
        }
    } while (!reader->IsValueEmpty(index));
}

// Retail: 0x06ef3950
EncounterParameters::EncounterParameters()
    : m_SystemID(NO_SYSTEM_ID)
    , m_ZoneID(NO_ZONE_ID)
    , m_RerollInterval(0.0f)
    , m_LastRerollTime(0.0f)
    , m_Difficulty(0)
    , m_CurrentPermutation(nullptr)
{
    m_Nickname.Clear();
}

// Retail: 0x06ef3830
EncounterParameters::EncounterParameters(INIReader* reader, unsigned int id, StarSystemID systemID)
    : m_SystemID(systemID)
    , m_ZoneID(NO_ZONE_ID)
    , m_RerollInterval(0.0f)
    , m_LastRerollTime(NEVER_REROLLED)
    , m_Difficulty(DIFFICULTY_UNSET)
    , m_CurrentPermutation(nullptr)
{
    m_Nickname.ID = id;
    Load(reader);
}

// A permutation names formations by their index.
void EncounterParameters::CheckPermutations(char const* fileName)
{
    int const formationCount = (int)m_Formations.size();
    for (unsigned int line = 0; line < m_Permutations.size(); ++line)
    {
        std::vector<EncounterPermutationEntry>& entries = m_Permutations[line].Entries;
        std::vector<EncounterPermutationEntry>::iterator entry = entries.begin();
        while (entry != entries.end())
        {
            if (entry->FormationIndex >= 0 && entry->FormationIndex < formationCount)
            {
                ++entry;
                continue;
            }
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [Creation] permutation line %u names formation %d, but "
                    "the file has %d [EncounterFormation] sections; the entry is left out\n",
                    __FILE__, __LINE__, fileName, line + 1, entry->FormationIndex, formationCount);
            entry = entries.erase(entry);
        }
    }
}

void EncounterParameters::CheckFormations(char const* fileName)
{
    // feeling_to_formation names a formation by its index. With an unknown index the line is
    // ignored.
    int const formationCount = (int)m_Formations.size();
    for (unsigned int index = 0; index < m_Formations.size(); ++index)
    {
        EncounterFormation& formation = m_Formations[index];
        if (!formation.FeelingToFormation)
            continue;
        if (formation.FeelingValue >= 0 && formation.FeelingValue < formationCount)
            continue;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [EncounterFormation] %u names formation %d in "
                "feeling_to_formation, but the file has %d; the line is ignored\n",
                __FILE__, __LINE__, fileName, index, formation.FeelingValue, formationCount);
        formation.FeelingToFormation = false;
    }

    // The first ship line gives the leader. With a minimum count below 1 a spawn can have no
    // leader, and SpawnFormation then drops it.
    for (unsigned int index = 0; index < m_Formations.size(); ++index)
    {
        std::vector<EncounterShip> const& ships = m_Formations[index].Ships;
        if (ships.empty() || ships.front().MinCount >= 1)
            continue;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: the first ship line of [EncounterFormation] %u has a "
                "minimum count of %d; a spawn without a ship from it is dropped\n",
                __FILE__, __LINE__, fileName, index, ships.front().MinCount);
    }
}

// Returns whether the first formation has a ship line.
// Retail: 0x06ef3ab0
bool EncounterParameters::Load(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("EncounterFormation"))
        {
            EncounterFormation formation(reader);
            m_Formations.push_back(formation);
        }
        else if (reader->IsHeader("Creation"))
        {
            ParseCreation(reader);
        }
    }

    // A file without an [EncounterFormation] spawns nothing.
    if (m_Formations.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: encounter 0x%08x has no [EncounterFormation]; it spawns "
                "nothing\n",
                __FILE__, __LINE__, reader->GetFileName(), m_Nickname.ID);
        m_Permutations.clear();
    }
    bool const hasShips = !m_Formations.empty() && !m_Formations[0].Ships.empty();

    CheckPermutations(reader->GetFileName());
    CheckFormations(reader->GetFileName());

    // Without a permutation there is one with all formations.
    if (m_Permutations.empty())
    {
        std::vector<EncounterPermutationEntry> entries;
        for (unsigned int index = 0; index < m_Formations.size(); ++index)
        {
            EncounterPermutationEntry entry;
            entry.FormationIndex = (int)index;
            entry.Star = false;
            entries.push_back(entry);
        }
        EncounterPermutation permutation;
        permutation.Entries = entries;
        permutation.Weight = 1.0f;
        m_Permutations.push_back(permutation);
    }

    // Refresh cannot pick a permutation when the weights add up to 0.
    float weightSum = 0.0f;
    for (EncounterPermutation const& choice : m_Permutations)
        weightSum += choice.Weight;
    if (weightSum <= 0.0f)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: the [Creation] permutation weights add up to %g; the "
                "encounter spawns nothing\n",
                __FILE__, __LINE__, reader->GetFileName(), (double)weightSum);
    }
    return hasShips;
}

// The last permutation line with an interval sets it for the whole encounter.
// Retail: 0x06ef3ef0
void EncounterParameters::ParseCreation(INIReader* reader)
{
    std::vector<EncounterPermutationEntry> entries;
    while (reader->ReadValue())
    {
        entries.clear();
        if (!reader->IsValue("permutation"))
            continue;

        char const* text = reader->GetValueString(0);
        int const length = (int)strlen(text);
        int position = 0;
        while (position < length && text[position] == ' ')
            ++position;
        EncounterPermutationEntry entry;
        entry.FormationIndex = (int)ParseNumber(text + position);
        entry.Star = false;
        entries.push_back(entry);

        // Numbers are separated by ' ' or '+'. A '*' after a number marks its entry.
        while (position < length && text[position] >= '0' && text[position] <= '9')
            ++position;
        while (position < length)
        {
            while (position < length && (text[position] == ' ' || text[position] == '+'))
                ++position;
            if (position == length)
                break;
            if (text[position] == '*')
            {
                entries.back().Star = true;
                ++position;
                continue;
            }
            entry.FormationIndex = (int)ParseNumber(text + position);
            entry.Star = false;
            entries.push_back(entry);
            while (position < length && text[position] >= '0' && text[position] <= '9')
                ++position;
        }

        EncounterPermutation permutation;
        permutation.Weight = (float)reader->GetValueInt(1);
        permutation.Entries = entries;
        m_Permutations.push_back(permutation);

        if (!reader->IsValueEmpty(2))
            m_RerollInterval = (float)reader->GetValueInt(2);
    }
}

// Retail: 0x06ef39a0
void EncounterParameters::ApplyDifficulty(int level)
{
    if (m_Difficulty != DIFFICULTY_UNSET)
        return;
    m_Difficulty = level;
    for (EncounterFormation& formation : m_Formations)
    {
        for (EncounterShip& ship : formation.Ships)
        {
            if (ship.ShipClasses.empty())
                continue;
            // Class names are cut to 9 characters.
            int tag = ship.DifficultyOffset + m_Difficulty;
            if (tag < 1)
                tag = 1;
            char name[10];
            FormatToBuffer(name, "diff%d", tag);
            AppendUnique(&ship.ShipClasses, CreateID(name));
        }
    }
}

// Keeps the factions of the zone that have a ship for every ship line.
// Retail: 0x06ef4180
bool EncounterParameters::BuildFormationFactions(EncounterFormation* formation)
{
    formation->Factions.Items.clear();

    std::vector<unsigned int> npcArchs;
    std::vector<ReputationGroupID> allowed;
    bool haveClassLine = false;
    for (EncounterShip const& ship : formation->Ships)
    {
        if (ship.NpcArch.ID != 0)
        {
            npcArchs.push_back(ship.NpcArch.ID);
            continue;
        }
        std::vector<ReputationGroupID> shipFactions;
        GetShipLineFactions(&ship, &shipFactions);
        allowed = haveClassLine ? IntersectIDs(allowed, shipFactions) : shipFactions;
        haveClassLine = true;
    }
    if (!npcArchs.empty())
    {
        std::vector<ReputationGroupID> archFactions;
        GetNpcArchFactions(npcArchs, &archFactions);
        allowed = haveClassLine ? IntersectIDs(allowed, archFactions) : archFactions;
    }

    for (std::pair<ReputationGroupID, float> const& choice : Factions.Items)
    {
        if (Contains(allowed, choice.first))
            formation->Factions.Items.push_back(choice);
    }
    if (formation->Factions.Items.empty() && !npcArchs.empty())
        ReportShipWithoutFaction(npcArchs);
    ReportMissingFormationClass(*formation);
    return !formation->Factions.Items.empty();
}

// Only for ship_by_npc_arch: a ship_by_class line can need several classes, and the factions
// that fit are drawn from the zone.
void EncounterParameters::ReportShipWithoutFaction(std::vector<unsigned int> const& npcArchs) const
{
    for (unsigned int const npcArch : npcArchs)
    {
        std::vector<ReputationGroupID> owners;
        GetNpcArchFactions(std::vector<unsigned int>(1, npcArch), &owners);
        bool const owned = std::any_of(Factions.Items.begin(), Factions.Items.end(),
                                       [&owners](std::pair<ReputationGroupID, float> const& choice)
                                       { return Contains(owners, choice.first); });
        if (owned)
            continue;
        if (s_ReportedShips.insert(std::make_pair(m_ZoneID, npcArch)).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [Zone] %s: encounter %s names ship_by_npc_arch %s, but no "
                    "faction of the zone has this npc_ship; the encounter is left out\n",
                    __FILE__, __LINE__, FormatLogID((unsigned int)m_ZoneID, true),
                    m_Nickname.GetLogString(), FormatLogID(npcArch, true));
        }
        return;
    }
}

void EncounterParameters::ReportMissingFormationClass(EncounterFormation const& formation) const
{
    unsigned int const formationClass = formation.FormationByClass.ID;
    if (formationClass == 0)
        return;
    for (std::pair<ReputationGroupID, float> const& choice : formation.Factions.Items)
    {
        unsigned int formationID;
        if (GetFactionProps(choice.first)->GetFormation(formationClass, &formationID))
            continue;
        if (s_ReportedClasses.insert(std::make_pair(m_Nickname.ID, formationClass)).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [Zone] %s: encounter %s names formation_by_class %s, but a "
                    "faction of the zone has no formation of this class; its ships have no formation\n",
                    __FILE__, __LINE__, FormatLogID((unsigned int)m_ZoneID, true),
                    m_Nickname.GetLogString(), FormatLogID(formationClass, true));
        }
        return;
    }
}

// Helpers local to this file.
namespace
{
    // Whether faction has one of the feelings in mask towards otherFaction.
    bool HasFeeling(unsigned int mask, ReputationGroupID faction, ReputationGroupID otherFaction)
    {
        if (mask == ENCOUNTER_FEELING_SAME)
            return faction == otherFaction;
        return (mask & GetFactionFeelingMask(faction, otherFaction)) != 0;
    }

    // first tells about the first refresh, reroll about the end of the reroll interval.
    bool IsFactionRerollDue(EncounterReroll frequency, bool first, bool reroll)
    {
        switch (frequency)
        {
        case ENCOUNTER_REROLL_ONCE:
            return first;
        case ENCOUNTER_REROLL_SYNCH:
            return reroll;
        case ENCOUNTER_REROLL_EVERY:
            return true;
        default:
            return false;
        }
    }
} // namespace

// A formation with a feeling takes only factions with that feeling towards the faction of the
// other formation.
// Retail: 0x06ef44b0
bool EncounterParameters::PickFaction(EncounterFormation* formation)
{
    WeightedVector<ReputationGroupID> choices;
    if (formation->FeelingToFormation)
    {
        // Load has checked the index.
        ReputationGroupID const otherFaction = m_Formations[formation->FeelingValue].Faction;
        for (std::pair<ReputationGroupID, float> const& choice : formation->Factions.Items)
        {
            if (HasFeeling(formation->FeelingMask, choice.first, otherFaction))
                choices.Items.push_back(choice);
        }
    }
    else
    {
        choices = formation->Factions;
    }
    if (choices.Items.empty())
        return false;

    std::pair<ReputationGroupID, float> const* picked = choices.Pick();
    if (picked == choices.Items.data() + choices.Items.size())
        return false;
    formation->Faction = picked->first;
    return true;
}

// Returns false when a formation finds no faction. The reroll interval starts again with every
// successful call.
// Retail: 0x06ef52d0
bool EncounterParameters::Refresh(float time)
{
    bool const first = m_LastRerollTime == NEVER_REROLLED;
    bool const reroll = first || time - m_LastRerollTime >= m_RerollInterval;
    if (first)
    {
        for (EncounterFormation& formation : m_Formations)
            BuildFormationFactions(&formation);
    }

    CSystemInfo* system = FindSystemInfo(m_SystemID);
    for (EncounterFormation& formation : m_Formations)
    {
        // Objects that are gone no longer count.
        std::vector<WorldObjectID>& objects = formation.CreatedObjects;
        objects.erase(std::remove_if(objects.begin(), objects.end(),
                                     [system](WorldObjectID id) { return system->FindShip(id) == nullptr; }),
                      objects.end());
        if (reroll)
            formation.TimesCreated = 0;
        if (!formation.FeelingToFormation &&
            IsFactionRerollDue(formation.RerollFrequency, first, reroll) && !PickFaction(&formation))
            return false;
    }

    // These depend on the factions picked above.
    for (EncounterFormation& formation : m_Formations)
    {
        if (formation.FeelingToFormation &&
            IsFactionRerollDue(formation.RerollFrequency, first, reroll) && !PickFaction(&formation))
            return false;
    }

    if (reroll)
    {
        std::vector<EncounterPermutation>::iterator const picked =
            PickByWeight(m_Permutations, &EncounterPermutation::Weight);
        m_CurrentPermutation = picked != m_Permutations.end() ? &*picked : nullptr;
    }

    m_LastRerollTime = time;
    return true;
}

// Helpers local to this file.
namespace
{
    // The escorts of a trader carry the same goods as their leader. GenerateCargo has already
    // filled the leader, so the loop starts at the second ship: with a second CargoDesc the
    // server would create two pods for a hardpoint and later use one that is deleted.
    void GenerateFormationCargo(std::list<ContentNpcShipParams>* blocks)
    {
        std::vector<CargoPick> cargo;
        GenerateCargo(&blocks->front(), &cargo);
        if (cargo.empty())
            return;
        std::list<ContentNpcShipParams>::iterator block = blocks->begin();
        for (++block; block != blocks->end(); ++block)
        {
            if (!Contains(block->ClassIDs, CreateID("class_freighter")) &&
                !Contains(block->ClassIDs, CreateID("class_transport")))
                continue;
            cargo.front().Count = 1;
            FitCargoToHold(block->ShipArchID, &cargo);
            for (CargoPick const& pick : cargo)
            {
                pub::SpaceObj::CargoDesc const entry = {pick.GoodID, pick.Count};
                block->Cargo.push_back(entry);
            }
        }
    }
} // namespace

int EncounterParameters::CreateFormationShips(SpawnRequest const* request,
                                              EncounterFormation* formation)
{
    std::list<ContentNpcShipParams> blocks;
    SpawnPlan plan;
    SpawnFormation(request, &plan, formation, &blocks);
    if (blocks.empty())
        return 0;

    std::list<CContentNpcShip*> ships;
    bool const fromDock = plan.Kind == SPAWN_PLAN_DOCK;
    FindSystemInfo(m_SystemID)->CreateNpcShips(blocks, fromDock ? plan.DockTarget : NO_OBJECT_ID, &ships);
    if (!fromDock && request->Arrival)
    {
        // The docking hail stays silent for the new ships at first.
        CGcsDockHailHandler* handler =
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(GCS_HANDLER_DOCK_HAIL));
        for (CContentNpcShip* ship : ships)
        {
            handler->SuppressHail(ship->SpaceObjID, nullptr,
                                  CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
        }
    }
    for (CContentNpcShip* ship : ships)
    {
        ship->SetEncounterParamsID(m_Nickname.ID);
        formation->CreatedObjects.push_back(ship->SpaceObjID);
    }
    return (int)blocks.size();
}

bool EncounterParameters::IsFactionWelcome(CContentPlayerShip const* playerShip, ReputationGroupID faction) const
{
    float standing;
    pub::Reputation::GetReputation(playerShip->ReputationHandle->GetReputation(), faction, standing);
    bool const hostile = standing <= REP_HOSTILE_THRESHOLD;
    // In single player hostile factions come only when SpacePop allows them.
    if (hostile && pub::SinglePlayer() && !SpacePopGetHostileClamp())
        return false;
    unsigned int const excluded =
        hostile ? PLAYER_FLAG_NO_HOSTILE_ENCOUNTERS : PLAYER_FLAG_NO_FRIENDLY_ENCOUNTERS;
    if ((FindContentPlayerStateByShip(playerShip->SpaceObjID)->GetFlags() & excluded) != 0)
        return false;

    // During a fight new ships come only below the max_battle_size of the zone, after a fight
    // only when its relief_time is over.
    ZonePopulation const& population =
        FindSystemInfo(m_SystemID)->FindZone(m_ZoneID)->Population;
    if (playerShip->IsInCombat())
    {
        return (unsigned int)playerShip->GetHostileContactCount() <
               (unsigned int)population.MaxBattleSize;
    }
    if (playerShip->GetCalmSince() == NEVER_IN_COMBAT)
        return true;
    double const elapsed = GetContentGameTime() - playerShip->GetCalmSince();
    return elapsed > 0.0 && (float)elapsed >= population.ReliefTime;
}

// Helpers local to this file.
namespace
{
    // Whether the limits of the formation allow another spawn.
    bool IsReadyToSpawn(EncounterFormation const& formation)
    {
        return (formation.AllowSimultaneousCreation || formation.CreatedObjects.empty()) &&
               (formation.TimesToCreate == TIMES_TO_CREATE_INFINITE ||
                formation.TimesCreated < formation.TimesToCreate) &&
               formation.Faction != NO_AFFILIATION && !formation.Ships.empty();
    }

    // False when a ship line finds no archetype. The lines after it keep their old one.
    bool PickShipArchs(EncounterFormation* formation)
    {
        for (EncounterShip& ship : formation->Ships)
        {
            if (ship.NpcArch.ID == 0)
                ship.Arch = PickFactionShipLineArch(formation->Faction, &ship, -1);
            else
                ship.Arch = FindNpcShipArch(ship.NpcArch.ID);
            if (ship.Arch == nullptr)
                return false;
        }
        return true;
    }
} // namespace

// Entries without a star stop at the first formation that spawns ships. Entries with a star
// ignore the density limits.
// Retail: 0x06ef54e0
int EncounterParameters::Spawn(SpawnRequest const* request, bool starred,
                               std::list<DensityRestriction> const& restrictions)
{
    // Refresh could not pick a permutation.
    if (m_CurrentPermutation == nullptr)
        return 0;

    int result = 0;
    for (EncounterPermutationEntry const& entry : m_CurrentPermutation->Entries)
    {
        EncounterFormation* formation = &m_Formations[entry.FormationIndex];
        if (entry.Star != starred || !IsFactionWelcome(request->PlayerShip, formation->Faction))
            continue;
        if (!IsReadyToSpawn(*formation) || !PickShipArchs(formation))
            continue;
        ++formation->TimesCreated;
        if (!starred && !CheckDensityRestrictions(&request->Placement, restrictions, formation))
            continue;
        result = CreateFormationShips(request, formation);
        if (result != 0 && !starred)
            break;
    }
    return result;
}

// A ship line counts once for each restriction, whatever its number of ships.
// Retail: 0x06ef5a20
bool EncounterParameters::CheckDensityRestrictions(SpaceObjPlacement const* placement,
                                                    std::list<DensityRestriction> const& restrictions,
                                                    EncounterFormation const* formation)
{
    for (DensityRestriction const& restriction : restrictions)
    {
        unsigned int const type = restriction.Type.ID;
        int count = 0;
        for (EncounterShip const& ship : formation->Ships)
        {
            if (Contains(ship.ShipClasses, type) || Contains(ship.MakeClasses, type))
            {
                ++count;
                continue;
            }
            if (ship.NpcArch.ID == 0)
                continue;
            // Spawn has checked that the archetype exists.
            NpcShipArch const* arch = FindNpcShipArch(ship.NpcArch.ID);
            if (Contains(arch->NpcClasses, type))
                ++count;
        }
        int const nearbyShips = CountNpcShipsNear(FindSystemInfo(m_SystemID), placement,
                                           g_EncounterDensityRadiusSP, ENCOUNTER_RESTRICTION_CONE,
                                           &type);
        if (count >= 1 && nearbyShips + count > restriction.MaxCount)
            return false;
    }
    return true;
}

// No ships are left in blocks when the formation cannot be placed.
// Retail: 0x06ef4eb0
void EncounterParameters::SpawnFormation(SpawnRequest const* request, SpawnPlan* plan,
                                          EncounterFormation const* formation,
                                          std::list<ContentNpcShipParams>* blocks)
{
    CSystemInfo* system = FindSystemInfo(m_SystemID);
    SystemZone const* zone = system->FindZone(m_ZoneID);
    BuildFormationBlocks(formation, blocks, zone, request->ControllerID);
    // The first ship leads the formation and has the guide. When the first ship line gives no
    // ship, nothing is spawned.
    if (blocks->empty() || blocks->front().GuideDesc == nullptr)
    {
        blocks->clear();
        return;
    }
    if (pub::SinglePlayer() && request->Arrival && !blocks->empty())
        blocks->front().InitialLifeTime = SP_ARRIVAL_LIFETIME;

    bool const placed = PlaceSpawnFormation(request, system, zone,
                                             formation->ZoneCreationDistance, formation->Arrival,
                                             plan, formation->Faction, blocks);
    if (!placed)
    {
        blocks->clear();
        return;
    }

    // A leader with patrol_path follows the path it is placed on. Only the arrival "cruise" gives
    // one.
    CGuideDescBase const* leaderDesc = blocks->front().GuideDesc;
    if (leaderDesc != nullptr && leaderDesc->Type == GUIDE_TYPE_PATROL_PATH && plan->Path == nullptr)
    {
        static std::set<unsigned int> s_ReportedPathlessEncounters;
        if (s_ReportedPathlessEncounters.insert(m_Nickname.ID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Encounter 0x%08x has behavior patrol_path and an arrival "
                    "other than cruise; a formation placed that way has no path and is not "
                    "spawned\n",
                    __FILE__, __LINE__, m_Nickname.ID);
        }
        blocks->clear();
        return;
    }

    NameFormationBlocks(blocks, formation);
    SetLeaderGuideTargets(system, plan, &blocks->front());
    ContentNpcShipParams const& leader = blocks->front();
    // BuildFormationBlocks gives the leader a CGuideDesc.
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader.GuideDesc.Get());
    if (desc != nullptr)
    {
        desc->Plan = *plan;
        if (desc->Type == GUIDE_TYPE_TRADE)
            GenerateFormationCargo(blocks);
    }

    Transform placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.rotation.e[row][column] = leader.Orientation.e[row][column];
    }
    placement.translation = leader.Position;

    // formation_by_class picks one of the faction's formations.
    IDString formationID;
    formationID.Clear();
    if (!formation->FormationByClass.IsEmpty())
        GetFactionProps(formation->Faction)->GetFormation(formation->FormationByClass.ID,
                                                          &formationID.ID);
    else if (!formation->Formation.IsEmpty())
        formationID.ID = formation->Formation.ID;
    if (!formationID.IsEmpty() && blocks->size() > 1)
    {
        // An unknown formation cannot be laid out, so nothing is spawned.
        Formation* const layout = FindFormation(formationID.ID);
        if (layout == nullptr)
        {
            if (s_ReportedFormations.insert(formationID.ID).second)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: Encounter 0x%08x names formation 0x%08x, which does "
                        "not exist; the encounter formation is not spawned\n",
                        __FILE__, __LINE__, m_Nickname.ID, formationID.ID);
            }
            blocks->clear();
            return;
        }
        PlaceFormationBlocks(blocks, layout, placement);
    }

    for (ContentNpcShipParams const& block : *blocks)
        SpacePopClampBlockAttitudes(request->PlayerShip, &block);
}

// Only the first ship of the first line has a guide.
// Retail: 0x06ef4780
void EncounterParameters::BuildFormationBlocks(EncounterFormation const* formation,
                                               std::list<ContentNpcShipParams>* blocks,
                                               SystemZone const* zone, ContentControllerID controllerID)
{
    int lineIndex = 0;
    for (std::vector<EncounterShip>::const_iterator line = formation->Ships.begin();
         line != formation->Ships.end(); ++line, ++lineIndex)
    {
        ContentNpcShipParams params;
        params.ControllerID = controllerID;
        CGuideDesc* desc = new CGuideDesc();
        params.GuideDesc.Adopt(desc);
        NpcShipArch const* arch = line->Arch;
        params.Level = arch->Level;
        if (lineIndex == 0)
        {
            desc->WanderZone = &zone->ZoneID;
            desc->Type = formation->Behavior;
        }
        else
        {
            params.GuideDesc.Reset();
        }
        params.Longevity = (float)formation->Longevity;
        params.InitialLifeTime = (float)((double)formation->Longevity * 2.0);

        int const count = RandomIndex(line->MaxCount - line->MinCount + 1) + line->MinCount;
        for (int shipIndex = 0; shipIndex < count; ++shipIndex)
        {
            ApplyNpcShipArch(&params, arch, nullptr,
                             line->PilotJob.IsEmpty() ? nullptr : &line->PilotJob);
            if (shipIndex > 0)
                params.GuideDesc.Reset();
            for (unsigned int classID : line->MakeClasses)
            {
                if (!Contains(params.ClassIDs, classID))
                    params.ClassIDs.push_back(classID);
            }
            blocks->push_back(params);
        }
    }
}

// The escorts get the designation of their leader.
// Retail: 0x06ef4cf0
void __cdecl NameFormationBlocks(std::list<ContentNpcShipParams>* blocks,
                                 EncounterFormation const* formation)
{
    NpcNameRequest request(blocks->front().GuideDesc->Type, (int)blocks->size(),
                            0, 0, 0);
    for (std::list<ContentNpcShipParams>::iterator block = blocks->begin(); block != blocks->end(); ++block)
    {
        request.RankLevel = block->Level;
        request.ShipArchID = block->ShipArchID;
        NpcNameParams name;
        PickNpcNameGender(formation->Faction, &name);
        if (BuildNpcName(formation->Faction, &request, &name, true))
        {
            ApplyNpcShipFaction(formation->Faction, name.Gender, &*block);
            CreateNpcNameReputation(&name, block->ReputationHandle.GetAddress());
        }
        if (block == blocks->begin())
        {
            GetFirstNameValue(&name.First, &name.Second, &request.Desig);
            GetFirstNameLastValue(&name.First, &name.Second, &request.DesigNumber);
        }
        ++request.EscortNumber;
    }
}
