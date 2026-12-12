---
title: NPC ship creation and replication
summary: Content plans the encounter, Server.dll creates the ship and clients receive CREATESHIP when it enters view.
icon: ship
subjects: [ships, random-missions-and-population, network-and-server]
---
Server.dll creates the NPC ship in its star system. When the ship enters a player's view, the observer sends the client enough data to recreate it with the same archetype and loadout.

## Encounter spawn decision

Zone population in Content picks an encounter for a zone. [[EncounterParameters::Spawn]] checks the archetypes and the density limits, builds one block of parameters per ship of the formation and asks the system to create them, either in space or launching from a dock.

:::excerpt EncounterParameters::Spawn
from: std::list<CContentNpcShipParams> blocks;
to: system->CreateNpcShips\(&blocks, 0, &ships\);
:::

## Content ship record

[[CSystemInfo::CreateNpcShip]] queues a ship that launches from a dock; any other becomes a [[CContentNpcShip]] in the system's list of space objects, announced to Content's controllers with `NPC_SHIP_CREATED`.

:::excerpt CSystemInfo::CreateNpcShip
from: // The ship takes System from the block.
to: NPC_SHIP_CREATED
:::

## NPC creation request

The [[CContentNpcShip]] constructor fills a `pub::SpaceObj::ShipInfo` with archetype, loadout, position, costume, reputation and voice, and calls [[pub::SpaceObj::Create]]. It then sets the pilot's personality.

:::excerpt CContentNpcShip::CContentNpcShip
from: info.ShipArchID = GetShipArchID\(\);
to: info.ControllerID = GetControllerID\(\);
:::

## Request validation and ID allocation

[[pub::SpaceObj::Create]] refuses an unknown archetype and leaves out an unknown loadout. It builds the equipment list, allocates an object id and hands the request to the star system.

:::excerpt src/Game/Server/Space/PubSpace.cpp
from: SubObjectID::EquipIDMaker equipIDs;
to: system->CreateShip\(request\);
:::

## System object creation

[[CStarSystem::CreateShip]] makes a [[CSrvShip]], the server's wrapper from the [server object tree](#/tree/server-objects), and the [[CShip]] of Common.dll from the archetype. The create parameters carry the id, owner, position, orientation, velocity, costume and voice.

:::excerpt CStarSystem::CreateShip
from: Archetype::CShipArchetype\* const arch = Archetype::GetShip
to: parms.Velocity = copy.Velocity;
:::

## Equipment installation

The loadout's items and the request's extra equipment go into the parameters together with the collision groups, and [[CShip::Init]] builds the ship: equipment, guns that need no ammunition switched on, thrust power from the power plants, steering and docking points.

:::excerpt CStarSystem::CreateShip
from: CopyLoadout\(parms.Equipment
to: cs->Init\(parms\);
:::

## System registration

The wrapper enters the system and joins its list of ships. Every player's [[CObserver]] in the system but the owner hears of the new ship through `CreateShipForPlayer`, which starts tracking it.

:::excerpt CStarSystem::CreateShip
from: wrapper->EnterSystem\(this, nullptr\);
to: view.CreateShipForPlayer
:::

## Observer visibility check

In multiplayer [[CObserver::Update]] walks the tracked objects the client does not have yet. For a ship the player can see it fills a [[CShipCreateInfo]] from the [[CShip]] and sends `CREATESHIP`, followed by the ship's targets.

:::excerpt CObserver::Update
from: // CREATESHIP: the CShipCreateInfo filled
to: SendShipTargets\(playerID, ship\);
:::

## CREATESHIP serialization

On the server `IClient` is RemoteClient.dll. [[CClientImpl::SendServerCreateShip]] packs the record into a `CServerCreateShipPacket`, with the reputation group's names and attitude outside single player.

:::excerpt CClientImpl::SendServerCreateShip
from: CServerCreateShipPacket\* packet = nullptr;
to: packet->GroupID
:::

## Client packet decoding

In the client RemoteServer.dll receives the packet, reads it back into a [[CShipCreateInfo]], sets the names and attitude of the ship's reputation group and calls the game's `IClient`.

:::excerpt RPCHandleServerPacket
from: static CShipCreateInfo gCreateShipInfo;
to: client->SendServerCreateShip
:::

## Client object creation

[[IClientImpl::SendServerCreateShip]] makes a [[CClientShipGameobj]]. In single player the CObject already exists in the shared object database and is found by id; in multiplayer [[MultiplayerCreateShip]] creates it. The companion meshes are loaded and the object is registered.

:::excerpt IClientImpl::SendServerCreateShip
from: CClientShipGameobj\* const go = new CClientShipGameobj\(\);
to: ClientObjDB_RegisterGameobj\(go, false\);
:::

## Shared ship initialization

[[MultiplayerCreateShip]] fills the same `CShip::CreateParms` from the record and calls [[CShip::Init]], the code the server ran. `PhySys::RCBegin` starts the remote physics that follow the server's updates.

:::excerpt MultiplayerCreateShip
from: parms.Equipment = equipment;
to: return true;
:::
