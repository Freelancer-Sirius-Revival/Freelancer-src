---
title: The archetype tree
summary: CRootArchetype and the archetype classes of Common.dll: one class per kind of ini section, from ships and solars to every kind of equipment and projectile.
icon: data
root: Archetype::CRootArchetype
subjects: [data-files-and-archetypes, equipment-and-weapons]
---
An archetype holds the values of one ini section, shared by every object made from it; the loaders pick the class by the section name. On the client each archetype also has a companion from the client archetype classes that holds models and sounds.

## Classes
- [[Archetype::CRootArchetype]] (data): the keys every archetype has: nickname, model file, type, names, hit points, mass, explosion, and the model and surface load.
- [[Archetype::CAsteroidArchetype]] (physics): adds a detection radius, an explosion offset and a recharge time.
- [[Archetype::CDynamicAsteroidArchetype]] (physics): an asteroid object type with no values of its own.
- [[Archetype::CEqObjArchetype]] (station): adds collision groups, shield links, fuses and docking spheres.
- [[Archetype::CShipArchetype]] (ship): adds the handling values, hold size, bay and nozzles, and the ship's voice data.
- [[Archetype::CSolarArchetype]] (station): adds destructibility, solar radius, toughness, open animation and loadout.
- [[Archetype::CEquipmentArchetype]] (cargo): adds volume, units per container and whether it can be looted.
- [[Archetype::CArmorArchetype]] (shield): adds the hit point scale of the hull.
- [[Archetype::CAttachedEquipmentArchetype]] (gun): adds what equipment on a hardpoint needs: separation explosion, debris, child hardpoint and toughness.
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
- [[Archetype::CPowerArchetype]] (engine): adds capacity, charge rate and the thrust capacitor's capacity and charge rate.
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
