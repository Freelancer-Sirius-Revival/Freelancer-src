// The dock queues: which ship gets which docking terminal.
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"

#include "DockQueues.h"

#include "Bases/BaseDB.h"
#include "Comms/Gcs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "GateLocks.h"
#include "SpacePaths.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "Missions/MissionObject.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"

#include "X86Math/X86Math.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <list>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Types, variables and helpers local to this file.
namespace
{
    // A ship that waits or docks.
    struct DockQueueEntry
    {
        // Sets Time to the game time.
        DockQueueEntry(StarSystemID systemID, WorldObjectID shipID, WorldObjectID dockTargetID,
                       int dockIndex);

        StarSystemID SystemID;
        WorldObjectID ShipID;
        WorldObjectID DockTargetID;
        int DockIndex;                   // -1 for any terminal
        // The ship is leaving: the entry has no timeout and ends when the ship is off the dock
        // point. In a waiting entry it is false.
        bool FinishOnClear = false;
        double Time;                     // game time
        // From the dock request. Lost while the ship waits.
        bool NoTimeout = false;
    };

    struct DockTerminal
    {
        WorldObjectID DockTargetID;
        int DockIndex;
        bool Occupied;
    };

    // The ships that wait for a terminal.
    std::list<DockQueueEntry> s_DockWaitingShips;
    // The ships that have a terminal and fly to it or leave it.
    std::list<DockQueueEntry> s_DockingShips;
    // The terminal states of the current message.
    std::vector<DockTerminal> s_DockTerminals;
    // The states last sent to the dock targets.
    std::vector<DockTerminal> s_DockTerminalsApplied;

    float s_DockHostileAttitude = -0.6f;
    // Else the ship's reputation counts. Airlocks never ask for it.
    bool s_JumpGatesIgnoreReputation = true;
    bool s_JumpHolesIgnoreReputation = true;

    const DecompExtended::Key DOCKING_KEYS[] = {
        DecompExtended::Float("Docking", "hostile_attitude", &s_DockHostileAttitude, -0.6f,
                            DecompExtended::SIDE_SERVER, "attitude",
                            "Refuse docking when the target's attitude towards the approaching "
                            "ship is at or below this value. Applies to players and NPCs.")
            .Range(-1.0, 1.0),
        DecompExtended::Bool("Docking", "jump_gates_ignore_reputation", &s_JumpGatesIgnoreReputation,
                           true, DecompExtended::SIDE_SERVER,
                           "Jump gates accept every ship. Off, they refuse ships they are "
                           "hostile to, as bases do."),
        DecompExtended::Bool("Docking", "jump_holes_ignore_reputation", &s_JumpHolesIgnoreReputation,
                           true, DecompExtended::SIDE_SERVER,
                           "Jump holes accept every ship. Off, they refuse ships they are "
                           "hostile to, as bases do."),
    };

    DecompExtended::Registration s_DockingKeysRegistration(DOCKING_KEYS);

    bool DoesTerminalFitClasses(TerminalType terminalType, std::vector<unsigned int> const& classIDs)
    {
        switch (terminalType)
        {
        case TERM_BERTH:
        case TERM_PAD:
        case TERM_RING:
            return Contains(classIDs, ID_CAN_USE_BERTHS);
        case TERM_MOOR_SMALL:
            return Contains(classIDs, ID_CAN_USE_SMALL_MOORS);
        case TERM_MOOR_MEDIUM:
            return Contains(classIDs, ID_CAN_USE_MEDIUM_MOORS);
        case TERM_MOOR_LARGE:
            return Contains(classIDs, ID_CAN_USE_LARGE_MOORS);
        case TERM_JUMP:
        case TERM_AIRLOCK:
            return true;
        default:
            return false;
        }
    }

    bool IsDockTerminalInUse(WorldObjectID dockTargetID, int dockIndex)
    {
        for (DockQueueEntry const& entry : s_DockingShips)
        {
            if (entry.DockIndex == dockIndex && entry.DockTargetID == dockTargetID)
                return true;
        }
        return false;
    }

    // A docking ship that has timed out.
    struct DockKick
    {
        CContentShipBase* Ship;      // null when the ship is gone
        WorldObjectID ShipID;
        WorldObjectID DockTargetID;
    };

    double DistanceSquared(Vector const& a, Vector const& b)
    {
        float x = a.x - b.x;
        float y = a.y - b.y;
        float z = a.z - b.z;
        return (double)z * z + (double)y * y + (double)x * x;
    }

    // The radio message of the answer to a dock request.
    void QueueDockAnswer(StarSystemID systemID, WorldObjectID shipID, WorldObjectID dockTargetID,
                         int dockIndex, DockHostResponse response, bool waitedInQueue)
    {
        CGcsDockGrantedEvent event;
        event.System = FindSystemInfo(systemID);
        if (dockIndex != -1)
        {
            pub::SpaceObj::TerminalInfo info;
            pub::SpaceObj::GetTerminalInfo(dockTargetID, dockIndex, info);
            event.DockType = info.Type;
        }
        else
        {
            CContentShipBase const* ship = event.System->FindShip(shipID);
            event.DockType = GetDockTypeForClasses(dockTargetID, ship->GetClassIDs());
        }
        event.Speaker = dockTargetID;
        event.Listener = shipID;
        event.DockIndex = dockIndex;
        event.Response = response;
        event.WaitedInQueue = waitedInQueue;
        g_GcsConversations.QueueConversation(&event);
    }

    // An occupied terminal stays occupied: false changes only a terminal that is not occupied.
    // Retail: 0x06f6e530
    void MarkDockTerminal(WorldObjectID dockTargetID, int dockIndex, bool occupied)
    {
        for (DockTerminal& terminal : s_DockTerminals)
        {
            if (terminal.DockTargetID == dockTargetID && terminal.DockIndex == dockIndex)
            {
                if (!terminal.Occupied)
                    terminal.Occupied = occupied;
                return;
            }
        }
        DockTerminal terminal;
        terminal.DockTargetID = dockTargetID;
        terminal.DockIndex = dockIndex;
        terminal.Occupied = occupied;
        s_DockTerminals.push_back(terminal);
    }

    // Retail: 0x06f6bbf0
    DockQueueEntry::DockQueueEntry(StarSystemID systemID, WorldObjectID shipID,
                                   WorldObjectID dockTargetID, int dockIndex)
        : SystemID(systemID)
        , ShipID(shipID)
        , DockTargetID(dockTargetID)
        , DockIndex(dockIndex)
        , Time(GetContentGameTime())
    {
    }

    // The first entry of the ship, or end().
    // Retail: 0x06f601f0
    std::list<DockQueueEntry>::iterator FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                           WorldObjectID shipID)
    {
        for (std::list<DockQueueEntry>::iterator it = list->begin(); it != list->end(); ++it)
        {
            if (it->ShipID == shipID)
                return it;
        }
        return list->end();
    }

    void EraseFirstTerminalOf(std::vector<DockTerminal>* terminals, WorldObjectID dockTargetID)
    {
        for (std::vector<DockTerminal>::iterator it = terminals->begin(); it != terminals->end();
             ++it)
        {
            if (it->DockTargetID == dockTargetID)
            {
                terminals->erase(it);
                return;
            }
        }
    }

    void FinishDocking(std::list<DockQueueEntry>::iterator* it);
} // namespace

TerminalType GetDockTerminalType(WorldObjectID dockTargetID, int dockIndex)
{
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(dockTargetID, dockIndex, info);
    return info.Type;
}

// Retail: 0x06f6ee40
void __cdecl CancelDockingBehindLeader(CContentShipBase const* ship, ShipFormationID formationID)
{
    CContentShipBase const* leader = FindFormationLeader(formationID);
    if (leader == nullptr)
        return;

    std::list<DockQueueEntry>::iterator const it =
        FindDockQueueEntry(&s_DockingShips, leader->SpaceObjID);
    if (it == s_DockingShips.end())
        return;

    TerminalType const type = GetDockTerminalType(it->DockTargetID, it->DockIndex);
    if (type == TERM_JUMP || type == TERM_AIRLOCK)
        CancelShipDocking(ship->SpaceObjID, false);
}

// Retail: 0x06f6eca0
bool __cdecl GetShipDockingTarget(WorldObjectID shipID, WorldObjectID* dockTargetID,
                                  int* dockIndex, TerminalType* outTerminalType)
{
    std::list<DockQueueEntry>::iterator const entry = FindDockQueueEntry(&s_DockingShips, shipID);
    if (entry == s_DockingShips.end())
        return false;
    *dockIndex = entry->DockIndex;
    *dockTargetID = entry->DockTargetID;
    if (outTerminalType != nullptr)
        *outTerminalType = GetDockTerminalType(entry->DockTargetID, entry->DockIndex);
    return true;
}

// Retail: 0x06f6dff0
void __cdecl SetDockEquipment(WorldObjectID shipID, bool on, bool formation, CSystemInfo* system)
{
    pub::SpaceObj::EQInfo info;
    info.Type = pub::SpaceObj::EQINFO_TYPE_DOCKING_LIGHTS;
    info.On = on;

    if (!formation)
    {
        pub::SpaceObj::ActivateEquipment(shipID, &info);
        return;
    }

    CContentShipBase* ship = system->FindShip(shipID);
    if (ship == nullptr)
        return;

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    if (members.empty())
        members.push_back(ship);
    for (CContentShipBase const* member : members)
        pub::SpaceObj::ActivateEquipment(member->SpaceObjID, &info);
}

// With formation the docking of the whole formation is cancelled.
// Retail: 0x06f6e810
void __cdecl CancelShipDocking(WorldObjectID shipID, bool formation)
{
    CSystemInfo* system = nullptr;

    std::list<DockQueueEntry>::iterator it = FindDockQueueEntry(&s_DockWaitingShips, shipID);
    while (it != s_DockWaitingShips.end())
    {
        if (it->ShipID != shipID)
        {
            ++it;
            continue;
        }
        if (system == nullptr)
            system = FindSystemInfo(it->SystemID);
        SetDockEquipment(it->ShipID, false, true, system);
        it = s_DockWaitingShips.erase(it);
    }

    it = FindDockQueueEntry(&s_DockingShips, shipID);
    if (it != s_DockingShips.end())
    {
        pub::SpaceObj::Dock(shipID, it->DockTargetID, -1, DOCK_HOST_RESPONSE_NO_TERMINAL);
        while (it != s_DockingShips.end())
        {
            if (it->ShipID != shipID)
            {
                ++it;
                continue;
            }
            if (system == nullptr)
                system = FindSystemInfo(it->SystemID);
            FinishDocking(&it);
        }
    }

    if (system == nullptr || !formation)
        return;

    // The system is that of the docking entry, which the ship may have left.
    CContentShipBase const* ship = system->FindShip(shipID);
    if (ship == nullptr)
        return;
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (CContentShipBase const* member : members)
    {
        if (member->SpaceObjID != shipID)
            CancelShipDocking(member->SpaceObjID, false);
    }
}

// A docking entry times out after 90 s. The docking of a ship that is gone is cancelled; a
// leader or a single ship cancels its directive and docks again; a wingman does nothing.
// Retail: 0x06f6c250
void __cdecl UpdateDockQueues()
{
    constexpr double DOCKING_TIMEOUT_SECONDS = 90.0;
    std::vector<DockKick> kicks;

    std::list<DockQueueEntry>::iterator it = s_DockingShips.begin();
    while (it != s_DockingShips.end())
    {
        DockQueueEntry const& entry = *it;
        if (!entry.NoTimeout && !entry.FinishOnClear)
        {
            double now = GetContentGameTime();
            if (GetContentTimeDistance(now, entry.Time) > DOCKING_TIMEOUT_SECONDS)
            {
                CSystemInfo* system = FindSystemInfo(entry.SystemID);
                CContentShipBase* ship = system->FindShip(entry.ShipID);
                if (ship == nullptr || !ship->IsFormationWingman())
                    kicks.push_back({ship, entry.ShipID, entry.DockTargetID});

                ++it;
                continue;
            }
        }

        if (IsShipAtDockPoint(entry.SystemID, entry.ShipID, entry.DockTargetID, entry.DockIndex))
        {
            MarkDockTerminal(entry.DockTargetID, entry.DockIndex, true);
            ++it;
            continue;
        }
        if (entry.FinishOnClear)
        {
            FinishDocking(&it);
            continue;
        }
        MarkDockTerminal(entry.DockTargetID, entry.DockIndex, false);
        ++it;
    }

    for (DockKick const& kick : kicks)
    {
        if (kick.Ship == nullptr)
        {
            CancelShipDocking(kick.ShipID, false);
            continue;
        }
        pub::AI::CDirectiveCancelOp cancel;
        pub::AI::SubmitDirective(kick.Ship->SpaceObjID, &cancel);
        pub::AI::CDirectiveDockOp dock;
        dock.DockObjectID = kick.DockTargetID;
        pub::AI::SubmitDirective(kick.Ship->SpaceObjID, &dock);
    }
}

namespace
{
    // Removes *it, which gets the next entry, and gives waiting ships their terminals. The
    // terminal becomes free only when no ship waits to launch from the target. At a jump object
    // the followers dock with their leader; at any other target the formation breaks up. A ship
    // whose terminal is busy keeps waiting.
    // Retail: 0x06f6e9d0
    void FinishDocking(std::list<DockQueueEntry>::iterator* it)
    {
        DockQueueEntry const& finished = **it;
        if (!HasQueuedLaunch(finished.DockTargetID))
            MarkDockTerminal(finished.DockTargetID, finished.DockIndex, false);
        *it = s_DockingShips.erase(*it);

        std::list<DockQueueEntry>::iterator wait = s_DockWaitingShips.begin();
        while (wait != s_DockWaitingShips.end())
        {
            int dockIndex = -1;
            DockHostResponse response = DOCK_HOST_RESPONSE_NO_TERMINAL;
            unsigned int targetType = 0;
            if (pub::SpaceObj::GetType(wait->DockTargetID, targetType) == 0)
            {
                if ((targetType & OBJ_DOCKING_RING) != 0)
                    dockIndex = wait->FinishOnClear ? RING_LAUNCH_TERMINAL : RING_DOCK_TERMINAL;
                response = TryStartDocking(wait->SystemID, wait->ShipID, wait->DockTargetID,
                                           &dockIndex, wait->NoTimeout);
                if (response == DOCK_HOST_RESPONSE_PROCEED)
                {
                    QueueDockAnswer(wait->SystemID, wait->ShipID, wait->DockTargetID, dockIndex,
                                    DOCK_HOST_RESPONSE_PROCEED, true);

                    unsigned int dockTargetType = 0;
                    pub::SpaceObj::GetType(wait->DockTargetID, dockTargetType);
                    pub::SpaceObj::Dock(wait->ShipID, wait->DockTargetID, dockIndex,
                                        DOCK_HOST_RESPONSE_PROCEED);
                    if ((dockTargetType & OBJ_JUMP_MASK) == 0)
                        BreakFormationAtDock(wait->SystemID, wait->ShipID, false, true);
                    else
                    {
                        DockFormationFollowers(wait->SystemID, wait->ShipID, wait->DockTargetID,
                                               dockIndex);
                    }
                    wait = s_DockWaitingShips.erase(wait);
                    continue;
                }
            }

            switch (response)
            {
            case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
            case DOCK_HOST_RESPONSE_ACCESS_DENIED:
            case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
            case DOCK_HOST_RESPONSE_NO_TERMINAL:
                pub::SpaceObj::Dock(wait->ShipID, wait->DockTargetID, -1, response);
                wait = s_DockWaitingShips.erase(wait);
                break;
            case DOCK_HOST_RESPONSE_BUSY:
                ++wait;
                break;
            default:
                break;
            }
        }
    }
} // namespace

bool FinishShipDocking(WorldObjectID shipID)
{
    std::list<DockQueueEntry>::iterator it = FindDockQueueEntry(&s_DockingShips, shipID);
    if (it == s_DockingShips.end())
        return false;
    FinishDocking(&it);
    return true;
}

void FinishShipDockingOutside(WorldObjectID shipID, StarSystemID systemID)
{
    std::list<DockQueueEntry>::iterator it = FindDockQueueEntry(&s_DockingShips, shipID);
    if (it != s_DockingShips.end() && it->SystemID != systemID)
        FinishDocking(&it);
}

void AddLeavingShip(StarSystemID systemID, WorldObjectID shipID, WorldObjectID dockTargetID,
                    int dockIndex)
{
    DockQueueEntry entry(systemID, shipID, dockTargetID, dockIndex);
    entry.FinishOnClear = true;
    s_DockingShips.push_back(entry);
}

void AnnounceLaunch(CSystemInfo* system, WorldObjectID shipID, WorldObjectID dockTargetID,
                    unsigned int targetType, int dockIndex, TerminalType terminalType)
{
    if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
    {
        // For all dock targets.
        static_cast<CGcsDockHailHandler*>(GetGcsHandler(GCS_HANDLER_DOCK_HAIL))
            ->SuppressHail(shipID, nullptr, CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
    }

    CGcsLaunchEvent event;
    event.System = system;
    event.DockType = terminalType;
    event.Speaker = dockTargetID;
    event.DockIndex = dockIndex;
    event.Listener = shipID;
    g_GcsConversations.QueueConversation(&event);
}

bool SetDockingShipLeaving(WorldObjectID shipID)
{
    std::list<DockQueueEntry>::iterator const it = FindDockQueueEntry(&s_DockingShips, shipID);
    if (it == s_DockingShips.end())
        return false;
    it->FinishOnClear = true;
    MarkDockTerminal(it->DockTargetID, it->DockIndex, false);
    return true;
}

void ForgetSentDockTerminalStates()
{
    s_DockTerminalsApplied.clear();
}

void ForgetDockTarget(WorldObjectID dockTargetID)
{
    EraseFirstTerminalOf(&s_DockTerminals, dockTargetID);
    EraseFirstTerminalOf(&s_DockTerminalsApplied, dockTargetID);
}

// Retail: 0x06f6d820
DockHostResponse __cdecl TryStartDocking(StarSystemID systemID, WorldObjectID shipID,
                            WorldObjectID dockTargetID, int* dockIndex, bool noTimeout)
{
    CSystemInfo* system = FindSystemInfo(systemID);
    CContentShipBase const* ship = system->FindShip(shipID);
    if (ship == nullptr)
        return DOCK_HOST_RESPONSE_NO_TERMINAL;

    Vector position;
    ship->GetPosition(&position);
    int shipRep = ship->ReputationHandle->GetReputation();
    DockHostResponse response = CheckDockPermission(ship->GetClassIDs(), shipRep, shipID, &position,
                                       dockTargetID, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    DockQueueEntry entry(systemID, shipID, dockTargetID, *dockIndex);
    entry.NoTimeout = noTimeout;
    s_DockingShips.push_back(entry);
    return response;
}

// Before it chooses a terminal, it takes the players for whom the gate is locked out of the
// formation. *dockIndex gets the chosen terminal, or -1 after a refusal.
// Retail: 0x06f6c920
DockHostResponse __cdecl CheckDockPermission(std::vector<unsigned int> const& classIDs, int shipRep,
                                WorldObjectID shipID, Vector const* position,
                                WorldObjectID dockTargetID, int* dockIndex)
{
    CContentPlayerState const* player = FindContentPlayerStateByShip(shipID);
    bool playerMayDock = true;
    if (player != nullptr)
        playerMayDock = player->CanDockAt(dockTargetID);

    if (IsGateLockedForShip(shipID, dockTargetID) || (player != nullptr && !playerMayDock))
    {
        if (player != nullptr)
        {
            VoiceLineID messageID;
            if (player->GetLiveMission() != NO_CONTROLLER_ID && !playerMayDock)
                messageID = (VoiceLineID)pub::GetNicknameID("dock_disallowed");
            else
                messageID = (VoiceLineID)pub::GetNicknameID("info_access_denied");
            pub::Player::SendNNMessage(player->GetPlayerID(), messageID);
        }
        *dockIndex = -1;
        return DOCK_HOST_RESPONSE_ACCESS_DENIED;
    }

    unsigned int anyAttitudeTypes = OBJ_AIRLOCK_GATE;
    if (s_JumpGatesIgnoreReputation)
        anyAttitudeTypes |= OBJ_JUMP_GATE;
    if (s_JumpHolesIgnoreReputation)
        anyAttitudeTypes |= OBJ_JUMP_HOLE;
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(dockTargetID, targetType);
    if ((targetType & anyAttitudeTypes) == 0)
    {
        float attitude = 1.0f;
        if (shipRep != -1)
        {
            int targetRep = 0;
            pub::SpaceObj::GetRep(dockTargetID, targetRep);
            pub::Reputation::GetAttitude(targetRep, shipRep, attitude);
        }
        if (attitude <= s_DockHostileAttitude)
        {
            *dockIndex = -1;
            if (player != nullptr)
                pub::Player::SendNNMessage(
                    player->GetPlayerID(),
                    (VoiceLineID)pub::GetNicknameID("nnv_dock_denied_destination_hostile"));
            return DOCK_HOST_RESPONSE_DENIED_HOSTILE;
        }
    }

    DropPlayersLockedOutOfGate(shipID, dockTargetID);
    DockHostResponse response = ChooseDockTerminal(classIDs, dockTargetID, position, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(dockTargetID, *dockIndex, info);
    constexpr double MOVING_TARGET_SPEED = 0.01;
    Vector linear;
    Vector angular;
    if (pub::SpaceObj::GetMotion(dockTargetID, linear, angular) != 0)
        return DOCK_HOST_RESPONSE_PROCEED;
    double linearSpeed = std::sqrt((double)linear.y * linear.y +
                                   (double)linear.z * linear.z +
                                   (double)linear.x * linear.x);
    if (linearSpeed > MOVING_TARGET_SPEED)
        return DOCK_HOST_RESPONSE_BUSY;
    double angularSpeed = std::sqrt((double)angular.y * angular.y +
                                    (double)angular.z * angular.z +
                                    (double)angular.x * angular.x);
    if (angularSpeed > MOVING_TARGET_SPEED)
        return DOCK_HOST_RESPONSE_BUSY;
    return DOCK_HOST_RESPONSE_PROCEED;
}

// An index of -1 stands for any terminal: the nearest free one, or a random one without a
// position. *dockIndex is -1 after a refusal. Does not call rand for a single candidate.
// Retail: 0x06f6c580
DockHostResponse __cdecl ChooseDockTerminal(std::vector<unsigned int> const& classIDs,
                               WorldObjectID dockTargetID, Vector const* position,
                               int* dockIndex)
{
    std::list<int> candidates;
    pub::SpaceObj::TerminalInfo info;

    if (*dockIndex == -1)
    {
        int index = 0;
        if (pub::SpaceObj::GetTerminalInfo(dockTargetID, 0, info) != 0)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_TERMINAL;
        }
        bool anyFits = false;
        do
        {
            if (DoesTerminalFitClasses(info.Type, classIDs))
            {
                anyFits = true;
                if (!IsDockTerminalInUse(dockTargetID, index))
                    candidates.push_back(index);
            }
            ++index;
        } while (pub::SpaceObj::GetTerminalInfo(dockTargetID, index, info) == 0);
        if (!anyFits)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL;
        }
    }
    else
    {
        if (pub::SpaceObj::GetTerminalInfo(dockTargetID, *dockIndex, info) != 0)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_TERMINAL;
        }
        if (!DoesTerminalFitClasses(info.Type, classIDs))
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL;
        }
        if (!IsDockTerminalInUse(dockTargetID, *dockIndex))
            candidates.push_back(*dockIndex);
    }

    if (candidates.empty())
    {
        *dockIndex = -1;
        return DOCK_HOST_RESPONSE_BUSY;
    }

    if (*dockIndex == -1 && position != nullptr)
    {
        int bestIndex = -1;
        float bestDistanceSquared = FLT_MAX;
        // Zero for a terminal without a hardpoint; after the first one, the offset of the
        // terminal before it.
        Vector work = {0.0f, 0.0f, 0.0f};
        for (int candidate : candidates)
        {
            pub::SpaceObj::GetTerminalInfo(dockTargetID, candidate, info);
            pub::SpaceObj::GetHardpoint(dockTargetID, info.Name, &work, nullptr);
            work = work - *position;
            double distanceSquared = (double)work.x * work.x +
                                     (double)work.z * work.z +
                                     (double)work.y * work.y;
            if (distanceSquared < bestDistanceSquared)
            {
                bestIndex = candidate;
                bestDistanceSquared = (float)distanceSquared;
            }
        }
        *dockIndex = bestIndex;
        return DOCK_HOST_RESPONSE_PROCEED;
    }

    *dockIndex = *std::next(candidates.begin(), PickIndex((int)candidates.size()));
    return DOCK_HOST_RESPONSE_PROCEED;
}

// At a TERM_RING terminal the ship can also be on the segment from the hardpoint to 5000 m
// behind it.
// Retail: 0x06f6bdd0
bool __cdecl IsShipAtDockPoint(StarSystemID systemID, WorldObjectID shipID,
                               WorldObjectID dockTargetID, int dockIndex)
{
    // Squared metres: 200 m, 2500 m, 500 m.
    constexpr float BERTH_DOCK_DISTANCE_SQUARED = 40000.0f;
    constexpr float JUMP_DOCK_DISTANCE_SQUARED = 6250000.0f;
    constexpr float AIRLOCK_DOCK_DISTANCE_SQUARED = 250000.0f;
    // The tolerance is for the sum of the distances to the ends of the segment. The factor is
    // for the radius of the target.
    constexpr float RING_SEGMENT_LENGTH = 5000.0f;
    constexpr double RING_SEGMENT_TOLERANCE = 25.0;
    constexpr double RING_HORIZONTAL_TOLERANCE = 10.0;
    constexpr float RING_RADIUS_FACTOR = 1.85f;

    pub::SpaceObj::TerminalInfo info;
    if (pub::SpaceObj::GetTerminalInfo(dockTargetID, dockIndex, info) != 0)
        return false;
    Vector hardpoint;
    Matrix hardpointOrientation;
    if (pub::SpaceObj::GetHardpoint(dockTargetID, info.Name, &hardpoint, &hardpointOrientation) != 0)
        return false;
    CSystemInfo* system = FindSystemInfo(systemID);
    if (system->FindShip(shipID) == nullptr)
        return false;
    Vector shipPosition;
    Matrix shipOrientation;
    if (pub::SpaceObj::GetLocation(shipID, shipPosition, shipOrientation) != 0)
        return false;

    switch (info.Type)
    {
    case TERM_BERTH:
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
    {
        Vector const delta = shipPosition - hardpoint;
        return ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                   (double)delta.x * delta.x < BERTH_DOCK_DISTANCE_SQUARED;
    }
    case TERM_JUMP:
        return DistanceSquared(shipPosition, hardpoint) < JUMP_DOCK_DISTANCE_SQUARED;
    case TERM_AIRLOCK:
        return DistanceSquared(shipPosition, hardpoint) < AIRLOCK_DOCK_DISTANCE_SQUARED;
    case TERM_RING:
        break;
    default:
        return false;
    }

    if (std::fabs((double)hardpoint.x - shipPosition.x) < RING_HORIZONTAL_TOLERANCE &&
        std::fabs((double)hardpoint.z - shipPosition.z) < RING_HORIZONTAL_TOLERANCE)
        return true;

    Transform hardpointXform;
    hardpointXform.rotation = hardpointOrientation;
    hardpointXform.translation = hardpoint;
    Vector back = {0.0f, 0.0f, -RING_SEGMENT_LENGTH};
    Vector farObject = TransformPoint(hardpointXform, back);

    double toFarSquare = DistanceSquared(shipPosition, farObject);
    float toFarStored = (float)toFarSquare;
    double toHardpointSquare = DistanceSquared(shipPosition, hardpoint);
    double toHardpoint = FastLength(toHardpointSquare);
    double toFar = FastLength(toFarStored);
    if (std::fabs(RING_SEGMENT_LENGTH - (toFar + toHardpoint)) < RING_SEGMENT_TOLERANCE)
        return true;

    float radius = 0.0f;
    Vector center;
    pub::SpaceObj::GetRadius(dockTargetID, radius, center);
    double const deltaX = (double)shipPosition.x - hardpoint.x;
    double const deltaY = (double)shipPosition.y - hardpoint.y;
    double const deltaZ = (double)shipPosition.z - hardpoint.z;
    double distanceSquare = deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX;
    double distance = FastLength(distanceSquare);
    return (double)radius * RING_RADIUS_FACTOR > distance;
}

// Retail: 0x06f6e420
TerminalType __cdecl GetDockTypeForClasses(WorldObjectID dockTargetID,
                                  std::vector<unsigned int> const& classIDs)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(dockTargetID, targetType);
    if ((targetType & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
        return TERM_JUMP;
    if ((targetType & OBJ_AIRLOCK_GATE) != 0)
        return TERM_AIRLOCK;
    if ((targetType & OBJ_DOCKING_RING) != 0)
        return Contains(classIDs, ID_CAN_USE_BERTHS) ? TERM_RING : TERM_NONE;
    if (Contains(classIDs, ID_CAN_USE_BERTHS))
        return TERM_BERTH;
    if (Contains(classIDs, ID_CAN_USE_SMALL_MOORS))
        return TERM_MOOR_SMALL;
    if (Contains(classIDs, ID_CAN_USE_MEDIUM_MOORS))
        return TERM_MOOR_MEDIUM;
    return Contains(classIDs, ID_CAN_USE_LARGE_MOORS) ? TERM_MOOR_LARGE : TERM_NONE;
}

// The first member is the leader.
// Retail: 0x06f6dd80
void __cdecl DockFormationFollowers(StarSystemID systemID, WorldObjectID shipID,
                                    WorldObjectID dockTargetID, int dockIndex)
{
    CSystemInfo* system = FindSystemInfo(systemID);
    CContentShipBase const* ship = system->FindShip(shipID);
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 1; index < (int)members.size(); ++index)
    {
        WorldObjectID memberID = members[index]->SpaceObjID;
        s_DockingShips.push_back(DockQueueEntry(systemID, memberID, dockTargetID, dockIndex));
        pub::SpaceObj::Dock(memberID, dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
    }
}

// The ship must be in the system.
// Retail: 0x06f6df00
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, WorldObjectID shipID)
{
    if (FindContentPlayerStateByShip(shipID) != nullptr)
        return true;
    std::vector<CContentShipBase*> members;
    CContentShipBase const* ship = system->FindShip(shipID);
    CollectFormationMembers(&members, ship->GetFormationID());
    for (CContentShipBase const* member : members)
    {
        if (FindContentPlayerStateByShip(member->SpaceObjID) != nullptr)
            return true;
    }
    return false;
}

// The leader must exist.
// Retail: 0x06f6ed10
void __cdecl FollowLeaderIntoDock(CContentShipBase const* ship)
{
    if (!ship->IsFormationWingman())
        return;
    CContentShipBase const* leader = FindFormationLeader(ship->GetFormationID());
    std::list<DockQueueEntry>::iterator const it =
        FindDockQueueEntry(&s_DockingShips, leader->SpaceObjID);
    if (it == s_DockingShips.end())
        return;

    WorldObjectID dockTargetID = it->DockTargetID;
    int const dockIndex = it->DockIndex;
    TerminalType const type = GetDockTerminalType(it->DockTargetID, dockIndex);
    if (type != TERM_JUMP && type != TERM_AIRLOCK)
        return;

    WorldObjectID shipID = ship->SpaceObjID;
    s_DockingShips.push_back(
        DockQueueEntry(ship->GetSystem()->GetSystemID(), shipID, dockTargetID, dockIndex));
    pub::SpaceObj::Dock(shipID, dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
}

// At a busy terminal, players, ships with a player in their formation and mission ships wait
// behind the players who are already waiting. Other ships go to the end.
// Retail: 0x06f6e110
DockHostResponse HandleDockRequest(pub::Controller::DockRequestMessage const* request)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(request->DockTargetID, targetType);
    int dockIndex = (targetType & OBJ_DOCKING_RING) != 0 ? RING_DOCK_TERMINAL : -1;
    DockHostResponse const response = TryStartDocking(request->SystemID, request->ShipID,
                                         request->DockTargetID, &dockIndex,
                                         request->NoTimeout);
    CSystemInfo* system = FindSystemInfo(request->SystemID);

    if (response != DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        QueueDockAnswer(request->SystemID, request->ShipID, request->DockTargetID, dockIndex,
                        response, false);
    }

    if (response == DOCK_HOST_RESPONSE_PROCEED)
    {
        unsigned int dockTargetType = 0;
        pub::SpaceObj::GetType(request->DockTargetID, dockTargetType);
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, dockIndex,
                            DOCK_HOST_RESPONSE_PROCEED);
        if ((dockTargetType & OBJ_JUMP_MASK) != 0)
        {
            DockFormationFollowers(request->SystemID, request->ShipID, request->DockTargetID,
                                   dockIndex);
        }
        else
        {
            bool const releasePlayers = (dockTargetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0;
            BreakFormationAtDock(request->SystemID, request->ShipID, false, releasePlayers);
        }
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_BUSY)
    {
        DockQueueEntry const entry(request->SystemID, request->ShipID, request->DockTargetID,
                                   dockIndex);

        bool behindPlayers = FindContentPlayerStateByShip(entry.ShipID) != nullptr ||
                              IsPlayerInShipFormation(system, entry.ShipID);
        if (!behindPlayers)
        {
            CContentNpcShip const* npc = system->FindSpaceObj(entry.ShipID);
            behindPlayers = npc != nullptr &&
                             (npc->GetCreationKind() == NPC_CREATION_MISSION ||
                              npc->GetCreationKind() == NPC_CREATION_RANDOM_MISSION);
        }
        std::list<DockQueueEntry>::iterator position = s_DockWaitingShips.end();
        if (behindPlayers)
        {
            position = s_DockWaitingShips.begin();
            while (position != s_DockWaitingShips.end() &&
                   FindContentPlayerStateByShip(position->ShipID) != nullptr)
                ++position;
        }
        s_DockWaitingShips.insert(position, entry);
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, -1, DOCK_HOST_RESPONSE_BUSY);
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL || response == DOCK_HOST_RESPONSE_ACCESS_DENIED ||
        response == DOCK_HOST_RESPONSE_DENIED_HOSTILE || response == DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, dockIndex,
                            response);
    }
    return response;
}

// Only an NPC leader has a guide to copy.
// Retail: 0x06f6d920
void __cdecl BreakFormationAtDock(StarSystemID systemID, WorldObjectID shipID,
                                  bool redirectPlayers, bool releasePlayers)
{
    std::vector<CContentShipBase*> members;
    CSystemInfo* system = FindSystemInfo(systemID);
    if (system == nullptr)
        return;
    CContentShipBase* leader = system->FindShip(shipID);
    if (leader == nullptr)
        return;
    if (leader->IsFormationWingman())
        return;
    CollectFormationMembers(&members, leader->GetFormationID());
    if (members.size() <= 1)
        return;

    std::vector<CContentNpcShip*> npcMembers;
    std::vector<CContentShipBase*> playerMembers;
    for (int index = 1; index < (int)members.size(); ++index)
    {
        CContentNpcShip* npc = system->FindSpaceObj(members[index]->SpaceObjID);
        if (npc != nullptr)
        {
            npcMembers.push_back(npc);
            continue;
        }
        WorldObjectID memberID = members[index]->SpaceObjID;
        CContentPlayerState const* const playerState = FindContentPlayerStateByShip(memberID);
        if (playerState == nullptr)
        {
            g_Fdump(FDUMP_WARNING,
                    "%s(%d) : *** WARNING: formation member %u at dock is neither in this system "
                    "nor a player's ship; it stays in the formation\n",
                    __FILE__, __LINE__, (unsigned int)memberID);
            continue;
        }
        playerMembers.push_back(playerState->GetShipObject());
    }

    for (CContentNpcShip* member : npcMembers)
    {
        RemoveFromFormation(member);
        member->FollowDirectivesOf(leader);
        CContentGuide* leaderGuide =
            leader->IsNpcShip() ? static_cast<CContentNpcShip*>(leader)->GetGuide() : nullptr;
        if (leaderGuide == nullptr)
            continue;
        ContentGuideHandle guide;
        guide.Adopt(leaderGuide->Clone());
        member->SetGuide(guide, true, false);
    }

    if (!releasePlayers && !redirectPlayers)
        return;
    for (CContentShipBase* player : playerMembers)
        RemoveFromFormation(player);
    if (!redirectPlayers || playerMembers.empty())
        return;

    for (CContentShipBase* player : playerMembers)
    {
        MissionDirectiveList const directives = leader->GetDirectives();
        std::list<DockQueueEntry>::iterator entry =
            FindDockQueueEntry(&s_DockingShips, player->SpaceObjID);
        if (!directives.empty())
        {
            CObjListDock const* dock = directives.front()->GetType() == OBJLIST_DOCK
                                     ? dynamic_cast<CObjListDock*>(directives.front().Get())
                                     : nullptr;
            if (dock != nullptr)
            {
                pub::AI::CDirectiveDockOp op(dock->Op);
                if (entry != s_DockingShips.end())
                {
                    op.DockObjectID = entry->DockTargetID;
                    op.DockPortSet = 1;
                    op.DockPortIndex = entry->DockIndex;
                }
                pub::AI::SubmitDirective(player->SpaceObjID, &op);
            }
        }
        else if (entry != s_DockingShips.end())
        {
            pub::AI::CDirectiveDockOp op;
            op.Priority = pub::AI::DIR_PRI_LOW;
            op.DockObjectID = entry->DockTargetID;
            op.DockPortSet = 1;
            op.DockPortIndex = entry->DockIndex;
            pub::AI::SubmitDirective(player->SpaceObjID, &op);
        }
    }
}

// Retail: 0x06f6d040
void __cdecl DropPlayersLockedOutOfGate(WorldObjectID shipID, WorldObjectID dockTargetID)
{
    if (!IsSetID(shipID))
        return;
    StarSystemID systemID = NO_SYSTEM_ID;
    pub::SpaceObj::GetSystem(shipID, systemID);
    CSystemInfo* system = FindSystemInfo(systemID);
    if (system == nullptr)
        return;
    CContentShipBase const* ship = system->FindShip(shipID);
    if (ship == nullptr || ship->GetFormationID() == NO_FORMATION_ID)
        return;

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentPlayerState const* player = FindContentPlayerStateByShip(members[index]->SpaceObjID);
        if (player == nullptr)
            continue;
        if (IsContentGateLocked(player->GetPlayerID(), dockTargetID))
            RemoveFromFormation(members[index]);
    }
}

// Retail: 0x06f6cb20
bool __cdecl IsGroupAtDockBase(ReputationGroupID group, WorldObjectID objectID)
{
    UniverseBaseID baseID = NO_BASE_ID;
    pub::SpaceObj::GetDockingTarget(objectID, baseID);
    if (baseID == NO_BASE_ID)
        return false;
    CContentBase* base = FindContentBaseInfo(baseID);
    return base != nullptr && base->FindFaction(group) != nullptr;
}

// Retail: 0x06f6cb90
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const& classIDs, ReputationGroupID group,
                              WorldObjectID dockTargetID)
{
    // The ship does not exist yet.
    constexpr WorldObjectID NO_SHIP_ID = NO_OBJECT_ID;
    if (IsGateLockedForShip(NO_SHIP_ID, dockTargetID))
        return false;

    float attitude = 1.0f;
    if (group != NO_AFFILIATION)
    {
        int targetRep = -1;
        pub::SpaceObj::GetRep(dockTargetID, targetRep);
        ReputationGroupID affiliation = NO_AFFILIATION;
        pub::Reputation::GetAffiliation(targetRep, affiliation);
        if (affiliation != NO_AFFILIATION)
            pub::Reputation::GetReputation(affiliation, group, attitude);
    }
    if (attitude <= s_DockHostileAttitude)
        return false;

    pub::SpaceObj::TerminalInfo info;
    int index = 0;
    if (pub::SpaceObj::GetTerminalInfo(dockTargetID, index, info) != 0)
        return false;
    for (;;)
    {
        switch (info.Type)
        {
        case TERM_JUMP:
        case TERM_AIRLOCK:
            return true;
        default:
            if (DoesTerminalFitClasses(info.Type, classIDs))
                return true;
            break;
        }
        ++index;
        if (pub::SpaceObj::GetTerminalInfo(dockTargetID, index, info) != 0)
            return false;
    }
}

// The list is emptied before the messages are sent.
// Retail: 0x06f6bc20
void __cdecl ApplyDockTerminalStates()
{
    std::vector<WorldObjectID> occupiedTargets;
    for (DockTerminal const& pending : s_DockTerminals)
    {
        std::vector<DockTerminal>::iterator applied = s_DockTerminalsApplied.begin();
        for (; applied != s_DockTerminalsApplied.end(); ++applied)
        {
            if (applied->DockTargetID == pending.DockTargetID &&
                applied->DockIndex == pending.DockIndex)
                break;
        }

        if (applied != s_DockTerminalsApplied.end())
        {
            if (applied->Occupied == pending.Occupied)
                continue;
            if (pub::SpaceObj::Activate(pending.DockTargetID, pending.Occupied,
                                        pending.DockIndex) != 0)
                continue;
            applied->Occupied = pending.Occupied;
        }
        else
        {
            if (pub::SpaceObj::Activate(pending.DockTargetID, pending.Occupied,
                                        pending.DockIndex) != 0)
                continue;
            s_DockTerminalsApplied.push_back(pending);
        }
        if (pending.Occupied)
            occupiedTargets.push_back(pending.DockTargetID);
    }
    s_DockTerminals.clear();

    for (WorldObjectID const targetID : occupiedTargets)
    {
        SendToAll<Message::JUMPGATE_ACT>(targetID);
    }
}
