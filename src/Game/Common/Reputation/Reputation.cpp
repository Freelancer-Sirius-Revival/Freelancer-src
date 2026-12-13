// The reputation system: the faction group registry, the feelings between groups and their save
// and load.
//
// Startup / Shutdown load and free the groups; GetID, GetNickname and GetName look a group up;
// LoadFeelings, Save and the feelings setters keep the group-to-group attitudes. The per-object
// vibe store is in Vibe.cpp, the costume database in CostumeDescriptions.cpp.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "Common/Reputation.h"
#include "ReputationInternal.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/ISave.h"
#include "DACOM/DACOM.h"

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

// Helpers local to this file.
namespace
{
    const char REPUTATION_SOURCE[] = "E:\\FL\\Scratch\\Source\\Common\\Reputation.cpp";

    // The story factions' nicknames, separated by commas ([Reputation] story_factions).
    char s_StoryFactionNames[0x200] =
        "fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,fc_ouk_grp,fc_uk_grp";

    const DecompExtended::Key REPUTATION_KEYS[] = {
        DecompExtended::Text("Reputation", "story_factions", s_StoryFactionNames,
                           "fc_ln_grp,fc_kn_grp,fc_rn_grp,fc_n_grp,fc_or_grp,fc_f_grp,fc_q_grp,"
                           "fc_ouk_grp,fc_uk_grp",
                           DecompExtended::SIDE_BOTH,
                           "Factions the reputation screen does not list and the server never "
                           "makes a player's affiliation, by group nickname.")
            .List(),
    };

    DecompExtended::Registration s_ReputationKeysRegistration(REPUTATION_KEYS);

    std::map<unsigned, Group> s_Groups;
} // namespace

namespace CmnReputation
{
    std::vector<unsigned> g_StoryFactionIDs;

    Group const* FindGroupConst(unsigned groupID)
    {
        std::map<unsigned, Group>::const_iterator it = s_Groups.find(groupID);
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
            unsigned short id = MakeID(name);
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

    Group* FindGroup(unsigned groupID)
    {
        std::map<unsigned, Group>::iterator it = s_Groups.find(groupID);
        if (it == s_Groups.end())
            return nullptr;
        return &it->second;
    }


    // One `rep` value of LoadFeelings, which the original has inline.
    void ReadRepValue(Group& group, INIReader& reader)
    {
        // A unique insert: a group already in the map keeps its first value.
        FixedString<16> otherName;
        CopyGroupNickname(otherName, reader.GetValueString(1));
        unsigned otherID = (unsigned)MakeID(otherName.Data);
        float feeling = reader.GetValueFloat(0);
        group.Feelings.insert(std::pair<unsigned const, float>(otherID, feeling));
    }

    // Read the first four values in order. Even an absent optional key consumes its slot.
    void ReadGroupBlock(INIReader& reader)
    {
        FixedString<16> name;
        ClearGroupNickname(name);
        reader.ReadValue();
        CopyGroupNickname(name, reader.GetValueString());
        unsigned id = MakeID(name.Data);

        // Unique insert of an empty record; an existing group keeps its feelings. The
        // original's stack record leaves the three ids uninitialised, but all are overwritten
        // below on every path.
        Group& group = s_Groups[id];
        group.Nickname = name;

        reader.ReadValue();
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

    }
} // namespace

// Load group names and resource IDs. LoadFeelings reads the relations separately.
// Retail: 0x0631e9a0
bool __cdecl Reputation::Startup(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return false;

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
    // The group registry only; the story-faction id list is left as it is.
    s_Groups.clear();
}

// Save each group's outgoing relations in group ID order.
// Retail: 0x0631eef0
void __cdecl Reputation::Save(ISave* writer)
{
    std::map<unsigned, Group>::const_iterator it = s_Groups.begin();
    for (; it != s_Groups.end(); ++it)
    {
        Group const& group = it->second;
        writer->WriteSection("Group");
        writer->WriteString("nickname", group.Nickname.Data);

        std::map<unsigned, float>::const_iterator feelIt = group.Feelings.begin();
        for (; feelIt != group.Feelings.end(); ++feelIt)
        {
            // For a stale relation (the id no longer names a group) the original prints the
            // uninitialised value of the map's head node; here the nickname is an empty string
            // and the line is still written.
            Group const* other = FindGroupConst(feelIt->first);
            char const* otherNick = (other != nullptr) ? other->Nickname.Data : "";
            char buffer[260];
            _snprintf_s(buffer, sizeof(buffer), _TRUNCATE, "%g, %s",
                        (double)feelIt->second, otherNick);
            writer->WriteString("rep", buffer);
        }
    }
}

// Merge relations into registered groups. Existing entries win over values in the file.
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
        unsigned id = MakeID(name.Data);
        // The original does not test find() against end(), so an unknown group's `rep` lines go
        // into the head node's uninitialised map; here the lines are skipped.
        Group* group = FindGroup(id);
        if (group == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Group] %s names no group of the [Data] groups file "
                  "(initialworld.ini); its rep lines are ignored\n",
                  REPUTATION_SOURCE, __LINE__, reader.GetFileName(), name.Data);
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

        // The name printed is the found record's nickname, which differs from name when two
        // nicknames share a 16-bit MakeID. name.Data only stands in for the unknown group above.
        char const* groupNick = (group != nullptr) ? group->Nickname.Data : name.Data;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: FACTION: save game has corrupted reputation data for group "
              "%s, please re-create the savegame",
              REPUTATION_SOURCE, 0x10e, groupNick);
    }
}

// Retail: 0x0631f160
void __cdecl Reputation::FreeFeelings()
{
    std::map<unsigned, Group>::iterator it = s_Groups.begin();
    for (; it != s_Groups.end(); ++it)
        it->second.Feelings.clear();
}

// Retail: 0x0631f3f0
unsigned __cdecl Reputation::GetID(FixedString<16> const& name)
{
    if (name.Length == 0)
        return NO_AFFILIATION;
    unsigned id = MakeID(name.Data);
    if (FindGroupConst(id) == nullptr)
        return NO_AFFILIATION;
    return id;
}

// Retail: 0x0631f460
int __cdecl Reputation::GetNickname(FixedString<16>& out, unsigned const& groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return -1;
    // out's bytes past the terminator are left as they were.
    out = group->Nickname.Data;
    return 0;
}

unsigned __cdecl Reputation::GetName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsName;
}

// Retail: 0x0631f550
unsigned __cdecl Reputation::GetShortName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsShortName;
}

// Retail: 0x0631f5a0
unsigned __cdecl Reputation::GetInfoCard(unsigned groupID)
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

// Visit groups in ID order until the callback returns zero.
// Retail: 0x0631f600
void __cdecl Reputation::Enumerate(CRepGroupCB* callback)
{
    std::map<unsigned, Group>::const_iterator it = s_Groups.begin();
    for (; it != s_Groups.end(); ++it)
    {
        unsigned const& id = it->first;
        if (callback->Execute(&id) == 0)
            return;
    }
}

// Unaffiliated groups are neutral. A registered group always likes itself.
// Return -1 for an unknown source or -2 for an unknown target and leave out unchanged.
// Retail: 0x0631f670
int __cdecl Reputation::GetFeelingsTowards(unsigned fromID, unsigned toID, float& out)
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
        out = 1.0f;
        return 0;
    }

    std::map<unsigned, float>::const_iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
        out = it->second;
    return 0;
}

// Adjust only the outgoing relation, clamping the result to [-1, 1].
// Retail: 0x0631f7a0
int __cdecl Reputation::AffectRelation(unsigned const& fromID, unsigned const& toID, float delta)
{
    Group* from = FindGroup(fromID);
    if (from == nullptr)
        return -1;

    // An existing Feelings entry is looked up first and toID is validated only when there is
    // none: a relation to a group that has since disappeared is still updated in place, not
    // rejected with -2.
    std::map<unsigned, float>::iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
    {
        // The sum is clamped unrounded (x87); a NaN becomes 1.0.
        double value = (double)delta + (double)it->second;
        if (!(value < 1.0))
            value = 1.0;
        if (-1.0 > value)
            value = -1.0;
        it->second = (float)value;
        return 0;
    }

    if (FindGroupConst(toID) == nullptr)
        return -2;

    // The same clamp (NaN -> 1.0), then a unique insert.
    float value = delta;
    if (!(value < 1.0f))
        value = 1.0f;
    if (-1.0f > value)
        value = -1.0f;
    from->Feelings.insert(std::pair<unsigned const, float>(toID, value));
    return 0;
}

// Retail: 0x0631f910
bool __cdecl Reputation::IsStoryFaction(unsigned groupID)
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

// Replace the named group's outgoing relations, creating a record if necessary.
// Retail: 0x0631f260
void __cdecl Reputation::Set(FixedString<16> const& name, Relation* const rels, unsigned count)
{
    unsigned const id = MakeID(name.Data);
    std::map<unsigned, Group>::iterator it = s_Groups.find(id);
    if (it != s_Groups.end())
    {
        it->second.Feelings.clear();
    }
    else
    {
        // The new group has an empty nickname, not name. The original carries uninitialised
        // IDsName, IDsInfo and IDsShortName into the registry; here they start at 0.
        Group record = Group();
        record.Nickname.Clear();
        it = s_Groups.insert(std::pair<unsigned const, Group>(id, record)).first;
    }

    // Unique inserts: for a repeated GroupID in rels the first value wins.
    // The original loop has no exit: after the count == 0 test it reads on past rels until the
    // read faults; here it stops after count entries. The only caller is Freelancer's
    // SETGROUPFEELINGS handler, and no server code sends that packet.
    if (count == 0)
        return;
    std::map<unsigned, float>& feelings = it->second.Feelings;
    unsigned index = 0;
    for (; index < count; ++index)
        feelings.insert(std::pair<unsigned const, float>(rels[index].GroupID, rels[index].Feeling));
}
