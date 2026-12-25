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
- [[CCndCmpToPlane]] (math): tests on which side of a plane a labelled ship is.
- [[CCndCommComplete]] (sound): matches the end of a comm, optionally from a labelled sender.
- [[CCndDestroyed]] (gun): counts destroyed objects with a given label. Filters by cause and optionally by killer.
- [[CCndDistCircle]] (lane): matches a labelled object crossing the plane of a ring object inside its radius.
- [[CCndDistShip]] (physics): checks the distance between two labelled objects, optionally for a minimum duration.
- [[CCndDistVec]] (physics): tests whether an object stays inside or outside a radius for an optional duration.
- [[CCndDistVecLbl]] (fleet): checks whether any or all objects with a given label are inside or outside a radius.
- [[CCndEncLaunched]] (fleet): matches the launch of a named encounter.
- [[CCndHasMsn]] (mission): checks whether the player has a mission.
- [[CCndHealthDec]] (shield): fires when an object's health falls below a threshold, optionally requiring a specific attacker.
- [[CCndInSpace]] (ship): tests whether the player is in space or docked.
- [[CCndInTradelane]] (lane): tests whether a ship is travelling in a trade lane.
- [[CCndInZone]] (atlas): tests whether a labelled ship is inside or outside the zones of one kind, such as nebulae or exclusion zones.
- [[CCndJumpgateAct]] (dock): matches the activation of a named jump gate.
- [[CCndJumpInComplete]] (dock): matches the player arriving in a system after a jump, or in any system.
- [[CCndLaunchComplete]] (dock): matches a labelled ship finishing its launch, optionally from a named base.
- [[CCndLocEnter]] (station): detects entry into a base room.
- [[CCndLocExit]] (station): detects departure from a base room.
- [[CCndLootAcquired]] (loot): counts labelled loot pickups by a specified ship until it reaches the required total. Saves preserve the count.
- [[CCndMsnResponse]] (mission): matches the player accepting or rejecting the mission offer.
- [[CCndNpcSystemEnter]] (fleet): fires shortly after all listed ships enter a system. The system ID is optional. Saves retain progress.
- [[CCndNpcSystemExit]] (fleet): fires after all listed ships leave a system. The system ID is optional. Saves retain progress.
- [[CCndPlayerLaunch]] (dock): matches the player launching from a base.
- [[CCndPlayerManeuver]] (thruster): tests a player manoeuvre, optionally against a labelled target. `inverse` reverses the test.
- [[CCndPopUpDialog]] (ui): matches the player pressing one button of a pop-up dialog.
- [[CCndProjHit]] (missile): counts hits on a single target, optionally from a specific shooter.
- [[CCndProjHitShipToLbl]] (missile): counts hits across a labelled group, optionally from a specific shooter.
- [[CCndRTCDone]] (render): matches the end of a named real-time cutscene.
- [[CCndRumorHeard]] (pilot): matches the player hearing a rumour from a character in a room of a base.
- [[CCndSpaceEnter]] (ship): matches the player entering space in a system, or in any system.
- [[CCndSpaceExit]] (ship): matches the player leaving space in a system, or in any system.
- [[CCndSystemEnter]] (atlas): matches the player entering a system, optionally coming from a given one.
- [[CCndSystemExit]] (atlas): matches the player leaving a system, optionally towards a given one.
- [[CCndTetherBroke]] (fleet): checks whether two ships exceed the tether distance for a set time. Saves preserve the tether state.
- [[CCndTimer]] (mission): fires after a delay and can count time spent docked. Saves retain elapsed time.
- [[CCndTlEntered]] (lane): matches a labelled ship entering a trade lane between two rings.
- [[CCndTlExited]] (lane): matches a labelled ship leaving a trade lane at a ring, or at any ring.
- [[CCndTrue]] (mission): always matches, so its actions run as soon as the trigger is active.
- [[CCndWatchTrigger]] (mission): checks whether another mission trigger reached the specified state.
- [[CCndWatchVibe]] (economy): compares one object's attitude towards another with a threshold.
