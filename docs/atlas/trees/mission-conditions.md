---
title: The conditions of the mission script
summary: CCnd and the Cnd_ conditions of a mission ini's [Trigger] sections: one class per key, each listening for controller messages and matching when its test holds.
icon: mission
root: CCnd
subjects: [missions-and-story]
---
Every `[Trigger]` of a script mission has one condition. [[Trigger::Load]] creates it from its `Cnd_` key, lets it parse the rest of the line and adds the controller messages it listens for; [[CMissionScript::DispatchTriggerEvent]] passes each such message to `Matches`, and a match runs the trigger's actions from the [action tree](#/tree/mission-actions). Most classes read labels of the [mission object](#/tree/mission-objects) and resolve them to object ids when the trigger is activated.

## Classes
- [[CCnd]] (mission): the base: the owning mission and trigger, `Parse` and `Matches`, the activation call and the state a save keeps.
- [[CCndBaseEnter]] (station): matches the player entering a base, or any base.
- [[CCndBaseExit]] (station): matches the player leaving a base, or any base.
- [[CCndCargoScanned]] (cargo): matches one labelled object scanning the cargo of another.
- [[CCndCharSelect]] (pilot): matches the player selecting a character in a room of a base.
- [[CCndCmpToPlane]] (math): matches a labelled ship being inside or outside a plane.
- [[CCndCommComplete]] (sound): matches the end of a comm, optionally from a labelled sender.
- [[CCndDestroyed]] (gun): counts the destroyed objects of a label, by kind of destruction and optional killer, until a number is reached.
- [[CCndDistCircle]] (lane): matches a labelled object crossing the plane of a ring object inside its radius.
- [[CCndDistShip]] (physics): matches two labelled objects being inside or outside a distance, optionally only after a time in range.
- [[CCndDistVec]] (physics): matches a labelled object being inside or outside a distance of a point, optionally only after a time in range.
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
- [[CCndLootAcquired]] (loot): counts the pick-ups of a labelled loot by a labelled ship until a number is reached; the count is saved.
- [[CCndMsnResponse]] (mission): matches the player accepting or rejecting the mission offer.
- [[CCndNpcSystemEnter]] (fleet): matches when every listed ship has entered a system, or any system, after a short delay; the progress is saved.
- [[CCndNpcSystemExit]] (fleet): matches when every listed ship has left a system, or any system; the progress is saved.
- [[CCndPlayerLaunch]] (dock): matches the player launching from a base.
- [[CCndPlayerManeuver]] (thruster): matches the player's ship flying a maneuver, optionally at a labelled target, or with `inverse` not flying it.
- [[CCndPopUpDialog]] (ui): matches the player pressing one button of a pop-up dialog.
- [[CCndProjHit]] (missile): counts the hits on a labelled object, optionally from a labelled shooter, until a number is reached.
- [[CCndProjHitShipToLbl]] (missile): counts the hits on any object of a label, optionally from a labelled shooter, until a number is reached.
- [[CCndRTCDone]] (render): matches the end of a named real-time cutscene.
- [[CCndRumorHeard]] (pilot): matches the player hearing a rumor from a character in a room of a base.
- [[CCndSpaceEnter]] (ship): matches the player entering space in a system, or in any system.
- [[CCndSpaceExit]] (ship): matches the player leaving space in a system, or in any system.
- [[CCndSystemEnter]] (atlas): matches the player entering a system, optionally coming from a given one.
- [[CCndSystemExit]] (atlas): matches the player leaving a system, optionally toward a given one.
- [[CCndTetherBroke]] (fleet): matches two tethered ships staying apart beyond a distance for a set time; the tether state is saved.
- [[CCndTimer]] (mission): matches after a number of seconds, optionally counting time on a base; the elapsed time is saved.
- [[CCndTlEntered]] (lane): matches a labelled ship entering a trade lane between two rings.
- [[CCndTlExited]] (lane): matches a labelled ship leaving a trade lane at a ring, or at any ring.
- [[CCndTrue]] (mission): always matches, so its actions run as soon as the trigger is active.
- [[CCndWatchTrigger]] (mission): matches another trigger of the mission reaching a state.
- [[CCndWatchVibe]] (economy): matches the attitude of one labelled object toward another being below, above or at a value.
