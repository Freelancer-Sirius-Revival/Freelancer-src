---
title: Base docking
summary: Docking requests pass through Content's port queue before approach and landing.
icon: dock
subjects: [flight-and-docking, ai-and-npcs, network-and-server]
---
Players and NPCs share the same docking behavior. Content.dll assigns a port through the server. The ship flies the approach and the server lands it when it reaches the port's docking sphere.

## Dock directive

The HUD sends directives to the player's behavior manager. For `BEHAVIOR_DOCK`, [[CHUD_Maneuvers::RequestManeuver]] stores the target ID in the directive. If the ship has a target, it also sends the maneuver to the server through `SetManeuver`.

:::excerpt CHUD_Maneuvers::RequestManeuver
from: case BEHAVIOR_DOCK:
to: break;
:::

## Port request

[[CDockBehavior]] enters `DOCK_STATE_AWAIT_REPLY` before calling `RequestEvent` because a local request can get an immediate reply. A directive that already specifies a port skips the request.

:::excerpt CDockBehavior::UpdateApproachTail
from: case DOCK_STATE_REQUEST:
to: this\);
:::

## Client request forwarding

[[CClientShipGameobj]] stores the callback on the client and sends the ship ID, target and player connection to the server.

:::excerpt CClientShipGameobj::RequestEvent
:::

## Server controller message

[[Server::IServerImpl::RequestEvent]] accepts only the sender's own ship. [[CSrvShip::RequestEvent]] marks the dock as in use and dispatches a `DOCK_REQUEST` message to the controllers of Content.dll.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_DOCK\)
to: return 0;
:::

## Docking authorization

Content.dll routes `DOCK_REQUEST` to [[HandleDockRequest]]. `TryStartDocking` selects a terminal and returns the station's response. Every response except "no terminal" queues a station radio message.

:::excerpt HandleDockRequest
from: unsigned int targetType = 0;
to: g_GcsConversations.QueueConversation
:::

## Port assignment and queueing

On `DOCK_HOST_RESPONSE_PROCEED` Content calls `pub::SpaceObj::Dock` with the port and breaks up the ship's formation, except at a jump gate, airlock gate or jump hole, where the other members dock behind the ship. On `BUSY` the ship joins `g_DockWaitingShips` behind the waiting players when it is a player's ship, has a player in its formation or is a mission or random mission ship, and at the end otherwise.

:::excerpt HandleDockRequest
from: if \(response == DOCK_HOST_RESPONSE_PROCEED\)
to: return response;
:::

## Docking response

In Server.dll, `pub::SpaceObj::Dock` calls [[CSrvShip::RequestReturned]] and activates the station's docking lights. The server calls local callbacks directly and sends `SendServerRequestReturned` to the player's client.

:::excerpt CSrvShip::RequestReturned
:::

## Approach control

[[CClientShipGameobj::RequestReturned]] passes the response to the pending callback on the client. A `BUSY` reply keeps the callback registered. When clearance arrives, [[CDockBehavior::OnResult]] records the port and starts the approach. At a jump gate or jump hole, the ship heads straight for the outer point.

:::excerpt CDockBehavior::OnResult
from: if \(requestEvent == REQUEST_EVENT_DOCK\)
to: EnterState\(DOCK_STATE_APPROACH\);
:::

## Docking timeout

After reaching the final point, the behaviour waits for the server to confirm docking. When no confirmation arrives within 3 seconds, or 10 seconds for a player's ship in multiplayer, it cancels the request and starts a new approach. Ships at mooring points finish the maneuver immediately.

:::excerpt CDockBehavior::UpdateApproachTail
from: case DOCK_STATE_WAIT_FOR_DOCK:
to: RecomputeApproach\(\);
:::

## Bay arrival detection

Each tick, [[CSrvEqObj::ProcessDockQueue]] checks whether queued ships have entered their assigned docking spheres. A ship at a gate or hole completes docking. A ship at a station joins the landing queue unless it used a mooring point.

:::excerpt CSrvEqObj::ProcessDockQueue
from: int const port = it->Port;
to: GetOwnerSystem\(\)->QueueDock
:::

## Landing notification

As the system processes its docking queue, each [[CObserver]] stops tracking the landed ship. [[CObserver::OnObjectLanded]] sends the landing notification and autosaves the character when the player's own ship lands in multiplayer.

:::excerpt CObserver::OnObjectLanded
from: ServerLandInfo wire;
to: SendServerLand
:::

## Client base transition

[[IClientImpl::SendServerLand]] identifies the ship and dock. For the player's ship, [[EnterBaseFromDock]] stores the base and sets the next state to `CLIENT_STATE_DOCKED`. The client then leaves space and loads the base rooms.

:::excerpt IClientImpl::SendServerLand
from: // With a dock: the player's ship
to: ship->SetOwnerPlayer
:::

## Server base transition

Entering the base location, the client calls `BaseEnter`. [[Server::IServerImpl::BaseEnter]] records the base, loads its rooms through the base database and dispatches `BASE_ENTER`, which Content's base support and mission scripts react to.

:::excerpt Server::IServerImpl::BaseEnter
from: slot.CurrentBase = baseID;
to: BASE_ENTER, &baseEvent\);
:::
