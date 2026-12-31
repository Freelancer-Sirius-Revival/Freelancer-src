---
title: Base docking
summary: Docking requests pass through Content's port queue before approach and landing.
icon: dock
subjects: [flight-and-docking, ai-and-npcs, network-and-server]
---
Players and NPCs share the same docking behaviour. Content.dll assigns a port through the server. The ship flies the approach and the server lands it when it reaches the port's docking sphere.

## Dock directive

For `BEHAVIOR_DOCK`, [[CHUD_Maneuvers::StartDirective]] stores the target ID in the directive for the player's behaviour manager. When the ship has a target, [[CHUD_Maneuvers::RequestManeuver]] then sends the manoeuvre to the server through `SetManeuver`.

:::excerpt CHUD_Maneuvers::StartDirective
from: case BEHAVIOR_DOCK:
to: return behavior->SetCurrentDirective\(info, &op\);
:::

## Port request

[[CDockBehavior]] enters `DOCK_STATE_AWAIT_REPLY` before calling `RequestEvent` because a local request can get an immediate reply. A directive that already specifies a port skips the request.

:::excerpt CDockBehavior::RequestDock
:::

## Client request forwarding

[[CClientShipGameobj]] stores the callback on the client and sends the ship ID, target and player connection to the server.

:::excerpt CClientShipGameobj::RequestEvent
:::

## Server controller message

[[Server::IServerImpl::RequestEvent]] accepts only the sender's own ship. [[CSrvShip::RequestEvent]] ignores the request while an earlier one is open, and refuses a player at a gate to a system that does not exist. Otherwise it dispatches a `DOCK_REQUEST` message to the controllers of Content.dll.

:::excerpt CSrvShip::RequestEvent
from: if \(requestType == REQUEST_EVENT_DOCK\)
to: SendToAll<Message::DOCK_REQUEST>
:::

## Docking authorisation

Content.dll routes `DOCK_REQUEST` to [[HandleDockRequest]], whose `TryStartDocking` selects a terminal and returns the station's response. Every response except "no terminal" queues a station radio message.

:::excerpt HandleDockRequest
from: unsigned int targetType = 0;
to: response, false\);
:::

## Port assignment and queueing

On `DOCK_HOST_RESPONSE_PROCEED` Content calls `pub::SpaceObj::Dock` with the port and breaks up the ship's formation, except at a jump gate, airlock gate or jump hole, where the other members dock behind the ship. On `BUSY` the ship joins `s_DockWaitingShips` behind the waiting players when it is a player's ship, has a player in its formation or is a mission or random mission ship, and at the end otherwise.

:::excerpt HandleDockRequest
from: if \(response == DOCK_HOST_RESPONSE_PROCEED\)
to: return response;
:::

## Docking response

In Server.dll, `pub::SpaceObj::Dock` calls [[CSrvShip::RequestReturned]] and activates the station's docking lights. The server calls local callbacks directly and sends `SendServerRequestReturned` to the player's client.

:::excerpt CSrvShip::RequestReturned
:::

## Approach control

[[CClientShipGameobj::RequestReturned]] passes the response to the pending callback, which stays registered after a `BUSY` reply. On clearance, [[CDockBehavior::OnResult]] records the port and starts the approach, at a jump gate or jump hole straight to the outer point.

:::excerpt CDockBehavior::OnResult
from: if \(requestType == REQUEST_EVENT_DOCK\)
to: EnterState\(DOCK_STATE_APPROACH\);
:::

## Docking timeout

At the final point the behaviour waits for the server to confirm docking and, without confirmation within 3 s (10 s for a player's ship in multiplayer), cancels the request and starts a new approach. At a mooring point the manoeuvre ends at once.

:::excerpt CDockBehavior::UpdateState
from: case DOCK_STATE_WAIT_FOR_DOCK:
to: OnEngage\(\);
:::

## Bay arrival detection

Each tick, [[CSrvEqObj::ProcessDockQueue]] checks whether queued ships have entered their assigned docking spheres. A ship at a gate or hole completes docking, and a ship at a station joins the landing queue unless it used a mooring point. [[CStarSystem::ProcessDockQueue]] lands a player's ship at a mooring point too, if it belongs to a base. A station that loses a collision group forgets its queued ships.

:::excerpt CSrvEqObj::ProcessDockQueue
from: for \(const DockRequest& request : arrived\)
to: GetOwnerSystem\(\)->QueueDock
:::

## Landing notification

As the system processes its docking queue, each [[CObserver]] stops tracking the landed ship. [[CObserver::OnObjectLanded]] sends the landing notification and autosaves the character when the player's own ship lands in multiplayer.

:::excerpt CObserver::OnObjectLanded
from: ServerLandInfo wire;
to: SendServerLand
:::

## Client base transition

[[IClientImpl::SendServerLand]] identifies the ship and dock. For the player's ship, [[SetDockedBase]] stores the base. The player stays in space until the landing action ends: [[CAction_Land::Update]] calls [[SetPendingLandBase]], and the next frame of [[CSpaceApp::Update]] changes the client to `CLIENT_STATE_BASE`, in which it leaves space and loads the base rooms.

:::excerpt IClientImpl::SendServerLand
from: // The base of the player is known
to: ship->SetOwnerPlayer
:::

## Server base transition

Entering the base location, the client calls `BaseEnter`. [[Server::IServerImpl::BaseEnter]] records the base, loads its rooms through the base database and dispatches `BASE_ENTER`, which Content's base support and mission scripts react to.

:::excerpt Server::IServerImpl::BaseEnter
from: slot.CurrentBase = baseID;
to: BASE_ENTER>\(baseEvent\);
:::
