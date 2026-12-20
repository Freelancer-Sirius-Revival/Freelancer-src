// Implementation of the trade lane request handlers declared in TradelaneRequests.h.
//
// Retail: Content.dll.

#include "TradelaneRequests.h"

#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Comms/Gcs.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"

#include <cstdint>

// Only trade lane rings can grant a request. Route restrictions apply to player ships only.
// Retail: 0x06f6fcb0
void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request)
{
    // Starts with the request pointer. Server's GetType clears the output even on failure, so
    // an unknown object fails the ring test.
    unsigned int ringType = (unsigned int)reinterpret_cast<std::uintptr_t>(request);
    pub::SpaceObj::GetType(request->RingID, ringType);
    DockHostResponse response = DOCK_HOST_RESPONSE_NO_TERMINAL;
    if ((ringType & OBJ_TRADELANE_RING) != 0)
    {
        CContentPlayerState* player = FindContentPlayerStateByShip(&request->ShipID);
        if (player != nullptr &&
            player->CheckTradelaneRoute(request->RingID, request->EndRingID) != TRADELANE_ROUTE_ALLOWED)
        {
            response = DOCK_HOST_RESPONSE_ACCESS_DENIED;
        }
        else
        {
            response = DOCK_HOST_RESPONSE_PROCEED;
            CGcsDockGrantedEvent event;
            event.System = FindSystemInfo(&request->SystemID);
            event.Speaker = request->RingID;
            event.Listener = request->ShipID;
            event.DockIndex = -1;
            event.DockType = TERM_NONE;
            event.WaitedInQueue = false;
            event.Response = response;
            g_GcsConversations.QueueConversation(&event);
        }
    }
    pub::SpaceObj::LaneResponse(request->ShipID, response);
    if (response == DOCK_HOST_RESPONSE_PROCEED)
        pub::SpaceObj::Activate(request->RingID, true, (int)request->ShipID);
}

// Retail: 0x06f6fc90
void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release)
{
    pub::SpaceObj::Activate(release->TargetID, false, (int)release->ShipID);
}
