---
title: The equipment tree
summary: CEquip and the equipment classes of Common.dll: what sits on a hardpoint, what lives inside the hull, launchers, shields and the controllers among them.
icon: gun
root: CEquip
subjects: [equipment-and-weapons, projectiles-damage-and-shields]
---
Equipment splits by where it sits. External equipment hangs on a hardpoint and attached equipment brings its own model there; internal equipment has no model and lives inside the hull. Engines and thrusters are physics controllers as well. Each class has an archetype in the [archetype tree](#/tree/archetypes).

## Classes
- [[CEquip]] (class): the base: id, owner, archetype, hit points and the active and destroyed state.
- [[CExternalEquip]] (gun): adds the hardpoint name and its connection on the owner's model.
- [[CAttachedEquip]] (gun): adds an engine instance of its own, attached to the hardpoint with or without physics.
- [[CECargoPod]] (cargo): a cargo pod on the hull.
- [[CECloakingDevice]] (effect): the cloak: the fade between visible and cloaked and the percentage other code reads.
- [[CELauncher]] (gun): adds up to eight barrels, the projectile archetype and the refire timer.
- [[CECounterMeasureDropper]] (missile): drops countermeasures.
- [[CEGun]] (gun): adds the turret joints and, for a lock seeker, the lock on a target.
- [[CEMineDropper]] (missile): drops mines.
- [[CEShield]] (shield): the shield itself: hit points from its generators, offline below a threshold, back after a rebuild time.
- [[CEShieldGenerator]] (shield): adds its capacity to the linked shield and recharges it from the owner's power.
- [[CEThruster]] (thruster): a physics controller that pushes the ship along its axis while it works.
- [[CEAttachedFX]] (effect): an effect on a hardpoint.
- [[CELightEquip]] (effect): a running light on a hardpoint.
- [[CInternalEquip]] (cargo): the base of equipment inside the hull, without a hardpoint.
- [[CEArmor]] (shield): armor; it adds nothing but its archetype, whose `hit_pts_scale` scales the hull's hit points.
- [[CECargo]] (cargo): a stack of a commodity or item in the hold.
- [[CEEngine]] (engine): a physics controller that applies thrust each step, with cruise.
- [[CEInternalFX]] (effect): an internal effect, such as the ambient effects of asteroid fields.
- [[CEPower]] (engine): the power plant: recharges the owner's power and the thrust capacitor.
- [[CERepairDroid]] (class): a repair droid with hit points of its own.
- [[CEScanner]] (ai): the scanner: the scan list of nearby objects and the last cargo scan.
- [[CETractor]] (loot): the tractor beam with one arm per towed loot.
- [[CETradeLaneEquip]] (lane): the equipment that lets a ship use trade lanes.
