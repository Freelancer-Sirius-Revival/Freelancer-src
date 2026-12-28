---
title: Adding a base
summary: How a mod adds a station with INI files. The example is a station in New York with a deck and a bar, two dealers, a job board, a bar visitor with a rumour and a news item.
cover: media/adding-a-base/cover.svg
schematic: media/adding-a-base/schematic.svg
tags: [Modding, Bases]
audience:
  - modders
symbols:
  - Universe::Startup
  - BaseData::ReadFromINI
  - RoomData::ReadFromINI
  - CContentBase::Load
  - LoadNewsItems
depends_on:
  - base-interiors-and-characters
pipeline_test: false
---

## Scope

This guide adds a base to the game. The example is Merrow Station, a space station in New York. The player can dock there, go into the bar, talk to a visitor, read the news, take a job and trade. The station has no ship dealer.

| File | Content | Step |
|---|---|---|
| `DATA\UNIVERSE\universe.ini` | Name and file of the base | [1](#/guide/adding-a-base?section=step-1-the-base-in-universe-ini) |
| `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini` | The station in space | [2](#/guide/adding-a-base?section=step-2-the-station-in-the-system-file) |
| `DATA\UNIVERSE\SYSTEMS\LI01\BASES\mod_base01_base.ini` (new) | List of the rooms | [3](#/guide/adding-a-base?section=step-3-the-rooms) |
| `...\BASES\ROOMS\mod_base01_deck.ini`, `mod_base01_bar.ini` (new) | One file for each room | [3](#/guide/adding-a-base?section=step-3-the-rooms) |
| `DATA\MISSIONS\mbases.ini` | Characters and jobs | [4](#/guide/adding-a-base?section=step-4-characters-and-jobs) |
| `DATA\EQUIPMENT\mod_base_market.ini` (new) | Offers of the dealers | [5](#/guide/adding-a-base?section=step-5-the-offers) |
| `DATA\MISSIONS\news.ini` | News | [6](#/guide/adding-a-base?section=step-6-the-news) |
| `EXE\ModBaseText.dll` (new), `EXE\freelancer.ini` | Names and texts | [7](#/guide/adding-a-base?section=step-7-texts-and-freelancer-ini) |

The sections refer to each other by nickname:

```mermaid
flowchart LR
  O["[Object] mod_base01<br/>Li01.ini"] -->|base, dock_with| B["[Base] mod_base01_base<br/>universe.ini"]
  B -->|file| F["[Room]<br/>mod_base01_base.ini"]
  F -->|file| R["mod_base01_deck.ini<br/>mod_base01_bar.ini"]
  M["[MBase]<br/>mbases.ini"] -->|nickname| B
  G["[BaseGood]<br/>mod_base_market.ini"] -->|base| B
  N["[NewsItem]<br/>news.ini"] -->|base| B
```

`universe.ini`, `Li01.ini`, `mbases.ini` and `news.ini` are binary files. [Turn them into text](../ini/parsers.md#turning-a-bini-file-into-text) before you change them, and keep a copy of the original files.

For a base in another system, use the file of that system in step 2 and its nickname in `system` in step 1. [Adding a system](#/guide/adding-a-system) creates a new one.

Start each new nickname with a prefix of your mod, such as `mod_`, so that it does not replace an original one. The models, scripts and sounds of the example are original ones. The blocks below show the files of a test in the repository, which docks at the station, visits its rooms, buys food and launches.

## Step 1: The base in universe.ini

Add this section to `DATA\UNIVERSE\universe.ini` above the first `[System]`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/universe.ini
from: ^\[Base\]
to: ^BGCS_base_run_by
:::

- The section must be above the `[System]` of its system, because the game reads the system file there and looks up the base of each object.
- `file` is relative to `DATA`.
- `strid_name` is the number of the name from step 7.
- `BGCS_base_run_by` is the voice line with which bar characters say who runs the base.

The [`[Base]` reference](../ini/world-data.md#23-base-universe-base-list) documents the keys.

## Step 2: The station in the system file

Add at the end of `DATA\UNIVERSE\SYSTEMS\LI01\Li01.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/new_york.ini
from: ^\[Object\]
to: ^visit
:::

- `base` and `dock_with` both name the base. `dock_with` makes the station dockable, and `base` connects it with the characters and offers of the base.
- `ids_name` must be the same number as `strid_name` in step 1.
- `archetype` is a `[Solar]` section of `DATA\SOLAR\solararch.ini`. For a base it needs `docking_sphere` lines. The original stations have them.
- `reputation` is the faction of the station, here Interspace Commerce. The station refuses a player whose reputation with it is -0.6 or lower.
- `voice` and `space_costume` are the voice and the look of the traffic controller on the radio.
- `visit = 1` shows the station on the nav map from the start.

The [`[Object]` reference](../ini/world-data.md#25-object) documents the keys.

## Step 3: The rooms

`DATA\UNIVERSE\SYSTEMS\LI01\BASES\mod_base01_base.ini` lists the rooms. The player enters `start_room` after docking:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/base.ini
from: ^\[BaseInfo\]
:::

The Launch button appears only in a room with the name `Deck`, `Cityscape` or `Planetscape`, so each base needs one of them.

The file of a room, here the bar in `BASES\ROOMS\mod_base01_bar.ini`, starts with the scene:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/bar.ini
from: ^\[Room_Info\]
to: ^name = Camera_0
:::

- `set_script` supplies the models, lights, cameras and the places for characters. It must be the first key, because the sections below use its content.
- `scene` starts the script for the moving parts of the room.
- `[CharacterPlacement]` starts a script for the player's character when it enters the bar.

The scripts of each original bar and deck are in `DATA\SCRIPTS\BASES`. The start of the name shows the house: `li`, `br`, `ku`, `rh`, or `pl` for pirates. Use the scripts of one room together.

A `[Hotspot]` is a button of the navigation bar. The first four of the bar are the tabs for the rooms, the other two open the news and the job board:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/bar.ini
from: ^; Tabs of the rooms
:::

`name` selects the picture and the label of the button, so use the original names.

The commodity trader and the equipment dealer are not rooms of their own. They stand on the deck, and each has a **virtual room** there: a camera position with its own buttons. This is `mod_base01_deck.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/deck.ini
from: ^\[Room_Info\]
:::

- `VirtualRoom` moves the camera to the dealer. `set_virtual_room` in the bar goes there directly.
- A button with `virtual_room` appears only in that virtual room.
- `state_read` and `state_send` are 1 and 2 for the front desk and 2 and 1 for the dealer in each original file.
- `[PlayerShipPlacement]` is the place of the player's ship on the deck.

The [room file reference](../ini/world-data.md#5-room-files-roomdata) documents the keys. The guide on [base interiors](#/guide/base-interiors-and-characters?section=base-and-room-files) explains how the files work together.

## Step 4: Characters and jobs

Add the base at the end of `DATA\MISSIONS\mbases.ini`. It starts with the factions:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/mbases.ini
from: ^\[MBase\]
to: ^npc = mod_base01_visitor
:::

- `nickname` must be the first key of `[MBase]`. `local_faction` is the faction that runs the base.
- `num_offers` is the lowest and highest number of jobs on the job board.
- `[BaseFaction]` names a faction with visitors in the bar. With `mission_type` it also offers jobs. The two numbers after `DestroyMission` are the lowest and highest difficulty, and the last one is a weight.
- `npc` names the visitors of the faction. Add one line for each.

A `[GF_NPC]` describes one person. These are the bartender and the visitor:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/mbases.ini
from: ^nickname = mod_base01_bartender
to: ^voice
:::

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/mbases.ini
from: ^nickname = mod_base01_visitor
to: ^rumor
:::

- `nickname`, `body`, `voice` and `individual_name` are necessary. Body parts are in `DATA\CHARACTERS\bodyparts.ini`.
- `room` limits the visitor to a room.
- `rumor` contains the first and last stage of the story in which the visitor tells it, the necessary reputation from 0 to 3, and the number of the text. A visitor can also sell information, bribes and missions ([keys](../ini/systems-and-bases.md#54-gf_npc-pass-2)).

The trader and the equipment dealer have the same keys as the bartender. The `[MRoom]` sections at the end put the persons into the rooms:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/mbases.ini
from: ^\[MRoom\]
:::

- A `fixture` always stands at the same place: person, place, idle script and role. Its `[GF_NPC]` must be above it.
- The place must be in the `set_script` of the room. `Zs/NPC/Bartender/01/A/Stand`, `Zs/NPC/Trader/01/A/Stand` and `Zs/NPC/Equipment/01/A/Stand` exist in the example's rooms.
- `character_density` is the number of persons in the room without the player. The fixtures count too, so 3 leaves room for two visitors.

The guide on base interiors explains [the choice of the visitors](#/guide/base-interiors-and-characters?section=bar-visitors) and [their offers](#/guide/base-interiors-and-characters?section=what-a-bar-character-offers).

## Step 5: The offers

`DATA\EQUIPMENT\mod_base_market.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/market.ini
from: ^\[BaseGood\]
:::

The last value is the price factor. The original price of food is 58 credits, so the station sells it for 69. The two stock values of consumer goods are 0, so the station only buys them. The commodity trader sells the commodities of the list, and the equipment dealer sells the rest.

A base also buys each good that is not in its list, at the price without a factor. The economy guide documents the values for [offers](#/guide/economy-and-dealers?section=offers-stock-level-and-reputation) and [prices](#/guide/economy-and-dealers?section=market-price-of-a-good-at-a-base).

## Step 6: The news

Add at the end of `DATA\MISSIONS\news.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/news.ini
from: ^\[NewsItem\]
:::

- `rank` contains the first and last stage of the story in which the item appears.
- `logo` is a picture in `DATA\INTERFACE\NEURONET\NEWSVENDOR\newsvendor.txm`.
- For an item at several bases, add one `base` line for each.

Without a news item the bar has no news button. The [news reference](../ini/systems-and-bases.md#6-missionsnewsini) documents the keys.

## Step 7: Texts and freelancer.ini

The texts are in a resource DLL. The gun guide describes [how to build it and how to calculate the numbers](#/guide/adding-a-gun?section=step-6-texts-in-your-own-dll).

:::excerpt tools/harnesses/fl_probe/scenarios/modding/base/text.rc
from: ^STRINGTABLE
:::

Add the DLL at the end of `[Resources]` and the offers at the end of `[Data]` in `EXE\freelancer.ini`:

```ini
[Resources]
DLL = ModBaseText.dll

[Data]
markets = equipment\mod_base_market.ini
```

Add only the lines, not the section names. The DLL is the seventh one there, so the text 1 has the number 458753. The other new files need no line, because `universe.ini` names the base file and the base file names the rooms.

## Check in the game

Load a game in New York and fly to the station in sector 3D. In single player, the chat line `jump mod_base01` moves the ship there. The console, a [plugin](../plugins.md) of the decomp, runs it.

:::media media/adding-a-base/station.jpg
caption: Merrow Station with Planet Manhattan behind it.
alt: A grey station with a tall tower and curved panels in front of a blue-green planet.
recipe: tools/harnesses/fl_probe/scenarios/modding_base.ini
:::

:::media media/adding-a-base/rooms.jpg
caption: Left, the deck with the player's ship. The upper row of the navigation bar has a tab for each room and dealer, and the Launch button is below it. Right, the bar with the buttons for the job board and the news. The bartender stands behind the counter, and the visitor in front of it.
alt: Two dark halls. The left one shows a Starflier on a landing pad. The right one shows a bar with tables, a round counter and three persons.
recipe: tools/harnesses/fl_probe/scenarios/modding_base.ini
:::

:::media media/adding-a-base/windows.jpg
caption: Left, the news with the text from the DLL. Right, the commodity trader. 58 credits × 1.2 is 69.6, and the game cuts the fraction.
alt: Two windows. The left one shows the headline Merrow Station Open for Traders. The right one sells food rations for 69 credits and water for 30 credits.
recipe: tools/harnesses/fl_probe/scenarios/modding_base.ini
:::

Then search the log `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for `ERROR` and `WARNING`. The game reads the rooms and characters when the player docks, so visit each room first.

## Mistakes

### Mistakes in the log

The lines are without the time and the source file at their start.

| Mistake | Effect | Line in the log |
|---|---|---|
| `[Base]` below the `[System]` | The price list of the nav map does not contain the station. | `get_base(mod_base01_base) failed.` |
| Wrong `system` in `[Base]` | The launch ends the current game. | `the system of base 0xb28a6382 is not in universe.ini` |
| Wrong `file` in `[Base]` | The game stops with a message when the player docks. | `Cannot open base .ini file ..\DATA\Universe\Systems\Li01\Bases\mod_base1_base.ini` |
| Wrong `start_room` | The game stops with a message when the player docks. | `Start location 0x86251047 of base 0xb28a6382 is no room of any base; the base's start room is used` |
| Wrong `base` in `[Object]` | As for `[Base]` below the `[System]` | `Could not find base mod_base1_base for solar object.` |
| No `dock_with` | The player cannot dock. | `0xa425d206 (mod_base01) is dockable, but doesn't have a valid base or system to go to` |
| Wrong `archetype` | No station | `Archetype "0x89d8a0c9 (largestation9)" not found while reading Solar object "0xa425d206 (mod_base01)"` |
| Wrong `loadout` | The station has no turrets and lights. | `0xa425d206 (mod_base01): Unable to find [Loadout] 0x8bc2b40c (space_station_co_1).` |
| Wrong `file` in `[Room]` | The room is black and has no buttons, so the player cannot leave it. | `room file Universe\Systems\Li01\Bases\Rooms\mod_base1_deck.ini cannot be opened; the room is black and has no buttons` |
| Wrong `set_script` | The room is black. | `Cannot load script file Scripts\Bases\Li_7_bar_hardpoint_01.thn` |
| Wrong `name` in `[PlayerShipPlacement]` | The ship stands in the wrong place. | `calls for setpoint X/Shipcentre/09 which does not exist in room .ini = Universe\Systems\Li01\Bases\Rooms\mod_base01_deck.ini` |
| Wrong `music` | No music | `unknown Sound archetype '0x83d28d8a (music_bar_generic3)'` |
| Wrong `name` of a `[Hotspot]` | The button is missing. | `unknown HotspotName = 'IDS_HOTSPOT_EQUIPMENTDEALER_ROM'` |
| Wrong `behavior` | The button is missing. | `..\DATA\Universe\Systems\Li01\Bases\Rooms\mod_base01_deck.ini: [Hotspot] IDS_HOTSPOT_COMMODITYTRADER names behavior StartDealr, which does not exist; the button is missing` |
| Wrong `room_switch` | The button has no effect. | `Room change to location 0x828f0900, which is no room of any base, is refused` |
| Wrong `nickname` in `[MBase]` | No characters and no jobs | `..\DATA\missions\mBases.ini: line 45331: [MBase] mod_base1_base is no base of universe.ini; its sections are ignored` |
| `[GF_NPC]` without `individual_name` or `voice`, or with a wrong `body` | The person is missing. | `mBases.ini: [mBase] mod_base01_base: [GF_NPC] 0xb3cf1b07 lacks a nickname, body, voice or individual_name; the npc is left out` |
| Wrong `npc` in `[BaseFaction]` | The visitor is missing. | `mBases.ini: [mBase] mod_base01_base: [BaseFaction] 0x00008fb5 names npc 0xa4d0670e, which has no [GF_NPC]; the npc is left out` |
| Wrong `faction` in `[BaseFaction]` | No jobs from this faction | `..\DATA\missions\mBases.ini line 45266: [BaseFaction] names faction co_ic_gr, which does not exist; it offers no jobs` |
| Wrong stage in `rumor` | The visitor does not tell the rumour. | `..\DATA\missions\mBases.ini line 45286: rumor names a story stage or a reputation level that does not exist; the line is left out` |
| Wrong `room` of a visitor | The visitor is missing. | `..\DATA\missions\mBases.ini line 45310: [GF_NPC] names room Br, which the base does not have; the npc is not there` |
| Wrong `nickname` in `[MRoom]` | The characters of the room are missing. | `..\DATA\missions\mBases.ini line 45320: [MRoom] names room Br, which the base does not have; its persons are missing` |
| Wrong person in `fixture`, or `[GF_NPC]` below the `[MRoom]` | The person is missing. The dealer's window still opens from the navigation bar. | `..\DATA\missions\mBases.ini line 45316: [MRoom] names person mod_base01_tradr, which has no [GF_NPC] above this line; the person is missing` |
| Wrong place in `fixture` | As for a wrong person | `..\DATA\missions\mBases.ini line 45316: [MRoom] names place Zs/NPC/Tradr/01/A/Stand, which the room does not have; the person is missing` |
| Wrong script in `fixture` | The person is missing. | `Cannot load script file scripts\vendors\li_commtrader_fidge.thn` |
| Wrong `base` in the market file | The dealers sell nothing. | `base name mod_base1_base is unknown in market data file ..\DATA\equipment\mod_base_market.ini` |
| Wrong `base` in `[NewsItem]` | No news button | `get_base(mod_base1_base) failed.` |
| Wrong stage in `rank` of `[NewsItem]` | The news item appears from the start of the story. | `..\DATA\missions\news.ini line 8530: [NewsItem] names rank base_0_rnk, which does not exist; base_0_rank counts` |
| Wrong `logo` in `[NewsItem]` | The news item has no picture. | `texture news_manhatan is not in Interface\NeuroNet\NewsVendor\NewsVendor.txm; the picture is missing` |
| DLL not in `EXE` | No names and texts | `Couldn't load ModBaseText.dll! Error code 126` |

A number such as `0xb28a6382` is the ID that the game calculates from a nickname.

### Mistakes without a line in the log

| Mistake | Effect |
|---|---|
| `ids_name` of the object is not `strid_name` of the base | The price list of the nav map does not contain the station. |
| `character_density` not higher than the number of fixtures | No visitors |
| No `mission_type` | The job board is empty. |
| No `markets` line in `freelancer.ini` | The dealers sell nothing. |

The economy guide lists [mistakes in offers](#/guide/economy-and-dealers?section=mistakes-that-remove-or-change-an-offer).

## Multiplayer

The server and all clients need the same `universe.ini`, system file, base file, room files and market file.

- The server reads the room files because it places the characters. It calculates the price of a purchase from its own market file ([purchases](#/guide/netcode-authority?section=purchases-sales-and-player-trades)).
- `mbases.ini` and `news.ini` are necessary only on the server. It sends the characters, jobs and news to each client.
- The text DLL is necessary only on the clients.
- Each player sees their own visitors in the bar.
