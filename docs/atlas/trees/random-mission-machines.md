---
title: Random mission state machines
summary: Random missions use CMessageHandler subclasses to track offers, objectives, ships, solars and loot.
icon: fleet
root: CMessageHandler
subjects: [random-missions-and-population]
---
[[CDestroyMission]] creates a [[CRmVignetteMachine]] for each offer. Three subordinate state machines track ships, solars and loot. They exchange messages through a router, and triggers advance the mission. Offer components supply dialogue and objectives for each stage. See the [mission object hierarchy](#/tree/mission-objects) for the controller behind [[CRandomMissionObject]].

## Classes
- [[CMessageHandler]] (network): registers with the router and sends immediate or delayed messages.
- [[CRmOfferComponent]] (mission): stores dialogue and objectives for one stage and identifies each line's speaker and listener.
- [[CRmShipComponent]] (ship): the hostile and friendly ship groups of an offer, with their objective position.
- [[CRmTargetShipComponent]] (gun): adds how the assassination target's group ends: after a time, a ship count or a health percentage.
- [[CRmSolarComponent]] (station): the solars of an offer, with their objective position.
- [[CStateMachineMessageHandler]] (ai): a state machine that receives messages as state events.
- [[CRmSubMachine]] (mission): adds the id of the runtime machine it reports to.
- [[CRmLootMachine]] (loot): keeps the records of spawned critical loot and reports when it is destroyed, picked up, dropped or lost.
- [[CRmShipMachine]] (ship): keeps the records of spawned ships and reports when a ship, a group or a group's targets are destroyed.
- [[CRmSolarMachine]] (station): keeps the records of spawned solars and reports when one is destroyed.
- [[CRmTrigger]] (mission): adds arming, firing once or again after a delay, and the fired message to its owner.
- [[CRmProximityLeaveTrigger]] (cruise): fires once no player ship of the system is within a radius of a point.
- [[CRmProximityTrigger]] (cruise): fires when a player ship of the system comes within a radius of a point.
- [[CRmShipCountTrigger]] (fleet): fires when the number of surviving hostile ships falls to or below a threshold.
- [[CRmShipHealthTrigger]] (shield): fires when ships of a specified type reach a health threshold.
- [[CRmTimerTrigger]] (mission): fires a number of seconds after it is armed.
- [[CStateMachineGroup]] (ai): adds a list of member machines that it passes each event to, and their removal.
- [[CRandomMissionObject]] (fleet): the mission controller as a machine group, with the mission's players, reputation changes and objectives.
- [[CDestroyMission]] (gun): adds the mission's states, a runtime machine per offer, the reward and the fail reasons.
- [[CRmMachineGroup]] (ai): adds members kept by id, some only until the next state change.
- [[CRmRuntimeMachine]] (mission): manages one offer's three subordinate machines, objectives, initial states and spawns.
- [[CRmVignetteMachine]] (fleet): adds the states of a vignette: pre-battle, target battle, approach, main battle and critical loot.
