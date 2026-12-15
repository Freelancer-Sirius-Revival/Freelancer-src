---
title: Ship archetype loading
summary: The ship loader reads shiparch.ini and indexes archetypes by nickname ID.
icon: data
subjects: [data-files-and-archetypes, ships]
---
Each `[Ship]` section in `DATA/SHIPS/shiparch.ini` defines a shared archetype for all ships of that type.

## Data files in freelancer.ini

The client calls [[DataConfig::Startup]] from [[InitializeEngine]] with the path to `freelancer.ini` and a factory for client companion objects. The server omits the factory. Each key in `[Data]` selects a loader.

:::excerpt DataConfig::Startup
from: INIReader reader;
to: \} while
:::

## Ship loader dispatch

For each `ships` entry in `[Data]`, the loader resolves the path relative to the data folder and calls [[Archetype::LoadShips]]. It logs files that add no records.

:::excerpt DispatchDataValue
from: else if \(reader.IsValue\("ships"\)\)
to: \}\s*$
:::

## Text and binary INI input

[[INIReader::Open]] maps the file and checks for the BINI signature. It reads matching files as binary INI and all others as text. Both formats use the same reader interface.

:::excerpt INIReader::Open
from: FileMap temp;
to: return true;
:::

## Ship and child sections

[[Archetype::LoadShips]] creates an [[Archetype::CShipArchetype]] for each `[Ship]` section. On the client, the factory also creates a companion object. Subsequent `[CollisionGroup]`, `[LOD]`, `[Simple]` and `[Explosion]` sections belong to that ship.

:::excerpt Archetype::LoadShips
from: if \(reader.IsHeader\("Ship"\)\)
to: delete record;
:::

## Inheritance and overrides

`ReadShipValues` processes keys in order. The `inherit` key copies values from a previously loaded ship. The archetype's `Read` method handles the remaining keys.

:::excerpt ReadShipValues
from: while \(reader.ReadValue\(\)\)
to: continue;\s*$
:::

## Ship handling and hardpoints

[[Archetype::CShipArchetype::Read]] delegates shared keys to its base classes. It then reads the bay door animation, bay and tractor hardpoints, exhaust nozzles, hold size, drag, steering torque, nudge and strafe force. [[INIReader::IsValue]] compares names case-insensitively.

:::excerpt Archetype::CShipArchetype::Read
from: if \(CEqObjArchetype::Read\(reader\)\)
to: HoldSize = reader.GetValueFloat
:::

## Shared archetype keys

[[Archetype::CRootArchetype::Read]] reads the nickname, model file, type, resource IDs for the name and infocard, hit points, mass and other shared values. [[CreateID]] converts the nickname to an ID. The client companion receives any unrecognized keys.

:::excerpt Archetype::CRootArchetype::Read
from: if \(reader.IsValue\("nickname"\)\)
to: IDsInfo = reader.GetValueInt
:::

## Cockpit and sound settings

[[Archetype::CCliObjFactoryArchetype::Create]] creates an [[Archetype::CCliShipArchetype]] to read client-specific keys such as sounds and the cockpit file.

:::excerpt Archetype::CCliShipArchetype::Read
from: if \(CCliObjArchetype::Read\(reader\)\)
to: CockpitINI.Value
:::

## Ship database registration

`g_ShipDB.Insert` indexes the record by nickname ID. [[Archetype::ArchDB::Insert]] rejects missing nicknames and allows duplicates only during a reload. The companion attaches to the retained record.

:::excerpt Archetype::LoadShips
from: ReadShipValues\(reader, record, companion\);
to: current = record;
:::

## Archetype lookup by ID

Both `CStarSystem::CreateShip` and the client creation handler pass the nickname ID to [[Archetype::GetShip]] to retrieve the archetype.

:::excerpt Archetype::GetShip
:::

## Lazy model loading

Before `Create`, `Load` reads the model specified by `DA_archetype`. For non-spherical models it also loads collision surfaces from the matching `.sur` file. A reference count keeps the model loaded while objects use it.

:::excerpt Archetype::CRootArchetype::Load
from: const char\* path = DAArchetype.Value;
to: loaded = true;
:::
