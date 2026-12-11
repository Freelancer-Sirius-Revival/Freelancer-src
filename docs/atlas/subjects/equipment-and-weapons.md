---
title: Equipment and weapons
summary: Guns, launchers, engines, shields and the rest of the equipment a ship mounts, from archetype to the firing code on both sides.
icon: gun
order: 2
guides: [ship-anatomy]
---
Everything a ship carries is equipment: a [[CEquip]] created from an equipment archetype and held by the object's [[EquipManager]]. External equipment sits on a hardpoint (guns, shields, thrusters); internal equipment lives inside the hull (engine, power plant, cargo). The server gives each piece a listener such as [[CSrvGun]], the client an effect wrapper such as [[CCliGunFX]].

## Start here
- [[CEquip]]: the base of all equipment: id, owner, hit points, active state.
- [[EquipManager]]: the list of an object's equipment: creation, lookup by id and traversal by type.
- [[CELauncher]]: the launcher that guns and droppers share: refire delay, power and ammunition checks.
- [[CEGun]]: the gun with its turret joint, muzzle cone and target point.
- [[Archetype::CGunArchetype]]: the values of a `[Gun]` section.
- [[EquipDesc]]: the description of one item of equipment or cargo, as saves and packets carry it.
- [[CSrvGun]]: the server's gun: firing, launching rounds and guided munitions.
- [[CCliGunFX]]: the client's gun: muzzle effects and the rounds the client draws.
- [[Loadout::Get]]: the loadouts that give ships and solars their starting equipment.

## Where it lives
- Common: the equipment classes in `src/Game/Common/Equipment` and their archetypes in `src/Game/Common/Archetypes`.
- Server: the server equipment listeners in [[src/Game/Server/Space/ServerEquip.cpp]].
- Freelancer: the effect wrappers in [[src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp]] and [[src/Freelancer/Client/Space/Effects/CliLauncher.cpp]].
- RemoteClient: the codecs of equipment records in the shared packet code.

## Data files
- DATA/EQUIPMENT/weapon_equip.ini [Gun] [Munition] [Motor] [MineDropper] [CloakingDevice]: guns, their rounds, missile motors, mine droppers and cloaks.
- DATA/EQUIPMENT/engine_equip.ini [Engine]: engines, with their cruise values.
- DATA/EQUIPMENT/st_equip.ini [ShieldGenerator] [Thruster]: shield generators and thrusters.
- DATA/EQUIPMENT/misc_equip.ini [Power] [Scanner] [Tractor] [CounterMeasureDropper]: power plants, scanners, tractor beams and countermeasure droppers.
- DATA/EQUIPMENT/select_equip.ini [Armor] [CargoPod] [Shield]: armor upgrades, cargo pods and the shield sub-objects.
- DATA/SHIPS/loadouts.ini [Loadout]: which equipment sits on which hardpoint.
