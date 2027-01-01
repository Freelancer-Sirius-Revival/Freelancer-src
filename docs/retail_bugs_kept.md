# Retail bugs kept in the decomp

These bugs of Freelancer 1.1 are still in the decomp, because a fix would have a visible disadvantage,
change the packets or change the script of a story mission. The IDs follow the scheme of the
[fixed bugs](retail_bugs_fixed.md). No setting fixes the bugs on this page.

## Graphics and input

| ID | Bug | When it shows | Where, and why it is kept |
|---|---|---|---|
| <span id="co-028">CO-028</span> | A direction counts as parallel to the up axis of a ship only when it is exactly parallel. | Hit effects on top and bottom surfaces and the target view of the HUD can have an unsteady roll. | `GetDirectionMatrix`. With a fix the target view jumps in roll when the target passes 11.5 degrees from the up or down axis. |
| <span id="ca-040">CA-040</span> | Escape closes some dialogs when it is pressed and others when it is released. | The ship trader, the error dialog and the options page react to the press, the network wait dialog and the server filter to the release. | `KeyEvent` of these windows. A fix changes which window gets the other half of the key; the effect on the page below is not known. |

## Story missions

These bugs are in the mission scripts under `DATA\MISSIONS`. The program does not correct these
scripts. A mod can correct them in its own files.

| ID | Bug |
|---|---|
| <span id="cb-295">CB-295</span> | Mission 3 never ends when the player destroys the eight pirates at the third buoy within about 20 s of their arrival. The line of Juni that stops the convoy then ends after the line that sends it on, and the convoy stays at the buoy. |
| <span id="cb-296">CB-296</span> | Mission 2 fails when the player destroys the four escorts of Ashcroft within about 10 s after reaching the convoy. King then gets the order to stop after the order to follow Ashcroft, and Ashcroft gives up only when King is near him. When the escorts die between about 10 and 21 s, the objective to destroy them comes back after their death. |
| <span id="cb-297">CB-297</span> | Mission 9 fails when the player meets one of the two patrols near Tekagi's arch before the visit to the base of the Blood Dragons. The patrols are within 14750 m of the arch, where the battle begins. The mission then fails when the player is more than 3000 m from Ozu for a minute, for example on the way to the base. |
| <span id="cb-298">CB-298</span> | Mission 6 stands still after the second false start in the first race, and after the first false start in the second race. The race does not start, the player cannot dock, and only loading a save helps. |
| <span id="cb-299">CB-299</span> | A false start in the first race of mission 6 between 9 and 3 s before the start does not stop the countdown. The race begins, although Dexter calls the player back. A player who flies on fails after 65 s, and for one who goes back a second countdown runs during the race. |
| <span id="cb-300">CB-300</span> | In mission 13 King has no protection at the Osiris until 15 s after the player has reached Orillion. When he is shot down in this time, the mission goes on without him and without a message. |
| <span id="cb-301">CB-301</span> | When King or Juni dies in mission 12, the message says "You fled the battle". |
| <span id="cb-302">CB-302</span> | The offer of mission 10 stays in the bar when the player has refused it and accepts it later. A second answer has no effect. |
| <span id="cb-303">CB-303</span> | Mission 10 fails when a time limit at one of the three jump holes ends during the jump to Sigma-13, New Berlin or Hamburg, and also when the player arrives while the last line before the failure is spoken. |

## Packets

Original clients or servers would read a corrected packet wrongly.
[Packet format quirks](re/packet_format_quirks.md) describes the bytes.

| ID | Bug | When it shows |
|---|---|---|
| <span id="ga-217">GA-217</span> | REQUESTSPACESCRIPT has no fields for position and camera mode. | Multiplayer: `Act_CallThorn` with a position plays the scene at the target object. Stock multiplayer missions do not use `Act_CallThorn`, and single player passes all fields. |
| <span id="ga-045">GA-045</span> | SETGROUPFEELINGS has no count of its relations. | No server sends it. |
| <span id="ga-042">GA-042</span> | TRADERESPONSE sends a pointer instead of its data. | No client sends it. |

The [list server library](re/list_server_protocol.md#unexpected-answers) also keeps the original
handling of unexpected answers.
