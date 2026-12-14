---
title: Trade lane transit
summary: Content authorizes entry. A lane action controls ship movement until exit or disruption.
icon: lane
subjects: [flight-and-docking, physics-and-collision, ai-and-npcs]
---
A trade lane connects a series of rings. The ship uses its normal docking behavior to approach the first ring and request entry. Once inside, a controller in Common.dll takes over from the ship's engine.

## Lane access request

At a trade lane ring, [[CDockBehavior::UpdateApproachTail]] requests `REQUEST_EVENT_TRADELANE` and supplies the next ring's ID as the second argument.

:::excerpt CDockBehavior::UpdateApproachTail
from: int requestType = REQUEST_EVENT_DOCK;
to: requestType = REQUEST_EVENT_TRADELANE;
:::

## Request forwarding to Content

After [[Server::IServerImpl::RequestEvent]] has checked the owner, [[CSrvShip::RequestEvent]] dispatches a `TRADELANE_REQUEST` with the ship and the first two rings. Despite its name, `EndRingID` identifies the next ring along the route.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_TRADELANE\)
to: return 0;
:::

## Lane authorization

[[HandleTradelaneRequest]] responds only to requests for lane rings. It denies entry if a player's route check fails. Other ships receive `PROCEED` and a radio message. The handler sends the result through `pub::SpaceObj::LaneResponse` and activates the ring for the ship.

:::excerpt HandleTradelaneRequest
from: if \(\(ringType & OBJ_TRADELANE_RING\) != 0\)
to: pub::SpaceObj::Activate\(request->RingID
:::

## Client response handling

On `PROCEED`, [[CDockBehavior::OnResult]] directs the ship to the ring's outer point with a small arrival radius. `ACCESS_DENIED` cancels docking.

:::excerpt CDockBehavior::OnResult
from: if \(requestEvent != REQUEST_EVENT_TRADELANE\)
to: ^    return false;
:::

## Lane entry point

In `DOCK_STATE_DOCK_POINT`, the ship aligns with the ring and clears its target. The behavior calls `GoTradelane` with the entrance and next rings, then waits in `DOCK_STATE_IN_TRADELANE`.

:::excerpt CDockBehavior::UpdateApproachTail
from: IObjRW\* entranceRing = WatchedObject\(m_TargetWatcher\);
to: m_RequestPending = 1;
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

[[CLaneAction]] uses the first two rings to choose a direction. Travel towards `next_ring` uses `HpRightLane`. The reverse route uses `HpLeftLane`. [[CLaneAction::InitializeApproach]] disables collisions and registers the controller.

A docking ship starts at its approach speed. With default settings it aligns over the first three seconds and gains 312.5 m/s each second until it reaches 2,500 m/s. An NPC using [[CInstantTradeLaneBehavior]] skips alignment and acceleration. If it joins on the last segment, braking applies immediately.

:::excerpt CLaneAction::InitializeApproach
from: IObjRW\* const traveller = TradelaneObj\(\);
to: m_EntryPathPos = traveller->GetPosition\(\);
:::

## NPC formation placement

For an NPC formation that spawns in transit, [[PlaceOnTradeLane]] places the leader along the first segment. `[NpcSpawn] tradelane_arrival_offset` sets that distance in metres (3,750 by default). In zones ahead of the player the offset is zero. For example, lowering the offset to 2,750 m places the formation 1 km closer to the first ring. Travel speed comes from `[TradeLane] travel_speed`.

:::excerpt PlaceOnTradeLane
from: float const offset =
to: AddLeaderDirective\(&leader, directive\);
:::

## Entry replication

[[Server::IServerImpl::GoTradelane]] checks ship ownership, records lane travel for anti-cheat checks and notifies players who can see the ship.

:::excerpt Server::IServerImpl::GoTradelane
:::

## Ring-to-ring movement

Each physics step, [[CLaneAction::do_simulation_controller]] projects the ship onto the current segment and advances its position directly. To measure travel speed, use [[CShip::GetTradelaneSpeed]] or compare successive positions. Physics velocity can stay near zero throughout the ride.

If the next ring is damaged, the ship breaks away once it reaches the halfway point. Otherwise passing the ring starts the next segment.

:::excerpt CLaneAction::do_simulation_controller
from: if \(m_LaneState == LANE_SPIN_UP \|\| m_LaneState == LANE_CRUISE
to: m_LaneState = LANE_LEAVING;
:::

## Exit and control transfer

On the last segment, speed falls with distance travelled, reaching 400 m/s at the final ring by default. After crossing, the ship brakes at a constant rate until it returns to its approach speed. Instant entry uses 80 m/s as the exit target.

[[CLaneAction::Stop]] unregisters the controller, gives the controls back, turns collisions on again, ends the lane on the ship and sets the throttle to full.

:::excerpt CLaneAction::Stop
from: m_LaneState = LANE_STOPPED;
to: rw->SetThrottle\(1.0f\);
:::
