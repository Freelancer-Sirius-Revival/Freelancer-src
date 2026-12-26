# Retail bugs kept in the decomp

These bugs of Freelancer 1.1 are still in the decomp, because a fix would change gameplay, visuals,
the packets or the behaviour of existing mods. The IDs follow the scheme of the
[fixed bugs](retail_bugs_fixed.md). No setting fixes the bugs on this page. Five other bugs have an
[optional fix](deviations.md#optional-fixes) that is off by default.

## Flight, combat and missions

| ID | Bug | When it shows | Where, and why it is kept |
|---|---|---|---|
| <span id="co-073">CO-073</span> | The AI expects more drag in a zone than the ship has: it adds the drag of the zone to the ship's own drag instead of replacing it. | Zones with damage, interference or drag, such as the Badlands radiation zone in Li01: NPCs and the autopilot expect about half the real top speed, so speed caps, formation speed and coast distances are wrong. The HUD speed is correct. | `CShip::CollectForceComponents`. A fix changes NPC and autopilot flight in every such zone. |
| <span id="co-076">CO-076</span> | The test for fighters and freighters in the loot behaviour never succeeds. | Other ships can fly towards loot outside their tractor range. | `CLootBehavior::OnUpdate`. A fix changes NPC flight. |
| <span id="ga-213">GA-213</span> | A directive of an `[ObjList]` without a priority takes the priority of the first ship that runs it, and keeps it for all later ships. | A mission gives one list to several ships and changes the priority of one with `Act_SetPriority`. A later ship may then leave its orders to fight. No stock mission does this reliably. | `DefaultPriority` in `MissionObjList.cpp`. A fix changes scripted NPCs. |
| <span id="ga-011">GA-011</span> | The end of a mission unlocks the maneuvers only when the player has no ship. | A modded mission ends in space after `Act_LockManeuvers`: the maneuver buttons have no effect until the next dock. Stock missions unlock them or dock the player. | `CMissionScript::EndMission`. A fix would also unlock them while the autopilot is docking the player. |
| <span id="co-074">CO-074</span> | In multiplayer all systems share one counter for physics time below 5.1 ms. | A server with players in two or more systems and a tick of 5.1 ms or less, or the rest of a tick above 0.2 s: one system loses up to 5.1 ms and the next one gains it. | `CPhysicalSystem::Update`. A fix changes the timing of the server; the effect is not measured. |
| <span id="co-024">CO-024</span> | A solar without a type counts as a system gate. | A modded solar whose type is missing, `NONE` or misspelt runs as a gate every tick, and its activation switches the gate instead of its equipment. | `CSolar::IsSystemGate`. A mod can depend on it. |

## Graphics and input

| ID | Bug | When it shows | Where, and why it is kept |
|---|---|---|---|
| <span id="co-028">CO-028</span> | A direction counts as parallel to the up axis of a ship only when it is exactly parallel. | Hit effects on top and bottom surfaces and the target view of the HUD can have an unsteady roll. | `GetDirectionMatrix`. With a fix the target view jumps in roll when the target passes 11.5 degrees from the up or down axis. |
| <span id="ca-040">CA-040</span> | Escape closes some dialogs when it is pressed and others when it is released. | The ship trader, the error dialog and the options page react to the press, the network wait dialog and the server filter to the release. | `KeyEvent` of these windows. A fix changes which window gets the other half of the key; the effect on the page below is not known. |

## Packets

Original clients or servers would read a corrected packet wrongly.
[Packet format quirks](re/packet_format_quirks.md) describes the bytes.

| ID | Bug | When it shows |
|---|---|---|
| <span id="ga-217">GA-217</span> | REQUESTSPACESCRIPT has no fields for position and camera mode. | Multiplayer: `Act_CallThorn` with a position plays the scene at the target object. Stock multiplayer missions do not use `Act_CallThorn`, and single player passes all fields. |
| <span id="ga-043">GA-043</span> | POP_UP_DIALOG sends the text with the length of the title. | Multiplayer: a pop-up dialog whose title and text differ in length. |
| <span id="ga-045">GA-045</span> | SETGROUPFEELINGS has no count of its relations. | No server sends it. |
| <span id="ga-042">GA-042</span> | TRADERESPONSE sends a pointer instead of its data. | No client sends it. |

The [list server library](re/list_server_protocol.md#unexpected-answers) also keeps the original
handling of unexpected answers.
