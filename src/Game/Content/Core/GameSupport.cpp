// The GameSupport controller: loads the game tables, keeps the game time and the player states,
// and handles the messages about players, saved games and best paths.
//
// Retail: Content.dll.

#include "ContentInternal.h"
#include "ContentMessageRouter.h"
#include "ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "StaticIDs.h"
#include "DefaultID.h"
#include "Bases/BaseDB.h"
#include "SpaceSupport/DockQueues.h"
#include "GameTables.h"
#include "IDLists.h"
#include "Missions/MissionObject.h"
#include "SpaceSupport/SpacePaths.h"
#include "SpaceSupport/SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemConnections.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"
#include "Server/IServerTypes.h"

#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionOffer.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <list>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    double s_GameSupportElapsed = 0.0;

    // Collects how the player with the reputation PlayerRep feels towards each group.
    struct CGroupFeelingEnumerator : pub::Reputation::CEnumerator
    {
        std::vector<Reputation::Relation> Feelings;
        int PlayerRep = 0;

        bool Execute(unsigned int groupID) override;
    };

    // 0 for a feeling that cannot be read.
    // Retail: 0x06f00000
    bool CGroupFeelingEnumerator::Execute(unsigned int groupID)
    {
        float feeling;
        if (pub::Reputation::GetGroupFeelingsTowards(PlayerRep, groupID, feeling) != 0)
            feeling = 0.0f;

        Reputation::Relation entry;
        entry.GroupID = groupID;
        entry.Feeling = feeling;
        Feelings.push_back(entry);
        return true;
    }

    // The reply to REQUEST_BEST_PATH is a BestPathHeader and Count BestPathPoint
    // (IServerTypes.h). NoPath means that there is no way, for example because of a locked gate.

    struct CGameSupport : IDLL
    {
    private:
        unsigned int m_ControllerID;

    public:
        explicit CGameSupport(unsigned int controllerID);
        ~CGameSupport() override;
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        static void OnPlayerWorthChanged(unsigned int playerID);
        static void OnBaseEnter(pub::Controller::BaseMessage const& baseEnter);
        static void OnBaseExit(pub::Controller::BaseMessage const& baseExit);
        static void OnPlayerSave(pub::Controller::PlayerSaveMessage const& save);
        static void OnPlayerLoad(pub::Controller::PlayerLoadMessage const& load);
        static void OnHeartbeat(float elapsed);
        static void OnLocationEnter(pub::Controller::LocationMessage const& location);
        static void OnLocationExit(pub::Controller::LocationMessage const& location);
        static void OnSpaceExit(pub::Controller::SpaceExitMessage const& spaceExit);
        static void OnObjectDestroyed(ObjectDestroyedMessage const& destroyed);
        static void OnSystemExit(pub::Controller::SystemExitMessage const& systemExit);
        static void OnPlayerStatsRequest(unsigned int playerID);
        static void OnSystemEnter(pub::Controller::SystemEnterMessage const& systemEnter);
        static void OnLoadGame(INIReader* reader);
        static void OnTradelaneEnter(pub::Controller::TradelaneMessage const& lane);
        static void OnTradelaneExit(pub::Controller::TradelaneMessage const& lane);
        static void OnShipLeftSystem(pub::Controller::ShipLeftSystemMessage const& left);
        static void OnPlayerLaunch(unsigned int playerID);
        static void OnBestPathRequest(pub::Controller::BestPathRequestMessage const& request);
    };

    // The start point is left out when it equals the end of the leg before, and when it is the
    // first point of the reply and has no object. last is the end point of the leg before. The
    // function does not limit index; a leg adds at most two points.
    void AppendLegPoints(BestPathPoint* points, int* index, Vector* last, NNPathLeg const* leg,
                         unsigned int systemID)
    {
        if (!(last->x == leg->PointA.x && last->y == leg->PointA.y && last->z == leg->PointA.z))
        {
            BestPathPoint* start = &points[*index];
            start->Position = leg->PointA;
            start->ObjectID = leg->ObjectA;
            if (*index != 0 || leg->ObjectA != 0)
            {
                start->SystemID = systemID;
                ++*index;
            }
        }
        BestPathPoint* end = &points[*index];
        end->Position = leg->PointB;
        end->SystemID = systemID;
        *last = end->Position;
        end->ObjectID = leg->ObjectB;
        ++*index;
    }

    // Fills in the header of the reply and sends it. reply has room for the header and at least
    // count points.
    void SendBestPath(pub::Controller::BestPathRequestMessage const& request,
                      std::vector<unsigned char>* reply, int count, bool noPath)
    {
        BestPathHeader* header = reinterpret_cast<BestPathHeader*>(reply->data());
        header->ClientCookie = request.ClientCookie;
        header->Count = count;
        header->NoPath = noPath;
        pub::Player::ReturnBestPath(request.PlayerID, reply->data(),
                                    count * (int)sizeof(BestPathPoint) +
                                        (int)sizeof(BestPathHeader));
    }

    // Without a system record there is no reply.
    void SendBestPathInSystem(pub::Controller::BestPathRequestMessage const& request)
    {
        CSystemInfo* system = FindSystemInfo(request.FromSystemID);
        if (system == nullptr)
            return;
        system->Load(false);

        std::list<NNPathLeg> legs;
        float const range = 500.0f;
        bool const path =
            BuildBestPathLegs(system, request.FromPosition, request.ToPosition, &legs, range);

        std::vector<unsigned char> reply(
            legs.size() * 2 * sizeof(BestPathPoint) + sizeof(BestPathHeader));
        BestPathPoint* points =
            reinterpret_cast<BestPathPoint*>(reply.data() + sizeof(BestPathHeader));
        int count = 0;
        Vector last = {0.0f, 0.0f, 0.0f};
        for (NNPathLeg const& leg : legs)
            AppendLegPoints(points, &count, &last, &leg, request.FromSystemID);

        SendBestPath(request, &reply, count, !path);
        system->Unload();
    }

    // The limit is tested before each leg, so the last leg can write one point past it.
    int const MAX_ROUTE_POINTS = 99;

    // Appends the points of the way from start to end in one system. False without a way.
    bool AppendSystemPoints(CSystemInfo* system, Vector const& start, Vector const& end,
                            BestPathPoint* points, int* count)
    {
        std::list<NNPathLeg> legs;
        float const range = 1.0f;
        if (!BuildNNPath(system, start, end, &legs, range))
            return false;

        Vector last = {0.0f, 0.0f, 0.0f};
        for (NNPathLeg const& leg : legs)
        {
            if (*count >= MAX_ROUTE_POINTS)
                break;
            AppendLegPoints(points, count, &last, &leg, system->GetSystemID());
        }
        return true;
    }

    // Appends the points of the way through the systems of route, which has at least two. False
    // when a gate on the way is locked, a system has no way from gate to gate or no record.
    bool AppendRoutePoints(pub::Controller::BestPathRequestMessage const& request,
                           std::list<unsigned int> const& route, BestPathPoint* points, int* count)
    {
        std::vector<unsigned int> lockedGates;
        CollectContentGateLocks(request.PlayerID, lockedGates);

        unsigned int currentSystemID = request.FromSystemID;
        unsigned int previousSystemID = currentSystemID;
        std::list<unsigned int>::const_iterator next = std::next(route.begin());
        bool pathFound = true;
        while (*count < MAX_ROUTE_POINTS)
        {
            // The route ends in the target system.
            unsigned int nextSystemID = request.ToSystemID;
            if (next != route.end())
            {
                nextSystemID = *next;
                ++next;
            }

            CSystemInfo* system = FindSystemInfo(currentSystemID);
            if (system == nullptr)
                return false;
            system->Load(false);

            // The way through the system starts at the player or at the jump gate from the
            // previous system.
            Vector start;
            if (currentSystemID == request.FromSystemID)
            {
                start = request.FromPosition;
            }
            else
            {
                unsigned int const entryGateID = GetNextHopConnectionObject(
                    currentSystemID, previousSystemID, CONN_TYPE_JUMP_GATE);
                GetConnectionPosition(currentSystemID, entryGateID, &start);
                if (Contains(lockedGates, entryGateID))
                    pathFound = false;
                if (!pathFound && !lockedGates.empty())
                {
                    system->Unload();
                    return false;
                }
            }

            // It ends at the target or at the jump gate to the next system.
            Vector end;
            unsigned int exitGateID = 0;
            if (currentSystemID == request.ToSystemID)
            {
                end = request.ToPosition;
            }
            else
            {
                exitGateID = GetNextHopConnectionObject(currentSystemID, nextSystemID,
                                                        CONN_TYPE_JUMP_GATE);
                GetConnectionPosition(currentSystemID, exitGateID, &end);
            }

            // The walk goes on after a failure.
            int const firstPoint = *count;
            if (!AppendSystemPoints(system, start, end, points, count))
                pathFound = false;
            // The exit gate belongs to the last point of its system.
            if (*count > firstPoint && currentSystemID != request.ToSystemID)
                points[*count - 1].ObjectID = exitGateID;

            system->Unload();
            if (currentSystemID == nextSystemID)
                break;
            previousSystemID = currentSystemID;
            currentSystemID = nextSystemID;
        }
        return pathFound;
    }

    // Best path between two points.
    void CGameSupport::OnBestPathRequest(pub::Controller::BestPathRequestMessage const& request)
    {
        if (request.FromSystemID == request.ToSystemID)
        {
            SendBestPathInSystem(request);
            return;
        }

        // Room for two points more than the limit.
        std::vector<unsigned char> reply(
            sizeof(BestPathHeader) + (MAX_ROUTE_POINTS + 2) * sizeof(BestPathPoint));
        BestPathPoint* points =
            reinterpret_cast<BestPathPoint*>(reply.data() + sizeof(BestPathHeader));
        std::list<unsigned int> const route =
            GetSystemPath(request.FromSystemID, request.ToSystemID, CONN_TYPE_JUMP_GATE);

        int count = 0;
        bool const pathFound =
            route.size() >= 2 && AppendRoutePoints(request, route, points, &count);
        SendBestPath(request, &reply, pathFound ? count : 0, !pathFound);
    }

    void CGameSupport::OnPlayerLaunch(unsigned int playerID)
    {
        ContentPlayerShipParams params;
        params.ShipID = 0;
        pub::Player::GetShip(playerID, params.ShipID);
        unsigned int shipArch;
        pub::Player::GetShipID(playerID, shipArch);
        params.ShipArchID = shipArch;
        GetShipMissionProperties(shipArch, &params.ClassIDs);

        CContentPlayerState* state = FindContentPlayerState(playerID);
        if (state == nullptr)
            return;

        if (params.ReputationHandle != state)
        {
            if (params.ReputationHandle != nullptr)
                params.ReputationHandle->Release();
            params.ReputationHandle = state;
            if (state != nullptr)
                state->AddRef();
        }
        params.System = state->GetSystemRecord();

        // The class of a fighter or freighter is added when the ship archetype does not name it.
        unsigned int type;
        pub::SpaceObj::GetType(params.ShipID, type);
        unsigned int const* classID = nullptr;
        if ((type & OBJ_FIGHTER) != 0)
            classID = &ID_FIGHTER;
        else if ((type & OBJ_FREIGHTER) != 0)
            classID = &ID_FREIGHTER;
        if (classID != nullptr &&
            std::find(params.ClassIDs.begin(), params.ClassIDs.end(), *classID) == params.ClassIDs.end())
        {
            params.ClassIDs.push_back(*classID);
        }

        state->SetShipObject(new CContentPlayerShip(&params));
    }

    // Retail: 0x06efeb10
    CGameSupport::CGameSupport(unsigned int controllerID)
        : m_ControllerID(controllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, 1.0f);
        new CContentMessageRouter;
        LoadContentGameTables();
    }

    // Retail: 0x06efebb0
    CGameSupport::~CGameSupport()
    {
        UnloadContentGameTables();
        delete g_MessageRouter;
    }

    // Retail: 0x06f002e0
    void CGameSupport::OnPlayerLoad(pub::Controller::PlayerLoadMessage const& load)
    {
        CContentPlayerState* state = ReplaceContentPlayerState(load.PlayerID);
        load.Reader->Reset();
        state->Load(load.Reader);
    }

    // Mission type 7 counts only in the completed missions.
    void CGameSupport::OnPlayerStatsRequest(unsigned int playerID)
    {
        CContentPlayerState* state = FindContentPlayerState(playerID);
        if (state == nullptr)
            return;

        CGroupFeelingEnumerator groups;
        pub::Player::GetRep(playerID, groups.PlayerRep);
        pub::Reputation::EnumerateGroups(groups);
        int groupCount = (int)groups.Feelings.size();

        unsigned int shipTypeCount = state->GetShipTypesKilledCount();
        int groupsOffset =
            (int)(shipTypeCount * sizeof(PlayerStatsShipKills) + sizeof(PlayerStatsHeader));
        int blockSize = groupsOffset + groupCount * (int)sizeof(Reputation::Relation);
        std::vector<unsigned char> data(blockSize);
        PlayerStatsHeader* block = reinterpret_cast<PlayerStatsHeader*>(data.data());
        PlayerStatsShipKills* const shipKills = reinterpret_cast<PlayerStatsShipKills*>(block + 1);

        state->CopyShipTypesKilled(shipKills);
        block->RandomMissionsCompleted = 0;
        block->RandomMissionsAborted = 0;
        block->RandomMissionsFailed = 0;
        block->RandomMissionsCompleted +=
            state->GetRandomMissionsCompleted(RM_MISSION_TYPE_SCRIPTED);
        for (unsigned char index = 0; index < RM_MISSION_TYPE_COUNT; ++index)
        {
            RmMissionType const missionType = (RmMissionType)index;
            block->RandomMissionsCompleted += state->GetRandomMissionsCompleted(missionType);
            block->RandomMissionsAborted += state->GetRandomMissionsAborted(missionType);
            block->RandomMissionsFailed += state->GetRandomMissionsFailed(missionType);
        }
        block->BasesVisited = state->GetBasesVisitedCount();
        block->HolesVisited = state->GetHolesVisitedCount();
        block->SystemsVisited = state->GetSystemsVisitedCount();
        block->TotalCashEarned = (float)state->GetTotalCashEarned();
        block->TotalTimePlayed = (float)state->GetTotalTimePlayed();
        block->ShipKillCount = (int)shipTypeCount;

        if (pub::SinglePlayer())
        {
            pub::Player::GetRank(playerID, block->Rank);
        }
        else
        {
            float rank;
            pub::Reputation::GetRank(groups.PlayerRep, rank);
            block->Rank = (int)rank;
        }

        int cash;
        pub::Player::InspectCash(playerID, cash);
        float assetValue = 0.0f;
        pub::Player::GetAssetValue(playerID, assetValue);
        block->Worth = cash + (int)assetValue;
        pub::Player::GetMoneyNeededToNextRank(playerID, block->MoneyNeededToNextRank);

        block->ReputationCount = groupCount;
        Reputation::Relation* groupOut = reinterpret_cast<Reputation::Relation*>(shipKills + shipTypeCount);
        for (int index = 0; index < groupCount; ++index)
            groupOut[index] = groups.Feelings[index];

        pub::Player::ReturnPlayerStats(playerID, data.data(), blockSize);
    }

    // The ship travels to the last ring of the lane in its direction.
    void CGameSupport::OnTradelaneEnter(pub::Controller::TradelaneMessage const& lane)
    {
        CSystemInfo* system = FindSystemInfo(lane.SystemID);
        if (system == nullptr)
            return;
        CContentShipBase* ship = system->FindShip(lane.ShipID);
        if (ship == nullptr)
            return;
        TradeLane* tradeLane;
        system->FindTradeLaneByRing(lane.EntranceRingID, &tradeLane);
        // The client sends the ring, so it can be one without a lane.
        if (tradeLane == nullptr)
            return;
        std::vector<TradeLaneRing> const& rings = tradeLane->Rings;
        unsigned int entryIndex = 0xffffffff;
        unsigned int targetIndex = 0xffffffff;
        for (unsigned int index = 0; index < rings.size(); ++index)
        {
            unsigned int const ringID = rings[index].ObjectID;
            if (ringID == lane.EntranceRingID)
            {
                entryIndex = index;
                if (targetIndex != 0xffffffff)
                    break;
            }
            else if (ringID == lane.ExitRingID)
            {
                targetIndex = index;
                if (entryIndex != 0xffffffff)
                    break;
            }
        }
        unsigned int shipID = ship->SpaceObjID;
        // entryIndex and targetIndex are 0xffffffff for a ring that was not found.
        if (entryIndex < targetIndex)
        {
            ship->SetTradeLaneRings(lane.EntranceRingID, rings.back().ObjectID);
            int const direction = 1;
            system->AddTradeLaneShip(lane.EntranceRingID, direction, shipID);
        }
        else
        {
            ship->SetTradeLaneRings(lane.EntranceRingID, rings.front().ObjectID);
            int const direction = -1;
            system->AddTradeLaneShip(lane.EntranceRingID, direction, shipID);
        }
    }

    void CGameSupport::OnTradelaneExit(pub::Controller::TradelaneMessage const& lane)
    {
        CSystemInfo* system = FindSystemInfo(lane.SystemID);
        if (system == nullptr)
            return;
        CContentShipBase* ship = system->FindShip(lane.ShipID);
        if (ship == nullptr)
            return;
        unsigned int const noRing = 0;
        ship->SetTradeLaneRings(noRing, noRing);
        system->RemoveTradeLaneShip(lane.ShipID, lane.EntranceRingID);
    }

    void CGameSupport::OnPlayerWorthChanged(unsigned int playerID)
    {
        CContentPlayerState* const state = FindContentPlayerState(playerID);
        if (state != nullptr)
            state->RecalculateRank();
    }

    void CGameSupport::OnBaseEnter(pub::Controller::BaseMessage const& baseEnter)
    {
        CContentPlayerState* const state = FindContentPlayerState(baseEnter.PlayerID);
        if (state != nullptr)
            state->OnBaseChange(baseEnter.BaseID);
        CContentBase* base = FindContentBaseInfo(baseEnter.BaseID);
        if (base != nullptr)
        {
            base->Load(nullptr);
            base->OnPlayerEnter(baseEnter.PlayerID);
        }
    }

    void CGameSupport::OnBaseExit(pub::Controller::BaseMessage const& baseExit)
    {
        CContentBase* base = FindContentBaseInfo(baseExit.BaseID);
        CContentPlayerState* state = FindContentPlayerState(baseExit.PlayerID);
        if (state == nullptr)
            return;
        if (base != nullptr)
            base->OnPlayerExit(baseExit.PlayerID);
        state->OnBaseChange(0);
    }

    void CGameSupport::OnPlayerSave(pub::Controller::PlayerSaveMessage const& save)
    {
        CContentPlayerState* const state = FindContentPlayerState(save.PlayerID);
        if (state != nullptr)
            state->Save(save.File);
    }

    void CGameSupport::OnHeartbeat(float elapsed)
    {
        s_GameSupportElapsed = s_GameSupportElapsed + elapsed;
        UpdateAllContentPlayerTimes(elapsed);
    }

    void CGameSupport::OnLocationEnter(pub::Controller::LocationMessage const& location)
    {
        CContentPlayerState* const state = FindContentPlayerState(location.PlayerID);
        if (state != nullptr)
            state->SetLocation(location.LocationID);
    }

    void CGameSupport::OnLocationExit(pub::Controller::LocationMessage const& location)
    {
        CContentPlayerState* const state = FindContentPlayerState(location.PlayerID);
        if (state != nullptr)
            state->SetLocation(0);
    }

    void CGameSupport::OnSpaceExit(pub::Controller::SpaceExitMessage const& spaceExit)
    {
        CContentPlayerState* const state = FindContentPlayerState(spaceExit.PlayerID);
        if (state != nullptr)
            state->SetShipObject(nullptr);
    }

    void CGameSupport::OnObjectDestroyed(ObjectDestroyedMessage const& destroyed)
    {
        CContentPlayerState* const state = FindContentPlayerStateByShip(destroyed.ObjID);
        if (state != nullptr)
            state->SetShipObject(nullptr);
    }

    void CGameSupport::OnSystemExit(pub::Controller::SystemExitMessage const& systemExit)
    {
        CContentPlayerState* const state = FindContentPlayerState(systemExit.PlayerID);
        if (state != nullptr)
            state->OnSystemChange(0);
    }

    void CGameSupport::OnSystemEnter(pub::Controller::SystemEnterMessage const& systemEnter)
    {
        CContentPlayerState* const state = FindContentPlayerState(systemEnter.PlayerID);
        if (state != nullptr)
            state->OnSystemChange(systemEnter.SystemID);
    }

    // Each step reads its own sections from the start of the file.
    void CGameSupport::OnLoadGame(INIReader* reader)
    {
        LoadDynBaseInfo(reader);
        reader->Reset();
        LoadContentGateLocks(reader);
        reader->Reset();
        LoadDynSysInfo(reader);
        reader->Reset();
        InitSystemPathTables();
    }

    void CGameSupport::OnShipLeftSystem(pub::Controller::ShipLeftSystemMessage const& left)
    {
        CContentPlayerState* const state = FindContentPlayerStateByShip(left.ShipID);
        if (state != nullptr)
            state->GetShipObject()->OnTargetChanged(left.GateID);
    }

    // Messages about a player without a state are ignored.
    // Retail: 0x06efec50
    void CGameSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        switch (messageID)
        {
        case Message::PLAYER_WORTH_CHANGED:
            OnPlayerWorthChanged(*static_cast<unsigned int const*>(parms));
            break;
        case Message::BASE_ENTER:
            OnBaseEnter(*static_cast<pub::Controller::BaseMessage const*>(parms));
            break;
        case Message::BASE_EXIT:
            OnBaseExit(*static_cast<pub::Controller::BaseMessage const*>(parms));
            break;
        case Message::PLAYER_SAVE:
            OnPlayerSave(*static_cast<pub::Controller::PlayerSaveMessage const*>(parms));
            break;
        case Message::PLAYER_LOAD:
            OnPlayerLoad(*static_cast<pub::Controller::PlayerLoadMessage const*>(parms));
            break;
        case Message::HEARTBEAT:
            OnHeartbeat(*static_cast<float const*>(parms));
            break;
        case Message::LOCATION_ENTER:
            OnLocationEnter(*static_cast<pub::Controller::LocationMessage const*>(parms));
            break;
        case Message::LOCATION_EXIT:
            OnLocationExit(*static_cast<pub::Controller::LocationMessage const*>(parms));
            break;
        case Message::SPACE_EXIT:
            OnSpaceExit(*static_cast<pub::Controller::SpaceExitMessage const*>(parms));
            break;
        case Message::OBJECT_DESTROYED:
            OnObjectDestroyed(*static_cast<ObjectDestroyedMessage const*>(parms));
            break;
        case Message::SYSTEM_EXIT:
            OnSystemExit(*static_cast<pub::Controller::SystemExitMessage const*>(parms));
            break;
        case Message::PLAYER_LOGOUT:
            RemoveContentPlayerState(*static_cast<unsigned int const*>(parms));
            break;
        case Message::REQUEST_PLAYER_STATS:
            OnPlayerStatsRequest(*static_cast<unsigned int const*>(parms));
            break;
        case Message::SYSTEM_ENTER:
            OnSystemEnter(*static_cast<pub::Controller::SystemEnterMessage const*>(parms));
            break;
        case Message::LOAD_GAME:
            OnLoadGame(static_cast<INIReader*>(const_cast<void*>(parms)));
            break;
        case Message::SAVE_GAME:
        {
            FILE* file = static_cast<FILE*>(const_cast<void*>(parms));
            SaveContentBases(file);
            SaveContentGateLocks(file);
            break;
        }
        case Message::TRADELANE_ENTER:
            OnTradelaneEnter(*static_cast<pub::Controller::TradelaneMessage const*>(parms));
            break;
        case Message::TRADELANE_EXIT:
            OnTradelaneExit(*static_cast<pub::Controller::TradelaneMessage const*>(parms));
            break;
        case Message::SHIP_LEFT_SYSTEM:
            OnShipLeftSystem(*static_cast<pub::Controller::ShipLeftSystemMessage const*>(parms));
            break;
        case Message::SPACE_ENTER:
            OnPlayerLaunch(static_cast<pub::Controller::SpaceEnterMessage const*>(parms)->PlayerID);
            break;
        case Message::REQUEST_BEST_PATH:
            OnBestPathRequest(*static_cast<pub::Controller::BestPathRequestMessage const*>(parms));
            break;
        default:
            break;
        }
    }
} // namespace

// Variables local to this file.
namespace
{
    // The last one given out.
    unsigned int s_LastFormationID = 0;
} // namespace

// Retail: 0x06efeb00
unsigned int __cdecl AllocateFormationID()
{
    return ++s_LastFormationID;
}

// Retail: 0x06efec10
double __cdecl GetContentGameTime()
{
    return s_GameSupportElapsed;
}

// Retail: 0x06efec20
double __cdecl GetContentTimeDistance(double a, double b)
{
    if (a == -1.0 || b == -1.0)
        return -1.0;
    return std::fabs(a - b);
}

IDLL* CreateGameSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CGameSupport(controllerID);
}
