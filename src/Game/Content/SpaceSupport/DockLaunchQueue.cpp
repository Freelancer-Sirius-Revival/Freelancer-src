// The dock launch queue (declared in DockLaunchQueue.h): ships queued to launch
// from a dock target, and their launch.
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

#include <cmath>
#include <cstdlib>
#include <cstring>

CI3DMathEngine* GetSpaceMathEngine()
{
    return ContentMathEngine();
}

// Helpers local to this file.
namespace
{
    unsigned int const JUMP_TARGETS = OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE;
    unsigned int const LAUNCH_TERMINALS = OBJ_DOCKING_RING | OBJ_TRADELANE_RING | OBJ_STATION |
                                          OBJ_CAPITAL | OBJ_MINING;
    float const JUMP_IN_DELAY = 2.0f;

    bool IsMooringTerminal(unsigned int type)
    {
        return type == TERM_MOOR_SMALL || type == TERM_MOOR_MEDIUM || type == TERM_MOOR_LARGE;
    }

    // The ship id CheckDockPermission gets for a ship that does not exist yet.
    unsigned int const LAUNCH_NO_SHIP_ID = 0;

    // The queue holds its own reference.
    void AddLeadingDirective(CContentNpcShipParams* params, CObjListDirective* directive)
    {
        params->Directives.Items.push_front(directive);
        directive->AddRef();
    }

    // Rings spawn ships 10 to 20 km above the hardpoint. At a terminal, turn the ship
    // outward unless moored, then align HpMount with the terminal in world space.
    // Retail: 0x06f603d0
    void PlaceLaunchedShip(CContentNpcShipParams* params, unsigned int const* targetType,
                           unsigned int terminalType, Vector const* hardpointPosition,
                           Matrix const* hardpointOrientation)
    {
        if ((*targetType & OBJ_DOCKING_RING) != 0)
        {
            constexpr double RING_LAUNCH_HEIGHT_MIN = 10000.0;
            constexpr double RING_LAUNCH_HEIGHT_RANGE = 10000.0;
            double const fraction = (double)rand() / (RAND_MAX + 1.0);
            float const height = (float)(RING_LAUNCH_HEIGHT_MIN + fraction * RING_LAUNCH_HEIGHT_RANGE);
            params->Position = *hardpointPosition;
            params->Position.y += height;
            return;
        }

        params->Orientation = *hardpointOrientation;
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
            Matrix rotation;
            GetSpaceMathEngine()->QuaternionToMatrix(rotation, quat);
            Matrix current = params->Orientation;
            Matrix product;
            GetSpaceMathEngine()->MulMatrix(product, rotation, current);
            params->Orientation = product;
        }

        Vector mountPosition = {0.0f, 0.0f, 0.0f};
        Matrix mountOrientation;
        std::memset(&mountOrientation, 0, sizeof(mountOrientation));
        pub::FindHardpoint("HpMount", params->ShipArchID, mountPosition, mountOrientation);

        Matrix current = params->Orientation;
        Vector rotated;
        GetSpaceMathEngine()->TransformMatrix(rotated, current, mountPosition);
        Vector mountPoint;
        mountPoint.x = rotated.x + hardpointPosition->x;
        mountPoint.y = rotated.y + hardpointPosition->y;
        mountPoint.z = rotated.z + hardpointPosition->z;

        // The mount rotation is computed but only its position is used.
        Matrix mountProduct;
        GetSpaceMathEngine()->MulMatrix(mountProduct, current, mountOrientation);

        Vector offset;
        offset.x = hardpointPosition->x - mountPoint.x;
        offset.y = hardpointPosition->y - mountPoint.y;
        offset.z = hardpointPosition->z - mountPoint.z;

        Matrix transposed(params->Orientation.e[0][0], params->Orientation.e[1][0],
                          params->Orientation.e[2][0], params->Orientation.e[0][1],
                          params->Orientation.e[1][1], params->Orientation.e[2][1],
                          params->Orientation.e[0][2], params->Orientation.e[1][2],
                          params->Orientation.e[2][2]);
        Vector local;
        GetSpaceMathEngine()->TransformMatrix(local, transposed, offset);
        Vector back;
        GetSpaceMathEngine()->TransformMatrix(back, current, local);
        params->Position.x = back.x + hardpointPosition->x;
        params->Position.y = back.y + hardpointPosition->y;
        params->Position.z = back.z + hardpointPosition->z;
    }

    // The whole-queue erase of LaunchQueuedShips: element by element from the front.
    void EraseLaunchQueue(std::list<CContentNpcShipParams>* queue)
    {
        while (!queue->empty())
            queue->erase(queue->begin());
    }
} // namespace

// Run all launch queues. The returned ship can come from another target.
// Checking this queue afterwards recreates it if the launch emptied it.
// Retail: 0x06f60340
bool __cdecl QueueDockLaunch(CContentNpcShipParams const* params, unsigned int dockTarget,
                             CContentNpcShip** outShip)
{
    g_DockLaunchQueues[dockTarget].push_back(*params);
    if (outShip != nullptr)
        *outShip = LaunchQueuedShips();
    else
        LaunchQueuedShips();
    return !g_DockLaunchQueues[dockTarget].empty();
}

// Jump arrivals bypass terminal checks. At a busy terminal only ships with negative
// longevity wait for another pass. A missing terminal cancels the entire queue.
// Retail: 0x06f607e0
CContentNpcShip* __cdecl LaunchQueuedShips()
{
    CContentNpcShip* result = nullptr;

    unsigned int targetType = 0;
    int dockIndex = -1;
    pub::SpaceObj::TerminalInfo info;
    std::memset(&info, 0, sizeof(info));
    Vector hardpointPosition = {0.0f, 0.0f, 0.0f};
    Matrix hardpointOrientation;
    std::memset(&hardpointOrientation, 0, sizeof(hardpointOrientation));

    std::map<unsigned int, std::list<CContentNpcShipParams>>::iterator queueIt =
        g_DockLaunchQueues.begin();
    while (queueIt != g_DockLaunchQueues.end())
    {
        unsigned int const* dockTargetID = &queueIt->first;
        std::list<CContentNpcShipParams>& queue = queueIt->second;

        std::list<CContentNpcShipParams>::iterator it = queue.begin();
        while (it != queue.end())
        {
            if (pub::SpaceObj::GetType(*dockTargetID, targetType) != 0)
            {
                EraseLaunchQueue(&queue);
                break;
            }

            CContentNpcShipParams& params = *it;
            dockIndex = params.DockIndex;

            bool const jumpArrival = (targetType & JUMP_TARGETS) != 0;
            if (jumpArrival)
            {
                if (params.FormationSlot == 0 || params.FormationID == NO_FORMATION_ID)
                {
                    RefHandle<CObjListDirective> directive;
                    CreateObjListDirective(OBJLIST_DELAY, &directive.Pointer);
                    static_cast<CObjListDelay*>(directive.Pointer)->SetDelay(JUMP_IN_DELAY);
                    AddLeadingDirective(&params, directive);
                }
            }
            else if ((targetType & LAUNCH_TERMINALS) != 0)
            {
                if ((targetType & OBJ_DOCKING_RING) != 0)
                    dockIndex = RING_LAUNCH_TERMINAL;
                int shipRep = params.ReputationHandle->GetReputation();
                int response = CheckDockPermission(&params.ClassIDs, &shipRep, &LAUNCH_NO_SHIP_ID,
                                                   nullptr, dockTargetID, &dockIndex);
                if (response == DOCK_HOST_RESPONSE_DENIED_HOSTILE || response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL)
                {
                    it = queue.erase(it);
                    continue;
                }
                if (response == DOCK_HOST_RESPONSE_NO_TERMINAL)
                {
                    EraseLaunchQueue(&queue);
                    break;
                }
                if (response == DOCK_HOST_RESPONSE_BUSY)
                {
                    if (params.Longevity >= 0.0f)
                    {
                        EraseLaunchQueue(&queue);
                        break;
                    }
                    ++it;
                    continue;
                }
                if (response == DOCK_HOST_RESPONSE_PROCEED)
                {
                    pub::SpaceObj::GetTerminalInfo(*dockTargetID, dockIndex, info);
                    pub::SpaceObj::GetHardpoint(*dockTargetID, info.Name, &hardpointPosition,
                                                &hardpointOrientation);
                }

                // Other responses, including ACCESS_DENIED, reuse the previous terminal data.
                PlaceLaunchedShip(&params, &targetType, info.Type, &hardpointPosition,
                                  &hardpointOrientation);
                bool const padOrMooring = info.Type == TERM_PAD || IsMooringTerminal(info.Type);
                if (params.Longevity != NO_LONGEVITY || !padOrMooring)
                {
                    RefHandle<CObjListDirective> directive;
                    CreateObjListDirective(OBJLIST_LAUNCH, &directive.Pointer);
                    static_cast<CObjListLaunch*>(directive.Pointer)->SetLaunch(
                        dockTargetID, dockIndex, (TerminalType)info.Type);
                    AddLeadingDirective(&params, directive);
                }
            }

            params.DockIndex = dockIndex;
            params.GuideTargetID = *dockTargetID;
            CContentNpcShip* ship = new CContentNpcShip(&params);
            if (params.Longevity >= 0.0f)
                result = ship;
            params.System->AddSpaceObj(ship);
            unsigned int const controller = 0;
            CContentNpcShip* msgShip = ship;
            pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SHIP_CREATED, &msgShip);

            if (jumpArrival)
            {
                unsigned int shipID = ship->SpaceObjID;
                pub::SpaceObj::JumpIn(shipID, *dockTargetID);
            }
            else if ((targetType & LAUNCH_TERMINALS) != 0)
            {
                DockQueueEntry entry;
                entry.SystemID = params.System->GetSystemID();
                entry.DockIndex = dockIndex;
                entry.DockTargetID = *dockTargetID;
                entry.ShipID = ship->SpaceObjID;
                entry.FinishOnClear = true;
                g_DockingShips.push_back(entry);

                if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
                {
                    // The dock hail handler keeps quiet about this ship for 30 s, for any phantom.
                    int const handlerType = GCS_HANDLER_DOCK_HAIL;
                    void* const anyPhantom = nullptr;
                    unsigned int shipID = ship->SpaceObjID;
                    static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType))
                        ->SuppressHail(&shipID, &anyPhantom,
                                       CGcsDockHailHandler::LAUNCH_HAIL_SUPPRESS_SECONDS);
                }

                // The info goes into the same local as the permission path's, so a later
                // block with DOCK_HOST_RESPONSE_ACCESS_DENIED sees it.
                CGcsLaunchEvent event;
                event.System = params.System;
                pub::SpaceObj::GetTerminalInfo(entry.DockTargetID, entry.DockIndex, info);
                event.TerminalType = info.Type;
                event.Speaker = entry.DockTargetID;
                event.DockIndex = entry.DockIndex;
                event.Listener = ship->SpaceObjID;
                g_GcsConversations.QueueConversation(&event);

                if ((targetType & OBJ_STATION) == 0)
                {
                    unsigned int shipID = ship->SpaceObjID;
                    pub::SpaceObj::Launch(shipID, *dockTargetID, 0);
                }
            }

            // After a launch the walk advances once more. Skip the next ship this pass
            // unless we just removed the last one, in which case restart at the front.
            it = queue.erase(it);
            if (it == queue.end())
                it = queue.begin();
            else
                ++it;
        }

        if (queue.empty())
            queueIt = g_DockLaunchQueues.erase(queueIt);
        else
            ++queueIt;
    }
    return result;
}
