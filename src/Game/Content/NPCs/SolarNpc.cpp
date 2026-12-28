// Solar NPCs and the keys of an [Object] that belong to them.
//
// Retail: Content.dll.

#include "SolarNpc.h"
#include "Bases/BaseDB.h"
#include "PilotPersonalities.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"

#include <set>
#include <string>
#include <utility>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Helpers local to this file.
namespace
{
    // Once for each object and value: the objects are read each time that their system is loaded.
    void ReportUnknownObjectName(INIReader* reader, CSolarNpcDesc const& desc, char const* key)
    {
        static std::set<std::pair<std::string, std::string>> s_Reported;
        std::string const object = desc.Nickname.Data;
        std::string const value = reader->GetValueString();
        if (!s_Reported.insert(std::make_pair(object, value)).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Object] %s names %s %s, which does not exist; the object has "
                "no %s\n",
                __FILE__, __LINE__, reader->GetFileName(), object.c_str(), key, value.c_str(),
                key);
    }
} // namespace

// Only the first base counts.
// Retail: 0x06ed5590
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc)
{
    bool result = true;
    if (reader->IsValue("nickname"))
    {
        desc->Nickname = reader->GetValueString();
        return result;
    }
    if (reader->IsValue("base"))
    {
        if (desc->Base != nullptr)
            return result;
        UniverseBaseID baseID;
        pub::GetBaseID(baseID, reader->GetValueString());
        desc->Base = FindContentBaseInfo(baseID);
        return result;
    }
    if (reader->IsValue("reputation"))
    {
        if (pub::Reputation::GetReputationGroup(desc->ReputationGroup, reader->GetValueString()) != 0)
            ReportUnknownObjectName(reader, *desc, "reputation");
        return result;
    }
    if (desc->ReadCommINIData(*reader))
        return result;
    if (reader->IsValue("pilot"))
    {
        unsigned int pilotID = CreateID(reader->GetValueString());
        if (GetPilotPersonality(&pilotID, &desc->PilotPersonality))
            desc->PilotKnown = true;
        else
            ReportUnknownObjectName(reader, *desc, "pilot");
        return result;
    }
    if (reader->IsValue("behavior"))
    {
        desc->StateGraph = pub::StateGraph::GetStateGraph(reader->GetValueString(),
                                                            pub::StateGraph::LEADER);
        return result;
    }
    result = false;
    return result;
}

CSolarNpcReputation::CSolarNpcReputation(char const* nickname, ReputationGroupID const& group)
{
    pub::Reputation::GetReputation(m_Reputation, nickname);
    pub::Reputation::SetAffiliation(m_Reputation, group);
}

// The solar creates its own reputation. Without a reputation group it has none.
// Retail: 0x06ed5720
CSolarNpc::CSolarNpc(CSolarNpcDesc const* desc)
    : CContentSpaceObj(desc)
    , m_StateGraph(desc->StateGraph)
    , m_HasPersonality(desc->PilotKnown)
{
    if (m_HasPersonality)
        m_Personality = desc->PilotPersonality;

    SpaceObjID = (WorldObjectID)pub::GetNicknameID(Nickname.Data);
    SetMsgIDPrefix(desc->GetStoredMsgIDPrefix().Data);

    if (IsSetID(SpaceObjID) && desc->ReputationGroup != NO_AFFILIATION)
    {
        ReputationGroupID group = desc->ReputationGroup;
        ReputationHandle.Adopt(new CSolarNpcReputation(Nickname.Data, group));
    }
}

// Retail: 0x06ed59f0
bool CSolarNpc::IsInCombat() const
{
    return m_InCombat;
}

// Retail: 0x06ed5a00
void CSolarNpc::CombatStateNotification(CSNType type, WorldObjectID objectID, WorldObjectID targetID)
{
    pub::Controller::CombatStateMessage msg;
    msg.Type = type;
    msg.ObjectID = objectID;
    msg.TargetID = targetID;
    msg.SystemID = GetSystem()->GetSystemID();
    m_InCombat = (type == CSN_ENGAGE);
    SendToAll<Message::COMBAT_STATE>(msg);
}

// A solar with a reputation gets its state graph also without a pilot. With submit false nothing
// happens.
// Retail: 0x06ed5960
void CSolarNpc::SubmitPersonalityState(bool submit)
{
    if (ReputationHandle == nullptr || !submit || m_StateGraph == -1)
        return;
    pub::AI::CSetPersonalityParams params;
    params.StateGraphID = m_StateGraph;
    params.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    params.DirectiveCallbackObject = nullptr;
    params.ValueSet = m_HasPersonality ? 1 : 0;
    if (m_HasPersonality)
        params.Value = m_Personality;
    pub::AI::SubmitState(SpaceObjID, &params);
}
