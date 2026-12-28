---
title: Base rooms, bar characters and story scenes
summary: How a base's rooms are defined and loaded, how the client builds a room scene, how Content.dll chooses and places the bartender, the dealers and the bar visitors of a room, what each character offers, and how story scenes run in a room. Planet Manhattan (Li01_01) is the example throughout.
cover: media/base-interiors-and-characters/cover.svg
schematic: media/base-interiors-and-characters/schematic.svg
tags: [Bases, Missions, Modding]
audience:
  - modders
  - contributors
symbols:
  - CRoomRuntime::Create
  - CRoomRuntime::StartScenes
  - RoomData::ReadFromINI
  - CContentBase::OnPlayerEnter
  - SpawnBasePopCharacters
  - BaseNpc::ChooseOffer
  - BarOffer::Accept
  - CBaseSupport::HandleMessage
  - CContentBase::CreateBarScene
  - CMissionScript::StartRTCScript
  - Server::IServerImpl::LocationEnter
depends_on: []
pipeline_test: false
---

## Scope

This guide documents what happens inside a base after docking: which files define the rooms, how the client builds the scene of a room, how `Content.dll` chooses and places the characters of a room, what a character offers when the player talks to it, and how a mission plays a story scene in a room. Planet Manhattan (`Li01_01_Base`) is the example.

| Part | Code | Data |
|---|---|---|
| Room data | [[BaseData::ReadFromINI]], [[RoomData::ReadFromINI]], [[RoomData::ReadSetScript]] | `universe.ini` `[Base]`, base INI, room INI, set script |
| Base and room entry | [[EnterClientLocationBase]], [[ChangeClientLocation]], [[Server::IServerImpl::BaseEnter]], [[Server::IServerImpl::LocationEnter]] | - |
| Room scene on the client | [[CRoomRuntime::Create]], [[CRoomRuntime::StartScenes]], [[CNavBar::Rebuild]] | room INI |
| Characters of a room | [[CContentBase::OnPlayerEnter]], [[CBasePop::HandleMessage]], [[SpawnBasePopCharacters]] | `missions\mBases.ini` |
| Offers and conversations | [[BaseNpc::ChooseOffer]], [[BuildBarBehavior]], [[BarOffer::Accept]], [[CBaseSupport::HandleMessage]] | `[GF_NPC]`, `scripts\gcs\genericScripts.ini` |
| News and job board | [[CBaseSupport::OnBaseEnter]] | `missions\news.ini`, `[MVendor]` |
| Story scenes | [[CMissionScript::StartRTCScript]], [[CContentBase::CreateBarScene]], [[CRoomRuntime::FindStartScript]] | `Act_AddRTC`, `[CharacterEncounter]` files |

Trading is out of scope: the guide names the hotspot that opens each dealer screen. The [economy guide](#/guide/economy-and-dealers), the [commodity purchase trail](#/trail/buying-a-commodity) and the [interface subject](#/atlas/hud-and-interface) document the dealer screens.

The fixes in this code are always active: [CA-012](../retail_bugs_fixed.md#ca-012) in the room runtime, [CB-073](../retail_bugs_fixed.md#cb-073), [CB-160](../retail_bugs_fixed.md#cb-160) and [CB-161](../retail_bugs_fixed.md#cb-161) in the navigation bar, [CB-201](../retail_bugs_fixed.md#cb-201) in the scene with a mission offer, and [GA-005](../retail_bugs_fixed.md#ga-005) in `Content.dll`. The `[Bar]` keys of [decomp_extended.ini](../ini/decomp_extended.md#bar) set the reputation limits of the offers. [Original bugs and decomp differences](#/guide/base-interiors-and-characters?section=original-bugs-and-decomp-differences) lists them.

## Base and room files

Four files define a room. [World data](../ini/world-data.md#3-base-files-basedata) lists the keys of the first three.

| File | Section | Reader | Read |
|---|---|---|---|
| `universe\universe.ini` | `[Base] file` | [[ReadBaseValues]] | at startup |
| base INI, for example `Li01_01_Base.ini` | `[BaseInfo] start_room`, `[Room] nickname, file` | [[BaseData::ReadFromINI]] | at startup, every base |
| room INI, for example `Li01_01_bar.ini` | `[Room_Info]`, `[Camera]`, `[CharacterPlacement]`, `[Hotspot]`, ... | [[RoomData::ReadFromINI]] | on the first entry into the base, every room of the base |
| set script, for example `scripts\bases\li_01_bar_hardpoint_01.thn` | Thorn entities | [[RoomData::ReadSetScript]] | when the room INI reads `set_script` |

The ID of a room is `CreateID("<base ID in hex>_<room nickname>")`, so the same room nickname at two bases gives two rooms. `start_room` names the room the client enters after docking. A `start_room` that is no room of the base stops the game with a message ([crash offset 3bb07](../crash_offsets.md)).

Rooms stay loaded once read, so a room INI is read once per run. The server loads the rooms of a base on `BaseEnter` ([[BaseDB::LoadBase]]) for the placement queries of `Content.dll`, and the client loads them in [[LoadLocationBase]].

### The set script supplies props, cameras and placements

`set_script` in `[Room_Info]` names a Thorn script whose entities [[RoomData::ReadSetScript]] reads at once:

| Entity | Result |
|---|---|
| `COMPOUND` | A room prop. Its `category` user property selects the `PetalDB.ini` record. Category 0 is the room's main mesh. |
| `CAMERA` | A room camera and a setpoint of the same name |
| `LIGHT` | A room light ([spotlight cones](#/guide/thorn-scenes?section=spotlight-cones-of-light-entities)), the shadow light `LtShadowSource` or the glare light `LtGlareSource` |
| `MARKER` | A setpoint |
| `SCENE` | The ambient colour |

Every setpoint whose name follows the `Zg/...` or `Zs/...` pattern becomes a **character placement**. [[SetpointProperties::ExtractFromName]] splits the name at `/` into prefix, character type (`PC`, `NPC`, `RPC` or `none`), segment, number, name and posture (`Stand`, `SitLow`, `SitHigh`, anything else special). The bar of Manhattan has these placements, among others:

```text
Zg/PC/Player/01/A/Stand          the player
Zs/NPC/Bartender/01/A/Stand      the bartender (segment Bartender)
Zg/NPC/mFloor2/01/A/Stand        a standing visitor
Zg/NPC/mTable3/01/A/SitLow       a seated visitor
```

The sections of the room INI that name a setpoint look it up in this list, so `[Room_Info]` with `set_script` must come first in the file. A `[CharacterPlacement]` creates no placement: it adds a `start_script` to an existing one. `[Spiels]` in stock room files is read by no code.

## Base and room entry

Docking ends with [[SetPendingLandBase]] on the client, at the end of the landing action ([docking trail](#/trail/docking-at-a-base)). The client then leaves space and calls the server for the base and for each room.

```mermaid
sequenceDiagram
  participant C as Client
  participant S as Server.dll
  participant K as Content.dll
  C->>S: BaseEnter
  S->>K: BASE_ENTER
  K->>S: fixtures, news, job board (pub::GF)
  C->>S: BaseInfoRequest
  S-->>C: start room, job board, news
  C->>S: LocationEnter (start room)
  S->>K: LOCATION_ENTER
  K->>S: bar visitors, conversations (pub::GF)
  C->>S: LocationInfoRequest
  S-->>C: characters, behaviours, ambient scripts
  C->>C: PlayScenes
  %% anchor C -> EnterClientLocationBase
  %% anchor S -> Server::IServerImpl::LocationEnter
  %% anchor K -> CBasePop::HandleMessage
```

1. [[EnterClientLocationBase]] sends `BaseEnter`. [[Server::IServerImpl::BaseEnter]] records the base, loads its rooms and dispatches `BASE_ENTER` to the controllers of `Content.dll`.
2. [[LoadLocationBase]] sends `BaseInfoRequest` and waits for the job board and news lists. The server answers with the start room of the base, unless a story scene of the base sets `start_room` ([[BaseEntry::SendStartRoom]]).
3. [[ChangeClientLocation]] sends `LocationEnter`. [[Server::IServerImpl::LocationEnter]] creates the player's own room character ([[RoomEntry::Enter]]) and dispatches `LOCATION_ENTER`.
4. [[EnsureRoomRuntime]] sends `LocationInfoRequest`, builds the room ([[CRoomRuntime::Create]]) and waits for the three lists of the room. It then plays the scenes and builds the navigation bar.

The controllers receive each message in priority order: `GameSupport`, the missions, `BaseSupport`, `BasePop` ([controller table](../re/content.md)). The characters, conversations, news and job board offers that `Content.dll` creates through `pub::GF` are records of the server's [[BaseDB]]. Each record has a filter, the player ID it is for, or 0 for every player. The server sends a record to the client of each player in the base or room that the filter admits.

### Room change

A room tab of the navigation bar fades out and queues the change ([[CExitDoorButton]]). [[ChangeClientLocation]] then:

1. releases the room: `LocationInfoRequest(..., false)` and the destruction of the room runtime with its props, characters, scripts and buttons;
2. sends `LocationExit` for the old room and `LocationEnter` for the new one;
3. builds the new room as in step 4.

The server dispatches `LOCATION_EXIT`, on which `BasePop` removes the bar visitors of the old room, and `LOCATION_ENTER`, on which it creates the visitors of the new room. A virtual room (`set_virtual_room`, used where the dealers share one scene) changes the camera and the navigation bar without a server call. Launching or leaving the base sends `LocationExit` and `BaseExit`, and `BASE_EXIT` removes the fixtures, the news and the job board offers of the visit.

## Room scene on the client

[[CRoomRuntime::Create]] builds the room in this order:

:::excerpt CRoomRuntime::Create
from: runtime->LoadProps\(\);
to: runtime->BuildButtons\(\);
caption: Props, camera, animations, lights, placements, flashlights, ships and buttons of a room
:::

| Step | Data |
|---|---|
| Props | The `COMPOUND` entities of the set script. `RtcSlider` skips props whose `priority` the performance option leaves out. |
| Camera | The set-script camera named by `[Camera] name`. An unknown name leaves the camera at the origin without a message. |
| Animations | `animation` and `animation_oneshot` of `[Room_Info]`, played on the main mesh |
| Placements | Every character placement except the special postures ([[BuildCharacterPlacements]]) |
| Flashlights | `[FlashlightSet]` and `[FlashlightLine]`: blinking lights on hardpoints of the main mesh or on setpoints |
| Ships | `[PlayerShipPlacement]` takes the player's ship with its `landing_script` and `launching_script`. Each ship package of the base market goes to the next free `[ForSaleShipPlacement]`. |
| Buttons | One per `[Hotspot]` |

### Characters on placements

The client receives each character as a record from the server and places it with [[CRoomRuntime::UpdateCharacter]]. A record that names a placement takes that placement. The player's own record names none and takes the first free `PC` placement of its posture. Another player's character needs a free `RPC` placement of its posture. Stock set scripts have no `RPC` placements, so other players are not shown in stock rooms.

:::excerpt CreatePlacedCharacter
from: if \(props.NameAnsi != nullptr
to: return CreateCharacterObject\(props, nullptr, NO_CHARACTER_PLACEMENT, room, true, frame\);
caption: A named placement, or the first free placement of the player's type and posture
:::

[[CCharacterObject::Load]] builds the character from the head, body, hands and accessories of its costume (`bodyparts.ini`, [costume keys](../ini/world-data.md#6-costumes-bodyparts-and-costumes)) and plays the record's script as a looping idle animation from a random start. The placement's segment gives the client role: `Bartender`, `Trader`, `ShipDealer` or `Equipment`.

### Scenes and hotspots

[[CRoomRuntime::StartScenes]] plays the `scene` lines of `[Room_Info]` and the ambient scripts of the server. When a story scene of the room has `autoplay`, it plays next ([Story scenes in a room](#/guide/base-interiors-and-characters?section=story-scenes-in-a-room)). Otherwise the room plays the landing script of the player's ship, the `goodscart_script` and the `start_script` of each occupied placement.

[[CNavBar::Rebuild]] makes one tab of the navigation bar per `[Hotspot]`. The [interface guide](#/guide/hud-and-interface?section=example-a-click-on-repair) follows a click on a tab to its window. A `NewsVendor` hotspot gets a tab only when the base has news. In rooms named exactly `Cityscape`, `Deck` or `Planetscape` the bar adds a Launch tab when the player has a ship.

| `behavior` | Opens |
|---|---|
| `ExitDoor` with `room_switch` | the room |
| `NewsVendor` | the news window (`CNNNews`) |
| `MissionVendor` | the job board (`CNNMissionVendor`) |
| `StartDealer` | the commodity dealer |
| `StartEquipDealer` | the equipment dealer |
| `StartShipDealer` | the ship dealer (`NN_ShipTrader`) |
| `Repair` | ship repair, in the equipment room |
| `FrontDesk`, `MoveLeft`, `MoveRight` | a camera move to the desk or along the room |
| `VirtualRoom` | another virtual room of the same scene |

The `Launch` behaviour is not needed in a room file: the Launch tab is added by name. [Launching from a base](#/guide/launching-from-a-base?section=base-screen-to-space) documents the launch.

When the player clicks a character, [[CCharacterObject::OnHotspotClick]] plays the character's conversation, if it has one, and sends `GFObjSelect` to the server. A character with a dealer role opens its dealer at the end of the conversation, or at once when it has none.

:::excerpt CCharacterObject::OnHotspotClick
from: if \(m_Props.BehaviorID != NO_BASE_DB_HANDLE\)
to: OpenRoleDealer\(m_Role\);
caption: A click plays the conversation and reports it to the server, or opens the dealer
:::

## Characters of a room

`Content.dll` creates three kinds of character for each player. Each character's record has the player's ID as filter, so the characters of one player are not shown to another.

| Kind | Data | Created on | Removed on |
|---|---|---|---|
| Fixture: bartender, dealers | `[mRoom] fixture` of `mBases.ini` | `BASE_ENTER`, in every room of the base ([[CContentBase::OnPlayerEnter]]) | `BASE_EXIT` ([[CContentBase::OnPlayerExit]]) |
| Bar visitor | `[BaseFaction] npc` and `[GF_NPC]` of `mBases.ini` | `LOCATION_ENTER`, in the entered room ([[CBasePop::HandleMessage]]) | `LOCATION_EXIT` |
| Story character | `[Char]` of a `[CharacterEncounter]` file | start of the story scene ([[CContentBase::CreateBarScene]]) | end of the scene |

On `BASE_ENTER` [[CGameSupport::HandleMessage]] reads the base's `[MVendor]`, `[GF_NPC]` and `[mRoom]` sections ([[CContentBase::Load]]) before it creates the fixtures. [Section 5 of the base data reference](../ini/systems-and-bases.md#5-missionsmbasesini) lists every key of `mBases.ini`.

### Fixtures: bartender and dealers

A `fixture = npc, placement, fidget, role` line of an `[mRoom]` puts a `[GF_NPC]` on a named placement. The loader skips the line when no `[GF_NPC]` of that nickname comes before it in the `[MBase]` block or the room has no placement of that name. Planet Manhattan's bar has one fixture:

```ini
[MRoom]
nickname = bar
character_density = 7
fixture = li0101_fix_bartender, Zs/NPC/Bartender/01/A/Stand, scripts\vendors\li_bartender_fidget.thn, bartender
```

| Value | Effect |
|---|---|
| `npc` | The `[GF_NPC]` that supplies costume, voice, name and offers. |
| `placement` | A character placement of the room's set script. |
| `fidget` | The idle Thorn script. When it is empty, [[BarCharacter::Create]] takes a random `FIDGET` script of `genericScripts.ini` for the character's gender and the placement's posture. |
| `role` | `bartender`, `trader`, `equipment` and `shipdealer` select the conversation scripts of the bartender and the dealers ([[BuildBarBehavior]]). Story scenes find a character by its role. |

The dealer screen of a fixture follows the segment of its placement on the client, not its `role`: a trader fixture needs a `Zs/NPC/Trader/...` placement. [[CContentBase::OnPlayerEnter]] skips a fixture whose placement a story scene of the player has reserved, and reuses the player's character of the same role when the room has one.

### Bar visitors

On `LOCATION_ENTER` [[CBasePop::HandleMessage]] fills the room with characters of the base's factions. [[CollectBasePopPlacements]] collects the placements whose name contains the parts `Zg`, `NPC`, a part that starts with `m`, and `A`, in this order and in any case. Placements on which the player already has a character or a reservation are dropped.

| Placements of the Manhattan bar | Bar visitor |
|---|---|
| `Zg/NPC/mFloor2/01/A/Stand`, `Zg/NPC/mFloor3/01/A/Stand`, `Zg/NPC/mFloor3/02/A/Stand`, `Zg/NPC/mTable3/01/A/SitLow`, `Zg/NPC/mTable3/02/A/SitLow` | yes |
| `Zg/NPC/mFloor3/01/B/Stand` and the other `B` and `C` placements | no: not `A` |
| `Zg/NPC/rFloor2/01/A/Stand` | no: `rFloor2` does not start with `m` |
| `Zs/NPC/Bartender/01/A/Stand` | no: `Zs` |
| `Zg/PC/Player/01/A/Stand` | no: `PC` |

[[SpawnBasePopCharacters]] creates `character_density` minus the player's characters already in the room, fixtures included, at most one per placement:

1. It drops the `[BaseFaction]` sections with `weight` 0 or less. In the other sections it drops the `npc` entries whose `[GF_NPC]` has `room` lines without this room. A `[GF_NPC]` without `room` lines can appear in every room.
2. It draws a faction by `weight`, then one of the faction's NPCs and one placement with equal chance. Each NPC and placement is used once.
3. It repeats step 2 until the count is reached or no faction or placement is left.

:::excerpt SpawnBasePopCharacters
from: while \(!factions.empty\(\) && wanted > 0
to: factions.erase\(faction\);
caption: One faction by weight, one of its NPCs and one placement for each bar visitor
:::

In the Manhattan bar, `character_density = 7` minus the bartender leaves six visitors, and the five `A` placements limit them to five. A visitor's role is its `[GF_NPC]` nickname, and its idle script is a random `FIDGET` script. The `affiliation` of a `[GF_NPC]` is replaced by the `faction` of the `[BaseFaction]` that lists it.

:::media media/base-interiors-and-characters/bar_density.png
caption: The Manhattan bar with stock data, character_density = 7 (left), and with character_density = 2 (right), the same random numbers in both runs. Left: the bartender, five visitors and the player's character in the doorway. Right: the bartender, one visitor at a table and the player's character, which stands on the PC placement and is not counted against character_density.
alt: Two views of the same bar from the room camera. On the left seven characters at the counter, at the tables and on the floor. On the right the bartender, one seated character and the player's character standing in the doorway.
recipe: tools/harnesses/fl_probe/scenarios/scene_bar_density.ini
:::

[[BarCharacter::Create]] passes the costume (`body`, `head`, `lefthand`, `righthand`, `accessory` or `base_appr`), `individual_name` and `voice` of the `[GF_NPC]` to `pub::GF::CharacterCreate`. The [character appearance keys](../ini/missions-support.md#specific_npcini) document these keys.

## What a bar character offers

[[BaseNpc::ChooseOffer]] picks one offer when the character is created, so a visitor gets a new offer on every room entry and a fixture on every base entry. It draws the kind of offer by weight among the kinds that apply:

| Offer | `[GF_NPC]` key | Condition | Weight |
|---|---|---|---|
| Mission | `misn` | at least one `misn` line | 30 |
| Bribe | `bribe` | the player's reputation with the bribe's group is below 0.6 (`[Bar] bribe_target_reputation`) for at least one line | 20 |
| Information | `know` | reputation with the character's faction reaches the level of the line and the player has not bought it, for at least one line | 15 |
| Rumour | `rumor`, `rumor_type2` | the player's story stage lies between the two stages of the line, reputation with the character's faction reaches the level and the player has not heard it | highest weight of these rumours |

[[BaseNpcRumor::GetWeight]] gives a rumour weight 64 when its first stage is after the start of the story and its last stage before the end, and (level + 1) × 5 otherwise. The levels 0 to 3 of `know` and `rumor` need reputation 0, 0.2, 0.4 and 0.6 (`[Bar] rumor_reputation_level_0` to `_3`).

:::excerpt BaseNpc::ChooseOffer
from: unsigned int bestRumor = 0;
to: PickByWeight\(choices, &BarOfferChoice::Weight\);
caption: The rumour candidate takes the weight of the strongest rumour.
:::

The offer is then made from the lines of the chosen kind:

| Offer | Line | Price or content |
|---|---|---|
| Mission | a random `misn` line | [[CreateBarMissionOffer]] generates a random mission of the line's type and difficulty range in up to five tries. Without a ship or when generation fails, the character offers nothing. |
| Bribe | a random offered `bribe` line | cost × (0.6 - reputation) × 10, rounded like mission rewards |
| Information | a random offered `know` line | the price of the line |
| Rumour | a rumour by weight | free |

### Conversation and acceptance

[[BuildBarBehavior]] builds the character's conversation from segments of `genericScripts.ini`: greeting, offer, and the answers for accept and decline. A character whose faction's reputation with the player is below 0 (`[Bar] offer_min_reputation`) gives a brush-off and no offer, except the bartender and the dealers. The client sets the cursor and the offer dialog from the conversation's dialog type: bribe, rumour, mission, information, story or brush-off.

When the player clicks a character, `BaseSupport` counts the talk ([[CBaseSupport::HandleMessage]], `GF_OBJ_SELECT`). A rumour is told by the click: the player's state records it, `RUMOR_HEARD` is sent to the missions (`Cnd_RumorHeard`), and the other characters of the room with the same rumour lose their offer. The other offers need the player's answer in the offer dialog, which the client sends as `MissionResponse`. [[BarOffer::Accept]] carries it out:

| Offer | Effect of acceptance |
|---|---|
| Information | Pays the price and records the information as heard. With too little cash nothing happens. |
| Bribe | Pays the price, raises the reputation with the group by 0.6 - reputation, changes the other groups by the rates of `empathy.ini` and rebuilds the job board. With too little cash nothing happens. |
| Mission | Starts the random mission unless the player's group runs a mission. |

After an accepted offer the character has no offer until the player leaves the room (visitor) or the base (fixture).

The server accepts a click or an answer only from a player who sees the character.

> **Original bug, fixed in the decomp:** [GA-255](../retail_bugs_fixed.md#ga-255)
>
> In multiplayer a changed client can accept the offer of a character that only another player sees, and the other player then gets no offer from it. In the decomp the server ignores the click and the answer.

> **Original bug, fixed in the decomp:** [CB-201](../retail_bugs_fixed.md#cb-201)
>
> The game can crash when the player accepts a group mission and the answer of the server arrives after the scene with the offer has ended. This needs a delay of several seconds. In the decomp the late answer is only stored.

## News and job board

[[CBaseSupport::OnBaseEnter]] runs on `BASE_ENTER`:

- When the player has a ship, the player gets the job board offers of the base (`[MVendor] num_offers`, [[BuildMissionVendorOffers]]). [Random missions](#/guide/random-mission-spawn-fixes?section=mission-sequence-from-offer-to-battle) documents their generation.
- Each `[NewsItem]` of `missions\news.ini` whose `base` lines name the base and whose `rank` stages hold the player's story stage becomes a news item ([news keys](../ini/systems-and-bases.md#6-missionsnewsini)). The news window lists the items with `autoselect` first, then those with the icon `critical`, then those with `breaking`, then the others, and opens with the first one selected.

`BASE_EXIT` destroys both.

## Story scenes in a room

A mission starts a story scene in a room with `Act_AddRTC = <file>[, repeatable]`. The file is a `[CharacterEncounter]` script, which names Thorn scripts and characters ([RTC script keys](../ini/missions-support.md#rtc-scripts-characterencounter-files)). Mission 1 adds the offer of Juni in Manhattan's equipment room:

```ini
[CharacterEncounter]
Location = Li01_01_base, Equipment
offer = scripts\story\s005a_offer_juni_li_01_Equipment_01.thn
decision = scripts\story\s005e_decision_juni_li_01_Equipment_01.thn
accept = scripts\story\s005b_accept_juni_li_01_Equipment_01.thn
reject = scripts\story\s005c_decline_juni_li_01_Equipment_01.thn
autoplay = true
mission_text_id = 21805
nooffer_text_id = 1840
relocate_player = Cityscape

[Reserve]
spot = Zg/NPC/mFloor2/01/A/Stand
spot = Zg/NPC/mFloor2/02/A/Stand

[Char]
npc = juni
actor = juni
fidget = scripts\extras\fidget_stand_female_NULL.thn
```

[[CMissionScript::StartRTCScript]] loads the file and starts the scene only when its `Location` base is the player's base. A scene added in space starts on the next base entry ([[CMissionScript::OnBaseEnter]]).

:::excerpt CMissionScript::StartRTCScript
caption: The scene starts only when its base is the player's base.
:::

[[CContentBase::CreateBarScene]] then:

1. reserves the `[Reserve]` spots, so that no fixture or bar visitor takes them;
2. for each `[Char]`, reuses the player's character in the room whose role is the `actor` value, or creates a character from the `specific_npc.ini` record named by `npc` or `actor`;
3. gives the first role's character one conversation with the Thorn scripts in the order `walkup`, `greet`, `action`, `offer`, then `decision` with the offer dialog and `accept` or `reject` (also read as `decline`).

With `autoplay`, the client plays the scene when the player enters the room ([[CRoomRuntime::FindStartScript]]), in place of the room's entry scripts. Without it, the scene plays when the player clicks the character. A scene added while the player is in its room plays after the next entry into the room. At the end of the scene the client sends `RTCDone`, on which `Cnd_RTCDone = <file>` fires, and moves the player to `relocate_player`.

| Event | Effect on the scene |
|---|---|
| The scene starts, by `autoplay` or by a click on its first character | A scene without `decision` is finished, unless it is `repeatable`. |
| The player accepts or declines the offer | The scene is finished, unless it is `repeatable`. |
| `Act_RemoveRTC = <file>` | The scene is finished and the character loses the conversation. |
| `LOCATION_EXIT` | Finished scenes release their characters and reservations. Roles of unfinished scenes in the room stay. |
| `BASE_EXIT` | Every scene releases its characters. Unfinished scenes start again on the next base entry. |

> **Original bug, fixed in the decomp:** [CB-289](../retail_bugs_fixed.md#cb-289)
>
> A scene with an offer is finished as soon as it starts. When the player closes the game before the answer, `BASE_EXIT` drops the scene and the automatic save has no `rtc` line for it. The trigger that added the scene has already fired, so the mission is not offered again.

`Act_AddAmbient = <thn>, <room>, <base>` plays a Thorn script in a room as an ambient script of the room, until `Act_RemoveAmbient`. [Mission scripting](#/guide/mission-scripting?section=trigger-loading-activation-and-firing) documents how triggers run these actions.

:::media media/base-interiors-and-characters/juni_offer.mp4
caption: The autoplay scene of Juni from Mission 1 in the Manhattan equipment room, at 4x speed, from the room entry to the offer dialog. A test mission adds the scene with the Act_AddRTC line of m01a.ini. The dialog opens 52.8 s after the start of the scene.
alt: The player stands at his ship in the equipment room, Juni walks up and talks to him, then the mission offer dialog with Accept and Decline opens.
symbols: [CMissionScript::StartRTCScript, CContentBase::CreateBarScene, CRoomRuntime::FindStartScript]
recipe: tools/harnesses/fl_probe/scenarios/scene_rtc_juni.ini
:::

## Original bugs and decomp differences

| ID or setting | Code | Original | Decomp |
|---|---|---|---|
| [GA-005](../retail_bugs_fixed.md#ga-005) | [[CBaseSupport::HandleMessage]], `CBasePop` | A debug breakpoint ends the process for a base exit without a visit record and for a second `BasePop` controller. | The process continues. |
| [CA-012](../retail_bugs_fixed.md#ca-012) | [[CRoomRuntime::UpdateCharacter]] | A 65th character of a room overwrites the scene flags. | It is not created. |
| [CB-073](../retail_bugs_fixed.md#cb-073), [CB-160](../retail_bugs_fixed.md#cb-160), [CB-161](../retail_bugs_fixed.md#cb-161) | [[CNavBar::Update]], [[CNavBar::ActivateButton]], [[CNavBar::CharacterClicked]] | The location frame flickers, a second dealer click leaves the dealer closed, and a dealer click during a room change can crash. | Fixed. |
| [CB-328](../retail_bugs_fixed.md#cb-328) | [[CNavBar::Rebuild]] | A click on another dealer while the repair window still shrinks leaves the bar with a deleted button. | [[CNavBar::Rebuild]] ends the animation and forgets the button. |
| [CB-334](../retail_bugs_fixed.md#cb-334) | [[GFScriptSequence::Play]] | A behaviour without a script crashes the client. | It ends in the next frame. |
| [CB-201](../retail_bugs_fixed.md#cb-201) | [[GFScriptSequence::~GFScriptSequence]] | An answer of the server to a group mission that arrives after the scene can crash. | It is only stored. |
| [CB-289](../retail_bugs_fixed.md#cb-289) | [[CMissionScript::OnCharacterSelect]], [[CMissionScript::OnOfferResponse]] | A story offer is lost when the game is closed before the answer. | The scene stays in the save. |
| [Crash offset 12e10](../crash_offsets.md) | [[CContentBase::Load]] | A `[BaseFaction] npc` without `[GF_NPC]` crashes the bar population. | The NPC is left out with an error line. |
| [Crash offset 63a98](../crash_offsets.md) | [[LoadGenericScripts]] | A script line without known `set_segment`, `set_gender` or `set_posture` is stored outside the table. | The line is left out with an error line. |
| [Spotlight falloff](../deviations.md#spotlight-falloff-in-base-interiors) | [[CEngineLight::SetLight]] | Thorn spotlights with equal inner and outer angles have a hard edge. | The inner angle of every spotlight is divided by 1.75. |
| `[Bar]` keys | [[src/Game/Content/Bases/BaseNpcRecords.cpp]], [[src/Game/Content/Bases/GenericScripts.cpp]] | Fixed values | Set in `decomp_extended.ini`. The defaults are the original values. |

`[Bar] npc_records_per_base` (default `true`) keeps a bar character's talk count and mission state per base. With `false`, the first record of the character at any base is used at every base.
