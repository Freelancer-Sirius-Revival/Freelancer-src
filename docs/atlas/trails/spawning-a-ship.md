---
title: NPC ship creation and replication
summary: Content plans the encounter, Server.dll creates the ship and clients receive CREATESHIP when it enters view.
icon: ship
subjects: [ships, random-missions-and-population, network-and-server]
---
Server.dll creates the NPC ship in its star system. When the ship enters a player's view, the observer sends the client enough data to recreate it with the same archetype and loadout.

## Encounter spawn decision

Content.dll selects an encounter for the zone. [[EncounterParameters::Spawn]] checks ship archetypes and density limits. [[EncounterParameters::CreateFormationShips]] prepares parameters for each ship in the formation and requests either a space spawn or a dock launch.

:::excerpt EncounterParameters::CreateFormationShips
from: std::list<ContentNpcShipParams> blocks;
to: system->CreateNpcShips\(&blocks, 0, &ships\);
:::

## Content ship record

[[CSystemInfo::CreateNpcShip]] queues ships awaiting a dock launch. Otherwise it adds a [[CContentNpcShip]] to the system's object list and sends `NPC_SHIP_CREATED` to Content's controllers.

:::excerpt CSystemInfo::CreateNpcShip
from: ContentNpcShipParams copy\(\*params\);
to: NPC_SHIP_CREATED
:::

## NPC creation request

The [[CContentNpcShip]] constructor fills a `pub::SpaceObj::ShipInfo` with archetype, loadout, position, costume, reputation and voice, and calls [[pub::SpaceObj::Create]]. It then sets the pilot's personality.

:::excerpt CContentNpcShip::CContentNpcShip
from: info.ShipArchID = GetShipArchID\(\);
to: info.ControllerID = GetControllerID\(\);
:::

## Request validation and ID allocation

[[pub::SpaceObj::Create]] rejects unknown archetypes and skips unknown loadouts. It builds the equipment list, allocates an object ID and sends the request to the star system.

:::excerpt src/Game/Server/Space/PubSpace.cpp
from: SubObjectID::EquipIDMaker equipIDs;
to: system->CreateShip\(request\);
:::

## System object creation

[[CStarSystem::CreateShip]] creates a [[CShip]] from the archetype and a [[CSrvShip]] wrapper in the [server object tree](#/tree/server-objects). Creation parameters include the ID, owner, position, orientation, velocity, costume and voice.

:::excerpt CStarSystem::CreateShip
from: Archetype::CShipArchetype\* const arch = Archetype::GetShip
to: parms.Velocity = copy.Velocity;
:::

## Equipment installation

The server combines the loadout, extra equipment and collision groups in the creation parameters. [[CShip::Init]] installs equipment, enables guns that require no ammunition, calculates thrust power from the power plants and initialises steering and docking points.

:::excerpt CStarSystem::CreateShip
from: CopyLoadout\(parms.Equipment
to: cs->Init\(parms\);
:::

## System registration

The wrapper enters the system and joins its list of ships. For each other player in the system, `CreateShipForPlayer` starts tracking the ship through that player's [[CObserver]].

:::excerpt CStarSystem::CreateShip
from: wrapper->EnterSystem\(this, nullptr\);
to: view.CreateShipForPlayer
:::

## Observer visibility check

In multiplayer, [[CObserver::Update]] checks tracked objects that the client has yet to receive. When a ship enters view, [[CObserver::SendObjectCreation]] builds a [[CShipCreateInfo]] from the [[CShip]] and sends `CREATESHIP`, followed by the ship's targets.

:::excerpt CObserver::SendObjectCreation
from: else if \(IsObjectClass\(raw, CObject::CLASS_SHIP\)\)
to: SendShipTargets\(playerID, ship\);
:::

## CREATESHIP serialisation

RemoteClient.dll implements `IClient` on the multiplayer server. [[CClientImpl::SendServerCreateShip]] packs the record into a `CServerCreateShipPacket` with the reputation group's names and attitude.

:::excerpt CClientImpl::SendServerCreateShip
from: CServerCreateShipPacket\* packet = new CServerCreateShipPacket;
to: packet->GroupID
:::

## Client packet decoding

On the client, [[HandleServerCreateShip]] in remoteserver.dll decodes the packet into a [[CShipCreateInfo]], sets the reputation group's names and attitude, then calls the game's `IClient`.

:::excerpt HandleServerCreateShip
from: CShipCreateInfo createInfo;
to: client->SendServerCreateShip
:::

## Client object creation

[[IClientImpl::SendServerCreateShip]] creates a [[CClientShipGameobj]] over the `CObject`, which single player looks up by ID in the shared database and multiplayer creates in [[MultiplayerCreateShip]]. The client then loads the companion meshes and registers the object.

:::excerpt IClientImpl::SendServerCreateShip
from: CClientShipGameobj\* const go = new CClientShipGameobj\(\);
to: ClientObjDB_RegisterGameobj\(go, false\);
:::

## Shared ship initialisation

[[MultiplayerCreateShip]] reconstructs `CShip::CreateParms` from the record and calls the same [[CShip::Init]] method as the server. `PhySys::RCBegin` starts the local simulation that follows server updates.

:::excerpt MultiplayerCreateShip
from: parms.Equipment = equipment;
to: return true;
:::
