// The functions of pub::Zone, pub::System and pub::Market, and pub::ReportFreeTerminal.
//
// Retail: Server.dll.

#include "Server/Pub.h"
#include "Common/Geometry.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Constants and variables local to this file.
namespace
{
    constexpr ZoneShape INVALID_ZONE_SHAPE = (ZoneShape)0;

    // Each is reported once.
    std::set<StarSystemID> s_ReportedFullConnectionSystems;

    // The answer to FREE_TERMINAL_REQUEST.
    int s_ReportedFreeTerminal = 0;
} // namespace

int Server_RequestFreeTerminal(WorldObjectID dockTargetID, GameClientID playerID)
{
    s_ReportedFreeTerminal = pub::AI::NO_DOCK_PORT;
    pub::Controller::FreeTerminalRequestMessage msg;
    msg.DockTargetID = dockTargetID;
    msg.PlayerID = playerID;
    SendToAll<Message::FREE_TERMINAL_REQUEST>(msg);
    return s_ReportedFreeTerminal;
}

namespace pub
{

// Retail: 0x06cffd10
SERVER_API int __cdecl ReportFreeTerminal(int terminalIndex)
{
    s_ReportedFreeTerminal = terminalIndex;
    return 0;
}

namespace Zone
{

// Retail: 0x06cfb920
SERVER_API bool __cdecl VerifyID(SpaceZoneID zoneID) // retail: VerifyId
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    return zone != nullptr;
}

// Retail: 0x06cfb940
SERVER_API SpaceZoneID __cdecl GetID(StarSystemID systemID, const char* name) // retail: GetId
{
    Universe::IZone const* zone = Universe::GetZone(name);
    if (zone != nullptr)
    {
        return zone->GetNicknameID();
    }
    return NO_ZONE_ID;
}

// Retail: 0x06cfb970
SERVER_API StarSystemID __cdecl GetSystem(SpaceZoneID zoneID)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        return zone->SystemID;
    }
    return NO_SYSTEM_ID;
}

// The weights belong to the zone.
// Retail: 0x06cfb990
SERVER_API int __cdecl GetPopulation(SpaceZoneID zoneID, const WeightedVector<ReputationGroupID>*& outPopulation)
{

    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outPopulation = &zone->GetPopulationWeights();
        return 0;
    }
    outPopulation = nullptr;
    return PUB_RESULT_NOT_FOUND;
}

// The origin for an unknown zone.
// Retail: 0x06cfb9d0
SERVER_API Vector __cdecl GetPos(SpaceZoneID zoneID)
{
    Vector result = {};
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (!zone) return result;
    result = zone->GetPosition();
    return result;
}

// Retail: 0x06cfba20
SERVER_API int __cdecl GetOrientation(const SpaceZoneID& zoneID, Matrix& outMatrix)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outMatrix = zone->GetOrientation();
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06cfba60
SERVER_API float __cdecl GetRadius(SpaceZoneID zoneID)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
        return zone->GetRadius();
    return 0.0f;
}

// Retail: 0x06cfba80
SERVER_API int __cdecl GetSize(SpaceZoneID zoneID, Vector& outSize)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outSize = zone->GetDimensions();
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// Retail: 0x06cfbad0
SERVER_API int __cdecl GetShape(SpaceZoneID zoneID, ZoneShape& outShape)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outShape = (ZoneShape)zone->GetShapeType();
        return 0;
    }
    outShape = INVALID_ZONE_SHAPE;
    return PUB_RESULT_NOT_FOUND;
}

// 1.0 (outside) for an unknown zone.
// Retail: 0x06cfbb10
SERVER_API float __cdecl ClassifyPoint(SpaceZoneID zoneID, const Vector& point)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        return zone->ClassifyPoint(point);
    }
    return 1.0f;
}

// Retail: 0x06cfbb40
SERVER_API bool __cdecl InZone(SpaceZoneID zoneID, const Vector& point, float margin)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        return zone->InZone(point, margin);
    }
    return false;
}

// Negative inside.
// Retail: 0x06cfbb70
SERVER_API float __cdecl GetDistance(SpaceZoneID zoneID, const Vector& point)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        return zone->GetDistance(point);
    }
    return 0.0f;
}

// Retail: 0x06cfbba0
SERVER_API bool __cdecl Intersect(SpaceZoneID zoneID, const Vector& start, const Vector& end, Vector& hitPoint)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        return zone->Intersect(start, end, hitPoint);
    }
    return false;
}

// Retail: 0x06cfbbe0
SERVER_API int __cdecl GetProperties(SpaceZoneID zoneID, unsigned long& outProps)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outProps = (unsigned long)zone->GetPropertyFlags();
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

// 0 with empty ids and counts for a zone without loot.
// Retail: 0x06cfbc10
SERVER_API int __cdecl GetLootableInfo(SpaceZoneID zoneID, IDString& outAsteroidLoot,
                                        IDString& outDynamicLoot, int& outDifficulty,
                                        int& outCountMin, int& outCountMax)
{
    outAsteroidLoot.Clear();
    outDynamicLoot.Clear();
    outCountMax = 0;
    outCountMin = 0;
    outDifficulty = 0;
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone == nullptr)
        return PUB_RESULT_NOT_FOUND;
    CmnAsteroid::LootableZoneEntry const* const loot = zone->GetLootableInfo();
    if (loot == nullptr)
        return 0;
    outAsteroidLoot = loot->AsteroidLootCommodityID;
    outDynamicLoot = loot->DynamicLootCommodityID;
    outDifficulty = loot->AsteroidLootDifficulty;
    outCountMin = loot->AsteroidLootCountMin;
    outCountMax = loot->AsteroidLootCountMax;
    return 0;
}

// Retail: 0x06cfbca0
SERVER_API int __cdecl GetName(SpaceZoneID zoneID, unsigned int& outNameID)
{
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
    {
        outNameID = (unsigned int)zone->GetIDsName();
        return 0;
    }
    return PUB_RESULT_NOT_FOUND;
}

} // namespace Zone

namespace System
{

// Loads the system without a player. -1 for an unknown system.
// Retail: 0x06cface0
SERVER_API int __cdecl LoadSystem(const StarSystemID& systemID)
{
    CStarSystem* sys = SysDB_LookupSystem(systemID);
    if (!sys)
    {
        return -1;
    }
    sys->AddPlayer(NO_CLIENT_ID);
    return 0;
}

// -3 when the system has no such solar. outID is set only on success.
// Retail: 0x06cfb260
SERVER_API int __cdecl Find(const StarSystemID& systemID, const char* name, WorldObjectID& outID)
{
    if (name == nullptr || name[0] == '\0') return PUB_RESULT_INVALID_ARGUMENT;
    if (!IsSetID(systemID)) return PUB_RESULT_INVALID_ARGUMENT;
    CStarSystem const* sys = SysDB_LookupSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;
    WorldObjectID const key = (WorldObjectID)CreateID(name);
    CSrvGameObject const* solar = sys->FindSolar(&key);
    if (solar == nullptr) return -3;
    outID = solar->GetID();
    return 0;
}

// Retail: 0x06cfb8e0
SERVER_API int __cdecl GetName(StarSystemID systemID, unsigned int& outNameID)
{
    outNameID = 0;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;
    outNameID = sys->StridName;
    return 0;
}

// The combined property flags of the zones at the position.
// Retail: 0x06cfb880
SERVER_API int __cdecl GetNestedProperties(const StarSystemID& systemID, const Vector& position, unsigned long& outProps)
{
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;
    Geometry::Sphere query;
    query.center = position;
    query.radius = 0.0f;
    outProps = sys->GetNestedProperties(&query);
    return 0;
}

// Appends to the enumerator. Connections without space are left out, with one line in the log for
// each system.
// Retail: 0x06cfb170
SERVER_API int __cdecl EnumerateConnections(const StarSystemID& systemID, ConnectionEnumerator& enumerator, ConnectionType connectionType)
{
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;

    int const count = sys->GetConnectionCount();
    for (int index = 0; index < count; ++index)
    {
        Universe::SystemConnection record;
        sys->GetConnection((unsigned int)index, &record);
        if (connectionType == CONN_TYPE_JUMP_GATE)
        {
            if (record.GateType != Universe::SOLAR_GATE_JUMP_GATE) continue;
        }
        else if (connectionType == CONN_TYPE_JUMP_HOLE)
        {
            if (record.GateType != Universe::SOLAR_GATE_JUMP_HOLE) continue;
        }
        else if (connectionType != CONN_TYPE_ALL)
        {
            continue;
        }
        if (enumerator.Count >= ConnectionEnumerator::CAPACITY)
        {
            if (s_ReportedFullConnectionSystems.insert(systemID).second)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: System %s has more than %u jump gates and jump "
                      "holes; the ones past the %uth are left out of its connection list\n",
                      __FILE__, __LINE__, sys->GetNickname(),
                      ConnectionEnumerator::CAPACITY, ConnectionEnumerator::CAPACITY);
            }
            break;
        }
        unsigned int const slot = enumerator.Count;
        enumerator.GotoSystemID[slot] = record.GotoSystemID;
        enumerator.Object[slot] = record.Object;
        enumerator.ObjectID[slot] = record.ObjectID;
        enumerator.Pos[slot] = record.Pos;
        ++enumerator.Count;
    }
    return 0;
}

// Stops when OnObject returns false. The names in the SysObj can lack the terminator.
// Retail: 0x06cfb2e0
SERVER_API int __cdecl EnumerateObjects(const StarSystemID& systemID, CSysObjEnumerator& enumerator)
{
    int result = PUB_RESULT_NOT_FOUND;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return result;

    result = 0;
    int const count = sys->GetObjectCount();
    for (int index = 0; index < count; ++index)
    {
        Universe::SystemObject record;
        record.Nickname.Clear();
        record.Reputation.Clear();
        sys->GetSystemObject((unsigned int)index, &record);

        SysObj object;
        strncpy(object.Nickname, record.Nickname.Data, sizeof(object.Nickname));
        object.Pos = record.Pos;
        object.ArchetypeID = record.ArchetypeID;
        object.IDsName = record.IDsName;
        object.IDsInfo = record.IDsInfo;
        strncpy(object.Reputation, record.Reputation.Data, sizeof(object.Reputation));
        object.DockWith = record.DockWith;
        object.GotoSystemID = record.GotoSystemID;
        object.SystemID = systemID;
        if (!enumerator.OnObject(&object)) break;
    }
    return result;
}

// The reader stands at the section of the zone.
// Retail: 0x06cfad60
SERVER_API int __cdecl EnumerateZones(const StarSystemID& systemID, CZoneEnumerator& enumerator)
{
    int result = PUB_RESULT_NOT_FOUND;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    INIReader reader;
    if (!sys) return result;

    char path[MAX_PATH];
    Universe::GetFilename(path, sys->GetFile());
    if (!reader.Open(path, false)) return result;

    std::list<Universe::SystemZone> const* zones = sys->GetZones();
    std::list<Universe::SystemZone>::const_iterator it = zones->begin();
    std::list<Universe::SystemZone>::const_iterator end = zones->end();
    for (; it != end; ++it)
    {
        reader.SetState(it->ReaderState);
        SpaceZoneID zoneID = it->Zone->GetID();
        enumerator.OnZone(&zoneID, &reader);
    }
    result = 0;
    return result;
}

// See CStarSystem::ScanObjects.
// Retail: 0x06cfad10
SERVER_API int __cdecl ScanObjects(const StarSystemID& systemID, WorldObjectID* const buffer,
                                    unsigned int maxResults, const Vector& position, float radius,
                                    unsigned int typeMask, unsigned int& outCount)
{
    outCount = 0;
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    if (system == nullptr) return PUB_RESULT_NOT_FOUND;
    outCount = system->ScanObjects(buffer, maxResults, &position, radius, typeMask);
    return 0;
}

// The zones that touch the sphere, at most maxZones.
// Retail: 0x06cfb640
SERVER_API int __cdecl InZones(StarSystemID systemID, const Vector& position, float radius,
                                       SpaceZoneID* const outZones, unsigned int maxZones,
                                       unsigned int& outCount)
{
    outCount = 0;
    if (radius < 0.0f) return PUB_RESULT_INVALID_ARGUMENT;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;

    ISpatialPartition* tree = sys->GetZoneTree();
    Geometry::Sphere query;
    query.center = position;
    query.radius = radius;
    SpatialQueryResult hits;
    SpatialFill(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.Count; ++index)
    {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.Items[index]);
        if (SphereCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();
        ++outCount;
    }
    return 0;
}

// The same for a view frustum.
// Retail: 0x06cfb760
SERVER_API int __cdecl InZones(StarSystemID systemID, const Transform& transform,
                                          float angleX, float angleY, float distance,
                                          SpaceZoneID* const outZones, unsigned int maxZones,
                                          unsigned int& outCount)
{
    outCount = 0;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return PUB_RESULT_NOT_FOUND;

    ISpatialPartition* tree = sys->GetZoneTree();
    Geometry::Frustum query;
    query.xform = transform;
    query.angleX = angleX;
    query.angleY = angleY;
    query.distance = distance;
    SpatialQueryResult hits;
    SpatialFillFrustum(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.Count; ++index)
    {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.Items[index]);
        if (FrustumCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();
        ++outCount;
    }
    return 0;
}

} // namespace System

namespace Market
{

// Functions with a base log an unknown base.
// All failures return PUB_RESULT_INVALID_ARGUMENT.

// 0 for a good that the base does not trade.
// Retail: 0x06d185c0
SERVER_API int __cdecl GetMinInventory(UniverseBaseID baseID, TradeGoodID goodID, int& outInv)
{
    if (!IsSetID(baseID) || !IsSetID(goodID))
        return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    std::map<TradeGoodID, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    outInv = (it != base->Market.end()) ? it->second.MinInventory : 0;
    return 0;
}

// The price of the base, or the nominal price when the base does not trade the good. The good
// must exist.
// Retail: 0x06d18610
SERVER_API int __cdecl GetPrice(UniverseBaseID baseID, TradeGoodID goodID, float& outPrice)
{
    if (!IsSetID(baseID) || !IsSetID(goodID))
        return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    std::map<TradeGoodID, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    if (it != base->Market.end())
    {
        outPrice = it->second.Price;
        return 0;
    }
    outPrice = GoodList::FindByID(goodID)->Price;
    return 0;
}

// Retail: 0x06d18660
SERVER_API int __cdecl GetNominalPrice(TradeGoodID goodID, float& outPrice)
{
    if (!IsSetID(goodID)) return PUB_RESULT_INVALID_ARGUMENT;
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return PUB_RESULT_INVALID_ARGUMENT;
    outPrice = good->Price;
    return 0;
}

// Retail: 0x06d18690
SERVER_API int __cdecl GetGoodJumpDist(TradeGoodID goodID, unsigned int& outDist)
{
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return PUB_RESULT_INVALID_ARGUMENT;
    outDist = (unsigned int)good->JumpDist;
    return 0;
}

// A good that the base does not trade is not in demand.
// Retail: 0x06d186c0
SERVER_API int __cdecl IsGoodInDemand(UniverseBaseID baseID, TradeGoodID goodID, bool& outDemand)
{
    outDemand = false;
    if (!IsSetID(baseID) || !IsSetID(goodID))
        return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    std::map<TradeGoodID, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    if (it != base->Market.end())
    {
        outDemand = (it->second.Type == TRANSACTION_BUY_AND_SELL ||
                     it->second.Type == TRANSACTION_DEMAND_ONLY);
    }
    return 0;
}

static bool MarketGoodIsCommodity(MarketGoodInfo const& entry)
{
    CGoodInfo const* info = GoodList::FindByID(entry.GoodID);
    return info != nullptr && info->Category == (unsigned int)GOOD_CATEGORY_COMMODITY;
}

static bool MarketGoodForSale(MarketGoodInfo const& entry)
{
    return MarketGoodIsCommodity(entry) &&
           (entry.Type == TRANSACTION_BUY_AND_SELL || entry.Type == TRANSACTION_SALE_ONLY);
}

static bool MarketGoodInDemand(MarketGoodInfo const& entry)
{
    return MarketGoodIsCommodity(entry) &&
           (entry.Type == TRANSACTION_BUY_AND_SELL || entry.Type == TRANSACTION_DEMAND_ONLY);
}

// Retail: 0x06d18710
SERVER_API int __cdecl GetNumCommoditiesForSale(UniverseBaseID baseID, int* outCount)
{
    *outCount = 0;
    if (!IsSetID(baseID)) return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    int count = 0;
    for (auto const& [goodID, marketGood] : base->Market)
    {
        if (MarketGoodForSale(marketGood))
            count++;
    }
    *outCount = count;
    return 0;
}

// outCount: in the space of outGoods, out the number of ids written.
// Retail: 0x06d18750
SERVER_API int __cdecl GetCommoditiesForSale(UniverseBaseID baseID, TradeGoodID* const outGoods,
                                             int* outCount)
{
    if (!IsSetID(baseID)) return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    int const maxCount = *outCount;
    int count = 0;
    for (auto const& [goodID, marketGood] : base->Market)
    {
        if (!MarketGoodForSale(marketGood))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = marketGood.GoodID;
    }
    *outCount = count;
    return 0;
}

// Retail: 0x06d18790
SERVER_API int __cdecl GetNumCommoditiesInDemand(UniverseBaseID baseID, int* outCount)
{
    *outCount = 0;
    if (!IsSetID(baseID)) return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    int count = 0;
    for (auto const& [goodID, marketGood] : base->Market)
    {
        if (MarketGoodInDemand(marketGood))
            count++;
    }
    *outCount = count;
    return 0;
}

// outCount: in the space of outGoods, out the number of ids written.
// Retail: 0x06d187d0
SERVER_API int __cdecl GetCommoditiesInDemand(UniverseBaseID baseID, TradeGoodID* const outGoods,
                                              int* outCount)
{
    if (!IsSetID(baseID)) return PUB_RESULT_INVALID_ARGUMENT;
    BaseEntry const* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return PUB_RESULT_INVALID_ARGUMENT;
    BaseData const* base = entry->Data;
    int const maxCount = *outCount;
    int count = 0;
    for (auto const& [goodID, marketGood] : base->Market)
    {
        if (!MarketGoodInDemand(marketGood))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = marketGood.GoodID;
    }
    *outCount = count;
    return 0;
}

} // namespace Market

} // namespace pub
