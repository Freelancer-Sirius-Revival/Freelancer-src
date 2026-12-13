---
title: Trade lane transit
summary: Content authorizes entry. A lane action controls ship movement until exit or disruption.
icon: lane
subjects: [flight-and-docking, physics-and-collision, ai-and-npcs]
---
A trade lane is a chain of ring solars. Entering one is a dock at the first ring: the same dock behavior flies to the ring and asks for passage; once in the lane a lane action of Common.dll moves the ship along the rings instead of its engine.

## Lane access request

At a trade-lane ring [[CDockBehavior::UpdateApproachTail]] asks for `REQUEST_EVENT_TRADELANE` instead of a dock and names the next ring of the chain as the second id.

:::excerpt CDockBehavior::UpdateApproachTail
from: int requestType = REQUEST_EVENT_DOCK;
to: requestType = REQUEST_EVENT_TRADELANE;
:::

## Request forwarding to Content

After [[Server::IServerImpl::RequestEvent]] has checked the owner, [[CSrvShip::RequestEvent]] dispatches a `TRADELANE_REQUEST` with the ship, the entrance ring and the ring at the end.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_TRADELANE\)
to: return 0;
:::

## Lane authorization

[[HandleTradelaneRequest]] answers only for a lane ring. A player whose route check fails is refused; every other ship gets `PROCEED` and the ring's radio line. The answer goes back through `pub::SpaceObj::LaneResponse`, and the ring is activated for the ship.

:::excerpt HandleTradelaneRequest
from: if \(\(ringType & OBJ_TRADELANE_RING\) != 0\)
to: pub::SpaceObj::Activate\(request->RingID
:::

## Client response handling

[[CDockBehavior::OnResult]] handles the lane answer: on `PROCEED` it flies to the outer point of the ring with a small radius; on `ACCESS_DENIED` the dock fails.

:::excerpt CDockBehavior::OnResult
from: if \(requestEvent != REQUEST_EVENT_TRADELANE\)
to: ^    return false;
:::

## Lane entry point

In `DOCK_STATE_DOCK_POINT` the behavior lines the ship up with the ring, drops the target and calls `GoTradelane` on its ship with the entrance ring and the next ring; then it waits in `DOCK_STATE_IN_TRADELANE`.

:::excerpt CDockBehavior::UpdateApproachTail
from: IObjRW\* entranceRing = WatchedObject\(m_TargetWatcher\);
to: m_RequestPending = 1;
:::

## Server entry notification

[[CClientShipGameobj::GoTradelane]] starts the lane on its [[CShip]], sends `GoTradelane` to the server and starts the ring effects of the client.

:::excerpt CClientShipGameobj::GoTradelane
from: CShip\* const ship = ObjectCast<CShip>
to: TradeLaneShipGoHandler\(this, entranceGo, exitGo\);
:::

## Lane action activation

[[CShip::GoTradelane]] marks the ship as using a trade lane and adds a [[CLaneAction]] to its actions. The same call runs on the server for NPC ships through [[CSrvShip::GoTradelane]].

:::excerpt CShip::GoTradelane
:::

## Physics control

The constructor of [[CLaneAction]] builds the frames of the entrance and exit rings. [[CLaneAction::InitializeApproach]] picks the starting speed, turns off the ship's collisions, excludes the pilot's controls and registers the action as the physics controller of the ship.

:::excerpt CLaneAction::InitializeApproach
from: IObjRW\* const traveller = TradelaneObj\(\);
to: m_CapturedShipPos = traveller->GetPosition\(\);
:::

## Entry replication

[[Server::IServerImpl::GoTradelane]] accepts only the sender's own ship, notes the lane for the cheat checks and lets the system announce it to the players who see the ship.

:::excerpt Server::IServerImpl::GoTradelane
:::

## Ring-to-ring movement

Each physics step [[CLaneAction::do_simulation_controller]] projects the ship onto the leg between two rings. Past the end of a leg the next ring becomes the target; with no ring after it the action starts leaving. A damaged ring ahead forces the exit half way.

:::excerpt CLaneAction::do_simulation_controller
from: if \(m_LaneState == LANE_SPIN_UP \|\| m_LaneState == LANE_CRUISE
to: m_LaneState = LANE_LEAVING;
:::

## Exit and control transfer

[[CLaneAction::Stop]] unregisters the controller, gives the controls back, turns collisions on again, ends the lane on the ship and sets the throttle to full.

:::excerpt CLaneAction::Stop
from: m_LaneState = LANE_STOPPED;
to: rw->SetThrottle\(1.0f\);
:::
