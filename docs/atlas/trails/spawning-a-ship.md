---
title: A ship spawns on the server and appears on a client
summary: An encounter in Content plans NPC ships, Server.dll creates the ship object, a player's observer sends CREATESHIP when the ship comes into view, and the client builds its own copy.
icon: ship
subjects: [ships, random-missions-and-population, network-and-server]
---
Ships exist on the server first. Content.dll decides that a ship should exist, Server.dll creates it inside a star system, and each player's observer sends it to that player's client when the player can see it. The client then builds a second object from the same archetype and loadout.

## An encounter decides to spawn

Zone population in Content picks an encounter for a zone. [[EncounterParameters::Spawn]] checks the archetypes and the density limits, builds one block of parameters per ship of the formation and asks the system to create them, either in space or launching from a dock.

:::excerpt EncounterParameters::Spawn
from: std::list<CContentNpcShipParams> blocks;
to: system->CreateNpcShips\(&blocks, 0, &ships\);
:::

## Content makes its own ship record

[[CSystemInfo::CreateNpcShip]] queues a ship that launches from a dock; any other becomes a [[CContentNpcShip]] in the system's list of space objects, announced to Content's controllers with `NPC_SHIP_CREATED`.

:::excerpt CSystemInfo::CreateNpcShip
from: // The ship takes System from the block.
to: NPC_SHIP_CREATED
:::

## The NPC asks Server.dll for a ship

The [[CContentNpcShip]] constructor fills a `pub::SpaceObj::ShipInfo` with archetype, loadout, position, costume, reputation and voice, and calls [[pub::SpaceObj::Create]]. It then sets the pilot's personality.

:::excerpt CContentNpcShip::CContentNpcShip
from: info.ShipArchID = GetShipArchID\(\);
to: info.ControllerID = GetControllerID\(\);
:::

## Server.dll checks the request and allocates an id

[[pub::SpaceObj::Create]] refuses an unknown archetype and leaves out an unknown loadout. It builds the equipment list, allocates an object id and hands the request to the star system.

:::excerpt src/Game/Server/Space/PubSpace.cpp
from: SubObjectID::EquipIDMaker equipIDs;
to: system->CreateShip\(request\);
:::

## The star system creates the objects

[[CStarSystem::CreateShip]] makes a [[CSrvShip]], the server's wrapper from the [server object tree](#/tree/server-objects), and the [[CShip]] of Common.dll from the archetype. The create parameters carry the id, owner, position, orientation, velocity, costume and voice.

:::excerpt CStarSystem::CreateShip
from: Archetype::CShipArchetype\* const arch = Archetype::GetShip
to: parms.Velocity = copy.Velocity;
:::

## The loadout becomes equipment

The loadout's items and the request's extra equipment go into the parameters together with the collision groups, and [[CShip::Init]] builds the ship: equipment, guns that need no ammunition switched on, thrust power from the power plants, steering and docking points.

:::excerpt CStarSystem::CreateShip
from: CopyLoadout\(parms.Equipment
to: cs->Init\(parms\);
:::

## The ship enters the system

The wrapper enters the system and joins its list of ships. Every player's [[CObserver]] in the system but the owner hears of the new ship through `CreateShipForPlayer`, which starts tracking it.

:::excerpt CStarSystem::CreateShip
from: wrapper->EnterSystem\(this, nullptr\);
to: view.CreateShipForPlayer
:::

## The observer sends it when it comes into view

In multiplayer [[CObserver::Update]] walks the tracked objects the client does not have yet. For a ship the player can see it fills a [[CShipCreateInfo]] from the [[CShip]] and sends `CREATESHIP`, followed by the ship's targets.

:::excerpt CObserver::Update
from: // CREATESHIP: the CShipCreateInfo filled
to: SendShipTargets\(playerID, ship\);
:::

## The record becomes a packet

On the server `IClient` is RemoteClient.dll. [[CClientImpl::SendServerCreateShip]] packs the record into a `CServerCreateShipPacket`, with the reputation group's names and attitude outside single player.

:::excerpt CClientImpl::SendServerCreateShip
from: CServerCreateShipPacket\* packet = nullptr;
to: packet->GroupID
:::

## The client decodes the packet

In the client RemoteServer.dll receives the packet, reads it back into a [[CShipCreateInfo]], sets the names and attitude of the ship's reputation group and calls the game's `IClient`.

:::excerpt RPCHandleServerPacket
from: static CShipCreateInfo gCreateShipInfo;
to: client->SendServerCreateShip
:::

## The client builds its game object

[[IClientImpl::SendServerCreateShip]] makes a [[CClientShipGameobj]]. In single player the CObject already exists in the shared object database and is found by id; in multiplayer [[MultiplayerCreateShip]] creates it. The companion meshes are loaded and the object is registered.

:::excerpt IClientImpl::SendServerCreateShip
from: CClientShipGameobj\* const go = new CClientShipGameobj\(\);
to: ClientObjDB_RegisterGameobj\(go, false\);
:::

## The client's ship runs the same Init

[[MultiplayerCreateShip]] fills the same `CShip::CreateParms` from the record and calls [[CShip::Init]], the code the server ran. `PhySys::RCBegin` starts the remote physics that follow the server's updates.

:::excerpt MultiplayerCreateShip
from: parms.Equipment = equipment;
to: return true;
:::
