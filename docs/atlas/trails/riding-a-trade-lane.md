---
title: Riding a trade lane
summary: The dock behavior asks a lane ring for passage, Content grants it, the ship enters the lane through a lane action that takes over its physics from ring to ring, and leaves at the last ring or a damaged one.
icon: lane
subjects: [flight-and-docking, physics-and-collision, ai-and-npcs]
---
A trade lane is a chain of ring solars. Entering one is a dock at the first ring: the same dock behavior flies to the ring and asks for passage; once in the lane a lane action of Common.dll moves the ship along the rings instead of its engine. The steps follow the player's ship docking at a ring.

## The dock behavior asks for a lane

At a trade-lane ring [[CDockBehavior::UpdateApproachTail]] asks for `REQUEST_EVENT_TRADELANE` instead of a dock and names the next ring of the chain as the second id.

:::excerpt CDockBehavior::UpdateApproachTail
from: int slotMode = REQUEST_EVENT_DOCK;
to: slotMode = REQUEST_EVENT_TRADELANE;
:::

## The server forwards the request to Content

After [[Server::IServerImpl::RequestEvent]] has checked the owner, [[CSrvShip::RequestEvent]] dispatches a `TRADELANE_REQUEST` with the ship, the entrance ring and the ring at the end.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_TRADELANE\)
to: return 0;
:::

## Content grants the lane

[[HandleTradelaneRequest]] answers only for a lane ring. A player whose route check fails is refused; every other ship gets `PROCEED` and the ring's radio line. The answer goes back through `pub::SpaceObj::LaneResponse`, and the ring is activated for the ship.

:::excerpt HandleTradelaneRequest
from: if \(\(ringType & OBJ_TRADELANE_RING\) != 0\)
to: pub::SpaceObj::Activate\(request->RingID
:::

## The behavior hears the answer

[[CDockBehavior::OnResult]] handles the lane answer: on `PROCEED` it flies to the outer point of the ring with a small radius; on `ACCESS_DENIED` the dock fails.

:::excerpt CDockBehavior::OnResult
from: if \(requestEvent != REQUEST_EVENT_TRADELANE\)
to: ^    return false;
:::

## At the dock point the ship enters the lane

In `DOCK_STATE_DOCK_POINT` the behavior lines the ship up with the ring, drops the target and calls `GoTradelane` on its ship with the entrance ring and the next ring; then it waits in `DOCK_STATE_IN_TRADELANE`.

:::excerpt CDockBehavior::UpdateApproachTail
from: IObjRW\* engineObj = WatchedObject\(m_TargetWatcher\);
to: m_RequestPending = 1;
:::

## The client ship starts the lane and tells the server

[[CClientShipGameobj::GoTradelane]] starts the lane on its [[CShip]], sends `GoTradelane` to the server and starts the ring effects of the client.

:::excerpt CClientShipGameobj::GoTradelane
from: CShip\* const ship = ObjectCast<CShip>
to: TradeLaneShipGoHandler\(this, entranceGo, exitGo\);
:::

## A lane action takes over

[[CShip::GoTradelane]] marks the ship as using a trade lane and adds a [[CLaneAction]] to its actions. The same call runs on the server for NPC ships through [[CSrvShip::GoTradelane]].

:::excerpt CShip::GoTradelane
:::

## The action owns the physics

The constructor of [[CLaneAction]] builds the frames of the entrance and exit rings. [[CLaneAction::InitializeApproach]] picks the starting speed, turns off the ship's collisions, excludes the pilot's controls and registers the action as the physics controller of the ship.

:::excerpt CLaneAction::InitializeApproach
from: IObjRW\* const traveller = TradelaneObj\(\);
to: m_CapturedShipPos = traveller->GetPosition\(\);
:::

## The server tells the other players

[[Server::IServerImpl::GoTradelane]] accepts only the sender's own ship, notes the lane for the cheat checks and lets the system announce it to the players who see the ship.

:::excerpt Server::IServerImpl::GoTradelane
:::

## The ship moves from ring to ring

Each physics step [[CLaneAction::do_simulation_controller]] projects the ship onto the leg between two rings. Past the end of a leg the next ring becomes the target; with no ring after it the action starts leaving. A damaged ring ahead forces the exit half way.

:::excerpt CLaneAction::do_simulation_controller
from: if \(m_LaneState == LANE_SPIN_UP \|\| m_LaneState == LANE_CRUISE
to: m_LaneState = LANE_LEAVING;
:::

## Leaving gives the ship back

[[CLaneAction::Stop]] unregisters the controller, gives the controls back, turns collisions on again, ends the lane on the ship and sets the throttle to full.

:::excerpt CLaneAction::Stop
from: m_LaneState = LANE_STOPPED;
to: rw->SetThrottle\(1.0f\);
:::
