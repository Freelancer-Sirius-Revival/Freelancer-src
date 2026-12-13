// The mission-objective table (g_BestPaths) and the accessors and server-message handlers that
// read and change it. Declared in BestPath.h.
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
#include <utility>

std::map<unsigned, BestPath> g_BestPaths;

// Helpers local to this file.
namespace
{
    // The docking solar of the last base a record named.
    BaseWatcher s_BestPathBaseWatcher;
    // The star system of s_BestPathBaseID (0 until Universe::GetBase answers).
    unsigned s_BestPathBaseSystem = 0;
    // The base id the watcher was resolved for.
    unsigned s_BestPathBaseID = 0;
    // The client object database's solar list was searched for s_BestPathBaseID's solar.
    unsigned char s_BestPathBaseSearched = 0;

    // The first solar of the client object database's solar list whose docking base is
    // s_BestPathBaseID becomes the watched object.
    // Retail: 0x004c5090
    void SearchBaseSolar()
    {
        s_BestPathBaseSearched = 1;
        int const solarKind = (int)ClientGameobjKind::SOLAR;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
             go = go->GetListNext())
        {
            // Narrowed to a solar and read without a null test, as in the original (the list
            // holds only solars).
            CObject* const obj = go->GetObject();
            CEqObj* const solar = ObjectCast<CEqObj>(obj, CObject::CLASS_SOLAR);
            if (solar->GetBase() == s_BestPathBaseID)
            {
                s_BestPathBaseWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));
                return;
            }
        }
    }

    // The object a base token names, for ResolveObject and ResolvePosition: a new base id
    // empties the watcher and looks the base up; the solar is searched for only while the base
    // is in the player's system. A base in another system returns the empty watcher at once.
    IObjRW* ResolveBaseObject(unsigned baseID)
    {
        if (s_BestPathBaseID != baseID)
        {
            s_BestPathBaseID = baseID;
            s_BestPathBaseSystem = 0;
            s_BestPathBaseWatcher.Set(nullptr);
            s_BestPathBaseSearched = 0;
            Universe::IBase* const base = Universe::GetBase(baseID);
            if (base != nullptr)
            {
                s_BestPathBaseSystem = base->SystemID;
                if (s_BestPathBaseSystem != GetPlayerStarSystemID())
                    return WatchedObject(s_BestPathBaseWatcher);
                SearchBaseSolar();
            }
        }
        if (s_BestPathBaseSystem == GetPlayerStarSystemID() && s_BestPathBaseSearched == 0)
            SearchBaseSolar();
        return WatchedObject(s_BestPathBaseWatcher);
    }

    // The first FmtStr::TAG_BASE or FmtStr::TAG_REP_INSTANCE token of the record's marker.
    FmtStr::Val const* FindObjectToken(BestPathWaypoint const* waypoint)
    {
        for (FmtStr::Val const* token = waypoint->Marker.GetHead(); token != nullptr; token = token->Next)
        {
            if (token->TypeTag == FmtStr::TAG_BASE || token->TypeTag == FmtStr::TAG_REP_INSTANCE)
                return token;
        }
        return nullptr;
    }

    // The object a base or rep-instance token names: a rep instance through
    // ClientObjDB_FindEqObjByVibeID, a base through ResolveBaseObject.
    IObjRW* ResolveObjectToken(FmtStr::Val const* token)
    {
        unsigned const data = token->Value;
        if (token->TypeTag == FmtStr::TAG_REP_INSTANCE)
            return ClientObjDB_FindEqObjByVibeID(data, 0);
        return ResolveBaseObject(data);
    }
} // namespace

// Retail: 0x004c4fb0
int BestPathGetWaypointCount()
{
    if (g_BestPaths.empty())
        return 0;
    BestPath const& path = g_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return 0;
    return (int)path.Waypoints.size();
}

// Retail: 0x004c4ff0
BestPathWaypoint* BestPathGetWaypoint(int index)
{
    if (g_BestPaths.empty())
        return nullptr;
    if (index < 0)
        return nullptr;
    BestPath& path = g_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return nullptr;
    if ((unsigned)index >= (unsigned)path.Waypoints.size())
        return nullptr;
    return &path.Waypoints[(size_t)index];
}

// Retail: 0x004c5040
BestPath* BestPathGetFirst()
{
    if (g_BestPaths.empty())
        return nullptr;
    return &g_BestPaths.begin()->second;
}

// Retail: 0x004c5490
int BestPathFirstIncompleteWaypoint()
{
    // Compare the entire state, including any outstanding request bits.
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
    if (g_BestPaths.empty())
        return false;
    BestPath const& path = g_BestPaths.begin()->second;
    if (path.Waypoints.empty())
        return false;
    unsigned const madLibID = path.Text.GetMadLibID();
    return madLibID != 1 && madLibID != 0;
}

// Every token rotates the hash. Reputation instances and nav markers contribute no payload.
// Retail: 0x004c5530
unsigned BestPathWaypointHash(int index)
{
    BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
    if (waypoint == nullptr)
        return 0;
    unsigned hash = waypoint->Marker.GetMadLibID();
    for (FmtStr::Val const* token = waypoint->Marker.GetHead(); token != nullptr; token = token->Next)
    {
        hash = (hash << 1) | (hash >> 31);
        if (token->TypeTag != FmtStr::TAG_REP_INSTANCE && token->TypeTag != FmtStr::TAG_NAV_MARKER)
            hash += token->Value; // the raw payload, whatever the tag (TAG_FMT_STR adds the pointer)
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

// Prefer the live object position and fall back to the first nav marker.
// Retail: 0x004c52d0
bool BestPathWaypoint::ResolvePosition(Vector* outPos, unsigned* outSystem) const
{
    FmtStr::Val const* const objectToken = FindObjectToken(this);
    if (objectToken != nullptr)
    {
        IObjRW* const object = ResolveObjectToken(objectToken);
        if (object != nullptr)
        {
            *outSystem = GetPlayerStarSystemID();
            *outPos = object->GetPosition();
            return true;
        }
    }

    // Otherwise the system and position of the first FmtStr::TAG_NAV_MARKER token's block.
    for (FmtStr::Val const* token = Marker.GetHead(); token != nullptr; token = token->Next)
    {
        if (token->TypeTag != FmtStr::TAG_NAV_MARKER)
            continue;

        FmtStr::NavMarker const* const block = token->Marker;
        *outSystem = block->SystemID;
        BitCopy(*outPos, block->Position);   // marker data, copied bit for bit
        return true;
    }
    return false;
}

// Invalidate the route and contact list, then consume the one-shot requests in waypoint order.
// Retail: 0x004bcbf0
void BestPathObjectivesChanged()
{
    g_NavMapRouteChanged = 1;
    g_HUDContactListRefreshRequested = 1;
    if (g_BestPaths.empty())
        return;

    ResetPlayerWaypoints();
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        // BestPathGetWaypoint cannot fail for index < count; there is no null test, as in the
        // original.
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
    // The original takes the mission with operator[] (an unknown id gets an empty path) and
    // writes the record at the index with no bounds test; here only a record that exists
    // changes.
    std::map<unsigned, BestPath>::iterator const it = g_BestPaths.find(info->MissionID);
    if (it == g_BestPaths.end())
        return;
    if (info->ObjectiveIndex >= it->second.Waypoints.size())
        return;
    BestPathWaypoint* const records = it->second.Waypoints.data();
    records[info->ObjectiveIndex].Marker = info->Text;
    records[info->ObjectiveIndex].ObjectiveState = info->ObjectiveType;
}

// Clear the old route even when the new message leaves the player waypoints untouched.
// Retail: 0x005a5bc0
void BestPathSetObjectives(ServerSetMissionObjectivesInfo const* info)
{
    g_BestPaths.clear();

    // An empty title while the player has waypoints and a mission type of 7 or 8 returns at
    // once, without BestPathObjectivesChanged.
    unsigned const titleMadLib = info->Title.GetMadLibID();
    if ((titleMadLib == 0 || titleMadLib == 1) && GetPlayerWaypointCount() > 0 &&
        (info->MissionType == 7 || info->MissionType == 8))
        return;

    // No records: straight to BestPathObjectivesChanged with the map left empty.
    if (info->Count != 0)
    {
        std::pair<std::map<unsigned, BestPath>::iterator, bool> const inserted =
            g_BestPaths.insert(std::make_pair(info->MissionID, BestPath()));
        BestPath& path = inserted.first->second;

        path.Waypoints.reserve(info->Count);

        for (unsigned index = 0; index < info->Count; ++index)
        {
            BestPathWaypoint record;
            record.Marker = info->Entries[index].Text;
            record.ObjectiveState = info->Entries[index].State;
            path.Waypoints.push_back(record);
        }

        path.Title = info->Title;
        path.MissionType = info->MissionType;
        path.Text = info->Description;
    }

    BestPathObjectivesChanged();
}

// Retail: 0x005a5e80
void BestPathSetObjectiveState(ServerMissionObjectiveStateInfo const* info)
{
    std::map<unsigned, BestPath>::iterator const it = g_BestPaths.find(info->MissionID);
    if (it == g_BestPaths.end())
        return;
    // The original does not test the index; here only a record that exists changes.
    if (info->ObjectiveIndex >= it->second.Waypoints.size())
        return;
    it->second.Waypoints.data()[info->ObjectiveIndex].ObjectiveState = info->State;
}
