# Retail bugs kept in the decomp

These bugs of Freelancer 1.1 are still in the decomp, because a fix would have a visible disadvantage or
change the packets. The IDs follow the scheme of the [fixed bugs](retail_bugs_fixed.md). No setting
fixes the bugs on this page.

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
