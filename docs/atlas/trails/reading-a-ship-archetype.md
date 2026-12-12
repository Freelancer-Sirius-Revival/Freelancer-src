---
title: Ship archetype loading
summary: The ship loader reads shiparch.ini and indexes archetypes by nickname ID.
icon: data
subjects: [data-files-and-archetypes, ships]
---
Each `[Ship]` section in `DATA/SHIPS/shiparch.ini` defines a shared archetype for all ships of that type.

## Data files in freelancer.ini

At start-up the client's [[InitializeEngine]] calls [[DataConfig::Startup]] with the path of `freelancer.ini` and the client's companion factory; the server calls it without a factory. Startup walks the `[Data]` section, and each key names a loader.

:::excerpt DataConfig::Startup
from: INIReader reader;
to: \} while
:::

## Ship loader dispatch

The `ships` key of `[Data]` resolves the file below the data folder and calls [[Archetype::LoadShips]]; a file that adds nothing is reported in the log.

:::excerpt DispatchDataValue
from: else if \(reader.IsValue\("ships"\)\)
to: \}\s*$
:::

## Text and binary INI input

[[INIReader::Open]] maps the file. A file that starts with the BINI magic is read as binary ini; any other file is read as text. Both forms answer the same calls, so no loader knows which one it reads.

:::excerpt INIReader::Open
from: FileMap temp;
to: return true;
:::

## Section iteration

[[Archetype::LoadShips]] reads one header after the other. A `[Ship]` section gets a new [[Archetype::CShipArchetype]] and, on the client, a companion from the factory; `[CollisionGroup]`, `[LOD]`, `[Simple]` and `[Explosion]` sections that follow belong to the last ship.

:::excerpt Archetype::LoadShips
from: if \(reader.IsHeader\("Ship"\)\)
to: delete record;
:::

## Section values

`ReadShipValues` reads key after key. `inherit` copies the values of a ship read earlier; every other key goes to the archetype's `Read`.

:::excerpt ReadShipValues
from: while \(reader.ReadValue\(\)\)
to: continue;\s*$
:::

## Class-specific keys

[[Archetype::CShipArchetype::Read]] asks its base classes first and then tests its own keys: bay door animation, hard points of the bay and tractor, exhaust nozzles and hold size, then drag, steering torque, nudge and strafe force. [[INIReader::IsValue]] compares the key name without case.

:::excerpt Archetype::CShipArchetype::Read
from: if \(CEqObjArchetype::Read\(reader\)\)
to: HoldSize = reader.GetValueFloat
:::

## Shared archetype keys

[[Archetype::CRootArchetype::Read]] reads the keys every archetype has: the nickname, turned into an id by [[CreateID]], the model file, the type, and the ids of its name and infocard in the resource DLLs; hit points, mass and the rest follow. A key no class takes goes to the client companion.

:::excerpt Archetype::CRootArchetype::Read
from: if \(reader.IsValue\("nickname"\)\)
to: IDsInfo = reader.GetValueInt
:::

## Client rendering keys

On the client the factory's [[Archetype::CCliObjFactoryArchetype::Create]] makes a [[Archetype::CCliShipArchetype]] for a ship. It reads the keys only the client needs, such as sounds and the cockpit file.

:::excerpt Archetype::CCliShipArchetype::Read
from: if \(CCliObjArchetype::Read\(reader\)\)
to: CockpitINI.Value
:::

## Ship database registration

`g_ShipDB.Insert` files the record under its nickname id; [[Archetype::ArchDB::Insert]] refuses a section without a nickname and a duplicate, which only a reload may redefine. The companion is bound to the record that was kept.

:::excerpt Archetype::LoadShips
from: ReadShipValues\(reader, record, companion\);
to: current = record;
:::

## Archetype lookup by ID

Code that creates a ship looks the archetype up with [[Archetype::GetShip]] and the nickname id, as `CStarSystem::CreateShip` and the client's create handler do.

:::excerpt Archetype::GetShip
:::

## Lazy model loading

`Load` before `Create` loads the model named by `DA_archetype` and, for a model that is not a sphere, the collision surfaces from the `.sur` file of the same name. A counter keeps the model while objects use it.

:::excerpt Archetype::CRootArchetype::Load
from: const char\* path = DAArchetype.Value;
to: loaded = true;
:::
