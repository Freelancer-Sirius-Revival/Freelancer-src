// The dock launch queue: NPC ships that wait to launch from a dock target.
//
// Retail: Content.dll.

#include "DockLaunchQueue.h"

#include "Comms/Gcs.h"
#include "Core/ContentInternal.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "DockQueues.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Variables and helpers local to this file.
namespace
{
    // The ships that wait to launch, by dock target.
    std::map<WorldObjectID, std::list<ContentNpcShipParams>> s_DockLaunchQueues;

    unsigned int const JUMP_TARGETS = OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE;
    unsigned int const LAUNCH_TERMINALS = OBJ_DOCKING_RING | OBJ_TRADELANE_RING | OBJ_STATION |
                                          OBJ_CAPITAL | OBJ_MINING;
    float const JUMP_IN_DELAY = 2.0f;

    bool IsMooringTerminal(unsigned int type)
    {
        return type == TERM_MOOR_SMALL || type == TERM_MOOR_MEDIUM || type == TERM_MOOR_LARGE;
    }

    // For a ship that does not exist yet.
    WorldObjectID const LAUNCH_NO_SHIP_ID = NO_OBJECT_ID;

    // From a docking ring the ship starts 10 to 20 km above the hardpoint. At a terminal its
    // HpMount is put on the hardpoint; unless it is moored, it faces outward.
    // Retail: 0x06f603d0
    void PlaceLaunchedShip(ContentNpcShipParams* params, unsigned int targetType,
                           unsigned int terminalType, Vector const& hardpointPosition,
                           Matrix const& hardpointOrientation)
    {
        if ((targetType & OBJ_DOCKING_RING) != 0)
        {
            constexpr double RING_LAUNCH_HEIGHT_MIN = 10000.0;
            constexpr double RING_LAUNCH_HEIGHT_RANGE = 10000.0;
            double const fraction = (double)rand() / (RAND_MAX + 1.0);
            float const height = (float)(RING_LAUNCH_HEIGHT_MIN + fraction * RING_LAUNCH_HEIGHT_RANGE);
            params->Position = hardpointPosition;
            params->Position.y += height;
            return;
        }

        params->Orientation = hardpointOrientation;
        if (!IsMooringTerminal(terminalType))
        {
            Vector axis = {params->Orientation.e[0][1], params->Orientation.e[1][1],
                           params->Orientation.e[2][1]};
            float sinHalf = (float)std::sin(HALF_PI_DOUBLE);
            double length = std::sqrt((double)axis.x * axis.x +
                                      (double)axis.y * axis.y +
                                      (double)axis.z * axis.z);
            float scale = (float)(sinHalf / length);
            Quaternion quat;
            quat.w = (float)std::cos(HALF_PI_DOUBLE);
            quat.x = scale * axis.x;
            quat.y = scale * axis.y;
            quat.z = scale * axis.z;
            Matrix const rotation = QuaternionToMatrix(quat);
            Matrix current = params->Orientation;
            params->Orientation = MultiplyMatrices(rotation, current);
        }

        Vector mountPosition = {0.0f, 0.0f, 0.0f};
        Matrix mountOrientation;
        std::memset(&mountOrientation, 0, sizeof(mountOrientation));
        pub::FindHardpoint("HpMount", params->ShipArchID, mountPosition, mountOrientation);

        Matrix current = params->Orientation;
        Vector const rotated = RotateVector(current, mountPosition);
        Vector mountPoint = rotated + hardpointPosition;

        Vector offset = hardpointPosition - mountPoint;

        Matrix transposed(params->Orientation.e[0][0], params->Orientation.e[1][0],
                          params->Orientation.e[2][0], params->Orientation.e[0][1],
                          params->Orientation.e[1][1], params->Orientation.e[2][1],
                          params->Orientation.e[0][2], params->Orientation.e[1][2],
                          params->Orientation.e[2][2]);
        Vector const local = RotateVector(transposed, offset);
        Vector const back = RotateVector(current, local);
        params->Position = back + hardpointPosition;
    }

    // The ship comes out of the jump object JUMP_IN_DELAY seconds later. A wingman follows its
    // leader.
    void DelayJumpIn(ContentNpcShipParams* params)
    {
        if (params->FormationSlot != 0 && params->FormationID != NO_FORMATION_ID)
            return;
        RefHandle<CObjListDelay> const delay = MakeRef<CObjListDelay>();
        delay->SetDelay(JUMP_IN_DELAY);
        params->Directives.emplace_front(delay);
    }

    CContentNpcShip* CreateLaunchedShip(ContentNpcShipParams const* params)
    {
        CContentNpcShip* ship = new CContentNpcShip(params);
        params->System->AddSpaceObj(ship);
        SendToAll<Message::NPC_SHIP_CREATED>(ship);
        return ship;
    }

    // The ship keeps the terminal until it has left it. *info gets the terminal.
    void StartLaunch(CContentNpcShip const* ship, CSystemInfo* system, WorldObjectID dockTargetID,
                     unsigned int targetType, int dockIndex, pub::SpaceObj::TerminalInfo* info)
    {
        WorldObjectID shipID = ship->SpaceObjID;
        AddLeavingShip(system->GetSystemID(), shipID, dockTargetID, dockIndex);

        if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
        {
            // For all dock targets.
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(GCS_HANDLER_DOCK_HAIL))
                ->SuppressHail(shipID, nullptr, CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
        }

        CGcsLaunchEvent event;
        event.System = system;
        pub::SpaceObj::GetTerminalInfo(dockTargetID, dockIndex, *info);
        event.DockType = info->Type;
        event.Speaker = dockTargetID;
        event.DockIndex = dockIndex;
        event.Listener = shipID;
        g_GcsConversations.QueueConversation(&event);

        if ((targetType & OBJ_STATION) == 0)
            pub::SpaceObj::Launch(shipID, dockTargetID, 0);
    }

    // Where a ship launches from.
    struct LaunchTerminal
    {
        int DockIndex = -1;
        pub::SpaceObj::TerminalInfo Info{};
        Vector HardpointPosition = {0.0f, 0.0f, 0.0f};
        Matrix HardpointOrientation = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    };

    enum LaunchDecision
    {
        LAUNCH_NOW,
        LAUNCH_IN_NEXT_PASS,
        LAUNCH_REFUSED,         // the ship leaves the queue
        LAUNCH_QUEUE_CANCELLED  // all ships of the queue leave it
    };

    // Asks for a terminal and puts the ship there. At a busy terminal a ship with a negative
    // longevity waits; any other ship cancels its queue, as does a missing terminal. Without
    // permission the ship launches from the terminal of the ship before it, which terminal still
    // holds.
    LaunchDecision PrepareTerminalLaunch(ContentNpcShipParams* params, WorldObjectID dockTargetID,
                                         unsigned int targetType, LaunchTerminal* terminal)
    {
        if ((targetType & OBJ_DOCKING_RING) != 0)
            terminal->DockIndex = RING_LAUNCH_TERMINAL;
        int const shipRep = params->ReputationHandle->GetReputation();
        DockHostResponse const response =
            CheckDockPermission(params->ClassIDs, shipRep, LAUNCH_NO_SHIP_ID, nullptr,
                                dockTargetID, &terminal->DockIndex);
        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
            return LAUNCH_REFUSED;
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            return LAUNCH_QUEUE_CANCELLED;
        case DOCK_HOST_RESPONSE_BUSY:
            return params->Longevity >= 0.0f ? LAUNCH_QUEUE_CANCELLED : LAUNCH_IN_NEXT_PASS;
        case DOCK_HOST_RESPONSE_PROCEED:
            pub::SpaceObj::GetTerminalInfo(dockTargetID, terminal->DockIndex, terminal->Info);
            pub::SpaceObj::GetHardpoint(dockTargetID, terminal->Info.Name,
                                        &terminal->HardpointPosition,
                                        &terminal->HardpointOrientation);
            break;
        default:
            break;
        }

        TerminalType const type = terminal->Info.Type;
        PlaceLaunchedShip(params, targetType, type, terminal->HardpointPosition,
                          terminal->HardpointOrientation);
        bool const padOrMooring = type == TERM_PAD || IsMooringTerminal(type);
        if (params->Longevity != NO_LONGEVITY || !padOrMooring)
        {
            RefHandle<CObjListLaunch> const launch = MakeRef<CObjListLaunch>();
            launch->SetLaunch(dockTargetID, terminal->DockIndex, type);
            params->Directives.emplace_front(launch);
        }
        return LAUNCH_NOW;
    }
} // namespace

bool HasQueuedLaunch(WorldObjectID dockTarget)
{
    std::map<WorldObjectID, std::list<ContentNpcShipParams>>::const_iterator const queue =
        s_DockLaunchQueues.find(dockTarget);
    return queue != s_DockLaunchQueues.end() && !queue->second.empty();
}

void DropQueuedLaunches(WorldObjectID dockTarget)
{
    s_DockLaunchQueues.erase(dockTarget);
}

void DropAllQueuedLaunches()
{
    s_DockLaunchQueues.clear();
}

// Launches from every queue, so *outShip can come from another dock target. True when ships
// still wait at dockTarget.
// Retail: 0x06f60340
bool __cdecl QueueDockLaunch(ContentNpcShipParams const* params, WorldObjectID dockTarget,
                             CContentNpcShip** outShip)
{
    s_DockLaunchQueues[dockTarget].push_back(*params);
    if (outShip != nullptr)
        *outShip = LaunchQueuedShips();
    else
        LaunchQueuedShips();
    return HasQueuedLaunch(dockTarget);
}

// Ships that arrive at a jump object need no terminal.
// Retail: 0x06f607e0
CContentNpcShip* __cdecl LaunchQueuedShips()
{
    CContentNpcShip* result = nullptr;
    unsigned int targetType = 0;
    LaunchTerminal terminal;

    std::map<WorldObjectID, std::list<ContentNpcShipParams>>::iterator queueIt =
        s_DockLaunchQueues.begin();
    while (queueIt != s_DockLaunchQueues.end())
    {
        WorldObjectID const dockTargetID = queueIt->first;
        std::list<ContentNpcShipParams>& queue = queueIt->second;

        std::list<ContentNpcShipParams>::iterator it = queue.begin();
        while (it != queue.end())
        {
            if (pub::SpaceObj::GetType(dockTargetID, targetType) != 0)
            {
                queue.clear();
                break;
            }

            ContentNpcShipParams& params = *it;
            terminal.DockIndex = params.DockIndex;

            LaunchDecision decision = LAUNCH_NOW;
            bool const jumpArrival = (targetType & JUMP_TARGETS) != 0;
            if (jumpArrival)
                DelayJumpIn(&params);
            else if ((targetType & LAUNCH_TERMINALS) != 0)
                decision = PrepareTerminalLaunch(&params, dockTargetID, targetType, &terminal);

            if (decision == LAUNCH_QUEUE_CANCELLED)
            {
                queue.clear();
                break;
            }
            if (decision == LAUNCH_REFUSED)
            {
                it = queue.erase(it);
                continue;
            }
            if (decision == LAUNCH_IN_NEXT_PASS)
            {
                ++it;
                continue;
            }

            params.DockIndex = terminal.DockIndex;
            params.GuideTargetID = dockTargetID;
            CContentNpcShip* ship = CreateLaunchedShip(&params);
            if (params.Longevity >= 0.0f)
                result = ship;
            if (jumpArrival)
                pub::SpaceObj::JumpIn(ship->SpaceObjID, dockTargetID);
            else if ((targetType & LAUNCH_TERMINALS) != 0)
                StartLaunch(ship, params.System, dockTargetID, targetType, terminal.DockIndex,
                            &terminal.Info);

            // The ship after the launched one waits for the next pass, unless the launched one
            // was the last; then the queue starts again at the front.
            it = queue.erase(it);
            if (it == queue.end())
                it = queue.begin();
            else
                ++it;
        }

        if (queue.empty())
            queueIt = s_DockLaunchQueues.erase(queueIt);
        else
            ++queueIt;
    }
    return result;
}
