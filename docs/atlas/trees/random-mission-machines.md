---
title: Random mission state machines
summary: CMessageHandler and the state machines a random mission runs as: the mission's machine group, one runtime machine per offer, the sub-machines that track spawned ships, solars and loot, the triggers and the offer components.
icon: fleet
root: CMessageHandler
subjects: [random-missions-and-population]
---
A random mission is a group of state machines that send each other messages through a router. [[CDestroyMission]] is the group; for each offer it adds a [[CRmVignetteMachine]], which owns three sub-machines for the objects it spawns and arms triggers that move it from state to state. The offer components hold the comms and objectives of each part of the offer. The mission side of [[CRandomMissionObject]] is in the [mission object tree](#/tree/mission-objects).

## Classes
- [[CMessageHandler]] (network): the base: registers with a message router and sends messages to other handlers at once or delayed.
- [[CRmOfferComponent]] (mission): one part of an offer: its comm sequences, the objectives and the resolution of speakers and listeners of a line.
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
- [[CRmShipCountTrigger]] (fleet): fires once at most a number of the hostile ship records are alive.
- [[CRmShipHealthTrigger]] (shield): fires when the health of the ships of one kind falls to a percentage.
- [[CRmTimerTrigger]] (mission): fires a number of seconds after it is armed.
- [[CStateMachineGroup]] (ai): adds a list of member machines that it passes each event to, and their removal.
- [[CRandomMissionObject]] (fleet): the mission controller as a machine group, with the mission's players, reputation changes and objectives.
- [[CDestroyMission]] (gun): adds the mission's states, a runtime machine per offer, the reward and the fail reasons.
- [[CRmMachineGroup]] (ai): adds members kept by id, some only until the next state change.
- [[CRmRuntimeMachine]] (mission): the machine of one offer: three sub-machines, the objectives, the spawning of ships, solars and loot, the start states.
- [[CRmVignetteMachine]] (fleet): adds the states of a vignette: pre-battle, target battle, approach, main battle and critical loot.
