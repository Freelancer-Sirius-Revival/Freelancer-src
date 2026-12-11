---
title: The behavior tree of the AI
summary: CBehavior and the behaviors IBehaviorManager switches between: flying to points, docking, formation, the combat runs and the evasions.
icon: ai
root: CBehavior
subjects: [ai-and-npcs, flight-and-docking]
---
A ship's [[IBehaviorManager]] runs one behavior at a time and forwards its per-tick commands to it. Most behaviors combine small "ideas" (move, face, afterburner, dodge) and take their numbers from the pilot's personality.

## Classes
- [[CBehavior]] (ai): the root: the interface the manager forwards its commands to, the owner and the manager it works for.
- [[CBaseFollowerBehavior]] (fleet): adds station keeping relative to a watched leader; the subclasses give the offset.
- [[CFollowBehavior]] (fleet): follows a leader at a set distance, steering to intercept when it falls behind.
- [[CFormationBehavior]] (fleet): holds the ship in its slot of the leader's formation.
- [[CBuzzBehavior]] (gun): head-toward and pass-by runs at a target, in the style the personality weighs.
- [[CCruiseBehavior]] (cruise): switches the cruise engine on and off.
- [[CDelayBehavior]] (ai): waits a set time, then finishes the directive.
- [[CDockBehavior]] (dock): the dock state machine: approach, request, reply and the moves onto the dock point or into a lane.
- [[CDrasticEvadeBehavior]] (thruster): a timed emergency move: a nudge along an offset or full reverse thrust.
- [[CEvadeBehavior]] (shield): picks a dodge, a break-away or a missile dodge each tick.
- [[CFaceBehavior]] (ai): turns the ship toward an object, a point or an orientation, with the engine-kill turn.
- [[CFleeBehavior]] (cruise): breaks off and runs to a point or a dock, and decides whether to flee at all.
- [[CGotoBehavior]] (cruise): flies to a point or an object, with spline moves and the proximity watcher.
- [[CFreeFlightBehavior]] (cruise): a goto without a destination, steered from outside: the player's free flight.
- [[CGuideBehavior]] (mission): leads the player along a course and waits for the escort.
- [[CIdleBehavior]] (ai): holds the ship idle.
- [[CInstantTradeLaneBehavior]] (lane): puts an NPC ship into a lane at the entrance ring and out at the exit.
- [[CLargeShipBehavior]] (ship): movement of capital ships, clear of the other ships' spheres.
- [[CLaunchBehavior]] (dock): the fly-out after launching from a base, with shields down and a time limit.
- [[CLootBehavior]] (loot): flies to the nearest loot that no other ship has claimed and collects it.
- [[CNullBehavior]] (ai): the placeholder when a ship has nothing to run.
- [[CStrafeBehavior]] (gun): attack runs that veer off to a strafe point and come back.
- [[CTrailBehavior]] (ai): tails a target at a set distance, matching its throttle.
