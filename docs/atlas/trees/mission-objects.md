---
title: The mission object tree
summary: CMissionObject and the mission controllers of Content.dll: the script mission with its triggers, the story chapters built on it, and the random mission controller.
icon: mission
root: CMissionObject
subjects: [missions-and-story, random-missions-and-population]
---
A mission is a controller of Content.dll ([[IDLL]]) that the server sends its messages to. [[CMissionObject]] holds what every mission has: the ships, solars, loot and players of the mission ini and the objectives sent to the players. The script mission adds the triggers whose conditions and actions are in the [condition tree](#/tree/mission-conditions) and the [action tree](#/tree/mission-actions); the random mission controller runs as a group of state machines from the [random mission machine tree](#/tree/random-mission-machines).

## Classes
- [[CMissionObject]] (mission): the base: the `[Msn*]` ships, solars, loot and encounters, the players and their objectives, save and respawn.
- [[CMissionScript]] (mission): adds the `[Trigger]` sections with conditions and actions, timers, dialogs, nags, cutscenes and the mission state.
- [[CChapterMission]] (mission): one of the story chapters 2 to 12: its chapter numbers and mission ini from a table row.
- [[CGenericMission]] (mission): a script mission whose ini path comes from the story save.
- [[CMission01a]] (mission): the first story mission, with its own base-enter handling and save block.
- [[CMission01b]] (mission): joins the group on the first base enter and starts its RTC script.
- [[CMission13]] (mission): the last story chapter; it adds an objective-history message on success.
- [[CRandomMissionObject]] (fleet): adds a state machine group, the mission's players, reputation changes and the path and player-count objectives.
- [[CDestroyMission]] (gun): the random destroy mission: its states, a runtime machine per offer, the reward and the fail reasons.
