---
title: Trade lane transit
summary: Content authorises entry. A lane action controls ship movement until exit or disruption.
icon: lane
subjects: [flight-and-docking, physics-and-collision, ai-and-npcs]
---
A trade lane connects a series of rings. The ship uses its normal docking behaviour to approach the first ring and request entry. Inside the lane, a physics controller in Common.dll moves the ship from ring to ring.

## Lane access request

At a trade lane ring, [[CDockBehavior::UpdateApproachTail]] requests `REQUEST_EVENT_TRADELANE` and supplies the next ring's ID as the second argument.

:::excerpt CDockBehavior::UpdateApproachTail
from: RequestEventType requestType = REQUEST_EVENT_DOCK;
to: requestType = REQUEST_EVENT_TRADELANE;
:::

## Request forwarding to Content

After [[Server::IServerImpl::RequestEvent]] has checked the owner, [[CSrvShip::RequestEvent]] dispatches a `TRADELANE_REQUEST` with the ship and the first two rings. Despite its name, `EndRingID` identifies the next ring along the route.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_TRADELANE\)
to: return 0;
:::

## Lane authorisation

At a lane ring, [[HandleTradelaneRequest]] denies entry to a player's ship whose route check fails and answers every other ship with `PROCEED` and a radio message; for any other object the response is `NO_TERMINAL`. The handler sends the response through `pub::SpaceObj::LaneResponse` and, on `PROCEED`, activates the ring for the ship.

:::excerpt HandleTradelaneRequest
from: if \(\(ringType & OBJ_TRADELANE_RING\) != 0\)
to: pub::SpaceObj::Activate\(request->RingID
:::

## Client response handling

On `PROCEED`, [[CDockBehavior::OnResult]] directs the ship to the ring's outer point with a small arrival radius. `ACCESS_DENIED` cancels docking.

:::excerpt CDockBehavior::OnResult
from: if \(requestType != REQUEST_EVENT_TRADELANE\)
to: ^    return false;
:::

## Lane entry point

In `DOCK_STATE_DOCK_POINT`, the ship aligns with the ring and clears its target. The behaviour calls `GoTradelane` with the entrance and next rings, then waits in `DOCK_STATE_IN_TRADELANE`.

:::excerpt CDockBehavior::UpdateDockPointState
from: IObjRW\* entranceRing = WatchedObject\(m_TargetWatcher\);
to: m_RequestActive = true;
:::

## Server entry notification

[[CClientShipGameobj::GoTradelane]] starts lane travel on the local [[CShip]], sends `GoTradelane` to the server and starts the ring effects.

:::excerpt CClientShipGameobj::GoTradelane
from: CShip\* const ship = ObjectCast<CShip>
to: TradeLaneShipGoHandler\(this, entranceGo, secondGo\);
:::

## Lane action activation

[[CShip::GoTradelane]] marks the ship as using a trade lane and adds a [[CLaneAction]] to its actions. The same call runs on the server for NPC ships through [[CSrvShip::GoTradelane]].

:::excerpt CShip::GoTradelane
:::

## Physics control

[[CLaneAction]] takes `HpRightLane` towards `next_ring` and `HpLeftLane` on the reverse route, and [[CLaneAction::InitializeApproach]] disables collisions and registers the controller. A docking ship aligns over three seconds and accelerates from its approach speed to `[TradeLane] travel_speed` (2,500 m/s), while an NPC with [[CInstantTradeLaneBehavior]] skips both and brakes at once when it joins on the last segment.

:::excerpt CLaneAction::InitializeApproach
from: IObjRW\* const traveller = TradelaneObj\(\);
to: m_EntryPathPos = traveller->GetPosition\(\);
:::

## NPC formation placement

For an NPC formation that spawns in transit, [[PlaceOnTradeLane]] places the leader on the first segment at the distance from the first ring that `[NpcSpawn] tradelane_arrival_offset` sets (3,750 m by default), or at the ring in zones ahead of the player. `[TradeLane] travel_speed` sets the travel speed.

:::excerpt PlaceOnTradeLane
from: float const offset =
to: AddLeaderDirective\(&leader, directive\);
:::

## Entry replication

[[Server::IServerImpl::GoTradelane]] checks ship ownership, records lane travel for anti-cheat checks and notifies players who can see the ship.

:::excerpt Server::IServerImpl::GoTradelane
:::

## Ring-to-ring movement

Each physics step, [[CLaneAction::do_simulation_controller]] projects the ship onto the current segment and sets its position directly, so the physics velocity stays near zero and [[CShip::GetTradelaneSpeed]] and successive positions give the travel speed. Passing a ring starts the next segment, except when the next ring is damaged: then the ship breaks away at the halfway point.

:::excerpt CLaneAction::do_simulation_controller
from: if \(m_LaneState == LANE_SPIN_UP \|\| m_LaneState == LANE_CRUISE
to: m_LaneState = LANE_LEAVING;
:::

## Exit and control transfer

On the last segment the speed falls with the distance travelled to `[TradeLane] last_leg_end_speed` (400 m/s) at the final ring, and after it the ship brakes at a constant rate to its approach speed, or to 80 m/s after an instant entry. [[CLaneAction::Stop]] unregisters the controller, gives the controls back, turns collisions on again, ends the lane on the ship and sets the throttle to full.

:::excerpt CLaneAction::Stop
from: m_LaneState = LANE_STOPPED;
to: rw->SetThrottle\(1.0f\);
:::
