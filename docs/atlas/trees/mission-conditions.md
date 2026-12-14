---
title: Mission script conditions
summary: Each Cnd_ key maps to a CCnd subclass that tests incoming events against one trigger condition.
icon: mission
root: CCnd
subjects: [missions-and-story]
---
Each `[Trigger]` has one condition. [[Trigger::Load]] reads the `Cnd_` key and its arguments, then registers the relevant event types. On activation, most conditions resolve [mission labels](#/tree/mission-objects) to object IDs. [[CMissionScript::DispatchTriggerEvent]] passes matching events to `Matches`. If the test succeeds, the trigger runs its [actions](#/tree/mission-actions).

## Classes
- [[CCnd]] (mission): tracks the owning mission and trigger, handles activation and saved state, and defines `Parse` and `Matches`.
- [[CCndBaseEnter]] (station): detects arrival at a specific base or any base.
- [[CCndBaseExit]] (station): detects departure from a specific base or any base.
- [[CCndCargoScanned]] (cargo): matches one labelled object scanning the cargo of another.
- [[CCndCharSelect]] (pilot): matches the player selecting a character in a room of a base.
- [[CCndCmpToPlane]] (math): matches a labelled ship being inside or outside a plane.
- [[CCndCommComplete]] (sound): matches the end of a comm, optionally from a labelled sender.
- [[CCndDestroyed]] (gun): counts the destroyed objects of a label, by kind of destruction and optional killer, until a number is reached.
- [[CCndDistCircle]] (lane): matches a labelled object crossing the plane of a ring object inside its radius.
- [[CCndDistShip]] (physics): checks the distance between two labelled objects, optionally for a minimum duration.
- [[CCndDistVec]] (physics): tests whether an object stays inside or outside a radius for an optional duration.
- [[CCndDistVecLbl]] (fleet): matches any or all objects of a label being inside or outside a distance of a point.
- [[CCndEncLaunched]] (fleet): matches the launch of a named encounter.
- [[CCndHasMsn]] (mission): matches the player having or not having a mission.
- [[CCndHealthDec]] (shield): matches a labelled object falling below a relative health, optionally from a labelled attacker.
- [[CCndInSpace]] (ship): matches the player being in space or docked.
- [[CCndInTradelane]] (lane): matches a labelled ship being in a trade lane or out of one.
- [[CCndInZone]] (atlas): matches a labelled object being in or out of a zone, or of any zone with given properties.
- [[CCndJumpgateAct]] (dock): matches the activation of a named jump gate.
- [[CCndJumpInComplete]] (dock): matches the player arriving in a system after a jump, or in any system.
- [[CCndLaunchComplete]] (dock): matches a labelled ship finishing its launch, optionally from a named base.
- [[CCndLocEnter]] (station): matches the player entering a room of a base.
- [[CCndLocExit]] (station): matches the player leaving a room of a base.
- [[CCndLootAcquired]] (loot): counts labelled loot pickups by a specified ship until it reaches the required total. Saves preserve the count.
- [[CCndMsnResponse]] (mission): matches the player accepting or rejecting the mission offer.
- [[CCndNpcSystemEnter]] (fleet): matches when every listed ship has entered a system, or any system, after a short delay; the progress is saved.
- [[CCndNpcSystemExit]] (fleet): matches when every listed ship has left a system, or any system; the progress is saved.
- [[CCndPlayerLaunch]] (dock): matches the player launching from a base.
- [[CCndPlayerManeuver]] (thruster): tests a player maneuver, optionally against a labelled target. `inverse` reverses the test.
- [[CCndPopUpDialog]] (ui): matches the player pressing one button of a pop-up dialog.
- [[CCndProjHit]] (missile): counts the hits on a labelled object, optionally from a labelled shooter, until a number is reached.
- [[CCndProjHitShipToLbl]] (missile): counts the hits on any object of a label, optionally from a labelled shooter, until a number is reached.
- [[CCndRTCDone]] (render): matches the end of a named real-time cutscene.
- [[CCndRumorHeard]] (pilot): matches the player hearing a rumor from a character in a room of a base.
- [[CCndSpaceEnter]] (ship): matches the player entering space in a system, or in any system.
- [[CCndSpaceExit]] (ship): matches the player leaving space in a system, or in any system.
- [[CCndSystemEnter]] (atlas): matches the player entering a system, optionally coming from a given one.
- [[CCndSystemExit]] (atlas): matches the player leaving a system, optionally toward a given one.
- [[CCndTetherBroke]] (fleet): checks whether two ships exceed the tether distance for a set time. Saves preserve the tether state.
- [[CCndTimer]] (mission): matches after a number of seconds, optionally counting time on a base; the elapsed time is saved.
- [[CCndTlEntered]] (lane): matches a labelled ship entering a trade lane between two rings.
- [[CCndTlExited]] (lane): matches a labelled ship leaving a trade lane at a ring, or at any ring.
- [[CCndTrue]] (mission): always matches, so its actions run as soon as the trigger is active.
- [[CCndWatchTrigger]] (mission): checks whether another mission trigger reached the specified state.
- [[CCndWatchVibe]] (economy): matches the attitude of one labelled object toward another being below, above or at a value.
