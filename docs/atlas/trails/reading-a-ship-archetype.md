---
title: Ship archetype loading
summary: The ship loader reads shiparch.ini and indexes archetypes by nickname ID.
icon: data
subjects: [data-files-and-archetypes, ships]
---
Each `[Ship]` section in `DATA/SHIPS/shiparch.ini` defines a shared archetype for all ships of that type.

## Data files in freelancer.ini

The client calls [[DataConfig::Startup]] from [[InitializeEngine]] with the path to `freelancer.ini` and a factory for client companion objects, which the server omits. [[ReadDataSections]] passes each key in `[Data]` to its loader.

:::excerpt ReadDataSections
:::

## Ship loader dispatch

For each `ships` entry in `[Data]`, the loader resolves the path relative to the data folder and calls [[Archetype::LoadShips]]. It logs files that add no records.

:::excerpt DispatchDataValue
from: else if \(reader.IsValue\("ships"\)\)
to: \}\s*$
:::

## Text and binary INI input

[[INIReader::Open]] maps the file and reads it as binary INI when it has the BINI signature and as text otherwise. Both formats use the same reader interface.

:::excerpt INIReader::Open
from: FileMap temp;
to: return true;
:::

## Ship and child sections

[[Archetype::LoadShips]] creates an [[Archetype::CShipArchetype]] for each `[Ship]` section and, on the client, a companion object from the factory. Subsequent `[CollisionGroup]` and `[LOD]` sections belong to that ship. `[Simple]` and `[Explosion]` sections define archetypes of their own.

:::excerpt Archetype::LoadShips
from: if \(reader.IsHeader\("Ship"\)\)
to: current = nullptr;
:::

## Inheritance and overrides

`ReadInheritingValues` processes keys in order: `inherit` copies the values of a previously loaded ship, and the archetype's `Read` method reads the remaining keys.

:::excerpt src/Game/Common/Archetypes/ArchetypeLoader.cpp
from: bool ReadInheritingValues
to: Archetype::InheritFrom
:::

## Ship handling and hardpoints

[[Archetype::CShipArchetype::Read]] delegates shared keys to its base classes and then reads the bay door animation, bay and tractor hardpoints, exhaust nozzles, hold size, drag, steering torque, nudge and strafe force. [[INIReader::IsValue]] compares names case-insensitively.

:::excerpt Archetype::CShipArchetype::Read
from: if \(CEqObjArchetype::Read\(reader\)\)
to: HoldSize = reader.GetValueFloat
:::

## Shared archetype keys

[[Archetype::CRootArchetype::Read]] reads the nickname, which [[CreateID]] converts to an ID, the model file, type, resource IDs for the name and infocard, hit points, mass and other shared values. The client companion receives any unrecognised keys.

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

`g_ShipDB.Insert` ([[Archetype::ArchDB::Insert]]) indexes the record by nickname ID, rejects missing nicknames and allows duplicates only during a reload. The companion attaches to the retained record.

:::excerpt Archetype::LoadShips
from: ReadInheritingValues\(reader, record.get\(\), g_ShipDB\);
to: BindInsertedRecord\(current\);
:::

## Archetype lookup by ID

Both `CStarSystem::CreateShip` and the client creation handler pass the nickname ID to [[Archetype::GetShip]] to retrieve the archetype.

:::excerpt Archetype::GetShip
:::

## Lazy model loading

Before `Create`, `Load` reads the model that `DA_archetype` names and, for a non-spherical model, the collision surfaces of the matching `.sur` file. A reference count keeps the model loaded while objects use it.

:::excerpt Archetype::CRootArchetype::Load
from: const char\* path = DAArchetype.Value;
to: InitPhysicalRepresentation
:::
