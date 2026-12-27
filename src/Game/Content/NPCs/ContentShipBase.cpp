// Directives, damage, formation and trade lane of the ships that Content knows.
//
// Retail: Content.dll.

#include "ContentShipBase.h"
#include "SpaceSupport/DockQueues.h"
#include "SpaceSupport/NpcShipEventList.h"
#include "Missions/MissionObjList.h"
#include "Missions/ObjListDirective.h"
#include "Core/ContentRef.h"
#include "Core/ContentPlayerState.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Server/Pub.h"

// Retail: 0x06f571a0
CContentShipBase::CContentShipBase(ContentShipParams const* params)
    : CContentSpaceObj(params)
    , m_ClassIDs(params->ClassIDs)
    , m_ShipArchID(params->ShipArchID)
    , m_FormationSlot(params->FormationSlot)
    , m_Formation(params->FormationArch)
    , m_FormationID(params->FormationID)
    , m_Priority(params->Priority)
    , m_ControllerID(params->ControllerID)
{
    m_CurrentDirective = m_Directives.end();
}

// Retail: 0x06f33d20
CContentShipBase::~CContentShipBase() = default;

// Retail: 0x06ea1480
bool CContentShipBase::IsNpcShip() const
{
    return false;
}

// Retail: 0x06f33cf0
bool CContentShipBase::IsInCombat() const
{
    return m_InCombat;
}

// Retail: 0x06f57c30
CObjListDirective* CContentShipBase::GetActiveDirective() const
{
    return m_ActiveDirective;
}

// Retail: 0x06f57820
void CContentShipBase::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    if (!m_Directives.empty())
        AdvanceDirective();
}

// Retail: 0x06f33e40
int CContentShipBase::GetReputationRank() const
{
    int rep = ReputationHandle->GetReputation();
    float rank;
    pub::Reputation::GetRank(rep, rank);
    return (int)rank;
}

// Retail: 0x06f57150
unsigned int CContentShipBase::GetCargoHoldSize() const
{
    unsigned int size = 0;
    pub::GetCargoHoldSize(m_ShipArchID, size);
    return size;
}

// Retail: 0x06f57170
unsigned int CContentShipBase::GetCargoSpaceOccupied() const
{
    unsigned int occupied = 0;
    WorldObjectID id = SpaceObjID;
    pub::SpaceObj::GetCargoSpaceOccupied(id, occupied);
    return occupied;
}

// Retail: 0x06f57310
void CContentShipBase::AddDamage(WorldObjectID attackerID, float amount)
{
    if (!IsSetID(attackerID))
        return;
    for (auto& [sourceID, damage] : m_Damage)
    {
        if (sourceID == attackerID)
        {
            damage = amount + damage;
            return;
        }
    }
    m_Damage.push_back(std::pair<WorldObjectID, float>(attackerID, amount));
}

// Of equal damage the last one counts.
// Retail: 0x06f57500
void CContentShipBase::GetTopDamagers(WorldObjectID* outTopPlayer, WorldObjectID* outTopAny) const
{
    WorldObjectID topAny = NO_OBJECT_ID;
    WorldObjectID topPlayer = NO_OBJECT_ID;
    float maxAny = 0.0f;
    float maxPlayer = 0.0f;
    for (auto const& [attackerID, damage] : m_Damage)
    {
        if (FindContentPlayerStateByShip(attackerID) != nullptr && damage >= maxPlayer)
        {
            maxPlayer = damage;
            topPlayer = attackerID;
        }
        if (damage >= maxAny)
        {
            maxAny = damage;
            topAny = attackerID;
        }
    }
    *outTopPlayer = topPlayer;
    *outTopAny = topAny;
}

// Retail: 0x06f575a0
bool CContentShipBase::HasClassID(unsigned int classID) const
{
    for (unsigned int ownClassID : m_ClassIDs)
    {
        if (ownClassID == classID)
            return true;
    }
    return false;
}

// Retail: 0x06f575d0
bool CContentShipBase::IsInShipClass(unsigned int shipClassID) const
{
    std::vector<unsigned int> const* members = FindShipClass(shipClassID);
    if (members == nullptr)
        return false;
    for (unsigned int member : *members)
    {
        if (HasClassID(member))
            return true;
    }
    return false;
}

// Retail: 0x06f57640
CContentShipBase* CContentShipBase::GetFormationLeader()
{
    if (m_FormationSlot == 0 || m_FormationID == NO_FORMATION_ID)
        return this;
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, m_FormationID);
    return members.front();
}

// Retail: 0x06f576c0
void CContentShipBase::SetFormation(ShipFormationID formationID, unsigned int formationSlot,
                                    Formation* formation)
{
    m_FormationID = formationID;
    m_FormationSlot = formationSlot;
    m_Formation = formation;
}

// Retail: 0x06f576f0
void CContentShipBase::SetTradeLaneRings(WorldObjectID entryRing, WorldObjectID endRing)
{
    m_TradeLaneEntryRing = entryRing;
    m_TradeLaneEndRing = endRing;
}

// Retail: 0x06f57710
bool CContentShipBase::IsInTradeLane() const
{
    return m_TradeLaneEntryRing != NO_OBJECT_ID;
}

// Retail: 0x06f57720
void CContentShipBase::GetTradeLaneRings(WorldObjectID* entryRing, WorldObjectID* endRing) const
{
    *entryRing = m_TradeLaneEntryRing;
    *endRing = m_TradeLaneEndRing;
}

// Retail: 0x06f57740
void CContentShipBase::CancelDirectives()
{
    g_NpcShipEvents.EndRepeat(this);
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);
    m_Directives.clear();
    m_CurrentDirective = m_Directives.end();
}

// Retail: 0x06f577d0
void CContentShipBase::AddDirective(CObjListDirective* directive)
{
    m_Directives.emplace_back(directive);
}

// Retail: 0x06f57840
void CContentShipBase::SetDirectives(MissionDirectiveList const* newList, int priority)
{
    m_Priority = priority;
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);

    m_Directives = *newList;
    m_CurrentDirective = m_Directives.end();
    AdvanceDirective();
}

// next keeps the directive alive while it runs. When it ends at once, the function calls itself
// and can release all other references.
// Retail: 0x06f57b00
void CContentShipBase::AdvanceDirective()
{
    g_NpcShipEvents.EndRepeat(this);
    if (m_CurrentDirective != m_Directives.end())
        m_CurrentDirective = m_Directives.erase(m_CurrentDirective);
    else
        m_CurrentDirective = m_Directives.begin();
    if (m_CurrentDirective == m_Directives.end())
        return;

    RefHandle<CObjListDirective> const next = *m_CurrentDirective;
    m_ActiveDirective = next;
    if (!next->Execute(this))
        AdvanceDirective();
}

// Retail: 0x06f57c00
void CContentShipBase::RestartDirectives()
{
    m_CurrentDirective = m_Directives.end();
    AdvanceDirective();
}

// A first Dock directive gets the docking target of this ship, also in the list of the leader,
// which shares the object.
// Retail: 0x06f579c0
void CContentShipBase::FollowDirectivesOf(CContentShipBase const* leader)
{
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);

    m_Directives = leader->m_Directives;

    // GetType is no test for a Dock directive: InstantTradelane returns the same type.
    CObjListDock* dock =
        m_Directives.empty() ? nullptr : dynamic_cast<CObjListDock*>(m_Directives.front().Get());
    if (dock != nullptr)
    {
        WorldObjectID ownID = SpaceObjID;
        int dockIndex = 0;
        if (GetShipDockingTarget(ownID, &dock->Op.DockObjectID, &dockIndex, nullptr))
        {
            dock->Op.DockPortSet = 1;
            dock->Op.DockPortIndex = dockIndex;
        }
    }

    m_CurrentDirective = m_Directives.end();
    AdvanceDirective();
}

// Retail: 0x06f57c20
bool CContentShipBase::HasNoDirectives() const
{
    return m_Directives.empty();
}

// Retail: 0x06f57c60
bool CContentShipBase::SubmitDirective(pub::AI::CBaseOp* op)
{
    return pub::AI::SubmitDirective(SpaceObjID, op) == 1;
}

// Retail: 0x06f57c80
int CContentShipBase::GetPriority() const
{
    return m_Priority;
}

// Retail: 0x06f57c90
void CContentShipBase::SetPriority(int priority)
{
    m_Priority = priority;
    pub::AI::SetDirectivePriority(SpaceObjID, (pub::AI::DirectivePriority)(priority));
}
