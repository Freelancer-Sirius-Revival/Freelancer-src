---
title: Equipment classes
summary: CEquip subclasses represent mounted and internal equipment. Engines and thrusters also control ship motion.
icon: gun
root: CEquip
subjects: [equipment-and-weapons, projectiles-damage-and-shields]
---
External equipment uses a hardpoint. Attached items also have their own model. Internal equipment has no model or hardpoint. Engines and thrusters are also physics controllers. Each class has a corresponding [archetype](#/tree/archetypes).

## Classes
- [[CEquip]] (class): tracks ID, owner, archetype, hit points and activation and destruction flags.
- [[CExternalEquip]] (gun): adds the hardpoint name and its connection on the owner's model.
- [[CAttachedEquip]] (gun): adds an engine instance of its own, attached to the hardpoint with or without physics.
- [[CECargoPod]] (cargo): a cargo pod on the hull.
- [[CECloakingDevice]] (effect): animates the transition into and out of cloak and reports progress as a percentage.
- [[CELauncher]] (gun): adds up to eight barrels, the projectile archetype and the refire timer.
- [[CECounterMeasureDropper]] (missile): drops countermeasures.
- [[CEGun]] (gun): adds the turret joints and, for a lock seeker, the lock on a target.
- [[CEMineDropper]] (missile): drops mines.
- [[CEShield]] (shield): combines generator hit points, goes offline below a threshold and returns after the rebuild delay.
- [[CEShieldGenerator]] (shield): adds its capacity to the linked shield and recharges it from the owner's power.
- [[CEThruster]] (thruster): a physics controller that pushes the ship along its axis while active.
- [[CEAttachedFX]] (effect): an effect on a hardpoint.
- [[CELightEquip]] (effect): a running light on a hardpoint.
- [[CInternalEquip]] (cargo): the base of equipment inside the hull, without a hardpoint.
- [[CEArmor]] (shield): scales hull hit points using `hit_pts_scale` from the armour archetype.
- [[CECargo]] (cargo): a stack of a commodity or item in the hold.
- [[CEEngine]] (engine): a physics controller that applies thrust each step, with cruise.
- [[CEInternalFX]] (effect): a looping sound or an animation of the owner, such as the rumble of a station.
- [[CEPower]] (engine): recharges the ship's power and thrust capacitor.
- [[CERepairDroid]] (class): a repair droid with hit points of its own.
- [[CEScanner]] (ai): stores nearby contacts and the last cargo scan.
- [[CETractor]] (loot): assigns one tractor arm to each towed item.
- [[CETradeLaneEquip]] (lane): the equipment of a trade lane ring, which defines the effects of a ship in the lane.
