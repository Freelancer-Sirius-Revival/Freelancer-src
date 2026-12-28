---
title: AI behaviour classes
summary: IBehaviorManager selects a CBehavior subclass for navigation, docking, formation flight, combat or evasion.
icon: ai
root: CBehavior
subjects: [ai-and-npcs, flight-and-docking]
---
Each tick, the ship's [[IBehaviorManager]] sends commands to one active behaviour. Most behaviours combine smaller actions called ideas (move, face, afterburner, dodge). The pilot's personality sets their parameters.

## Classes
- [[CBehavior]] (ai): receives commands and tracks the ship and behaviour manager.
- [[CBaseFollowerBehavior]] (fleet): holds position relative to a leader. Subclasses specify the offset.
- [[CFollowBehavior]] (fleet): follows a leader at a set distance, steering to intercept when it falls behind.
- [[CFormationBehavior]] (fleet): holds the ship in its slot of the leader's formation.
- [[CBuzzBehavior]] (gun): chooses approach and flyby patterns using weights from the pilot's personality.
- [[CCruiseBehavior]] (cruise): switches the cruise engine on and off.
- [[CDelayBehavior]] (ai): waits a set time, then finishes the directive.
- [[CDockBehavior]] (dock): handles approach, docking requests, responses and final movement to a port or lane.
- [[CDrasticEvadeBehavior]] (thruster): a timed emergency move: a nudge along an offset or full reverse thrust.
- [[CEvadeBehavior]] (shield): picks a dodge, a break-away or a missile dodge each tick.
- [[CFaceBehavior]] (ai): turns the ship towards an object, a point or an orientation, with the engine-kill turn.
- [[CFleeBehavior]] (cruise): decides whether to flee and directs the ship to a point or dock.
- [[CGotoBehavior]] (cruise): flies to a point or an object, with spline moves and the proximity watcher.
- [[CFreeFlightBehavior]] (cruise): allows the player to steer without a fixed destination.
- [[CGuideBehavior]] (mission): leads the player along a course and waits for the escort.
- [[CIdleBehavior]] (ai): holds the ship idle.
- [[CInstantTradeLaneBehavior]] (lane): puts an NPC directly into a lane, skipping the docking approach and acceleration.
- [[CLargeShipBehavior]] (ship): movement of cruisers with a target, clear of the other ships' spheres.
- [[CLaunchBehavior]] (dock): the fly-out after launching from a base, with shields down and a time limit.
- [[CLootBehavior]] (loot): flies to the nearest loot that no other ship has claimed and collects it.
- [[CNullBehavior]] (ai): the initial behaviour of a ship, which does nothing.
- [[CStrafeBehavior]] (gun): attack runs that veer off to a strafe point and come back.
- [[CTrailBehavior]] (ai): tails a target at a set distance, matching its throttle.
