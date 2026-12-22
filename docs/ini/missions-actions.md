# Mission trigger actions (`Act_*`)

This page lists the 85 `Act_*` actions of a mission `[Trigger]` with their arguments, defaults and effects. When the trigger's condition becomes true, the mission runs its `Act_*` lines in file order. Each trigger accepts any number of actions. Each action's `Parse` function reads its comma-separated arguments by position.

## File locations and loading order

Put `Act_*` lines inside a [mission trigger](missions.md#trigger). [`ACT_FACTORY`](../../src/Game/Content/Missions/MissionScript.cpp) matches action names without regard to case. [MissionAct.cpp](../../src/Game/Content/Missions/MissionAct.cpp) and [MissionNag.cpp](../../src/Game/Content/Missions/MissionNag.cpp) implement the actions. [Save files](missions-saves.md#triggersave) track active triggers and condition progress. Individual actions have no saved state.

## Conventions

* Types and "label"/"nick" are explained in [missions.md](missions.md#conventions-used-in-the-tables) and [missions-conditions.md](missions-conditions.md#conventions). An **optional** value means the code tests `IsValueEmpty(i)` and keeps the constructor default when it is empty.
* "Quaternion W,X,Y,Z" values are normalised and converted to a matrix at load time; `0, 0, 0, 0` logs an error and gives the identity.
* Words listed for a value are the only ones the code compares (`stricmp`, case-insensitive unless noted); an unknown word silently keeps the default.
* An action without values (`Act_GiveNNObjs`, `Act_PobjIdle`, `Act_RevertCam`) is written with the single placeholder value `no_params` in the stock missions; its `Parse` reads no value, so the text is not interpreted.
* Examples show argument values from the original campaign, without the key. Where scripts use alternate spellings, the table lists them with their frequency.
* The stock missions do not use `Act_PilotParams`, `Act_PlayNN`, `Act_PlayerForm`, `Act_RelocateForm`, `Act_RepChangeRequest`, `Act_SetFlee` and `Act_SpawnShipRel`.

## Trigger and mission-flow control

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_ActTrig` | 0: trigger nickname | id | `CreateID("")` | Queues the trigger for activation; activations queued during an event pass are processed after the pass. | `king_dies` |
| `Act_DeactTrig` | 0: trigger nickname | id | `CreateID("")` | Sets the trigger `INACTIVE` immediately (a `COMPLETE` trigger is left alone) and removes pending activations for it. | `pjh_transport2` |
| `Act_ChangeState` | 0: state<br>1: message id (optional) | str<br>int | -1<br>1 | Sets the mission's desired state: `FAIL`, `SUCCEED`, or `NO_STATE`; any other word gives -1 (not validated). Value 1 is the string-table id of the message shown; the default 1 selects the built-in success/fail text. The mission applies the state after the event pass (`SUCCEED` also advances the story). | `FAIL, 21960` |
| `Act_Save` | 0: trigger nickname to save<br>1: save type (optional) | id<br>int | 0<br>1 | Marks the mission so that the next `[TriggerSave]` records that trigger id, shows mission message 0x762 and calls `pub::Save(player, type)`. | `saveit, 32005` |
| `Act_StartDialog` | 0: dialog nickname<br>1: delay seconds (optional) | id<br>int | 0<br>-1 | Starts a `[Dialog]` (see [missions.md](missions.md#dialog)). A delay is accepted only as -1 or 1..10; any other number (including 0) is replaced by -1 and no timer is created. With a delay (1..10, or an explicit -1) the first execution only arms a timer of that many seconds (-1 expires on the next tick) and the dialog starts when it expires; after each run the action re-arms itself for the next time unless the delay is -1. | `FP7_Rendezvous_transport` |
| `Act_DebugMsg` | 0: text | str (127) | empty | Parsed but never displayed or logged. | `hey` |
| `Act_GiveNNObjs` | none | - | - | Re-numbers and re-sends all navigation objectives to the player. | `no_params` |

## Objectives and texts

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_SetTitle` | 0: string id | int | 0 | Sets the mission title text and re-sends the objectives. | `21800` |
| `Act_SetOffer` | 0: string id | int | 0 | Sets the mission offer text; unless the id is 0 or 1 it is also shown to the player (message type 8). Re-sends objectives. | `21805` |
| `Act_SetNNObj` | 0: objective nickname<br>1: kind (optional) | id<br>str | 0<br>0x3a | Cancels the navigation route and hides every objective except the specified `[NNObjective]`. Kind selects the state code: `OBJECTIVE` = 0x11a, `HISTORY` = 0x12a, `OBJECTIVE_HISTORY` = 0x13a; absent or other word = 0x3a. | `mlog_job` |
| `Act_SetNNState` | 0: objective nickname<br>1: state | id<br>str | 0<br>4 | `ACTIVE` = 1, `INACTIVE` = 4, `COMPLETE` = 3, `FAILED` = 2; other words keep 4. (Value 1 is read even when absent, which gives 4.) | `mlog_21845, ACTIVE` |
| `Act_SetNNHidden` | 0: objective nickname or `all`<br>1: hidden | id<br>bool | 0<br>visible | `all` hides every objective. Otherwise cancels the NN path and shows (`false`) / hides (`true`) that objective; value 1 is read even when absent (an empty value reads as `false`, that is, show). | `mlog_21855, true` |
| `Act_NNIds` | 0: string id<br>1: kind (optional) | int<br>str | 1<br>9 | Displays a message of the specified type. `OBJECTIVE` = message type 7, `HISTORY` = 8, `OBJECTIVE_HISTORY` = 9 (default 9). | `30000, HISTORY` |
| `Act_NNPath` | 0: travel string id<br>1: target string id<br>2,3,4: x,y,z (form A)<br>5: system nickname (form A, optional)<br>2: object label (form B)<br>3: system nickname (form B) | int<br>int<br>float<br>str<br>str (47)<br>str | 0<br>0<br>0,0,0<br>current system | Starts the "NN path": a guided route with objective text. **Form A** (value 4 present): the target is the position `x,y,z`; value 5, if present, names its system, else the player's current system. **Form B** (value 4 empty, value 2 present): value 2 is an object label; if value 3 (system) is present the object's position is looked up by enumerating that system (0,0,0 if not found), otherwise the position is left at 0,0,0 and resolved from the label while the path runs. `Act_SetNNObj` and `Act_SetNNHidden` (non-`all`) cancel the path. | `22210, 22210, dock_ring_Li01_01, Li01` |
| `Act_MarkObj` | 0: label<br>1: mode | str (47)<br>int | empty<br>0 | `pub::Player::MarkObj` on the object(s) with that label or, if there is none, on the object of the universe with that nickname: mode 1 marks (and remembers the name for saves), 0 unmarks; other values are passed to the engine and the bookkeeping returns failure. | `escort, 1` |
| `Act_PopUpDialog` | 0: title string id<br>1: text string id<br>2: buttons (optional) | int<br>int<br>str | 1<br>1<br>0 | Shows a pop-up. Buttons: `YES_NO` = 3, `YES_NO_LATER` = 7, `CLOSE` = 8; absent/other = 0. The player's answer is tested with `Cnd_PopUpDialog`. | `21891, 21925, CLOSE`<br>Also written `Act_Popupdialog` in 16 of 18 uses. |
| `Act_RepChangeRequest` | 0: system nickname<br>1...49: faction nicknames | str | 0 | Arms the "reputation changed" pop-up for the system and faction list (duplicates removed). | Not used in the stock missions. |

## Spawning, removing and moving objects

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_SpawnShip` | 0: ship or group name<br>1: `[ObjList]` nickname (optional)<br>2,3,4: x,y,z (optional)<br>5..8: quaternion W,X,Y,Z (optional) | str (47)<br>id<br>float<br>float | -<br>0<br>-<br>- | Spawns the `[MsnShip]`/`[MsnFormation]` group whose nickname equals value 0 (matched **case-sensitively**; hit points are reset). Values 1 and further are honoured only when value 1 is present: value 1 replaces the first ship's initial objectives (the word `no_ol` keeps them); value 2 non-empty switches to an absolute position (requires 2,3,4); value 5 non-empty adds an orientation. An unknown group does nothing. | `fp7base_escort1, FP7_attackers_hold_position` |
| `Act_SpawnShipRel` | 0: ship name<br>1: `[ObjList]` nickname<br>2: reference label<br>3: mode<br>4,5,6: offset x,y,z<br>7: heading (optional)<br>8: new nickname (optional) | str (47)<br>id<br>str (47)<br>str<br>float<br>float<br>str | -<br>-<br>-<br>-1 (invalid)<br>0<br>-1.0<br>none | Spawns one ship placed relative to the reference object. Mode: `POINT` (0), `DIRECTIONAL` (1), `RELATIVE` (2); other words leave -1. Offset is a vector in the reference frame; a heading >= 0 (degrees, pi/180 applied) yields a rotated frame. With value 8 the spawned ship gets that new nickname. Value 1 `no_ol` keeps the ship's own objectives. | Not used in the stock missions. |
| `Act_SpawnSolar` | 0: `[MsnSolar]` name<br>1,2,3: x,y,z (optional)<br>4..7: quaternion (optional) | str (47)<br>float | -<br>-<br>- | Spawns the named solar. Value 1 non-empty overrides the position (needs 1,2,3), value 4 non-empty the orientation (otherwise the solar's own). | `fp7base` |
| `Act_SpawnFormation` | 0: `[MsnShip]`/`[MsnFormation]` name<br>1..3: position (optional)<br>4..7: quaternion (optional) | str (47)<br>float | -<br>- | Spawns the whole group; the optional values override the group's position/orientation. | `rcruiser_frm_two` |
| `Act_SpawnLoot` | 0: `[MsnLoot]` name<br>1..3: position (optional)<br>4..7: quaternion (optional) | str (47)<br>float | -<br>- | Spawns the loot crate; optional position/orientation override. | `trainingloot` |
| `Act_Destroy` | 0: label<br>1: kind (optional) | str (47)<br>str | -<br>`EXPLODE` | Destroys the object with that label: `EXPLODE` (1) or `SILENT` (0). | `fp7base_escort1, SILENT` |
| `Act_RelocateShip` | 0: label<br>1,2,3: x,y,z<br>4..7: quaternion (optional) | str (47)<br>float | -<br>identity | Teleports the object to the position (and orientation) in the player's current system. | `fp7_transport1, 100000, 102000, 100000` |
| `Act_RelocateForm` | 0: NPC name<br>1,2,3: x,y,z<br>4..7: quaternion (optional) | str (47)<br>float | -<br>identity | Moves the NPC's whole formation: each member is placed at its formation slot relative to the given frame. | Not used in the stock missions. |
| `Act_SetOrient` | 0: label<br>1..4: quaternion W,X,Y,Z | str (47)<br>float | -<br>0 | Rotates the object in place (position unchanged). The quaternion is stored as given (no normalisation in the parser) and converted to a matrix when the action runs. | `PEscort1, 1, 0, 0, 0` |
| `Act_MovePlayer` | 0,1,2: x,y,z<br>3: radius | float | 0,0,0 | If the player's ship is farther than the radius from the point, teleports it to the point (keeping its orientation); otherwise nothing happens. Needs the player in space. | `3254, 1354, -21807, 1` |
| `Act_SetInitialPlayerPos` | 0,1,2: x,y,z<br>3..6: quaternion W,X,Y,Z | float | 0,0,0 / identity | Sets the position and orientation the player will launch with. | `57710, -576, -68758, -0.150000, 0, 0.920000, 0` |
| `Act_RemoveCargo` | 0: `[MsnLoot]` name<br>1: count (optional) | str (47)<br>int | -<br>1 | Removes that many units of the loot's equipment from the player's cargo. | `ashcroft_pod` |
| `Act_LightFuse` | 0: label<br>1: fuse nickname<br>2: delay (optional) | str (47)<br>str (47)<br>float | -<br>-<br>0.0 | Lights a fuse (`fuses.ini`) on the object. | `fp7base, freeport7_main_fuse1`<br>Also written `Act_Lightfuse` in 1 of 138 uses. |
| `Act_DisableTradelane` | 0: trade lane ring nickname | nick | 0 | Drains the ring's shields (disables the lane). | `Li01_Trade_Lane_Ring_34` |
| `Act_LockDock` | 0: target<br>1: gate nickname<br>2: mode | str (47)<br>str (47)<br>str | -<br>-<br>-1 | Locks or unlocks docking at a gate/hole. Target is `Player` or `Everyone` (case-sensitive); other values do nothing. Mode `lock` or `unlock`. | `Player, Li01_to_Li02, lock` |
| `Act_Jumper` | 0: label<br>1: jumper flag | id<br>bool | 0<br>false | Marks every NPC with the label as a gate-jumper (or clears the flag). | `king, false` |
| `Act_SetLifeTime` | 0: NPC name or label<br>1: seconds | str (47)<br>float | -<br>1.0 | Sets the NPC's remaining lifetime (a named NPC, else every NPC carrying the label). | `harmony, 100000`<br>Also written `Act_SetLifetime` in 26 of 86 uses. |
| `Act_Invulnerable` | 0: label (or `Player`)<br>1: invulnerable<br>2: flag (optional)<br>3: max health loss (optional) | str (47)<br>bool<br>bool<br>float | -<br>false<br>false<br>0.0 | Makes the object(s) invulnerable (`pub::SpaceObj::SetInvincible`); the state is remembered for saves. Value 2 (the third argument of `SetInvincible`; the decomp stores it as `m_PlayerCanDamage`) and value 3 (its maximum health loss, a fraction) are passed straight to the engine. | `escort, true, false, 0.990000` |
| `Act_AdjHealth` | 0: label<br>1: delta | id<br>float | 0<br>0.0 | Adds `delta` to the relative health (0..1) of every object with the label, clamped to [0, 1]. | `escort, 0.300000` |
| `Act_Cloak` | 0: label<br>1: cloak | str (47)<br>bool | -<br>false | Activates (`true`) / deactivates (`false`) the cloak equipment on every object with the label; decloaked names are remembered for saves. | `fp7base_attacker1, true` |
| `Act_SetShipAndLoadout` | 0: ship archetype nickname or `none`<br>1: loadout nickname or `none` (optional) | str | 0 | Changes the player's ship archetype and loadout (`pub::GetShipID` / `pub::GetLoadoutID`; `none` skips that part). A loadout name is resolved only if value 1 is present. | `none, none` |
| `Act_ForceLand` | 0: base nickname | str (31) | 0 | Forces the player to land at the base. | `Li01_01_Base`<br>Also written `Act_Forceland` in 2 of 3 uses. |
| `Act_DockRequest` | 0: object nickname | nick | 0 | Orders the first player's ship to dock with the object. | `St02_lair_enter` |
| `Act_AdjAcct` | 0: amount | int | 0 | Adds (or subtracts) cash from the player's account. | `750` |

## NPC behaviour, formations and vibes

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_GiveObjList` | 0: NPC name or `Player`<br>1: `[ObjList]` nickname | str (47)<br>id | -<br>0 | Replaces the NPC's current guide with the specified list of orders. | `fp7base_escort1, ol_fp7_goto_convoy1` |
| `Act_GiveMB` | 0: NPC name<br>1: `[MetaBehavior]` nickname | str (47)<br>id | -<br>0 | Assigns the first guide in the `[MetaBehavior]` list to the NPC. | `quint, mb_to_Leeds` |
| `Act_PobjIdle` | none | - | - | Sends an idle directive to the player's ship. | `no_params`<br>Also written `Act_PObjIdle` in 6 of 42 uses. |
| `Act_PlayerForm` | 0: formation nickname<br>1: NPC name | id<br>str (47) | none<br>empty | Forms the player and the NPC into the formation from `formations.ini`. | Not used in the stock missions. |
| `Act_SetPriority` | 0: label<br>1: priority | id<br>str | 0<br>0 | `NORMAL` -> 1, `ALWAYS_EXECUTE` -> 0, other words 0; applied to NPCs with the label. | `lbl_friends, NORMAL` |
| `Act_PilotParams` | 0: NPC name<br>1: flee mode | str (47)<br>str | -<br>0 | `no_flee` -> 0, `normal_flee` -> 1; other words keep 0. Mode 0 forces the NPC's flee parameters to the "never flee" set; mode 1 re-reads them from its pilot personality. | Not used in the stock missions. |
| `Act_SetFlee` | 0: mode<br>1: NPC name<br>SET_POS: 2,3,4: x,y,z, 5: distance, 6: bool<br>SET_OBJ: 2: object label, 3: distance, 4: bool | str<br>str (47)<br>float | 2 (`CLEAR`)<br>-<br>- | Mode `CLEAR` (2), `SET_POS` (0), `SET_OBJ` (1). Sets or clears the NPC's flee destination. The bool is passed to the engine as-is (SET_OBJ). | Not used in the stock missions. |
| `Act_SetVibe` | 0: label A<br>1: label B<br>2: value<br>3: value (optional) | str (47)<br>str (47)<br>float or word | -<br>-<br>0 | Sets the attitude of object A towards B. Value 2 is the lower bound, value 3 (when present) the upper bound of the range; with only value 2 both are equal. A value is a number when its first character is a digit or `-`; otherwise it must be one of the `REP_*` words (see below), unknown words give -2.0. | `fp7base_escort1, Player, REP_FRIEND_MAXIMUM` |
| `Act_SetVibeLbl` | 0: label A (group)<br>1: label B (group)<br>2, 3: as above | id<br>id | `CreateID(nullptr)` | As `Act_SetVibe` between two label groups. | `lbl_fp7_attackers, fp7base, REP_HOSTILE_MAXIMUM` |
| `Act_SetVibeLblToShip` | 0: label (group)<br>1: ship label<br>2, 3: as above | id<br>str (47) | - | Attitude of each member of a label group towards a ship. | `lbl_fp7_attackers, Player, REP_FRIEND_MAXIMUM`<br>Also written `Act_SetVibeLbltoShip` in 292 of 686 uses. |
| `Act_SetVibeShipToLbl` | 0: ship label<br>1: label (group)<br>2, 3: as above | str (47)<br>id | - | Attitude of a ship towards each member of a label group. | `escort, us, REP_FRIEND_MAXIMUM`<br>Also written `Act_SetVibeShiptoLbl` in 247 of 325 uses. |
| `Act_SetVibeOfferBaseHack` | 0: base object nickname | nick | 0 | Sets the player's reputation towards the base's faction to 1.0 (a hack used by offer missions). | `dock_ring_Li01_01` |
| `Act_SetRep` | 0: label (`Player` allowed)<br>1: faction nickname<br>2: value | str (47)<br>str<br>float or word | -<br>0<br>0.0 | Sets the reputation of the object (or the player) with the faction. Value 2 is a number when the engine's `is_number` accepts it; otherwise it is looked up in the `REP_*` words below (unknown -> -2.0). | `Player, li_n_grp, 0.910000` |
| `Act_EnableEnc` | 0: `[MsnRandEnc]` nickname | str (31) | empty | Resets and enables that random encounter. | `spa_enc1` |
| `Act_DisableEnc` | 0: `[MsnRandEnc]` nickname | str (31) | empty | Disables that random encounter. | `se_nomads_5` |
| `Act_DisableFriendlyFire` | 0...: labels | str (47) | none | Adds each label to the mission's list of "friendly fire excused" labels (saved in `[MissionState]`). Reads values until the first empty one. | `navy_patrol1` |
| `Act_LockManeuvers` | 0 | bool | false | Locks (`true`) or unlocks the player's manoeuvres. | `true` |
| `Act_EnableManeuver` | 0: maneuver name<br>1: enable | str<br>bool | -1 (unresolved)<br>true | Enables or disables one manoeuvre of the player (name via `BehaviorTypes::GetBehaviorID`; unknown names are not validated). | `formation, false` |
| `Act_PlayerEnemyClamp` | 0: min<br>1: max | int<br>int | 2<br>2 | Passed to `pub::AI::SetPlayerEnemyClamp` for the player's ship. | `0, 2` |
| `Act_PlayerCanDock` | 0: allow<br>1...: object nicknames (exceptions) | bool<br>nick | false<br>none | Sets whether the player can dock (`true`) or not (`false`); a listed object gets the opposite setting. | `false` |
| `Act_PlayerCanTradelane` | 0: allow<br>1...: pairs of ring nicknames | bool<br>nick, nick | true<br>none | Sets whether the player can use trade lanes (`true`) or not (`false`); each listed pair (ring A, ring B) is an exception. Pairs are read two values at a time. | `false` |

`REP_*` words accepted where a reputation value is expected (`Act_SetVibe*`, `Act_SetRep`, `Cnd_WatchVibe`): `REP_HOSTILE_MAXIMUM` = -1.0, `REP_HOSTILE_THRESHOLD` = -0.6, `REP_NEUTRAL_HOSTILE` = -0.2, `REP_NEUTRAL` = 0.0, `REP_NEUTRAL_FRIENDLY` = 0.2, `REP_FRIEND_THRESHOLD` = 0.6, `REP_FRIEND_MAXIMUM` = 1.0 ([MissionAct.cpp](../../src/Game/Content/Missions/MissionAct.cpp)).

## Nag actions

A nag is a reminder line that an NPC or the navigation voice plays while the player does not follow an instruction. Each nag has an ID. `Act_NagOff` removes one nag. `Act_NagClamp = true` pauses all of them.

`Act_NagDistLeaving` and `Act_NagDistTowards` use the same timing (`CMissionNagDist`):

1. When the player's ship moves beyond `distance` from the target object or fixed point, a 20-second timer starts.
2. At each timeout, the speaker plays a nag line if the ship is still outside that distance and has moved less than 900 units closer since the last check. Otherwise the nag disarms and its count returns to four. The target type selects `nag_pos`, `nag_dst_ship`, `nag_dst_base`, `nag_dst_hole`, `nag_dst_gate` or `nag_dst_tl`. A speaker in the player's formation stays silent.
3. When the fourth nag line finishes playing, the mission enters `FAIL` and displays the *fail text id*.
4. Docking at the target base or entering the target gate, jump hole or trade lane ends the nag.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_NagGreet` | 0: nag id<br>1: speaker ship name or `none` | id<br>str (47) | 0<br>empty | Greeting nag: when the player's ship finishes launching, the speaker plays `nag_greet_combat` or `nag_greet_normal` (by its combat state). A nag id that already exists is kept (the new one is dropped). The speaker's voice/costume come from its `[NPC]` record. | `greet, escort` |
| `Act_NagDistLeaving` | 0: nag id<br>1: speaker<br>2: target label or `position`<br>label form: 3: fail text id, 4: distance, 5: combat mode<br>`position` form: 3,4,5: x,y,z, 6: fail text id, 7: distance, 8: combat mode | id<br>str (47)<br>str (47)<br>int<br>float<br>str | 0<br>empty<br>empty<br>1<br>4000.0<br>`NAG_OUT_OF_COMBAT` | Nag when the player is leaving the area. With the target `position` (or an empty target) the speaker is dropped and the generic line `nag_leaving_mission_area` is used; `position` takes a fixed point from values 3..5. A distance value of exactly -1 is replaced by 4000.0. Combat mode (case-insensitive): `NAG_IN_COMBAT` (only while the target ship is in combat), `NAG_OUT_OF_COMBAT`, `NAG_ALWAYS`; other words keep the default. An existing nag with the same id is replaced. | `std, escort, escort, 21970, 4000, NAG_IN_COMBAT` |
| `Act_NagDistTowards` | 0: form `OBJ` or `POS`<br>1: nag id<br>2: speaker<br>`OBJ`: 3: target label, 4: fail text id, 5: distance, 6: combat mode<br>`POS`: 3,4,5: x,y,z, 6: fail text id, 7: distance, 8: combat mode | str<br>id<br>str (47)<br>str (47)<br>int<br>float<br>str | `POS`<br>0<br>empty<br>-<br>1<br>4000.0<br>`NAG_OUT_OF_COMBAT` | Nag when the player is **not** approaching the target. In `OBJ` form the distance -1 becomes 4000.0; in `POS` form the distance is used as given. A value 0 other than `OBJ`/`POS` is treated as `POS`. An existing nag with the same id is replaced. | `OBJ, gopittslate, escort, Li01_Trade_Lane_Ring_34, 21985, 1900, NAG_ALWAYS` |
| `Act_NagOff` | 0: nag id | id | 0 | Removes the nag. | `greet` |
| `Act_NagClamp` | 0 | bool | false | Sets the mission's nag clamp (stops all nag processing) and a per-ship flag on every mission NPC (`CContentNpcShip::SetCommMuted`; a muted NPC skips its tether and lead-progress comm events and its pending event timer is cleared). | `true` |

## Comms and audio

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_SendComm` | 0: sender label<br>1: receiver label (or `anyone`, `Player`)<br>2: comm text nickname<br>3: duration (optional)<br>4: voice nickname (optional)<br>5: comm type (optional, with 4)<br>6: head (optional)<br>7: body<br>8...: accessories | str (47)<br>str (47)<br>nick<br>int<br>str<br>int<br>str | -<br>-<br>0<br>-1<br>none<br>0 | Plays a comm from a ship in the player's system. Duration must be -1 or 1..10 (seconds); any other number (including 0) becomes -1, which means 0.5 s (1.0 s when the receiver is the player's ship). Values 4 onwards are only read when value 4 is present; value 6 `NO_HEAD` means no head part; a costume given here is registered with the mission when the receiver is `Player`. | `transport1, escort, DX_M01_0560_TRANSPORT1` |
| `Act_EtherComm` | 0: voice nickname<br>1: comm type<br>2: receiver label<br>3: comm text nickname<br>4: duration<br>5: head (or `NO_HEAD`)<br>6: body<br>7...: accessories | str<br>int<br>str (47)<br>nick<br>int<br>str | 0<br>0<br>empty<br>0<br>-1 | Plays a message without a sender ship. All parameters are required. Duration follows the `Act_SendComm` rules. | `M01a_newark, 196773, Player, DX_M01_0140_STATION_NEWARK, -1, br_captain_head, li_rockford_body`<br>Also written `Act_Ethercomm` in 93 of 236 uses. |
| `Act_PlayNN` | 0: message nickname | nick | 0 | Plays a navigation-network voice message. | Not used in the stock missions. |
| `Act_PlaySoundEffect` | 0: sound nickname | nick | 0 | Plays a sound effect for the player. | `depot_wallah_srtc` |
| `Act_PlayMusic` | 0,1,2,3: track nicknames<br>4: float (optional)<br>5: bool (optional) | nick<br>float<br>bool | 0,0,0,0<br>-1.0<br>false | Sets the player's music (`pub::Audio::SetMusic`, a 4-id + float + flag record). Values 0..3 are the space, danger, battle and override music; value 4 is the fade and value 5 the play-once flag. A value that is empty or the word `none` leaves its slot (or, for 4 and 5, the default) unchanged. If value 0 is empty or the word `no_params` the music is cancelled instead (`pub::Audio::CancelMusic`). | `none, none, none, music_srtc_initial_cue, 3` |
| `Act_AddAmbient` | 0: ambient script file<br>1: room name<br>2: base nickname | str (127)<br>str<br>str | empty | Starts an ambient (background) bar scene in that room of the base; remembered in `[MissionState]`. | `Scripts\Bases\Li_01_Cityscape_gamestart_01.thn, Cityscape, Li01_01_Base` |
| `Act_RemoveAmbient` | 0: ambient script file | str (127) | empty | Stops the scene started by `Act_AddAmbient` with that file name. | `scripts\story\Li_01_Equipment_ambi_s005_ship_01.thn` |
| `Act_AddRTC` | 0: RTC script path<br>1: `repeatable` (optional) | str (127)<br>str | empty<br>not repeatable | Starts a `[CharacterEncounter]` RTC script (see [missions-support.md](missions-support.md#rtc-scripts-characterencounter-files)). Only the exact word `repeatable` (case-insensitive) matters. Remembered in `[MissionState] rtc =`. | `missions\m01a\M000_s002xe_Li01_01_nrml.ini` |
| `Act_RemoveRTC` | 0: RTC script path | str (127) | empty | Marks the started script with that path as finished and releases its character. | `missions\m01a\M001a_s005a_Li01_01_offer.ini` |
| `Act_CallThorn` | 0: Thorn script name<br>1: target label (optional)<br>**or** 1,2,3: x,y,z | str (47)<br>str (47) / int | empty<br>`Player` | Runs a Thorn (cutscene) script (`pub::SpaceObj::RequestSpaceScript`). If value 2 is empty: value 1 is the target (default `Player`), mode 1. Otherwise the target is `Player`, values 1..3 are an integer position, mode 2. Until `Act_RevertCam`, it also makes the player's ship invulnerable, sets the nag clamp, mutes every mission NPC (`CContentNpcShip::SetCommMuted`) and sets the GCS clamp. | `missions\m01a\m01a_fp7_01.thn, fp7base` |
| `Act_StaticCam` | 0,1,2: camera x,y,z<br>3..6: quaternion W,X,Y,Z<br>7: field of view (optional)<br>8: aspect (optional) | float | 0,0,0 / identity<br>0.0<br>0.0 | Switches the player to a fixed camera until `Act_RevertCam`, with the same invulnerability, nag clamp, NPC muting and GCS clamp as `Act_CallThorn`. | `57148.132813, 99.349976, -52280.164063, -0.009337, -0.008945, 0.966306, 0.257073` |
| `Act_RevertCam` | none | - | - | Returns the camera to the player and removes the clamps set by `Act_StaticCam` / `Act_CallThorn`. | `no_params` |

## Random population and space clamps

These actions change global settings. `CMissionScript::EndMission` resets all of them except the GCS clamp, which `Act_RevertCam` clears. Saves record the settings in `[MissionState]` (`random_pop`, `tradelane_attacks`, `att_clamp`, `gcs_clamp`, `hostile_clamp`; the saved `scan_clamp` has no action of its own).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Example from the stock missions |
|---|---|---|---|---|---|
| `Act_RandomPop` | 0 | bool | false | Enables (`true`) or disables random NPC population. | `false` |
| `Act_RandomPopSphere` | 0,1,2: centre x,y,z<br>3: radius<br>4: `on` / `off` | float<br>str | 0<br>`on` | `off` adds a sphere in which no random population spawns; `on` removes such a sphere. Any other word keeps `on`. | `-33290, 0, -27510, 10000, OFF` |
| `Act_RpopAttClamp` | 0 | bool | false | Sets the random-population attack clamp. While it is set, `SpacePopClampBlockAttitudes` raises the attitudes between each spawned random-population formation and the ships in the system that are not random population, including the player, to at least -0.59. `ApplyKillReputation` also skips the reputation change for a kill while it is set. | `true` |
| `Act_RpopTLAttacksEnabled` | 0 | bool | false | Enables random attacks in trade lanes. | `true` |
| `Act_GCSClamp` | 0 | bool | false | Sets the generic communication system (GCS) clamp. While it is set, `IsGcsCommAllowed` refuses every GCS comm (NPC chatter). | `true` |
| `Act_HostileClamp` | 0 | bool | stored value 1 | The value is **inverted** when stored (`true` stores 0, `false` stores 1) and passed to `SpacePopSetHostileClamp`. While the stored value is 0, the single-player encounter spawner skips formations of factions at reputation <= -0.6 with the player, so `true` suppresses hostile encounters. | `true` |
