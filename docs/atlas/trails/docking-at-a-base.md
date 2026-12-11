---
title: Docking at a base
summary: The dock maneuver on the client, the dock behavior's request, Content's dock queues, the approach to the docking sphere and the landing that takes the player into the base.
icon: dock
subjects: [flight-and-docking, ai-and-npcs, network-and-server]
---
The player targets a station and presses the dock button. The player's ship flies the same dock behavior as an NPC; the server forwards the request to Content, which grants a dock port; the ship flies the approach, and the server lands it when it reaches the docking sphere.

## The dock button sets a directive

The maneuver buttons of the HUD give the player's behavior manager a directive. For `BEHAVIOR_DOCK` [[CHUD_Maneuvers::RequestManeuver]] fills a dock directive with the target's id; with a target the maneuver is also sent to the server with `SetManeuver`.

:::excerpt CHUD_Maneuvers::RequestManeuver
from: case BEHAVIOR_DOCK:
to: break;
:::

## The dock behavior asks for a port

[[CDockBehavior]] flies the approach in states. Close to the target it enters `DOCK_STATE_REQUEST`, waits in `DOCK_STATE_AWAIT_REPLY` and calls `RequestEvent` on its ship with itself as the callback; a trade-lane ring asks for a lane in the same way.

:::excerpt CDockBehavior::UpdateApproachTail
from: case DOCK_STATE_REQUEST:
to: this\);
:::

## The client ship forwards the request

On the client the ship is a [[CClientShipGameobj]]. It keeps the callback and sends the request to the server with its own id, the target and the player's connection.

:::excerpt CClientShipGameobj::RequestEvent
:::

## The server turns it into a controller message

[[Server::IServerImpl::RequestEvent]] accepts only the sender's own ship. [[CSrvShip::RequestEvent]] marks the dock as in use and dispatches a `DOCK_REQUEST` message to the controllers of Content.dll.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_DOCK\)
to: return 0;
:::

## Content decides

Content's space support routes `DOCK_REQUEST` to [[HandleDockRequest]]. `TryStartDocking` picks a terminal and returns the host's answer; every answer but "no terminal" queues the station's radio line.

:::excerpt HandleDockRequest
from: unsigned int targetType = 0;
to: g_GcsConversations.QueueConversation
:::

## Proceed, or wait in the queue

On `DOCK_HOST_RESPONSE_PROCEED` Content calls `pub::SpaceObj::Dock` with the port and breaks up the ship's formation. On `BUSY` the ship joins `g_DockWaitingShips`, players ahead of NPCs.

:::excerpt HandleDockRequest
from: if \(response == DOCK_HOST_RESPONSE_PROCEED\)
to: return response;
:::

## The answer goes back to the ship

`pub::SpaceObj::Dock` in Server.dll calls [[CSrvShip::RequestReturned]] and switches on the station's docking lights. A ship with a server-side callback hears it directly; a player's ship is told through `SendServerRequestReturned`.

:::excerpt CSrvShip::RequestReturned
:::

## The behavior flies the approach

On the client [[CClientShipGameobj::RequestReturned]] hands the answer to the pending callback. [[CDockBehavior::OnResult]] stores the dock port and moves on to the approach; for a jump gate or hole it goes straight to the outer point.

:::excerpt CDockBehavior::OnResult
from: if \(requestEvent == REQUEST_EVENT_DOCK\)
to: EnterState\(DOCK_STATE_APPROACH\);
:::

## The bay sees the ship arrive

Each tick [[CSrvEqObj::ProcessDockQueue]] checks the ships queued at the station's bays. A ship inside the docking sphere of its port completes the dock at a gate or hole, or is queued for landing at a base; mooring points do not land.

:::excerpt CSrvEqObj::ProcessDockQueue
from: int const port = it->Port;
to: GetOwnerSystem\(\)->QueueDock
:::

## The player's view is told of the landing

When the system works through its dock queue, each player's [[CObserver]] drops the ship from its tracked objects. [[CObserver::OnObjectLanded]] autosaves a multiplayer character whose own ship landed and sends the land notice.

:::excerpt CObserver::OnObjectLanded
from: ServerLandInfo wire;
to: SendServerLand
:::

## The client switches to the base

[[IClientImpl::SendServerLand]] finds the ship and the dock. For the player's own ship [[EnterBaseFromDock]] stores the base and sets the next client state to `CLIENT_STATE_DOCKED`; the space state ends and the base rooms load.

:::excerpt IClientImpl::SendServerLand
from: // With a dock: the player's ship
to: ship->SetOwnerPlayer
:::

## The server enters the base

Entering the base location, the client calls `BaseEnter`. [[Server::IServerImpl::BaseEnter]] records the base, loads its rooms through the base database and dispatches `BASE_ENTER`, which Content's base support and mission scripts react to.

:::excerpt Server::IServerImpl::BaseEnter
from: slot.CurrentBase = baseID;
to: BASE_ENTER, &baseEvent\);
:::
