// The nodes of the random mission tree (VignetteParams.ini): their parameters, difficulty windows,
// texts and radio messages. Declared in RandomMissionGen.h.
//
// Retail: Content.dll.

#include "RandomMissionGen.h"

#include "Comms/Gcs.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "RandomMissionDB.h"
#include "RandomMissionOffer.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Decomp/MsvcrtCompat.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <string.h>

// Variables local to this file. They are built before the generator in RandomMissionGen.cpp, whose
// constructor reads the nodes.
namespace
{
    // The factions of the value "all".
    CRmAllGroupsEnumerator s_RmAllGroups;
} // namespace

// Adds each group once.
bool CRmAllGroupsEnumerator::Execute(ReputationGroupID groupID)
{
    std::vector<ReputationGroupID>::iterator it = m_Groups.begin();
    for (; it != m_Groups.end(); ++it)
    {
        if (*it == groupID)
            break;
    }
    if (it == m_Groups.end())
        m_Groups.push_back(groupID);
    return true;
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
            m_Entries.push_back(RmOfferTextEntry());
            entry = &m_Entries.back();
        }

        char const* token = reader->GetValueString(index);
        if (MsvcrtAtoi(token) != 0)
        {
            entry->StrID = reader->GetValueInt(index);
            ++index;
            while (!reader->IsValueEmpty(index))
            {
                RmTextParam param = RM_TEXT_PARAM_NONE;
                if (!FindRmNamedValue(RM_TEXT_PARAM_NAMES, reader->GetValueString(index), &param))
                    break;
                entry->Params.push_back(param);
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
                         IRmTextParamSource* source) const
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

// Constants local to this file.
namespace
{
    RmNamedValue const OBJECTIVE_NAMES[] = {
        {"guide_to_main_battle", RM_OBJ_GUIDE_TO_MAIN_BATTLE},
        {"guide_to_pre_battle", RM_OBJ_GUIDE_TO_PRE_BATTLE},
        {"guide_to_main_from_pre", RM_OBJ_GUIDE_TO_MAIN_FROM_PRE},
        {"kill_big_solar", RM_OBJ_KILL_BIG_SOLAR},
        {"kill_other_solars", RM_OBJ_KILL_OTHER_SOLARS},
        {"pb_kill_ships", RM_OBJ_PB_KILL_SHIPS},
        {"pb_kill_big_ships", RM_OBJ_PB_KILL_BIG_SHIPS},
        {"pb_dont_kill_ships", RM_OBJ_PB_DONT_KILL_SHIPS},
        {"mb_kill_ships", RM_OBJ_MB_KILL_SHIPS},
        {"mb_kill_big_ships", RM_OBJ_MB_KILL_BIG_SHIPS},
        {"mb_dont_kill_ships", RM_OBJ_MB_DONT_KILL_SHIPS},
        {"return_to_battle", RM_OBJ_RETURN_TO_BATTLE},
        {"destroy_loot", RM_OBJ_DESTROY_LOOT},
        {"tractor_loot", RM_OBJ_TRACTOR_LOOT},
        {"return_loot", RM_OBJ_RETURN_LOOT},
        {"jettison_loot", RM_OBJ_JETTISON_LOOT},
    };
} // namespace

// A second line for an objective replaces the values of the first. A line with an unknown name has
// no effect.
// Retail: 0x06f99560
void CRmObjectiveText::Parse(INIReader* reader, unsigned int index)
{
    int objective = 0;
    if (!FindRmNamedValue(OBJECTIVE_NAMES, reader->GetValueString(index), &objective))
        return;

    std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
        Texts.insert(std::make_pair(objective, CRmParamText()));
    inserted.first->second.Parse(reader, index + 1);
}

RmCommLine::RmCommLine()
    : Speaker(RM_TARGET_BASE)
{
    Text.Clear();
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

    FindRmNamedValue(RM_COMM_TRIGGER_NAMES, reader->GetValueString(0), &Trigger);
    FindRmNamedValue(RM_COMM_TARGET_NAMES, reader->GetValueString(1), &Target);
    reader->GetValueFloat(2); // the call reports a missing value
    MinDelay = reader->GetValueFloat(3);
    MaxDelay = reader->GetValueFloat(4);
    if (Trigger == RM_COMM_GLOBAL_SUCCESS || Trigger == RM_COMM_GLOBAL_FAIL_COMBAT_RANGE ||
        Trigger == RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT || Trigger == RM_COMM_GLOBAL_FAIL_OTHER)
    {
        if (MaxDelay > MAX_GLOBAL_DELAY)
        {
            MaxDelay = MAX_GLOBAL_DELAY;
            if (MinDelay >= MAX_GLOBAL_DELAY)
                MinDelay = MAX_GLOBAL_DELAY;
        }
    }

    unsigned int index = 5;
    while (!reader->IsValueEmpty(index))
    {
        Lines.push_back(RmCommLine());
        RmCommLine& line = Lines.back();
        FindRmNamedValue(RM_COMM_TARGET_NAMES, reader->GetValueString(index), &line.Speaker);
        ++index;
        line.Text = reader->GetValueString(index);
        ++index;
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
    void ParseRmReputationGroups(INIReader* reader, std::vector<ReputationGroupID>* groups)
    {
        if (_stricmp(reader->GetValueString(0), "all") == 0)
        {
            if (!s_RmAllGroups.Enumerated)
            {
                pub::Reputation::EnumerateGroups(s_RmAllGroups);
                s_RmAllGroups.Enumerated = true;
            }
            *groups = s_RmAllGroups.GetGroups();
            return;
        }
        ReputationGroupID groupID = NO_AFFILIATION;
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
        OfferTexts.push_back(CRmOfferText());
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
        CommSequences.push_back(RmCommSequence());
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
    : NodeID(NO_NODE_ID)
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
        Children.push_back(childID);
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
