# Content.dll: campaign and world game logic

`Content.dll` has the server's game logic: the campaign, random missions, NPCs in space and in bases, docking, NPC radio messages and the statistics of the player. This page documents its controllers, their messages and how to add one.

The behaviour is in the guides [mission scripting](../architecture/mission-scripting.md), [NPC population](../architecture/npc-population.md), [NPC AI](../architecture/npc-ai.md) and [base interiors](../architecture/base-interiors-and-characters.md), the data files in the [INI reference](../ini/README.md).

## Loading

`Content.dll` is not a DACOM component. It exports `CreateInstance`, which creates a controller by its name, and `DestroyInstance`. A controller is an object of a class derived from `IDLL` (`src/include/Content/Content.h`) and receives messages in `HandleMessage`.

Server creates the controllers named in `[Initial SP DLLs]` or `[Initial MP DLLs]` of [`freelancer.ini`](../ini/freelancer-ini.md#initial-sp-dlls-and-initial-mp-dlls). Code creates others with `pub::Controller::Create`. An unknown name creates nothing.

## Controllers

| Name | Priority | Heartbeat | Task |
|---|---|---|---|
| `GameSupport` | `HIGHEST` | 1 s | Loads the [data tables](../ini/systems-and-bases.md#1-loading-order), player state and statistics, best paths |
| `SpaceSupport` | `NORMAL` | 1 s | Gates, docks, launches, trade lanes, NPC ships, reputation changes in combat |
| `BaseSupport` | `NORMAL` | none | Conversations, news and offers in bases |
| `StoryLauncher` | `BELOW_NORMAL` | none | Single player only. Creates `Story` when the player logs in. |
| `SpacePop` | `LOWEST` | 3 s ([`[SpacePop] heartbeat_interval`](../ini/decomp_extended.md)) | Random encounters |
| `BasePop` | `LOWEST` | none | Room characters without a fixed place |
| `Story` | `NORMAL` | 5 s | The campaign: creates the controller of the current mission and the next one after it |
| `Mission_01a`, `Mission_01b`, `Mission_02` to `Mission_13` | `ABOVE_NORMAL`, `NORMAL` after a load | 1/30 s | Story missions |
| `GenericMission` | as a story mission | 1/30 s | A mission from the INI file that the save names |
| `DestroyMission` | `ABOVE_NORMAL` | 1 s | Random missions |

The initial lists name the first six. `StoryLauncher` creates `Story`, and missions are created when they start. `bin\freelancer.ini` also lists `AISandbox` and `TestAutomation`, which do not exist.

## Messages

`pub::Controller::Message` in `src/include/Server/Controller.h` lists all messages with sender and the mission condition that they fire. `MessageRecord` below it names the record of each message. The records are in `ControllerMessages.h` and `GameObjectEvents.h` beside it. Values below `0x1000` are messages of Server, some of which Content sends too. The others are only from Content.

- `SendTo<Message::X>(controllerID, record)` sends a message to one controller, `SendToAll<Message::X>(record)` to all controllers in the order of their priority. Both call the receivers directly.
- `HandleMessage` gets the record as `const void*`. `ReadMessage<Message::X>(parms)` returns it with its type.
- A record of the wrong type does not compile. The compiler does not check that the `case` in `HandleMessage` names the same message as `ReadMessage`.
- `MISSION_START` has no record: `_SendMessage` sends it with a null pointer.
- `HEARTBEAT` has the elapsed time in seconds. `SetHeartbeatInterval` sets the interval; a negative one turns it off.
- `pub::Controller::Destroy` sends `CONTROLLER_DESTROYED` at once. The object is deleted at the next heartbeat pass, so it can destroy itself in `HandleMessage`.

## Adding a controller

1. Derive a class from `IDLL` and handle the messages you need in `HandleMessage`. Ignore the others.
2. Write a create function and add it with its name to `FACTORIES` in `src/Game/Content/Core/Content.cpp`. Raise the number of names in the `static_assert` below the table.
3. Add a `DLL` line to both initial lists of `freelancer.ini`, or create the controller with `pub::Controller::Create`.

Another DLL can also provide controllers, if it exports `CreateInstance` and `DestroyInstance`. A [story mission](../architecture/mission-scripting.md#campaign-order-in-contentdll) needs further entries.

## Reports of the AI

The AI of an NPC reports to a `pub::AI::CContentCallback` (`src/include/Common/PubAI.h`): events of formations, attacks and damage, and requests for a flee destination or the cargo of a target. Each function has an empty default. Content implements the interface for ships in `CContentNpcShip` and for solars in `CSolarNpc`, and passes it to `pub::AI::SubmitState` with the pilot's personality and state graph.

## Source folders

| Folder of `src/Game/Content` | Content |
|---|---|
| `Core` | Entry points, `GameSupport`, data tables, player state |
| `Missions` | `Story`, story missions, triggers, conditions, actions, objectives |
| `RandomMissions` | Offers, generator and runtime of random missions |
| `Encounters` | Encounter files, zone population, formations |
| `NPCs` | NPC ships and solars, pilots, factions, names, cargo |
| `SpaceSupport` | `SpaceSupport`, `SpacePop`, docking queues, gate locks, trade lanes |
| `Bases` | `BaseSupport`, `BasePop`, `mBases.ini`, bar characters |
| `Comms` | Radio messages and voices |
| `Guides` | The reminders and markers that lead the player |
| `Universe` | Systems, zones and paths between systems |
