---
title: Archetype classes
summary: Common.dll maps INI section names to archetype classes derived from CRootArchetype.
icon: data
root: Archetype::CRootArchetype
subjects: [data-files-and-archetypes, equipment-and-weapons]
---
The loader selects a class by INI section name. All objects created from that section share one archetype. The client adds a companion object for models and sounds.

## Classes
- [[Archetype::CRootArchetype]] (data): handles shared keys such as nickname, model, type, names, hit points, mass and explosion. Loads models and collision surfaces.
- [[Archetype::CAsteroidArchetype]] (physics): adds a detection radius, an explosion offset and a recharge time.
- [[Archetype::CDynamicAsteroidArchetype]] (physics): an asteroid object type with no values of its own.
- [[Archetype::CEqObjArchetype]] (station): adds collision groups, shield links, fuses and docking spheres.
- [[Archetype::CShipArchetype]] (ship): adds the handling values, hold size, bay and nozzles, and the ship's voice data.
- [[Archetype::CSolarArchetype]] (station): adds destructibility, solar radius, toughness, open animation and loadout.
- [[Archetype::CEquipmentArchetype]] (cargo): adds volume, units per container and whether it can be looted.
- [[Archetype::CArmorArchetype]] (shield): adds the hit point scale of the hull.
- [[Archetype::CAttachedEquipmentArchetype]] (gun): adds the separation explosion, debris, child hardpoint and toughness for mounted equipment.
- [[Archetype::CCargoPodArchetype]] (cargo): a cargo pod, with no values of its own.
- [[Archetype::CCloakingDeviceArchetype]] (effect): adds power use, cloak in and out times and their effects.
- [[Archetype::CLauncherArchetype]] (gun): adds damage per fire, power use, refire delay, muzzle velocity and the projectile.
- [[Archetype::CCounterMeasureDropperArchetype]] (missile): adds the range at which AI ships use it.
- [[Archetype::CGunArchetype]] (gun): adds dispersion, turn rate, turret limits and the hardpoint types it fits.
- [[Archetype::CMineDropperArchetype]] (missile): a mine dropper, with no values of its own.
- [[Archetype::CShieldArchetype]] (shield): the shield sub-object, with no values of its own.
- [[Archetype::CShieldGeneratorArchetype]] (shield): adds shield type, regeneration, capacity, power draw and the offline threshold and rebuild time.
- [[Archetype::CThrusterArchetype]] (thruster): adds power use and maximum thrust.
- [[Archetype::CAttachedFXEquipArchetype]] (effect): attached effect equipment, with its own class type only.
- [[Archetype::CCommodityArchetype]] (economy): adds the decay rate and the loot and pod appearances.
- [[Archetype::CEngineArchetype]] (engine): adds thrust, drag, power draw, cruise power and cruise charge time.
- [[Archetype::CInternalFXEquipArchetype]] (effect): adds a use animation.
- [[Archetype::CLightArchetype]] (effect): adds whether the light is always on or a docking light.
- [[Archetype::CLootCrateArchetype]] (loot): a loot crate, with its own class type only.
- [[Archetype::CPowerArchetype]] (engine): sets capacity and charge rate for both the power plant and the thrust capacitor.
- [[Archetype::CProjectileArchetype]] (missile): adds lifetime, owner-safe time, whether it needs ammunition and the loot appearance.
- [[Archetype::CCounterMeasureArchetype]] (missile): adds drag, range and the chance to divert a missile.
- [[Archetype::CMineArchetype]] (missile): adds drag, detonation and seek distance, acceleration and top speed.
- [[Archetype::CMunitionArchetype]] (missile): adds hull and energy damage, weapon type, motor, seeker and lock values.
- [[Archetype::CRepairDroidArchetype]] (class): adds the repair rate.
- [[Archetype::CRepairKitArchetype]] (class): a repair kit, with its loot appearance.
- [[Archetype::CScannerArchetype]] (ai): adds the power threshold, radar range and cargo scan range.
- [[Archetype::CShieldBatteryArchetype]] (shield): a shield battery, with its loot appearance.
- [[Archetype::CTractorArchetype]] (loot): adds the beam's maximum length and reach speed.
- [[Archetype::CTradeLaneEquipArchetype]] (lane): trade lane equipment, with its own class type only.
