// The objectives of a random mission: text, nav marker, targets and countdown. Declared in
// RandomMissionRuntime.h.
//
// Retail: Content.dll.

#include "RandomMissionMachine.h"

#include "Core/ContentPlayerState.h"
#include "Missions/MissionObject.h"
#include "Server/Pub.h"

// Retail: 0x06f85440
CRmObjective* CRmObjective::Clone() const
{
    return new CRmObjective(*this);
}

// Retail: 0x06ee9e10
RmObjectiveKind CRmObjective::GetType() const
{
    return RM_OBJECTIVE_KIND_TEXT;
}

// Retail: 0x06f85590
CMissionObjective* CRmObjective::CreateMissionObjective(CMissionObject* mission,
                                                        CRmRuntimeMachine* machine)
{
    CMissionObjective* created = nullptr;
    ::CreateMissionObjective(NNOBJ_TEXT, mission, &created);
    created->Objective.Type = (unsigned int)m_ObjectiveType;
    IRmTextParamSource* source = nullptr;
    if (machine != nullptr)
        source = machine;
    static_cast<CNNObjectiveText*>(created)->SetText(*Build(source));
    created->Hidden = false;
    return created;
}

// Retail: 0x06ea1470
bool CRmObjective::GetPosition(Vector* /*Out*/)
{
    return false;
}

// Retail: 0x06f85580
void CRmObjective::SetPosition(Vector /*position*/)
{
}

// Retail: 0x06ea1470
bool CRmObjective::GetSystemID(StarSystemID* /*Out*/)
{
    return false;
}

// Retail: 0x06f855f0
CRmObjectiveNavMarker::CRmObjectiveNavMarker(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// The marker is part of the text and is built with it only once.
// Retail: 0x06f860a0
FmtStr* CRmObjectiveNavMarker::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() == 0)
    {
        m_Text.BeginMadLib((unsigned int)StrID);
        for (RmTextParam param : m_Params)
            source->GetTextParam(param, &m_Text);
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.TextIDs = m_MarkerValue;
        marker.Position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    return &m_Text;
}

// Retail: 0x06f85790
CRmObjective* CRmObjectiveNavMarker::Clone() const
{
    return new CRmObjectiveNavMarker(*this);
}

// Retail: 0x06ee9660
RmObjectiveKind CRmObjectiveNavMarker::GetType() const
{
    return RM_OBJECTIVE_KIND_NAV_MARKER;
}

// Retail: 0x06f86060
bool CRmObjectiveNavMarker::GetPosition(Vector* out)
{
    *out = m_MarkerPosition;
    return true;
}

// Retail: 0x06f86080
void CRmObjectiveNavMarker::SetPosition(Vector position)
{
    m_MarkerPosition = position;
}

// Retail: 0x06f858b0
bool CRmObjectiveNavMarker::GetSystemID(StarSystemID* out)
{
    *out = m_MarkerSystemID;
    return true;
}

// Retail: 0x06f86030
void CRmObjectiveNavMarker::SetMarker(StarSystemID systemID, int value, Vector position)
{
    m_MarkerSystemID = systemID;
    m_MarkerValue = value;
    m_MarkerPosition = position;
}

// Retail: 0x06f858c0
CRmObjectiveTargets::CRmObjectiveTargets(CRmParamText const* source)
{
    StrID = source->StrID;
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// Removes the marks of the remaining targets.
// Retail: 0x06f85f60
CRmObjectiveTargets::~CRmObjectiveTargets()
{
    for (WorldObjectID id : m_IDs)
    {
        for (CContentPlayerState const* player : *m_Players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_UNMARK);
    }
}

// Retail: 0x06f85aa0
CRmObjective* CRmObjectiveTargets::Clone() const
{
    return new CRmObjectiveTargets(*this);
}

// Retail: 0x06f5e540
RmObjectiveKind CRmObjectiveTargets::GetType() const
{
    return RM_OBJECTIVE_KIND_TARGETS;
}

// Retail: 0x06f85d90
void CRmObjectiveTargets::SetTargets(std::vector<WorldObjectID> const& ids,
                                   std::vector<CContentPlayerState*>* players,
                                   StarSystemID systemID, Vector position)
{
    m_MarkerPosition = position;
    m_MarkerSystemID = systemID;
    m_MarkerValue = 0;
    m_Players = players;
    m_Text.Destroy();
    m_Text = FmtStr();
    for (WorldObjectID id : m_IDs)
    {
        for (CContentPlayerState const* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_UNMARK);
    }
    if (&m_IDs != &ids)
        m_IDs = ids;
    for (WorldObjectID id : ids)
    {
        for (CContentPlayerState const* player : *players)
            pub::Player::MarkObj(player->GetPlayerID(), id, MARK_OBJ_MARK);
    }
}

// Only living objects with one of the flags are marked.
// Retail: 0x06f85c40
void CRmObjectiveTargets::SetTargetRecords(CRmRecordList const* records,
                                         std::vector<CContentPlayerState*>* players,
                                         unsigned int mask, StarSystemID systemID,
                                         Vector position)
{
    std::vector<WorldObjectID> found;
    found.reserve(records->Records.size());
    for (CRmSpawnRecord const* record : records->Records)
    {
        if ((record->Flags & mask) != 0 && record->State == RM_RECORD_ALIVE)
            found.push_back(record->ObjectID);
    }
    SetTargets(found, players, systemID, position);
}

// Helpers local to this file.
namespace
{
    // True when a coordinate is farther than 1 from 0.
    bool RmIsAwayFromOrigin(Vector const& at)
    {
        double const x = at.x;
        double const y = at.y;
        double const z = at.z;
        return x * x > 1.0 || y * y > 1.0 || z * z > 1.0;
    }
} // namespace

// The seconds come after the marker.
// Retail: 0x06f86230
FmtStr* CRmObjectiveCountdown::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)StrID);
    for (RmTextParam param : m_Params)
        source->GetTextParam(param, &m_Text);
    if (RmIsAwayFromOrigin(m_MarkerPosition))
    {
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.TextIDs = m_MarkerValue;
        marker.Position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    m_Text.AppendInt((unsigned int)m_Seconds);
    return &m_Text;
}

// Retail: 0x06f25080
RmObjectiveKind CRmObjectiveCountdown::GetType() const
{
    return RM_OBJECTIVE_KIND_COUNTDOWN;
}

// Retail: 0x06f861c0
bool CRmObjectiveCountdown::GetPosition(Vector* out)
{
    if (!RmIsAwayFromOrigin(m_MarkerPosition))
        return false;
    *out = m_MarkerPosition;
    return true;
}

// A position near the origin keeps the old marker.
// Retail: 0x06f86120
void CRmObjectiveCountdown::SetCountdown(int seconds, StarSystemID systemID, int value,
                                     Vector position)
{
    m_Text.Destroy();
    m_Text = FmtStr();
    if (RmIsAwayFromOrigin(position))
    {
        m_MarkerSystemID = systemID;
        m_MarkerValue = value;
        m_MarkerPosition = position;
    }
    m_Seconds = seconds;
}
