---
title: Equipment and weapons
summary: Equipment archetypes, mounting, engines, shields and launcher behaviour.
icon: gun
order: 2
guides: [ship-anatomy, engine-and-light-upgrades]
---
The ship's [[EquipManager]] stores each item as a [[CEquip]] instance created from an equipment archetype. Guns, shields and thrusters attach to external hardpoints. The engine, power plant and cargo are internal equipment without a hardpoint. The server attaches a listener such as [[CSrvGun]] to each item. The client adds a visual effect wrapper such as [[CCliGunFX]].

## Entry points
- [[CEquip]]: base class with item ID, owner, hit points and active state.
- [[EquipManager]]: creates items, looks them up by ID and iterates by type.
- [[CELauncher]]: shared checks for guns and droppers, including refire delay, power and ammunition.
- [[CEGun]]: the gun with its turret joint, muzzle cone and target point.
- [[Archetype::CGunArchetype]]: the values of a `[Gun]` section.
- [[EquipDesc]]: equipment or cargo record in saves and packets.
- [[CSrvGun]]: server simulation of shots and guided munitions.
- [[CCliGunFX]]: client rendering of muzzle effects and projectiles.
- [[Loadout::Get]]: looks up starting equipment for ships and solars.

## Modules
- Common: the equipment classes in `src/Game/Common/Equipment` and their archetypes in `src/Game/Common/Archetypes`.
- Server: the server equipment listeners in [[src/Game/Server/Space/ServerEquip.cpp]].
- Freelancer: the effect wrappers in [[src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp]] and [[src/Freelancer/Client/Space/Effects/CliLauncher.cpp]].
- RemoteClient: the packet codecs for equipment records, which it shares with RemoteServer ([[src/Network/RemoteCommon/EquipmentCodecs.cpp]]).

## Data files
- DATA/EQUIPMENT/weapon_equip.ini [Gun] [Munition] [Motor] [MineDropper] [CloakingDevice]: guns, their rounds, missile motors, mine droppers and cloaks.
- DATA/EQUIPMENT/engine_equip.ini [Engine]: engine thrust, drag and cruise charge time.
- DATA/EQUIPMENT/light_equip.ini [Light]: running light colours, bulb size and glow.
- DATA/EQUIPMENT/st_equip.ini [ShieldGenerator] [Thruster]: shield generators and thrusters.
- DATA/EQUIPMENT/misc_equip.ini [Power] [Scanner] [Tractor] [CounterMeasureDropper]: power plants, scanners, tractor beams and countermeasure droppers.
- DATA/EQUIPMENT/select_equip.ini [Armor] [CargoPod] [Shield]: armour upgrades, cargo pods and the shield sub-objects.
- DATA/SHIPS/loadouts.ini [Loadout]: equipment assignments by hardpoint.
