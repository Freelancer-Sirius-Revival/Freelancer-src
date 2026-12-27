// The state of a player: ship, location, saving, rumors, records of bar characters, and the
// rights to dock and to use trade lanes. Loading and rank are in ContentPlayerStateLoad.cpp.
//
// Retail: Content.dll.

// First, so that its static ids are initialized before the map of the player states.
#include "StaticIDs.h"

#include "ContentPlayerState.h"
#include "NPCs/ContentNpcShip.h"
#include "SpaceSupport/GateLocks.h"
#include "Bases/BaseDB.h"
#include "ContentInternal.h"
#include "IDLists.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/IServerTypes.h"
#include "Common/DecompExtended.h"

#include <algorithm>
#include <memory>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Types and helpers local to this file.
namespace
{
    // By player id. A state that is still in the map when the module is unloaded is not deleted.
    struct ContentPlayerStateMap : public std::map<GameClientID, std::unique_ptr<CContentPlayerState>>
    {
        ~ContentPlayerStateMap()
        {
            for (iterator it = begin(); it != end(); ++it)
                it->second.release();
        }
    };

    ContentPlayerStateMap s_ContentPlayerStates;

    // "FP7_system".
    StarSystemID s_Fp7SystemID = NO_SYSTEM_ID;

    // When false, the first record of a character counts at every base.
    bool s_BarNpcRecordsPerBase = true;

    const DecompExtended::Key PLAYER_STATE_KEYS[] = {
        DecompExtended::Bool("Bar", "npc_records_per_base", &s_BarNpcRecordsPerBase, true,
                           DecompExtended::SIDE_SERVER,
                           "Track conversations and mission progress separately at each "
                           "base. Disable to share the same NPC's state across bases."),
    };

    DecompExtended::Registration s_PlayerStateKeysRegistration(PLAYER_STATE_KEYS);

    // Constants local to this file.
    // Hostile objects count within 2500 m of the player's ship.
    constexpr float HOSTILE_CONTACT_RANGE_SQUARED = 2500.0f * 2500.0f;

    bool IsVnpcRecordOf(VnpcRecord const& record, UniverseBaseID baseID, unsigned int npcID)
    {
        return (record.BaseID == baseID || !s_BarNpcRecordsPerBase) && record.NpcID == npcID;
    }
} // namespace

// Retail: 0x06eb6be0
CContentPlayerStateBase::CContentPlayerStateBase()
    : m_Reputation(-1)
{
}

// Retail: 0x06eb6bb0
ReputationGroupID CContentPlayerStateBase::GetAffiliation() const
{
    int handle = m_Reputation;
    ReputationGroupID affiliation;
    pub::Reputation::GetAffiliation(handle, affiliation);
    return affiliation;
}

// Retail: 0x06f33f80
int CContentPlayerStateBase::GetReputation() const
{
    return m_Reputation;
}

// The map of the player states owns the object.
// Retail: 0x06f479a0
unsigned int CContentPlayerState::Release()
{
    --m_ReferenceCount;
    return m_ReferenceCount;
}

// Retail: 0x06f46b90
CContentPlayerState::CContentPlayerState(GameClientID playerID)
    : m_PlayerID(playerID)
    , m_CanDock(true)
    , m_CanTradelane(true)
    , m_EncounterFlags(0)
    , m_MissionAreaTimeout(-1.0f)
    , m_LiveMissionID(NO_CONTROLLER_ID)
    , m_MissionNumber(0)
    , m_NextVendorOfferID(1)
    , m_ManeuverBehaviorID(0)
    , m_ManeuverTargetID(NO_OBJECT_ID)
{
    pub::Player::GetRep(m_PlayerID, m_Reputation);
}

// Retail: 0x06f471d0
CContentPlayerShip::CContentPlayerShip(ContentPlayerShipParams const* params)
    : CContentShipBase(params)
{
    SpaceObjID = params->ShipID;

    pub::AI::CSetPersonalityParams op;
    op.ValueSet = 0;
    op.StateGraphID = pub::StateGraph::GetStateGraph("PLAYER", pub::StateGraph::LEADER);
    op.ContentCallbackObject = nullptr;
    op.DirectiveCallbackObject = nullptr;
    pub::AI::SubmitState(SpaceObjID, &op);
}

// Retail: 0x06f472e0
CContentPlayerShip::~CContentPlayerShip()
{
}

// A jump hole counts as visited together with the hole at its other end.
// Retail: 0x06f47430
void CContentPlayerShip::OnTargetChanged(WorldObjectID newTargetID)
{
    m_TargetID = newTargetID;
    unsigned int type;
    pub::SpaceObj::GetType(newTargetID, type);

    CContentPlayerState* owner = FindContentPlayerStateByShip(SpaceObjID);
    if (owner == nullptr || (type & OBJ_JUMP_HOLE) == 0)
        return;

    std::vector<WorldObjectID>& holes = owner->Stats.HolesVisited;
    WorldObjectID hole = newTargetID;
    AppendUnique(&holes, hole);
    StarSystemID jumpSystem = NO_SYSTEM_ID;
    WorldObjectID jumpObject = NO_OBJECT_ID;
    pub::SpaceObj::GetJumpTarget(newTargetID, jumpSystem, jumpObject);
    AppendUnique(&holes, jumpObject);
}

// Retail: 0x06f47880
void CContentPlayerState::SetShipObject(CContentPlayerShip* newShip)
{
    delete m_ShipObject;
    m_ShipObject = newShip;
}

// Retail: 0x06f478c0
CSystemInfo* CContentPlayerState::GetSystemRecord() const
{
    return m_SystemRecord;
}

// Retail: 0x06f47980
CContentBase* CContentPlayerState::GetBaseRecord() const
{
    return m_BaseRecord;
}

// Retail: 0x06f478b0
StarSystemID CContentPlayerState::GetSystemID() const
{
    if (m_SystemRecord == nullptr)
        return NO_SYSTEM_ID;
    return m_SystemRecord->GetSystemID();
}

// Retail: 0x06f481e0
WorldObjectID CContentPlayerState::GetShipID() const
{
    if (m_ShipObject == nullptr)
        return NO_OBJECT_ID;
    return m_ShipObject->SpaceObjID;
}

// Retail: 0x06ef00d0
bool CContentPlayerState::HasShip() const
{
    return m_ShipObject != nullptr;
}

// Retail: 0x06f47af0
Vector* CContentPlayerState::GetPosition(Vector* out) const
{
    Vector position = {0.0f, 0.0f, 0.0f};
    if (m_ShipObject != nullptr)
    {
        m_ShipObject->GetPosition(&position);
    }
    else
    {
        UniverseBaseID const baseID = m_BaseRecord != nullptr ? m_BaseRecord->BaseID : NO_BASE_ID;
        StarSystemID const systemID = m_SystemRecord != nullptr ? m_SystemRecord->GetSystemID() : NO_SYSTEM_ID;
        pub::GF::GetBasePosition(systemID, baseID, position);
    }
    *out = position;
    return out;
}

// systemID is 0 when the player leaves a system. FP7 never counts as visited.
// Retail: 0x06f478d0
void CContentPlayerState::OnSystemChange(StarSystemID systemID)
{
    m_SystemRecord = FindSystemInfo(systemID);
    if (m_ShipObject != nullptr)
    {
        m_ShipObject->SetSystem(m_SystemRecord);
    }

    if (!IsSetID(systemID))
        return;

    pub::GetSystemID(s_Fp7SystemID, "FP7_system");
    if (systemID == s_Fp7SystemID)
        return;

    AppendUnique(&Stats.SystemsVisited, systemID);
}

// Retail: 0x06f479b0
void CContentPlayerState::OnBaseChange(UniverseBaseID baseID)
{
    m_BaseRecord = FindContentBaseInfo(baseID);
    if (!IsSetID(baseID))
        return;

    AppendUnique(&Stats.BasesVisited, baseID);
}

// Retail: 0x06f47b90
void CContentPlayerState::SetLocation(BaseRoomID locationID)
{
    m_LocationID = locationID;
}

// The mission area flag is cleared when its countdown ends.
// Retail: 0x06f49030
void CContentPlayerState::UpdateTime(float deltaTime)
{
    Stats.TotalTimePlayed = deltaTime + Stats.TotalTimePlayed;

    if (m_MissionAreaTimeout == -1.0f)
        return;

    m_MissionAreaTimeout = m_MissionAreaTimeout - deltaTime;
    if (m_MissionAreaTimeout <= 0.0f)
    {
        m_MissionAreaTimeout = -1.0f;
        m_EncounterFlags &= ~(unsigned int)PLAYER_FLAG_MISSION_AREA;
    }
}

// Retail: 0x06f481f0
void CContentPlayerState::Save(FILE* file)
{
    std::vector<WorldObjectID> gates;
    CollectContentGateLocks(m_PlayerID, gates);

    fprintf(file, "[%s]\n", "mPlayer");
    for (WorldObjectID gateID : gates)
        fprintf(file, "%s = %u\n", "locked_gate", (unsigned int)gateID);

    for (VnpcRecord const& record : m_Vnpcs)
    {
        // Stays empty for a base that is no longer in the game data.
        char baseNickname[0x40] = "";
        pub::GetBaseNickname(baseNickname, sizeof(baseNickname), record.BaseID);
        IDString vnpcID;
        vnpcID.ID = record.NpcID;
        fprintf(file, "%s = %u, %u, %u, %u ; %s, %s\n", "vnpc", (unsigned int)record.BaseID,
                record.NpcID, record.TalkCount, record.MissionState, baseNickname,
                vnpcID.GetString());
    }

    for (RumorRecord const& rumor : m_Rumors)
        fprintf(file, "%s = %u, %u\n", "rumor", rumor.RumorID, rumor.Count);

    fprintf(file, "%s = %d\n", "can_dock", m_CanDock ? 1 : 0);
    for (WorldObjectID objectID : m_DockExceptions)
        fprintf(file, "%s = %u\n", "dock_exception", (unsigned int)objectID);

    fprintf(file, "%s = %d\n", "can_tl", m_CanTradelane ? 1 : 0);
    for (TlrException const& pair : m_TradelaneExceptions)
        fprintf(file, "%s = %u, %u\n", "tlr_exception", (unsigned int)pair.FirstRingID, (unsigned int)pair.SecondRingID);

    Stats.Save(file);
}

// Helpers local to this file.
namespace
{
    int FindMissionCount(std::map<unsigned char, int> const& counts, RmMissionType missionType)
    {
        std::map<unsigned char, int>::const_iterator entry = counts.find(missionType);
        if (entry == counts.end())
            return 0;
        return entry->second;
    }
} // namespace

// Retail: 0x06f49210
int CContentPlayerState::GetRandomMissionsCompleted(RmMissionType missionType) const
{
    return FindMissionCount(Stats.RandomMissionsCompleted, missionType);
}

// Retail: 0x06f49270
int CContentPlayerState::GetRandomMissionsAborted(RmMissionType missionType) const
{
    return FindMissionCount(Stats.RandomMissionsAborted, missionType);
}

// Retail: 0x06f492d0
int CContentPlayerState::GetRandomMissionsFailed(RmMissionType missionType) const
{
    return FindMissionCount(Stats.RandomMissionsFailed, missionType);
}

// Retail: 0x06f49330
int CContentPlayerState::GetBasesVisitedCount() const
{
    return (int)Stats.BasesVisited.size();
}

// Retail: 0x06f49350
int CContentPlayerState::GetHolesVisitedCount() const
{
    return (int)Stats.HolesVisited.size();
}

// Retail: 0x06f49370
int CContentPlayerState::GetSystemsVisitedCount() const
{
    return (int)Stats.SystemsVisited.size();
}

// Retail: 0x06f49390
int CContentPlayerState::GetTotalCashEarned() const
{
    return (int)Stats.TotalCashEarned;
}

// Retail: 0x06f493a0
int CContentPlayerState::GetTotalTimePlayed() const
{
    return (int)Stats.TotalTimePlayed;
}

// Retail: 0x06f493b0
unsigned int CContentPlayerState::GetShipTypesKilledCount() const
{
    return (unsigned int)Stats.ShipTypesKilled.size();
}

// Retail: 0x06f493c0
void CContentPlayerState::CopyShipTypesKilled(PlayerStatsShipKills* out) const
{
    for (std::map<GameArchetypeID, int>::const_iterator it = Stats.ShipTypesKilled.begin();
         it != Stats.ShipTypesKilled.end(); ++it, ++out)
    {
        out->ShipArchID = it->first;
        out->Count = it->second;
    }
}

// Retail: 0x06f48d80
unsigned int CContentPlayerState::FindRumor(unsigned int id) const
{
    for (RumorRecord const& rumor : m_Rumors)
    {
        if (rumor.RumorID == id)
            return rumor.Count;
    }
    return 0;
}

// Retail: 0x06f48db0
void CContentPlayerState::AddRumor(unsigned int id)
{
    for (RumorRecord& rumor : m_Rumors)
    {
        if (rumor.RumorID == id)
        {
            ++rumor.Count;
            return;
        }
    }
    RumorRecord record;
    record.RumorID = id;
    record.Count = 1;
    m_Rumors.push_back(record);
}

// Retail: 0x06f48ca0
void CContentPlayerState::RecordVnpcTalk(UniverseBaseID baseID, unsigned int npcID)
{
    if (npcID == 0)
        return;
    std::vector<VnpcRecord>::iterator it = std::find_if(
        m_Vnpcs.begin(), m_Vnpcs.end(), [baseID, npcID](VnpcRecord const& record)
        { return IsVnpcRecordOf(record, baseID, npcID); });
    if (it == m_Vnpcs.end() || it->TalkCount == 0)
    {
        VnpcRecord record;
        record.BaseID = baseID;
        record.NpcID = npcID;
        record.TalkCount = 1;
        record.MissionState = VNPC_MISSION_NONE;
        m_Vnpcs.push_back(record);
        return;
    }
    if (it->MissionState != VNPC_MISSION_ACTIVE)
        it->MissionState = VNPC_MISSION_NONE;
    ++it->TalkCount;
}

// Retail: 0x06f48c50
unsigned int CContentPlayerState::AllocateVendorOfferID()
{
    unsigned int const id = m_NextVendorOfferID;
    m_NextVendorOfferID = id + 1;
    return id;
}

// Retail: 0x06f48070
double CContentPlayerState::GetWorth() const
{
    int cash = 0;
    pub::Player::InspectCash(m_PlayerID, cash);
    float assetValue = 0.0f;
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    return (double)cash + (double)assetValue;
}

// Retail: 0x06f487d0
ContentControllerID CContentPlayerState::GetGroupLiveMission() const
{
    if (m_LiveMissionID != NO_CONTROLLER_ID)
        return m_LiveMissionID;
    std::vector<GameClientID> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (GameClientID memberID : members)
    {
        CContentPlayerState const* member = FindContentPlayerState(memberID);
        if (member != nullptr && member->m_LiveMissionID != NO_CONTROLLER_ID)
            return member->m_LiveMissionID;
    }
    return NO_CONTROLLER_ID;
}

// Retail: 0x06f495f0
void ContentPlayerStats::Save(FILE* file) const
{
    for (auto const& [shipArchID, count] : ShipTypesKilled)
        fprintf(file, "ship_type_killed = %u, %d\n", (unsigned int)shipArchID, count);

    for (auto const& [missionType, count] : RandomMissionsCompleted)
        fprintf(file, "rm_completed = %u, %d\n", (unsigned int)missionType, count);

    for (auto const& [missionType, count] : RandomMissionsAborted)
        fprintf(file, "rm_aborted = %u, %d\n", (unsigned int)missionType, count);

    for (auto const& [missionType, count] : RandomMissionsFailed)
        fprintf(file, "rm_failed = %u, %d\n", (unsigned int)missionType, count);

    fprintf(file, "total_cash_earned = %f\n", (double)TotalCashEarned);
    fprintf(file, "total_time_played = %f\n", (double)TotalTimePlayed);

    for (StarSystemID systemID : SystemsVisited)
        fprintf(file, "sys_visited = %u\n", (unsigned int)systemID);
    for (UniverseBaseID baseID : BasesVisited)
        fprintf(file, "base_visited = %u\n", (unsigned int)baseID);
    for (WorldObjectID holeID : HolesVisited)
        fprintf(file, "holes_visited = %u\n", (unsigned int)holeID);
}

// Retail: 0x06f49b00
CContentPlayerState* FindContentPlayerState(GameClientID playerID)
{
    std::map<GameClientID, std::unique_ptr<CContentPlayerState>>::iterator entry =
        s_ContentPlayerStates.find(playerID);
    if (entry == s_ContentPlayerStates.end())
        return nullptr;
    return entry->second.get();
}

// Retail: 0x06f47ba0
void CContentPlayerState::SetDockAccess(bool allowed, std::vector<WorldObjectID> const* exceptions)
{
    m_CanDock = allowed;
    m_DockExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_DockExceptions)
        return;
    m_DockExceptions = *exceptions;
}

// Retail: 0x06f47d60
void CContentPlayerState::SetTradelaneAccess(bool allowed,
                                             std::vector<TlrException> const* exceptions)
{
    m_CanTradelane = allowed;
    m_TradelaneExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_TradelaneExceptions)
        return;
    m_TradelaneExceptions = *exceptions;
}

// Helpers local to this file.
namespace
{
    // True when ringID is one of the two rings of the exception or lies between them.
    bool CoversRing(TlrException const& exception, std::vector<TradeLaneRing> const& laneRings,
                    WorldObjectID ringID)
    {
        if (ringID == exception.FirstRingID || ringID == exception.SecondRingID)
            return true;
        bool inside = false;
        for (TradeLaneRing const& ring : laneRings)
        {
            if (ring.ObjectID == exception.FirstRingID || ring.ObjectID == exception.SecondRingID)
                inside = !inside;
            else if (ring.ObjectID == ringID && inside)
                return true;
        }
        return false;
    }
} // namespace

// The last exception that starts at ringA counts. It reverses can_tl when ringB is one of its two
// rings or lies between them, and refuses every other destination.
// Retail: 0x06f47ee0
TradelaneRouteResult CContentPlayerState::CheckTradelaneRoute(WorldObjectID ringA, WorldObjectID ringB)
{
    TradelaneRouteResult result = m_CanTradelane ? TRADELANE_ROUTE_ALLOWED : TRADELANE_ROUTE_DENIED;
    if (m_SystemRecord == nullptr || m_TradelaneExceptions.empty())
        return result;

    TradelaneRouteResult const exceptionResult =
        m_CanTradelane ? TRADELANE_ROUTE_DENIED : TRADELANE_ROUTE_ALLOWED;
    std::vector<TradeLaneRing> rings;
    if (!m_SystemRecord->GetTradeLaneRingsByRing(ringA, &rings))
        return result;
    for (TlrException const& exception : m_TradelaneExceptions)
    {
        if (exception.FirstRingID == ringA)
            result = CoversRing(exception, rings, ringB) ? exceptionResult
                                                         : TRADELANE_ROUTE_OUTSIDE_EXCEPTION;
    }
    return result;
}

// Retail: 0x06f49c30
CContentPlayerState* GetFirstContentPlayerState()
{
    if (s_ContentPlayerStates.empty())
        return nullptr;
    return s_ContentPlayerStates.begin()->second.get();
}

// Retail: 0x06f49bc0
CContentPlayerState* FindContentPlayerStateByShip(WorldObjectID shipID)
{
    for (auto const& [playerID, state] : s_ContentPlayerStates)
    {
        CContentPlayerShip const* ship = state->GetShipObject();
        if (ship != nullptr && ship->SpaceObjID == shipID)
            return state.get();
    }
    return nullptr;
}

// Retail: 0x06f49b50
CContentPlayerState* FindContentPlayerStateByLiveMission(ContentControllerID controllerID)
{
    for (auto const& [playerID, state] : s_ContentPlayerStates)
    {
        if (state->GetLiveMission() == controllerID)
            return state.get();
    }
    return nullptr;
}

std::map<GameClientID, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates()
{
    return s_ContentPlayerStates;
}

// Retail: 0x06f47d10
bool CContentPlayerState::CanDockAt(WorldObjectID dockTargetID) const
{
    bool const listed = Contains(m_DockExceptions, dockTargetID);
    return m_CanDock ? !listed : listed;
}

CContentPlayerState* ReplaceContentPlayerState(GameClientID playerID)
{
    RemoveContentPlayerState(playerID);
    std::unique_ptr<CContentPlayerState> state(new CContentPlayerState(playerID));
    return s_ContentPlayerStates.emplace(playerID, std::move(state)).first->second.get();
}

void RemoveContentPlayerState(GameClientID playerID)
{
    std::map<GameClientID, std::unique_ptr<CContentPlayerState>>::iterator entry =
        s_ContentPlayerStates.find(playerID);
    if (entry == s_ContentPlayerStates.end())
        return;
    // The state is still in the map while it is destroyed.
    entry->second.reset();
    s_ContentPlayerStates.erase(entry);
}

// Retail: 0x06f48030
void CContentPlayerState::AdjustCash(int amount)
{
    GameClientID const id = m_PlayerID;
    pub::Player::AdjustCash(id, amount);
}

// Retail: 0x06f48050
void CContentPlayerState::RewardGroup(int amount)
{
    pub::Player::RewardGroup(m_PlayerID, amount);
}

// Retail: 0x06f480c0
unsigned int CContentPlayerState::GetGroupSize() const
{
    unsigned int size = 1;
    pub::Player::GetGroupSize(m_PlayerID, size);
    return size;
}

// Retail: 0x06f487c0
ContentControllerID CContentPlayerState::GetLiveMission() const
{
    return m_LiveMissionID;
}

void CContentPlayerState::LeaveLiveMission()
{
    JoinMission(NO_CONTROLLER_ID, m_PlayerID, false, 0);
}

// Retail: 0x06f48a20
void CContentPlayerState::EndLiveMission(VnpcMissionState vnpcState, bool group)
{
    for (VnpcRecord& record : m_Vnpcs)
    {
        if (record.MissionState == VNPC_MISSION_ACTIVE)
            record.MissionState = (unsigned int)vnpcState;
    }
    if (!group)
    {
        LeaveLiveMission();
        return;
    }
    std::vector<GameClientID> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (GameClientID memberID : members)
    {
        CContentPlayerState* member = FindContentPlayerState(memberID);
        if (member == nullptr)
            continue;
        member->LeaveLiveMission();
    }
}

void UpdateAllContentPlayerTimes(float deltaTime)
{
    for (auto const& [playerID, state] : s_ContentPlayerStates)
        state->UpdateTime(deltaTime);
}

// Retail: 0x06f471a0
unsigned int CContentPlayerState::GetFlags() const
{
    return m_EncounterFlags;
}

// Retail: 0x06f471b0
void CContentPlayerState::SetFlags(unsigned int flags)
{
    m_EncounterFlags = flags;
}

// Retail: 0x06f471c0
void CContentPlayerState::SetCountdown(float countdown)
{
    m_MissionAreaTimeout = countdown;
}

// Retail: 0x06f480e0
std::wstring* CContentPlayerState::GetName(std::wstring* out) const
{
    std::wstring name;
    pub::Player::GetName(m_PlayerID, name);
    *out = name;
    return out;
}

// Retail: 0x06f48190
bool CContentPlayerState::IsGroupMember(GameClientID otherPlayerID) const
{
    bool member = false;
    if (m_PlayerID == otherPlayerID)
        return true;
    pub::Player::IsGroupMember(m_PlayerID, otherPlayerID, member);
    return member;
}

// Retail: 0x06f481c0
void CContentPlayerState::GetGroupMembers(std::vector<GameClientID>* out) const
{
    pub::Player::GetGroupMembers(m_PlayerID, *out);
}

// Retail: 0x06f48ba0
void CContentPlayerState::JoinMission(ContentControllerID controllerID, GameClientID subID,
                                      bool notify, unsigned int notifyArg)
{
    m_LiveMissionID = controllerID;
    pub::Controller::PlayerMissionChangedMessage const message = {controllerID, m_PlayerID};
    SendToAll<Message::PLAYER_MISSION_CHANGED>(message);
    if (subID == NO_CLIENT_ID)
        subID = m_PlayerID;
    pub::Player::SetMsnID(m_PlayerID, m_LiveMissionID, subID, notify, notifyArg);
}

// Retail: 0x06f49090
void CContentPlayerState::CountRandomMissionCompleted(RmMissionType missionType)
{
    ++Stats.RandomMissionsCompleted[(unsigned char)missionType];
}

// Retail: 0x06f49110
void CContentPlayerState::CountRandomMissionAborted(RmMissionType missionType)
{
    ++Stats.RandomMissionsAborted[(unsigned char)missionType];
}

// Retail: 0x06f49190
void CContentPlayerState::CountRandomMissionFailed(RmMissionType missionType)
{
    ++Stats.RandomMissionsFailed[(unsigned char)missionType];
}

// vnpcOwner is the base of the bar character vnpc.
// Retail: 0x06f488b0
void CContentPlayerState::JoinMissionAsGroup(ContentControllerID controllerID, UniverseBaseID vnpcOwner,
                                             IDString const* vnpc, bool notify,
                                             unsigned int notifyArg)
{
    if (vnpcOwner != NO_BASE_ID && !vnpc->IsEmpty())
    {
        for (VnpcRecord& record : m_Vnpcs)
        {
            if (IsVnpcRecordOf(record, vnpcOwner, vnpc->ID))
            {
                record.MissionState = VNPC_MISSION_ACTIVE;
                break;
            }
        }
    }

    std::vector<GameClientID> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (GameClientID memberID : members)
    {
        CContentPlayerState* member = FindContentPlayerState(memberID);
        if (member != nullptr)
            member->JoinMission(controllerID, m_PlayerID, notify, notifyArg);
    }
}

// Retail: 0x06f48770
bool CContentPlayerState::FindVnpcMissionState(UniverseBaseID baseID, unsigned int npcID,
                                         VnpcMissionState* outValue) const
{
    for (VnpcRecord const& record : m_Vnpcs)
    {
        if (IsVnpcRecordOf(record, baseID, npcID))
        {
            *outValue = (VnpcMissionState)record.MissionState;
            return true;
        }
    }
    return false;
}

// Retail: 0x06f48c60
unsigned int CContentPlayerState::GetVnpcTalkCount(UniverseBaseID baseID, unsigned int npcID) const
{
    for (VnpcRecord const& record : m_Vnpcs)
    {
        if (IsVnpcRecordOf(record, baseID, npcID))
            return record.TalkCount;
    }
    return 0;
}

// Retail: 0x06f48c20
void CContentPlayerState::SetManeuverBehaviorID(unsigned int value)
{
    m_ManeuverBehaviorID = value;
}

// Retail: 0x06f48c40
void CContentPlayerState::SetManeuverTargetID(WorldObjectID value)
{
    m_ManeuverTargetID = value;
}

// Retail: 0x06f48c10
unsigned int CContentPlayerState::GetManeuverBehaviorID() const
{
    return m_ManeuverBehaviorID;
}

// Retail: 0x06f48c30
WorldObjectID CContentPlayerState::GetManeuverTargetID() const
{
    return m_ManeuverTargetID;
}

// Retail: 0x06f48fb0
void CContentPlayerState::CountShipTypeKilled(GameArchetypeID shipArchID)
{
    ++Stats.ShipTypesKilled[shipArchID];
}

// Retail: 0x06f49f90
bool IsContentSystemOccupied(StarSystemID systemID)
{
    CSystemInfo* system = FindSystemInfo(systemID);
    return !system->GetPlayers()->empty();
}

// Retail: 0x06f47850
void CContentPlayerShip::ResetHostileState()
{
    m_InCombat = 0;
    m_CalmSince = (double)(-1.0f);
    m_HostileContactCount = 0;
}

// Retail: 0x06f47840
double CContentPlayerShip::GetCalmSince() const
{
    return m_CalmSince;
}

// Retail: 0x06f47870
int CContentPlayerShip::GetHostileContactCount() const
{
    return m_HostileContactCount;
}

bool CContentPlayerShip::IsHostileToShip(CContentSpaceObj const& object) const
{
    int const shipRep = ReputationHandle->GetReputation();
    int const objectRep = object.ReputationHandle->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(objectRep, shipRep, attitude);
    return attitude <= REP_HOSTILE_THRESHOLD;
}

// Hostile are objects with an attitude of -0.6 or less. In single player a known contact is
// dropped when its attitude rises above that, in multiplayer only when it is out of range. While
// there are contacts, the NPC ships of the system are muted.
// Retail: 0x06f47590
void CContentPlayerShip::UpdateHostileContacts(float deltaTime)
{
    for (HostileContact& contact : m_HostileContacts)
        contact.TimeSinceSeen += deltaTime;

    CSystemInfo* shipSystem = GetSystem();
    Vector position;
    GetPosition(&position);
    for (CContentNpcShip* object : shipSystem->GetSpaceObjs())
    {
        Vector objectPosition;
        object->GetPosition(&objectPosition);
        Vector const delta = objectPosition - position;
        double distanceSquare = (double)delta.y * delta.y +
                                (double)delta.z * delta.z +
                                (double)delta.x * delta.x;
        if (distanceSquare > HOSTILE_CONTACT_RANGE_SQUARED)
            continue;

        std::list<HostileContact>::iterator const contact = std::find_if(
            m_HostileContacts.begin(), m_HostileContacts.end(),
            [object](HostileContact const& known) { return known.Object == object; });
        bool const known = contact != m_HostileContacts.end();
        if ((!known || pub::SinglePlayer()) && !IsHostileToShip(*object))
            continue;
        if (known)
        {
            contact->TimeNear += deltaTime;
            contact->TimeSinceSeen = 0.0f;
            continue;
        }
        m_HostileContacts.push_back({object, deltaTime, 0.0f});
        ++m_HostileContactCount;
    }

    m_HostileContacts.remove_if([](HostileContact const& contact)
                                { return contact.TimeSinceSeen != 0.0f; });

    bool const inCombat = !m_HostileContacts.empty();
    if (inCombat == m_InCombat)
        return;
    m_InCombat = inCombat;
    if (inCombat)
    {
        m_CalmSince = -1.0;
    }
    else
    {
        m_CalmSince = GetContentGameTime();
        m_HostileContactCount = 0;
    }
    shipSystem->SetNpcShipsCommEnabled(!inCombat);
}
