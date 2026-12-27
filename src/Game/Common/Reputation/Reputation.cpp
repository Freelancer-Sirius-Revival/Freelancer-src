// The factions, their feelings towards each other and the save and load of these.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "Common/Reputation.h"
#include "ReputationInternal.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/ISave.h"
#include "DACOM/DACOM.h"
#include "INI/CommonFileNames.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using CmnReputation::EnsureStoryFactionIDs;
using CmnReputation::Group;
using CmnReputation::FindGroupConst;
using CmnReputation::g_StoryFactionIDs;
using CmnReputation::MAX_FEELING;
using CmnReputation::MIN_FEELING;

// Helpers local to this file.
namespace
{
    // The story factions' nicknames, separated by commas ([Reputation] story_factions).
    char s_StoryFactionNames[0x200] =
        "fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp";

    const DecompExtended::Key REPUTATION_KEYS[] = {
        DecompExtended::Text("Reputation", "story_factions", s_StoryFactionNames,
                           "fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,"
                           "fc_ouk_grp,fc_uk_grp",
                           DecompExtended::SIDE_BOTH,
                           "Faction nicknames hidden on the reputation "
                           "screen and excluded from player affiliations.")
            .List(),
    };

    DecompExtended::Registration s_ReputationKeysRegistration(REPUTATION_KEYS);

    std::map<ReputationGroupID, Group> s_Groups;
} // namespace

namespace CmnReputation
{
    std::vector<ReputationGroupID> g_StoryFactionIDs;

    Group const* FindGroupConst(ReputationGroupID groupID)
    {
        std::map<ReputationGroupID, Group>::const_iterator it = s_Groups.find(groupID);
        if (it == s_Groups.end())
            return nullptr;
        return &it->second;
    }

    void EnsureStoryFactionIDs()
    {
        if (!g_StoryFactionIDs.empty())
            return;

        char name[0x80];
        char const* cursor = s_StoryFactionNames;
        while ((cursor = DecompExtended::NextListItem(cursor, name, sizeof(name))) != nullptr)
        {
            ReputationGroupID id = (ReputationGroupID)MakeID(name);
            g_StoryFactionIDs.push_back(id);
        }
    }
}

// Helpers local to this file.
namespace
{
    void ClearGroupNickname(FixedString<16>& dest)
    {
        dest.Clear();
        unsigned index = 1;
        for (; index < sizeof(dest.Data); ++index)
            dest.Data[index] = '\0';
    }

    void CopyGroupNickname(FixedString<16>& dest, char const* src)
    {
        ClearGroupNickname(dest);
        if (src == nullptr)
            return;

        unsigned len = 0;
        while (src[len] != '\0' && len < sizeof(dest.Data) - 1)
        {
            dest.Data[len] = src[len];
            len += 1;
        }
        dest.Data[len] = '\0';
        dest.Length = len;
    }

    Group* FindGroup(ReputationGroupID groupID)
    {
        std::map<ReputationGroupID, Group>::iterator it = s_Groups.find(groupID);
        if (it == s_Groups.end())
            return nullptr;
        return &it->second;
    }

    void ReadRepValue(Group& group, INIReader& reader)
    {
        // The first value of a faction stays.
        FixedString<16> otherName;
        CopyGroupNickname(otherName, reader.GetValueString(1));
        ReputationGroupID otherID = (ReputationGroupID)MakeID(otherName.Data);
        float feeling = reader.GetValueFloat(0);
        group.Feelings.insert(std::pair<ReputationGroupID const, float>(otherID, feeling));
    }

    // The keys must be in the order nickname, ids_name, ids_info, ids_short_name. Without ids_info
    // the ids_short_name key is not read. The names of the first two keys are not compared.
    void ReadGroupBlock(INIReader& reader)
    {
        FixedString<16> name;
        ClearGroupNickname(name);
        reader.ReadValue();
        reader.AcceptName();
        CopyGroupNickname(name, reader.GetValueString());
        ReputationGroupID id = (ReputationGroupID)MakeID(name.Data);

        // A faction that already exists keeps its feelings.
        Group& group = s_Groups[id];
        group.Nickname = name;

        reader.ReadValue();
        reader.AcceptName();
        group.IDsName = (int)reader.GetValueFloat(0);

        reader.ReadValue();
        if (reader.IsValue("ids_info"))
            group.IDsInfo = (int)reader.GetValueFloat(0);
        else
            group.IDsInfo = 0;

        reader.ReadValue();
        if (reader.IsValue("ids_short_name"))
            group.IDsShortName = (int)reader.GetValueFloat(0);
        else
            group.IDsShortName = 0;

        // LoadFeelings uses the rep lines. Here only their names count, for WarnUnknownNames.
        while (reader.ReadValue())
        {
        }
    }
} // namespace

// Retail: 0x0631e9a0
bool __cdecl Reputation::Startup(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return false;
    reader.WarnUnknownNames(FACTION_NAMES);

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Group"))
            ReadGroupBlock(reader);
    }
    return true;
}

// Retail: 0x0631e8e0
void __cdecl Reputation::Shutdown()
{
    s_Groups.clear();
}

// Retail: 0x0631eef0
void __cdecl Reputation::Save(ISave* writer)
{
    for (auto const& [id, group] : s_Groups)
    {
        writer->WriteSection("Group");
        writer->WriteString("nickname", group.Nickname.Data);

        for (auto const& [otherID, feeling] : group.Feelings)
        {
            // A relation with a faction that does not exist any more is written with an empty name.
            Group const* other = FindGroupConst(otherID);
            char const* otherNick = (other != nullptr) ? other->Nickname.Data : "";
            char buffer[260];
            _snprintf_s(buffer, sizeof(buffer), _TRUNCATE, "%g, %s",
                        (double)feeling, otherNick);
            writer->WriteString("rep", buffer);
        }
    }
}

// Retail: 0x0631efe0
void __cdecl Reputation::LoadFeelings(INIReader& reader)
{
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Group"))
            continue;

        FixedString<16> name;
        ClearGroupNickname(name);
        reader.ReadValue();
        CopyGroupNickname(name, reader.GetValueString());
        ReputationGroupID id = (ReputationGroupID)MakeID(name.Data);
        Group* group = FindGroup(id);
        if (group == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Group] %s names no group of the [Data] groups file "
                  "(initialworld.ini); its rep lines are ignored\n",
                  __FILE__, __LINE__, reader.GetFileName(), name.Data);
        }
        unsigned repCount = 0;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("rep"))
                continue;
            repCount += 1;
            if (group != nullptr)
                ReadRepValue(*group, reader);
        }

        if (repCount != 0)
            continue;

        char const* groupNick = (group != nullptr) ? group->Nickname.Data : name.Data;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: FACTION: save game has corrupted reputation data for group "
              "%s, please re-create the savegame",
              __FILE__, __LINE__, groupNick);
    }
}

// Retail: 0x0631f160
void __cdecl Reputation::FreeFeelings()
{
    for (auto& [id, group] : s_Groups)
        group.Feelings.clear();
}

// Retail: 0x0631f3f0
ReputationGroupID __cdecl Reputation::GetID(FixedString<16> const& name)
{
    if (name.Length == 0)
        return NO_AFFILIATION;
    ReputationGroupID id = (ReputationGroupID)MakeID(name.Data);
    if (FindGroupConst(id) == nullptr)
        return NO_AFFILIATION;
    return id;
}

// Retail: 0x0631f460
int __cdecl Reputation::GetNickname(FixedString<16>& out, ReputationGroupID const& groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return -1;
    out = group->Nickname.Data;
    return 0;
}

unsigned __cdecl Reputation::GetName(ReputationGroupID groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsName;
}

// Retail: 0x0631f550
unsigned __cdecl Reputation::GetShortName(ReputationGroupID groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsShortName;
}

// Retail: 0x0631f5a0
unsigned __cdecl Reputation::GetInfoCard(ReputationGroupID groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsInfo;
}

// Retail: 0x0631f5f0
unsigned __cdecl Reputation::GroupCount()
{
    return (unsigned)s_Groups.size();
}

// Stops when the callback returns 0.
// Retail: 0x0631f600
void __cdecl Reputation::Enumerate(CRepGroupCB* callback)
{
    for (auto const& [id, group] : s_Groups)
    {
        if (callback->Execute(&id) == 0)
            return;
    }
}

// A faction feels MAX_FEELING towards itself. out is not set after a failure.
// Retail: 0x0631f670
int __cdecl Reputation::GetFeelingsTowards(ReputationGroupID fromID, ReputationGroupID toID, float& out)
{
    if (fromID == NO_AFFILIATION || toID == NO_AFFILIATION)
    {
        out = 0.0f;
        return 0;
    }

    Group const* from = FindGroupConst(fromID);
    if (from == nullptr)
        return -1;

    Group const* to = FindGroupConst(toID);
    if (to == nullptr)
        return -2;

    out = 0.0f;
    if (fromID == toID)
    {
        out = MAX_FEELING;
        return 0;
    }

    std::map<ReputationGroupID, float>::const_iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
        out = it->second;
    return 0;
}

// Retail: 0x0631f7a0
int __cdecl Reputation::AffectRelation(ReputationGroupID const& fromID, ReputationGroupID const& toID, float delta)
{
    Group* from = FindGroup(fromID);
    if (from == nullptr)
        return -1;

    // An existing relation changes even if the faction toID does not exist any more.
    std::map<ReputationGroupID, float>::iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
    {
        // The sum is rounded to float after the limits. The save game stores the result.
        double value = (double)delta + (double)it->second;
        if (value >= MAX_FEELING)
            value = MAX_FEELING;
        if (MIN_FEELING > value)
            value = MIN_FEELING;
        it->second = (float)value;
        return 0;
    }

    if (FindGroupConst(toID) == nullptr)
        return -2;

    float value = delta;
    if (value >= MAX_FEELING)
        value = MAX_FEELING;
    if (MIN_FEELING > value)
        value = MIN_FEELING;
    from->Feelings.insert(std::pair<ReputationGroupID const, float>(toID, value));
    return 0;
}

// Retail: 0x0631f910
bool __cdecl Reputation::IsStoryFaction(ReputationGroupID groupID)
{
    EnsureStoryFactionIDs();
    unsigned index = 0;
    for (; index < g_StoryFactionIDs.size(); ++index)
    {
        if (g_StoryFactionIDs[index] == groupID)
            return true;
    }
    return false;
}

// Retail: 0x0631f260
void __cdecl Reputation::Set(FixedString<16> const& name, Relation const* const rels, unsigned count)
{
    ReputationGroupID const id = (ReputationGroupID)MakeID(name.Data);
    std::map<ReputationGroupID, Group>::iterator it = s_Groups.find(id);
    if (it != s_Groups.end())
    {
        it->second.Feelings.clear();
    }
    else
    {
        // The new faction has no nickname.
        Group record = Group();
        record.Nickname.Clear();
        it = s_Groups.insert(std::pair<ReputationGroupID const, Group>(id, record)).first;
    }

    // The first value of a faction in rels wins.
    if (count == 0)
        return;
    std::map<ReputationGroupID, float>& feelings = it->second.Feelings;
    unsigned index = 0;
    for (; index < count; ++index)
        feelings.insert(std::pair<ReputationGroupID const, float>(rels[index].GroupID, rels[index].Feeling));
}
