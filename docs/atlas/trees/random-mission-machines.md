---
title: Random mission state machines
summary: Random missions use CMessageHandler subclasses to track offers, objectives, ships, solars and loot.
icon: fleet
root: CMessageHandler
subjects: [random-missions-and-population]
---
[[CDestroyMission]] creates a [[CRmVignetteMachine]] for each offer. Three subordinate state machines track ships, solars and loot. They exchange messages through a router, and triggers advance the mission. Offer components store the dialogue and objectives of each stage. [[CRandomMissionObject]], the mission controller, is also part of the [mission object hierarchy](#/tree/mission-objects).

## Classes
- [[CMessageHandler]] (network): registers with the router and sends immediate or delayed messages.
- [[CRmOfferComponent]] (mission): stores dialogue and objectives for one stage and identifies each line's speaker and listener.
- [[CRmShipComponent]] (ship): the hostile and friendly ship groups of an offer, with their objective position.
- [[CRmTargetShipComponent]] (gun): the target ships and the groups that fight with them, and the time, ship count or ship health that ends the target battle.
- [[CRmSolarComponent]] (station): the solars of an offer, with their objective position.
- [[CStateMachineMessageHandler]] (ai): a state machine that receives messages as state events.
- [[CRmSubMachine]] (mission): stores the ID of the runtime machine it reports to.
- [[CRmLootMachine]] (loot): keeps the records of spawned critical loot and reports when it is destroyed, picked up, dropped or lost.
- [[CRmShipMachine]] (ship): keeps the records of spawned ships and reports when a ship, a group or a group's targets are destroyed.
- [[CRmSolarMachine]] (station): keeps the records of spawned solars and reports when one is destroyed.
- [[CRmTrigger]] (mission): notifies its owner when it fires and can rearm after a delay.
- [[CRmProximityLeaveTrigger]] (cruise): fires when no player ship remains within the specified radius.
- [[CRmProximityTrigger]] (cruise): fires when a player ship enters the specified radius.
- [[CRmShipCountTrigger]] (fleet): fires when the number of surviving hostile ships falls to or below a threshold.
- [[CRmShipHealthTrigger]] (shield): fires when ships of a specified type reach a health threshold.
- [[CRmTimerTrigger]] (mission): fires a number of seconds after it is armed.
- [[CStateMachineGroup]] (ai): forwards events to its member machines and handles their removal.
- [[CRandomMissionObject]] (fleet): the mission controller as a machine group, with the mission's players, reputation changes and objectives.
- [[CDestroyMission]] (gun): tracks mission progress, rewards and failure conditions for each offer.
- [[CRmMachineGroup]] (ai): indexes members by ID and removes temporary members on a state change.
- [[CRmRuntimeMachine]] (mission): manages one offer's three subordinate machines, objectives, initial states and spawns.
- [[CRmVignetteMachine]] (fleet): adds the states of a vignette: pre-battle, target battle, approach, main battle and critical loot.
