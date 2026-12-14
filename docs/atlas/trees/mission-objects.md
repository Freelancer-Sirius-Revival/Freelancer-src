---
title: Mission object classes
summary: Content.dll builds scripted missions, campaign chapters and random missions on CMissionObject.
icon: mission
root: CMissionObject
subjects: [missions-and-story, random-missions-and-population]
---
Each mission receives server messages through the [[IDLL]] controller interface. [[CMissionObject]] manages ships, solars, loot, players and objectives from the mission INI. Scripted missions add triggers with [conditions](#/tree/mission-conditions) and [actions](#/tree/mission-actions). Random missions use [state machines](#/tree/random-mission-machines).

## Classes
- [[CMissionObject]] (mission): tracks `[Msn*]` ships, solars, loot, encounters, players and objectives. Handles saves and respawns.
- [[CMissionScript]] (mission): adds the `[Trigger]` sections with conditions and actions, timers, dialogs, nags, cutscenes and the mission state.
- [[CChapterMission]] (mission): loads chapter numbers and mission INI paths for chapters 2 to 12 from a table.
- [[CGenericMission]] (mission): loads a mission INI path from the campaign save.
- [[CMission01a]] (mission): the first story mission, with its own base-enter handling and save block.
- [[CMission01b]] (mission): joins the group on the first base visit and starts a real-time cutscene.
- [[CMission13]] (mission): the last story chapter; it adds an objective-history message on success.
- [[CRandomMissionObject]] (fleet): adds a state machine group, the mission's players, reputation changes and the path and player-count objectives.
- [[CDestroyMission]] (gun): the random destroy mission: its states, a runtime machine per offer, the reward and the fail reasons.
