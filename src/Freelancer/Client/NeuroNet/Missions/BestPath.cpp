// The mission objectives from the server and the route through them.
//
// Retail: freelancer.exe.

#include "BestPath.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Decomp/BitCast.h"
#include "Space/HUD/HUD_ContactList.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "NNStoryStar.h"
#include "Space/PlayerSpawn.h"
#include "RPC/IClientArgs.h"

#include <cstring>
#include <map>
#include <utility>

namespace
{
    // By mission id.
    std::map<ContentControllerID, BestPath> s_BestPaths;

    // The object of the base that the last base marker named. It is searched for once per base, and
    // only while the player is in the system of the base.
    BaseWatcher s_BestPathBaseWatcher;
    // 0 for a base that does not exist.
    StarSystemID s_BestPathBaseSystem = NO_SYSTEM_ID;
    UniverseBaseID s_BestPathBaseID = NO_BASE_ID;
    bool s_BestPathBaseSearched = false;

    // Watches the first solar at which a ship docks with the base.
    // Retail: 0x004c5090
    void SearchBaseSolar()
    {
        s_BestPathBaseSearched = true;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(ClientGameobjKind::SOLAR); go != nullptr;
             go = go->GetListNext())
        {
            CObject const* const obj = go->GetObject();
            CEqObj const* const solar = ObjectCast<CEqObj>(obj, CObject::CLASS_SOLAR);
            if (solar->GetBase() == s_BestPathBaseID)
            {
                s_BestPathBaseWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));
                return;
            }
        }
    }

    // Null while the player is in another system than the base.
    IObjRW* ResolveBaseObject(UniverseBaseID baseID)
    {
        if (s_BestPathBaseID != baseID)
        {
            s_BestPathBaseID = baseID;
            s_BestPathBaseSystem = NO_SYSTEM_ID;
            s_BestPathBaseWatcher.Set(nullptr);
            s_BestPathBaseSearched = false;
            Universe::IBase const* const base = Universe::GetBase(baseID);
            if (base != nullptr)
            {
                s_BestPathBaseSystem = base->SystemID;
                if (s_BestPathBaseSystem != GetPlayerStarSystemID())
                    return WatchedObject(s_BestPathBaseWatcher);
                SearchBaseSolar();
            }
        }
        if (s_BestPathBaseSystem == GetPlayerStarSystemID() && !s_BestPathBaseSearched)
            SearchBaseSolar();
        return WatchedObject(s_BestPathBaseWatcher);
    }

    FmtStr::Val const* FindObjectToken(BestPathWaypoint const* waypoint)
    {
        for (FmtStr::Val const* token = waypoint->Marker.GetHead(); token != nullptr; token = token->Next)
        {
            if (token->TypeTag == FmtStr::TAG_BASE || token->TypeTag == FmtStr::TAG_REP_INSTANCE)
                return token;
        }
        return nullptr;
    }

    IObjRW* ResolveObjectToken(FmtStr::Val const* token)
    {
        unsigned const data = token->Value;
        if (token->TypeTag == FmtStr::TAG_REP_INSTANCE)
            return ClientObjDB_FindEqObjByVibeID(data);
        return ResolveBaseObject((UniverseBaseID)data);
    }
} // namespace

// Retail: 0x004c4fb0
int BestPathGetWaypointCount()
{
    if (s_BestPaths.empty())
        return 0;
    BestPath const& path = s_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return 0;
    return (int)path.Waypoints.size();
}

// Retail: 0x004c4ff0
BestPathWaypoint* BestPathGetWaypoint(int index)
{
    if (s_BestPaths.empty())
        return nullptr;
    if (index < 0)
        return nullptr;
    BestPath& path = s_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return nullptr;
    if ((unsigned)index >= (unsigned)path.Waypoints.size())
        return nullptr;
    return &path.Waypoints[(size_t)index];
}

// Retail: 0x004c5040
BestPath* BestPathGetFirst()
{
    if (s_BestPaths.empty())
        return nullptr;
    return &s_BestPaths.begin()->second;
}

void BestPathClear()
{
    s_BestPaths.clear();
}

// Retail: 0x004c5490
int BestPathFirstIncompleteWaypoint()
{
    // A state with a request bit is not complete either.
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
        if (waypoint->ObjectiveState != NN_OBJECTIVE_COMPLETE)
            return index;
    }
    return -1;
}

// Retail: 0x004c58e0
bool BestPathHasText()
{
    if (s_BestPaths.empty())
        return false;
    BestPath const& path = s_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return false;
    unsigned const madLibID = path.Text.GetMadLibID();
    return madLibID != 1 && madLibID != 0;
}

// Objects and nav markers do not change the hash.
// Retail: 0x004c5530
unsigned BestPathWaypointHash(int index)
{
    BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
    if (waypoint == nullptr)
        return 0;
    unsigned hash = waypoint->Marker.GetMadLibID();
    for (FmtStr::Val const* token = waypoint->Marker.GetHead(); token != nullptr; token = token->Next)
    {
        hash = (hash << 1) | (hash >> 31);
        if (token->TypeTag != FmtStr::TAG_REP_INSTANCE && token->TypeTag != FmtStr::TAG_NAV_MARKER)
            hash += token->Value; // for a nested text this is its pointer
    }
    return hash;
}

// Retail: 0x004c5110
IObjRW* BestPathWaypoint::ResolveObject() const
{
    FmtStr::Val const* const token = FindObjectToken(this);
    if (token == nullptr)
        return nullptr;
    return ResolveObjectToken(token);
}

// An object can move, so its position comes before that of a nav marker.
// Retail: 0x004c52d0
bool BestPathWaypoint::ResolvePosition(Vector* outPos, StarSystemID* outSystem) const
{
    FmtStr::Val const* const objectToken = FindObjectToken(this);
    if (objectToken != nullptr)
    {
        IObjRW const* const object = ResolveObjectToken(objectToken);
        if (object != nullptr)
        {
            *outSystem = GetPlayerStarSystemID();
            *outPos = object->GetPosition();
            return true;
        }
    }

    for (FmtStr::Val const* token = Marker.GetHead(); token != nullptr; token = token->Next)
    {
        if (token->TypeTag != FmtStr::TAG_NAV_MARKER)
            continue;

        FmtStr::NavMarker const* const block = token->Marker;
        *outSystem = block->SystemID;
        BitCopy(*outPos, block->Position);
        return true;
    }
    return false;
}

// The requests of each waypoint are carried out once and in their order.
// Retail: 0x004bcbf0
void BestPathObjectivesChanged()
{
    g_NavMapEvents.RouteChanged = true;
    HUDContactListRequestRefresh();
    if (s_BestPaths.empty())
        return;

    ResetPlayerWaypoints();
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        if ((waypoint->ObjectiveState & OBJECTIVE_REQUEST_RESET) != 0)
            StoryStarReset();
        if ((waypoint->ObjectiveState & OBJECTIVE_REQUEST_HISTORY) != 0)
            StoryStarAddHistory(&waypoint->Marker);
        if ((waypoint->ObjectiveState & OBJECTIVE_REQUEST_PENDING) != 0)
            StoryStarPushPending(&waypoint->Marker);
        waypoint->ObjectiveState &= OBJECTIVE_STATE_MASK;
    }
}

// Retail: 0x005a5b60
void BestPathReplaceObjective(ServerReplaceMissionObjectiveInfo const* info)
{
    // An unknown mission or index is ignored.
    std::map<ContentControllerID, BestPath>::iterator const it = s_BestPaths.find(info->MissionID);
    if (it == s_BestPaths.end())
        return;
    if (info->ObjectiveIndex >= it->second.Waypoints.size())
        return;
    BestPathWaypoint* const records = it->second.Waypoints.data();
    records[info->ObjectiveIndex].Marker = info->Text;
    records[info->ObjectiveIndex].ObjectiveState = info->ObjectiveType;
}

// The old route goes even when the message is ignored.
// Retail: 0x005a5bc0
void BestPathSetObjectives(ServerSetMissionObjectivesInfo const* info)
{
    s_BestPaths.clear();

    // An empty objective does not replace the waypoints of the player.
    unsigned const titleMadLib = info->Title.GetMadLibID();
    if ((titleMadLib == 0 || titleMadLib == 1) && GetPlayerWaypointCount() > 0 &&
        (info->MissionType == RM_MISSION_TYPE_SCRIPTED ||
         info->MissionType == RM_MISSION_TYPE_UNKNOWN_8))
        return;

    if (info->Count != 0)
    {
        std::pair<std::map<ContentControllerID, BestPath>::iterator, bool> const inserted =
            s_BestPaths.insert(std::make_pair(info->MissionID, BestPath()));
        BestPath& path = inserted.first->second;

        unsigned count = info->Count;
        if (count > MAX_BEST_PATH_WAYPOINTS)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: mission %u has %u objectives; only the first %u are "
                    "shown\n",
                    __FILE__, __LINE__, (unsigned int)info->MissionID, count, MAX_BEST_PATH_WAYPOINTS);
            count = MAX_BEST_PATH_WAYPOINTS;
        }
        path.Waypoints.reserve(count);

        for (unsigned index = 0; index < count; ++index)
        {
            BestPathWaypoint record;
            record.Marker = info->Entries[index].Text;
            record.ObjectiveState = info->Entries[index].State;
            path.Waypoints.push_back(record);
        }

        path.Title = info->Title;
        path.MissionType = (RmMissionType)info->MissionType;
        path.Text = info->Description;
    }

    BestPathObjectivesChanged();
}

// Retail: 0x005a5e80
void BestPathSetObjectiveState(ServerMissionObjectiveStateInfo const* info)
{
    std::map<ContentControllerID, BestPath>::iterator const it = s_BestPaths.find(info->MissionID);
    if (it == s_BestPaths.end())
        return;
    if (info->ObjectiveIndex >= it->second.Waypoints.size())
        return;
    it->second.Waypoints.data()[info->ObjectiveIndex].ObjectiveState = info->State;
}
