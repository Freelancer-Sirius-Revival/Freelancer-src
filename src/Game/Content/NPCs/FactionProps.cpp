// Properties, names and goods of the factions, and how reputation changes spread between them.
//
// Retail: Content.dll.

#include "FactionProps.h"

#include "Core/IDLists.h"
#include "Core/ContentInternal.h"
#include "Decomp/Vc6Sort.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "NpcArchetypes.h"
#include "Comms/Voices.h"
#include "Encounters/Formations.h"
#include "Guides/Guides.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

// Types, variables and helpers local to this file.
namespace
{
    typedef std::map<ReputationGroupID, CFactionProps> FactionPropsMap;
    typedef std::map<ReputationGroupID, FactionNames> FactionNamesMap;
    typedef std::map<ReputationGroupID, FactionEmpathy> FactionEmpathyMap;

    // The groups that have a [FactionProps] section.
    std::vector<ReputationGroupID> s_FactionGroups;
    FactionPropsMap s_FactionProps;
    FactionNamesMap s_FactionNames;
    FactionEmpathyMap s_FactionEmpathy;

    // Timer ids for the release of names.
    unsigned int const FACTION_NAME_MSG_PILOT = NextContentTimerID();
    unsigned int const FACTION_NAME_MSG_LARGE_SHIP = NextContentTimerID();
    unsigned int const FACTION_NAME_MSG_FORMATION = NextContentTimerID();

    // Resource strings.
    constexpr unsigned int PATROL_NAME_STRID = 0x4074;
    constexpr unsigned int RAIDERS_NAME_STRID = 0x4075;
    constexpr unsigned int CONVOY_NAME_STRID = 0x4076;
    // The client writes nothing for this string.
    constexpr int NO_NAME_STRING_ID = 2;

    // Draws an index and goes on from there until one is free. False when none is free; *outIndex
    // is then the drawn index.
    template <typename IsFreeType>
    bool PickFreeIndex(int count, IsFreeType isFree, int* outIndex)
    {
        int const start = RandomIndex(count);
        for (int offset = 0; offset < count; ++offset)
        {
            *outIndex = (start + offset) % count;
            if (isFree(*outIndex))
                return true;
        }
        *outIndex = start;
        return false;
    }

    // Draws a first index and picks a free second index for it. When all of them are in use, the
    // next first index is tried. The caller has checked that a pair is free.
    template <typename IsFreeType>
    void PickFreePair(int firstCount, int secondCount, IsFreeType isFree, int* outFirst,
                      int* outSecond)
    {
        auto const hasFreeSecond = [&](int first)
        {
            return PickFreeIndex(
                secondCount, [&](int second) { return isFree(first, second); }, outSecond);
        };
        PickFreeIndex(firstCount, hasFreeSecond, outFirst);
    }

    std::vector<FactionNamePairUse>::iterator FindPairUse(std::vector<FactionNamePairUse>* uses,
                                                           int first, int second)
    {
        return std::find_if(uses->begin(), uses->end(), [first, second](FactionNamePairUse const& use)
                            { return use.First == first && use.Second == second; });
    }

    std::vector<FactionNameUse>::iterator FindNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        return std::find_if(uses->begin(), uses->end(),
                            [name](FactionNameUse const& use) { return use.Name == name; });
    }

    void AddPairUse(std::vector<FactionNamePairUse>* uses, int first, int second)
    {
        std::vector<FactionNamePairUse>::iterator const it = FindPairUse(uses, first, second);
        if (it != uses->end())
            ++it->UseCount;
        else
            uses->push_back({first, second, 1});
    }

    void AddNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        std::vector<FactionNameUse>::iterator const it = FindNameUse(uses, name);
        if (it != uses->end())
            ++it->UseCount;
        else
            uses->push_back({name, 1});
    }

    // use can be the end.
    template <typename UseType>
    void ReleaseUse(std::vector<UseType>* uses, typename std::vector<UseType>::iterator use)
    {
        if (use == uses->end())
            return;
        --use->UseCount;
        if (use->UseCount == 0)
            uses->erase(use);
    }

    void ReleasePairUse(std::vector<FactionNamePairUse>* uses, int first, int second)
    {
        ReleaseUse(uses, FindPairUse(uses, first, second));
    }

    void ReleaseNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        ReleaseUse(uses, FindNameUse(uses, name));
    }

    bool EmpathyRateLess(FactionEmpathyRate const& a, FactionEmpathyRate const& b)
    {
        return a.Rate < b.Rate;
    }

    void SetFactionNameTimer(unsigned int messageID, ReputationGroupID group)
    {
        pub::Controller::TimerExpired timer;
        timer.TimerID = messageID;
        timer.UserData = (unsigned int)group;
        constexpr float FACTION_NAME_RELEASE_SECONDS = 30.0f;
        pub::SetTimer(g_SpaceSupportControllerID, timer, FACTION_NAME_RELEASE_SECONDS);
    }

    // A group without [FactionProps] has no NPC ships and is left out of s_FactionGroups, so
    // every group in that list has properties.
    struct CFactionGroupCollector : public pub::Reputation::CEnumerator
    {
        char const* FileName = "";

        bool Execute(ReputationGroupID groupID) override
        {
            if (s_FactionProps.find(groupID) == s_FactionProps.end())
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: reputation group 0x%08x has no [FactionProps]; "
                        "it is left out of the encounter factions\n",
                        __FILE__, __LINE__, FileName, (unsigned int)groupID);
                return true;
            }
            AppendUnique(&s_FactionGroups, groupID);
            return true;
        }
    };

    struct CFactionGroupCounter : public pub::Reputation::CEnumerator
    {
    private:
        int m_Count = 0;

    public:
        bool Execute(ReputationGroupID groupID) override
        {
            (void)groupID;
            ++m_Count;
            return true;
        }

        int GetCount() const
        {
            return m_Count;
        }
    };

    double s_ReputationChangeLimit = (double)1.0f - 0.1;

    const DecompExtended::Key REPUTATION_LIMIT_KEYS[] = {
        DecompExtended::Double("Reputation", "max_reputation", &s_ReputationChangeLimit, 0.9,
                             DecompExtended::SIDE_SERVER, "reputation",
                             "Cap the resulting faction reputation from kills, damage, "
                             "bribes, mission rewards and empathy at plus or minus "
                             "this value. Direct assignments bypass the limit.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_ReputationLimitKeysRegistration(REPUTATION_LIMIT_KEYS);

    float ClampFactionReputation(double sum)
    {
        return (float)std::clamp((double)(float)sum, -s_ReputationChangeLimit,
                                 s_ReputationChangeLimit);
    }
} // namespace

// Retail: 0x06f4f060
CFactionProps::CFactionProps()
    : CCommReferrable()
    , JumpPreference(FACTION_JUMP_ANY)
    , ScanChance(1.0f)
    , ScanAnnounce(true)
    , Legality(FACTION_LEGALITY_UNSET)
    , SingularNickname(true)
    , McCostume(0)
{
}

// Retail: 0x06f4f3d0
bool CFactionProps::GetFormation(unsigned int key, unsigned int* out) const
{
    std::map<unsigned int, unsigned int>::const_iterator it = Formations.find(key);
    if (it == Formations.end())
        return false;
    *out = it->second;
    return true;
}

// Retail: 0x06f4f430
bool CFactionProps::PickSpaceCostume(int gender, Costume* out) const
{
    std::vector<unsigned int> matches;
    if (!SpaceCostumes.empty())
        matches.reserve(SpaceCostumes.size());

    for (unsigned int index = 0; index < SpaceCostumes.size(); ++index)
    {
        CostumeGender skeletonGender;
        pub::GF::GetCostumeSkeletonGender(SpaceCostumes[index], skeletonGender);
        if (gender == skeletonGender)
            matches.push_back(index);
    }

    if (matches.empty())
        return false;

    int const matchCount = (int)matches.size();
    int const pick = RandomIndex(matchCount);
    Costume const& source = SpaceCostumes[matches[pick]];
    out->CopyFrom(&source);
    return true;
}

// Retail: 0x06f4f620
bool CFactionProps::PickVoice(unsigned int roles, VoiceProfileID* out) const
{
    std::vector<VoiceProfileID> candidates(Voices.begin(), Voices.end());

    while (!candidates.empty())
    {
        int const count = (int)candidates.size();
        int pick = 0;
        if (count != 1)
            pick = RandomIndex(count);

        VoiceProperties const* props = FindVoiceProperties(candidates[pick]);
        if (props != nullptr && props->SupportsRoles(roles))
        {
            *out = candidates[pick];
            return true;
        }
        candidates.erase(candidates.begin() + pick);
    }
    return false;
}

// Retail: 0x06f4f7c0
bool CFactionProps::PickGender(CostumeGender* out) const
{
    unsigned int maleCount = 0;
    for (VoiceProfileID voice : Voices)
    {
        VoiceProperties const* props = FindVoiceProperties(voice);
        if (props != nullptr && props->SupportsRoles(VOICE_GENDER_MALE))
            ++maleCount;
    }

    if (Voices.empty())
        return false;

    // Voices without voice_properties count as female.
    int const count = (int)Voices.size();
    unsigned int const draw = (unsigned int)(RandomIndex(count));
    *out = (draw < maleCount) ? GENDER_MALE : GENDER_FEMALE;
    return true;
}

FactionNameList::FactionNameList()
    : Count(0)
    , MissingReported(false)
{
}

void FactionNameList::AddRange(INIReader const* reader)
{
    FactionNameRange range;
    range.First = reader->GetValueInt(0);
    if (reader->IsValueEmpty(1))
        range.Last = range.First;
    else
        range.Last = reader->GetValueInt(1);
    Ranges.push_back(range);
    Count += range.Last - range.First + 1;
}

// index counts through all ranges and must be below Count.
// Retail: 0x06f4f020
int FactionNameList::GetName(unsigned int index) const
{
    std::vector<FactionNameRange>::const_iterator range = Ranges.begin();
    unsigned int size = (unsigned int)(range->Last - range->First + 1);
    while (size <= index)
    {
        index -= size;
        ++range;
        size = (unsigned int)(range->Last - range->First + 1);
    }
    return range->First + (int)index;
}

// Retail: 0x06f4f050
bool FactionNameList::IsEmpty() const
{
    return Count == 0;
}

// Retail: 0x06f50ff0
FactionNames::FactionNames()
    : m_LargeShipDesig(0)
    , m_ShortGroupName(0)
{
    m_RankDesig[0] = 0;
    m_RankDesig[1] = 0;
    m_RankDesig[2] = 0;
    for (int index = 0; index < 8; ++index)
        m_NameIDs[index] = 0;
    m_RankThreshold[0] = 0;
    m_RankThreshold[1] = 0;
}

// Retail: 0x06f52230
bool FactionNames::ReadINIValue(INIReader* reader)
{
    if (reader->IsValue("affiliation"))
    {
        pub::Reputation::GetReputationGroup(m_Group, reader->GetValueString());
        pub::Reputation::GetShortGroupName(m_Group, m_ShortGroupName);
        return false;
    }
    if (reader->IsValue("firstname"))
        return false;
    std::pair<char const*, FactionNameList*> const lists[] = {
        {"firstname_male", &m_MaleFirstNames},
        {"firstname_female", &m_FemaleFirstNames},
        {"lastname", &m_LastNames},
        {"formation_desig", &m_FormationDesigs},
        {"large_ship_names", &m_LargeShipNames},
    };
    for (auto const& [key, names] : lists)
    {
        if (reader->IsValue(key))
        {
            names->AddRange(reader);
            return true;
        }
    }
    if (reader->IsValue("large_ship_desig"))
    {
        m_LargeShipDesig = reader->GetValueInt(0);
        return false;
    }
    if (!reader->IsValue("rank_desig"))
        return false;

    for (int index = 0; index < 3; ++index)
        m_RankDesig[index] = (unsigned int)reader->GetValueInt(index);
    m_RankThreshold[0] = reader->GetValueInt(3);
    m_RankThreshold[1] = reader->GetValueInt(4);
    return false;
}

// Retail: 0x06f521d0
int FactionNames::GetLargeShipDesig() const
{
    return m_LargeShipDesig;
}

// Retail: 0x06f521e0
unsigned int FactionNames::GetShortGroupName() const
{
    return m_ShortGroupName;
}

// Retail: 0x06f521f0
unsigned int FactionNames::GetNameID(int index) const
{
    return m_NameIDs[index];
}

// Retail: 0x06f52200
unsigned int FactionNames::GetRankDesig(int level) const
{
    if (level < m_RankThreshold[0])
        return m_RankDesig[0];
    if (level < m_RankThreshold[1])
        return m_RankDesig[1];
    return m_RankDesig[2];
}

// NO_NAME_STRING_ID when the faction has no names of this kind.
int FactionNames::DrawName(FactionNameList& names, char const* key)
{
    if (!names.IsEmpty())
        return names.GetName((unsigned int)RandomIndex(names.Count));

    if (!names.MissingReported)
    {
        FixedString<16> nickname = {};
        ::Reputation::GetNickname(nickname, m_Group);
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [FactionProps] %s has no %s; its ships fly without that name\n",
                __FILE__, __LINE__, nickname.Data, key);
        names.MissingReported = true;
    }
    return NO_NAME_STRING_ID;
}

// Without outFirst only the last name is drawn.
// Retail: 0x06f51520
bool FactionNames::PickPilotName(int* outFirst, int* outLast, CostumeGender gender, bool reserve)
{
    bool const male = gender == GENDER_MALE;
    FactionNameList& firstNames = male ? m_MaleFirstNames : m_FemaleFirstNames;
    bool const hasFree = (unsigned int)m_PilotNameUses.size() <
                         (unsigned int)(m_LastNames.Count * firstNames.Count);
    int first = 1;
    int last;
    if (hasFree)
    {
        auto const isFree = [this](int firstName, int lastIndex)
        {
            int const lastName = m_LastNames.GetName((unsigned int)lastIndex);
            return FindPairUse(&m_PilotNameUses, firstName, lastName) == m_PilotNameUses.end();
        };
        int index;
        if (outFirst != nullptr)
        {
            int firstIndex;
            PickFreePair(firstNames.Count, m_LastNames.Count,
                         [&](int candidate, int lastIndex)
                         { return isFree(firstNames.GetName((unsigned int)candidate), lastIndex); },
                         &firstIndex, &index);
            first = firstNames.GetName((unsigned int)firstIndex);
        }
        else
        {
            PickFreeIndex(
                m_LastNames.Count, [&](int lastIndex) { return isFree(first, lastIndex); }, &index);
        }
        last = m_LastNames.GetName((unsigned int)index);
    }
    else
    {
        if (outFirst != nullptr)
            first = DrawName(firstNames, male ? "firstname_male" : "firstname_female");
        last = DrawName(m_LastNames, "lastname");
    }

    if (reserve)
        AddPairUse(&m_PilotNameUses, first, last);
    if (outFirst != nullptr)
        *outFirst = first;
    *outLast = last;
    return hasFree;
}

// Retail: 0x06f51920
bool FactionNames::PickFormationDesig(int* outDesig, int* outNumber, bool reserve)
{
    int const NUMBERS_PER_DESIG = 20;
    bool const hasFree = (unsigned int)m_FormationDesigUses.size() <
                         (unsigned int)(m_FormationDesigs.Count * NUMBERS_PER_DESIG);
    if (hasFree)
    {
        auto const isFree = [this](int desigIndex, int number)
        {
            int const desig = m_FormationDesigs.GetName((unsigned int)desigIndex);
            return FindPairUse(&m_FormationDesigUses, desig, number) == m_FormationDesigUses.end();
        };
        int desigIndex;
        PickFreePair(m_FormationDesigs.Count, NUMBERS_PER_DESIG, isFree, &desigIndex, outNumber);
        *outDesig = m_FormationDesigs.GetName((unsigned int)desigIndex);
    }
    else
    {
        *outDesig = DrawName(m_FormationDesigs, "formation_desig");
        *outNumber = RandomIndex(NUMBERS_PER_DESIG);
    }
    if (reserve)
        AddPairUse(&m_FormationDesigUses, *outDesig, *outNumber);
    return hasFree;
}

// Retail: 0x06f51b80
bool FactionNames::PickLargeShipName(int* outName, bool reserve)
{
    int const count = m_LargeShipNames.Count;
    bool const hasFree = (unsigned int)m_LargeShipNameUses.size() < (unsigned int)count;
    if (hasFree)
    {
        auto const isFree = [this](int candidate)
        {
            int const name = m_LargeShipNames.GetName((unsigned int)candidate);
            return FindNameUse(&m_LargeShipNameUses, name) == m_LargeShipNameUses.end();
        };
        int index;
        PickFreeIndex(count, isFree, &index);
        *outName = m_LargeShipNames.GetName((unsigned int)index);
    }
    else
    {
        *outName = DrawName(m_LargeShipNames, "large_ship_names");
    }
    if (reserve)
        AddNameUse(&m_LargeShipNameUses, *outName);
    return hasFree;
}

// Retail: 0x06f51db0
void FactionNames::AddFormationDesigUse(int desig, int number)
{
    AddPairUse(&m_FormationDesigUses, desig, number);
}

// Retail: 0x06f51ee0
void FactionNames::ReleasePilotName(int first, int last, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_PilotNameUses, first, last);
        return;
    }
    FactionNamePair pending;
    pending.First = first;
    pending.Second = last;
    m_PendingPilotNames.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_PILOT, m_Group);
}

// Retail: 0x06f51fe0
void FactionNames::ReleaseLargeShipName(int name, bool immediate)
{
    if (immediate)
    {
        ReleaseNameUse(&m_LargeShipNameUses, name);
        return;
    }
    m_PendingLargeShipNames.push_back(name);
    SetFactionNameTimer(FACTION_NAME_MSG_LARGE_SHIP, m_Group);
}

// Retail: 0x06f520d0
void FactionNames::ReleaseFormationDesig(int desig, int number, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_FormationDesigUses, desig, number);
        return;
    }
    FactionNamePair pending;
    pending.First = desig;
    pending.Second = number;
    m_PendingFormationDesigs.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_FORMATION, m_Group);
}

// Retail: 0x06f513c0
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer)
{
    ReputationGroupID const group = (ReputationGroupID)timer->UserData;
    if (timer->TimerID == FACTION_NAME_MSG_PILOT)
        GetFactionNames(group)->ReleaseFirstPendingPilotName();
    else if (timer->TimerID == FACTION_NAME_MSG_LARGE_SHIP)
        GetFactionNames(group)->ReleaseFirstPendingLargeShipName();
    else if (timer->TimerID == FACTION_NAME_MSG_FORMATION)
        GetFactionNames(group)->ReleaseFirstPendingFormationDesig();
}

void FactionNames::ReleaseFirstPendingPilotName()
{
    FactionNamePair const front = m_PendingPilotNames.front();
    ReleasePilotName(front.First, front.Second, true);
    m_PendingPilotNames.pop_front();
}

void FactionNames::ReleaseFirstPendingLargeShipName()
{
    int const front = m_PendingLargeShipNames.front();
    ReleaseNameUse(&m_LargeShipNameUses, front);
    m_PendingLargeShipNames.pop_front();
}

void FactionNames::ReleaseFirstPendingFormationDesig()
{
    FactionNamePair const front = m_PendingFormationDesigs.front();
    ReleasePairUse(&m_FormationDesigUses, front.First, front.Second);
    m_PendingFormationDesigs.pop_front();
}

// Helpers local to this file.
namespace
{
    // An unknown formation is left out; the ships then fly without one.
    void ParseFormation(INIReader* reader, std::string const& faction, CFactionProps* props)
    {
        unsigned int const formation = CreateID(reader->GetValueString(1));
        if (FindFormation(formation) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [FactionProps] %s names formation %s, which "
                    "does not exist; the line is left out\n",
                    __FILE__, __LINE__, reader->GetFileName(), faction.c_str(),
                    reader->GetValueString(1));
            return;
        }
        // The first line of a class counts.
        props->Formations.insert(std::make_pair(CreateID(reader->GetValueString(0)), formation));
    }

    // An unknown good is left out.
    void ParseScanForCargo(INIReader* reader, std::string const& faction, CFactionProps* props)
    {
        TradeGoodID good = NO_GOOD_ID;
        if (pub::GetGoodID(good, reader->GetValueString(0)) != 0)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [FactionProps] %s names scan_for_cargo %s, which "
                    "does not exist; the line is left out\n",
                    __FILE__, __LINE__, reader->GetFileName(), faction.c_str(),
                    reader->GetValueString(0));
            return;
        }

        FactionScanCargo cargo;
        cargo.Archetype = NO_ARCHETYPE_ID;
        cargo.Level = SCAN_LEVEL_LOW;
        pub::SpaceObj::GetArchetypeID(good, cargo.Archetype);
        int const level = reader->GetValueInt(1);
        if (level == 1)
            cargo.Level = SCAN_LEVEL_MEDIUM;
        else if (level == 2)
            cargo.Level = SCAN_LEVEL_HIGH;

        bool const known = std::any_of(
            props->ScanForCargo.begin(), props->ScanForCargo.end(),
            [&cargo](FactionScanCargo const& other)
            { return other.Archetype == cargo.Archetype && other.Level == cargo.Level; });
        if (!known)
            props->ScanForCargo.push_back(cargo);
    }

    // An unknown ship is left out.
    void ParseNpcShip(INIReader* reader, std::string const& faction, CFactionProps* props)
    {
        unsigned int const arch = CreateID(reader->GetValueString());
        if (FindNpcShipArch(arch) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [FactionProps] %s names npc_ship %s, which "
                    "does not exist; the line is left out\n",
                    __FILE__, __LINE__, reader->GetFileName(), faction.c_str(),
                    reader->GetValueString());
            return;
        }
        props->NpcShips.push_back(arch);
    }

    void ParseJumpPreference(INIReader* reader, CFactionProps* props)
    {
        char const* value = reader->GetValueString(0);
        if (value != nullptr && strcmp(value, "jumpgate") == 0)
            props->JumpPreference = FACTION_JUMP_GATE;
        else if (value != nullptr && strcmp(value, "jumphole") == 0)
            props->JumpPreference = FACTION_JUMP_HOLE;
        else
            props->JumpPreference = FACTION_JUMP_ANY;
    }

    // What the comms call the formations of the faction.
    void SetFormationNames(FactionLegality legality, FactionNames* names)
    {
        if (legality != FACTION_LEGALITY_LAWFUL && legality != FACTION_LEGALITY_UNLAWFUL)
            return;
        unsigned int const nameID =
            legality == FACTION_LEGALITY_LAWFUL ? PATROL_NAME_STRID : RAIDERS_NAME_STRID;
        names->SetNameID(GUIDE_TYPE_PATROL_GUIDE, nameID);
        names->SetNameID(GUIDE_TYPE_PATROL_PATH, nameID);
        names->SetNameID(GUIDE_TYPE_TRADE, CONVOY_NAME_STRID);
        names->SetNameID(GUIDE_TYPE_WANDER, nameID);
    }
} // namespace

// Retail: 0x06f4f870
void __cdecl CFactionProps::LoadFactionProps(INIReader* reader)
{
    ReputationGroupID group = (ReputationGroupID)0;
    VoiceProfileID voice = NO_VOICE_ID;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("FactionProps"))
            continue;

        CFactionProps props;
        FactionNames names;
        std::string affiliationName;

        while (reader->ReadValue())
        {
            if (reader->IsValue("affiliation"))
            {
                affiliationName = reader->GetValueString();
                pub::Reputation::GetReputationGroup(group, reader->GetValueString());
                names.ReadINIValue(reader);
            }
            else if (reader->IsValue("scan_announce"))
            {
                props.ScanAnnounce = reader->GetValueBool(0);
            }
            else if (reader->IsValue("formation"))
            {
                ParseFormation(reader, affiliationName, &props);
            }
            else if (reader->IsValue("scan_chance"))
            {
                props.ScanChance = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("npc_ship"))
            {
                ParseNpcShip(reader, affiliationName, &props);
            }
            else if (reader->IsValue("scan_for_cargo"))
            {
                ParseScanForCargo(reader, affiliationName, &props);
            }
            else if (props.ReadCommINIData(*reader))
            {
            }
            else if (reader->IsValue("mc_costume"))
            {
                pub::GetCostumeID(props.McCostume, reader->GetValueString(0));
            }
            else if (reader->IsValue("space_costume"))
            {
                Costume appearance;
                appearance.PartIDs[COSTUME_HEAD] = 0;
                appearance.PartIDs[COSTUME_BODY] = 0;
                appearance.PartIDs[COSTUME_LEFT_HAND] = 0;
                appearance.PartIDs[COSTUME_RIGHT_HAND] = 0;
                appearance.AccessoryCount = 0;
                ParseSpaceCostume(&appearance, reader);
                props.SpaceCostumes.push_back(appearance);
            }
            else if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voice, reader->GetValueString());
                props.Voices.push_back(voice);
            }
            else if (names.ReadINIValue(reader))
            {
            }
            else if (reader->IsValue("jump_preference"))
            {
                ParseJumpPreference(reader, &props);
            }
            else if (reader->IsValue("assassinate_target"))
            {
                unsigned int const target = CreateID(reader->GetValueString(0));
                props.AssassinateTargets.push_back(target);
            }
            else if (reader->IsValue("Legality"))
            {
                if (_stricmp(reader->GetValueString(0), "lawful") == 0)
                    props.Legality = FACTION_LEGALITY_LAWFUL;
                else if (_stricmp(reader->GetValueString(0), "unlawful") == 0)
                    props.Legality = FACTION_LEGALITY_UNLAWFUL;
            }
            else if (reader->IsValue("nickname_plurality"))
            {
                if (_stricmp(reader->GetValueString(0), "singular") == 0)
                    props.SingularNickname = true;
                else if (_stricmp(reader->GetValueString(0), "plural") == 0)
                    props.SingularNickname = false;
            }
        }

        SetFormationNames(props.Legality, &names);
        s_FactionNames.insert(std::make_pair(group, names));
        s_FactionProps.insert(std::make_pair(group, props));
    }

    CFactionGroupCollector collector;
    collector.FileName = reader->GetFileName();
    pub::Reputation::EnumerateGroups(collector);
}

// Retail: 0x06f503d0
void __cdecl CFactionProps::LoadFactionGoods(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("FactionGood"))
            continue;

        CFactionProps* props = nullptr;
        ReputationGroupID group = NO_AFFILIATION;
        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                props = GetFactionProps(group);
            }
            else if (reader->IsValue("MarketGood"))
            {
                // A MarketGood before a known faction is left out, and so is an unknown good.
                if (props == nullptr)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [FactionGood] MarketGood %s comes before a "
                            "known faction line; the line is left out\n",
                            __FILE__, __LINE__, reader->GetFileName(), reader->GetValueString(0));
                    continue;
                }
                TradeGoodID good = NO_GOOD_ID;
                if (pub::GetGoodID(good, reader->GetValueString(0)) != 0)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [FactionGood] MarketGood %s does not exist; "
                            "the line is left out\n",
                            __FILE__, __LINE__, reader->GetFileName(), reader->GetValueString(0));
                    continue;
                }
                props->MarketGoods.push_back(good);
            }
        }
    }
}

// Retail: 0x06f50880
void __cdecl LoadFactionEmpathy(char const* relativePath)
{
    INIReader reader;
    if (!OpenContentDataINI(relativePath, &reader))
        return;
    reader.WarnUnknownNames();

    CFactionGroupCounter counter;
    pub::Reputation::EnumerateGroups(counter);

    FactionEmpathyRate rate;
    rate.Group = (ReputationGroupID)0;
    rate.Rate = 0.0f;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("RepChangeEffects"))
            continue;

        FactionEmpathy empathy;
        empathy.EventRates[FACTION_EVENT_OBJECT_DESTRUCTION] = 0.0f;
        empathy.EventRates[FACTION_EVENT_RANDOM_MISSION_SUCCESS] = 0.0f;
        empathy.EventRates[FACTION_EVENT_RANDOM_MISSION_FAILURE] = 0.0f;
        empathy.EventRates[FACTION_EVENT_RANDOM_MISSION_ABORTION] = 0.0f;
        empathy.EmpathyRates.reserve((unsigned int)counter.GetCount());
        ReputationGroupID group = NO_AFFILIATION;

        while (reader.ReadValue())
        {
            if (reader.IsValue("empathy_rate"))
            {
                pub::Reputation::GetReputationGroup(rate.Group, reader.GetValueString(0));
                rate.Rate = reader.GetValueFloat(1);
                empathy.EmpathyRates.push_back(rate);
            }
            else if (reader.IsValue("group"))
            {
                pub::Reputation::GetReputationGroup(group, reader.GetValueString());
            }
            else if (reader.IsValue("event"))
            {
                char const* event = reader.GetValueString(0);
                FactionEmpathyEvent index;
                if (_stricmp(event, "object_destruction") == 0)
                    index = FACTION_EVENT_OBJECT_DESTRUCTION;
                else if (_stricmp(event, "random_mission_success") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_SUCCESS;
                else if (_stricmp(event, "random_mission_failure") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_FAILURE;
                else if (_stricmp(event, "random_mission_abortion") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_ABORTION;
                else
                    continue;
                empathy.EventRates[index] = reader.GetValueFloat(1);
            }
        }

        // The order of equal rates decides which factions GetFactionHostileGroups returns, and
        // only this sort keeps it.
        if (!empathy.EmpathyRates.empty())
        {
            FactionEmpathyRate* first = &empathy.EmpathyRates[0];
            Vc6Sort::Sort(first, first + empathy.EmpathyRates.size(), &EmpathyRateLess);
        }

        s_FactionEmpathy.insert(std::make_pair(group, empathy));
    }
}

// Retail: 0x06f506a0
void __cdecl UnloadFactionProps()
{
    s_FactionProps.clear();
}

// Retail: 0x06f50ed0
void __cdecl UnloadFactionEmpathy()
{
    s_FactionEmpathy.clear();
}

// Retail: 0x06f50650
CFactionProps* __cdecl GetFactionProps(ReputationGroupID group)
{
    FactionPropsMap::iterator it = s_FactionProps.find(group);
    if (it == s_FactionProps.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f51370
FactionNames* __cdecl GetFactionNames(ReputationGroupID group)
{
    FactionNamesMap::iterator it = s_FactionNames.find(group);
    if (it == s_FactionNames.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f50760
std::vector<ReputationGroupID>* __cdecl GetFactionGroups()
{
    return &s_FactionGroups;
}

// The allies change also when the reputation itself is at its limit.
// Retail: 0x06f50c50
void __cdecl ApplyFactionReputationChange(int vibeHandle, float delta, ReputationGroupID group,
                                          bool empathy)
{
    if (delta == 0.0f)
        return;
    if (group == NO_AFFILIATION)
        return;

    float reputation = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, reputation);
    float clamped = ClampFactionReputation((double)reputation +
                                           (double)delta);
    pub::Reputation::SetReputation(vibeHandle, group, clamped);

    if (!empathy)
        return;

    FactionEmpathyMap::iterator entry = s_FactionEmpathy.find(group);
    if (entry == s_FactionEmpathy.end())
        return;
    for (FactionEmpathyRate const& rate : entry->second.EmpathyRates)
    {
        pub::Reputation::GetReputation(vibeHandle, rate.Group, reputation);
        double const sum = (double)delta * (double)rate.Rate +
                           (double)reputation;
        clamped = ClampFactionReputation(sum);
        pub::Reputation::SetReputation(vibeHandle, rate.Group, clamped);
    }
}

// Retail: 0x06f50e10
void __cdecl GetFactionHostileGroups(ReputationGroupID group, ReputationGroupID* out, unsigned int count)
{
    FactionEmpathyMap::iterator entry = s_FactionEmpathy.find(group);
    if (entry == s_FactionEmpathy.end())
        return;

    std::vector<FactionEmpathyRate>::iterator it = entry->second.EmpathyRates.begin();
    for (unsigned int index = 0; index < count; ++index)
    {
        if (it != entry->second.EmpathyRates.end() && it->Rate < 0.0f)
        {
            out[index] = it->Group;
            ++it;
        }
        else
        {
            out[index] = NO_AFFILIATION;
        }
    }
}

// Retail: 0x06f50f90
float __cdecl GetFactionEventRate(ReputationGroupID group, FactionEmpathyEvent event)
{
    FactionEmpathyMap::iterator entry = s_FactionEmpathy.find(group);
    if (entry == s_FactionEmpathy.end())
        return 0.0f;
    return entry->second.EventRates[event];
}
