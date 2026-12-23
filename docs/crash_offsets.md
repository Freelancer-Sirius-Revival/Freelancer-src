# Crash offsets

This page lists the crash offsets of the original game with the function in the decomp, the cause
of the crash and the decomp's response. It is for players, server operators and modders who have
the module and hexadecimal offset from the Windows crash dialog of the original. The offsets are
those of The Starport's Crash Offsets wiki and forum thread and of FLHook's crash catcher. Rows
marked "Not reported" were found in the code. The offsets belong to version 1.1; those of
version 1.0 say so.

The decomp usually skips an invalid item and logs the file, section or ID in `FLSpew.txt`. If the
game cannot continue, it displays an error and stops. Where the cause of a crash is unknown, a
check only prevents the crash. The decomp also has checks at places without a known crash offset
(see [deviations](deviations.md)).

The tables omit the common log prefix `<file>(<line>) : *** ERROR: `. An `<id>` is a hashed
nickname or an object ID, printed as a number and, in some messages, followed by the nickname in
parentheses.

The [probe scenarios](../tools/harnesses/README.md) `tools/harnesses/fl_probe/scenarios/crash_*.ini`
reproduce the cases that game data triggers during normal play. `mp_shot_off_gun.ini` reproduces
124bd of `engbase.dll` on a server.

## common.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| af690 | `INIReader::INIReader` | FLHook allocates 1,024 bytes for an INI reader that requires 5480. The constructor writes past the allocation. | No change. The compiler determines the size of every reader the decomp allocates. | |
| 5e010 | `CFuse::UnBurn` | An `ignite_fuse` chain that leads back to the same fuse with the same sub-object and time (shipped in the `li_cruiser`, `br_destroyer`, `freeport7` and battleship fuse files) makes the inner `UnBurn` erase the burn the outer call is still working on. | The outer call removes the burn before undoing its actions. The inner call then finds nothing to remove. The data is valid, so nothing is logged. | |
| e3f9d | `p_calloc` (physics library) | The allocation fails when the 32-bit process has no address space left. | No change. | |
| f24a0 | `IVP_VHash::RemoveElem` | The same damage as fc376: the element to remove is not in the hash, and the original writes to address 0 on purpose. | The decomp returns no element and the callers ignore it. | |
| 103141 | `IVP_Priority_Pool::Insert` | An insert into an empty hull pool reads an entry far past the pool when the hull value is not a number or above 1e10 (see f20e3). | An empty pool takes the entry as its head. | |
| 603d6 | `IObjInspectImpl::IsTargetable` | The inspection interface still references a destroyed object. | No change. Which caller keeps the reference is unknown. | |
| 4f486 | `CObject::~CObject` | The object is deleted at the end of the program, after the static object lists of `common.dll`. Which object lives that long is unknown. Reading of `.cmp` files is not involved. | No change. | |
| 10dea | `GoodInfoList::ReadGoodBlock` | A commodity or equipment good with no `equipment` line has no equipment archetype, and the loader reads through the missing archetype. | The good is skipped; market lines that name it are skipped. | `<goods file>: [Good] <nickname> has no equipment line; the good is left out` |
| 91f38, 91eb8 (version 1.0) | `PlayerData::LoadSaveRecord`, fault in `CEqObjArchetype::GetUndamagedCollisionGroupList` | A blank or unknown `ship_archetype` in a save gives no ship archetype, and its collision groups are read through it. | The character is not loaded ("Failed to load saved game"). | `<save path>: [Player] ship_archetype = <value> names no ship; the character is not loaded` |
| 5be63 | `AsteroidField::Load`, `CAsteroidExclusionZoneMgr::back` | An exclusion line whose zone does not exist adds no zone, and the keys after it (`exclude_billboards`, `billboard_count`, `exclude_dynamic_asteroids`, `empty_cube_frequency`) go to the last zone of an empty list. | The keys apply to the zone the last exclusion line added; with none they are ignored. The client's nebula loader already tests this. | `AsteroidField linked to missing Exclusion Zone (<zone>) in file named (<file>)`, then per key `<file>: [Exclusion Zones] <key> follows no existing exclusion zone; the line is ignored` |
| 25cc9 | `PhySys::CController::Register` | A `.sur` part without a surface block builds no physics body, and a controller is then registered on the missing body. | The controller is not attached. | `An object of archetype <id> (<model file>) has no physics body; its controller is not attached` |
| 62555 | `ResolveLaneStart`, caller `CDockBehavior::RecomputeApproach` | A lane ring whose `prev_ring` and `next_ring` name no existing object has no next ring, and its position is read through the missing ring. | The server refuses docking at the ring. | `Tradelane ring <id> has no prev_ring or next_ring that exists; docking with it is refused` |
| f20e3, f20e7 | `CheckHullSynapsesAndReset` | The hull loop runs on an empty pool when a hull value is not a number or above 1e10, and calls through an entry past the pool. A speed above about 1e9 m/s is enough. A mod can reach it when it raises the speed limit. | The loop stops on an empty pool. | |
| c22fe, c21de (version 1.0) | `Reputation::LoadFeelings` | The reputation entries of a save's `[Group]` that `initialworld.ini` does not define go into a map that does not exist. | The group's lines are skipped; a log line is added. | `<save file>: [Group] <nickname> names no group of the [Data] groups file (initialworld.ini); its rep lines are ignored` |
| aa91a | `EquipDesc::GetCargoSpaceOccupied`; `GoodInfoList::ReadGoodBlock` | A cargo item whose id names no equipment is measured through the missing archetype. A ship package's `addon` line that names no equipment puts such an item into the bought ship. | The goods loader leaves such an addon out; an item from a save or the network occupies no cargo space. | `<goods file>: [Good] <package> names addon <name>, which is no equipment; the addon is left out` / `Equipment <id> of a cargo item does not exist; the item occupies no cargo space` |
| 4aa02 (version 1.0), 4a6b2 | `CNonPhysAttachment::Connect`, fault in `ComputeExplosiveImpulses` | The model of a gun or other equipment lacks the hardpoint that `HP_child` names, usually `HpConnect`. The equipment counts as mounted but has no place on the ship, and the game crashes when it flies off the exploding ship. Without this fault the original crashes at 33be4 next. | The equipment counts as not mounted. | `CAttachedEquip: Failed to connect <hardpoint> on <model> to <hardpoint of the ship> (Ignorable)` |
| 9143 | `CopyLoadout`, caller `CStarSystem::CreateSolar` | The loadout of a mission solar names no loadout in `loadouts.ini`, and the loadout is copied from the missing record. | The object is created without the loadout. | `Loadout <id> of object <id> does not exist; the object is created without it` |
| 9fbeb | `CostumeDescriptions::GetCostumeGender` | A costume part id that no bodyparts file has is read through the missing part. `mbases.ini` and save files resolve their part names at load, so an unknown name there leaves the character out or the part empty; an id from the network reaches the function. | The part counts as one with no gender. | `Costume <body\|head\|left hand\|right hand> <id> names no body part of the bodyparts file; it counts as a part with no gender` |
| 4fe6c | `CLaunchAction::CLaunchAction`, lookup in `IClientImpl::SendServerLaunch` | The server launches the player's ship from a base object the client's system file names differently, so the client has no such object. | Stops with a message: the player's ship cannot leave the base. | `The server launches the player's ship from object <id>, which this client's system files do not have; the game cannot go on` |
| 45c30 | `AsteroidField::PopulateAsteroidsInternal` | An `[Asteroids]` block of a system file names a zone the system does not have; the field is kept and its cubes are built from the missing zone. | The field is skipped on the client and the server, and a field without zone creates no cubes. | `AsteroidField (<file>) linked to missing Zone (<zone>); the field is left out` |
| 96879 | `CGunArchetype::GetHPType` | A gun whose `projectile_archetype` does not exist reads its hardpoint type through the missing munition. | The gun fits no hardpoint. | `[Gun] <gun> names projectile_archetype <munition>, which does not exist; the gun fits no hardpoint` |
| f1e32 | `CheckHullSynapsesAndReset`, inlined in `set_transformation` | The same as f20e3. | Same check as f20e3. | |
| fc376 | `IVP_OV_Node::~IVP_OV_Node` | A speed that is not a number, or a position more than about 1e11 m from the centre, damages the tree of the collision detection. A node is then removed from a parent that does not list it, and the removal reads past the list. | The node is unlinked only when the parent lists it. The server refuses such positions from clients. | |
| fd32b | `IVP_OV_Tree_Manager::remove_ov_element` | The same removal as fc376 for an element its node does not list. | The removal ends when the element is not found. | |
| c9b78 | `CRDLRefNode::Update` | A text reference node points to a display list that has been freed. What frees it is unknown. | No change. The node cannot tell that the list is freed. | |
| 97e93 | `LoadMotorSection` in `Archetype::LoadEquipment` | A `[Motor]` section with no nickname takes the redefine path and calls through a motor that does not exist. The `force_gun_ori` and `requires_ammo` values are not involved. | The section is skipped. | `<equipment file>: [Motor] has no nickname; the section is left out` |
| 10dce | `GoodInfoList::ReadGoodBlock` | A good whose `equipment` line names an equipment that does not exist; the same failed lookup as 10dea. Goods missing from base markets are the effect of the left-out good. | The good is skipped. | `<goods file>: [Good] <nickname> names equipment <equipment>, which does not exist; the good is left out` |
| 52753 | `CShip::Init`, lookup in `CELauncher::CELauncher` | A launcher whose projectile does not exist is created anyway, and the ship reads its ammunition settings through the missing munition. | The launcher is left out of the ship. | `Object(<ship arch>): launcher <gun> names projectile <munition>, which does not exist; the launcher is left out` |
| 5da50 | `CFuse::CFuse` copy, callers `CClientEquippedObj::LightFuse`, `CSrvEqObj::LightFuse` | A fuse name that no fuse file defines is looked up without an end test, and an unrelated value is copied as a fuse. | Both callers test the lookup. | `Fuse(<id>) not found in FuseDB. Aborting.` |
| 44a99 | `AsteroidField::Load` | An `asteroid` line of a `[Cube]` names no asteroid archetype and is loaded through it. | The line is ignored. | `<field file>: [Cube] asteroid <nickname> names no asteroid archetype; the line is ignored` |
| f1e2a | `CheckHullSynapsesAndReset` | The same as f20e3. Model data is not involved. | Same check as f20e3. | |
| 6c282 | `CFormationBehavior::Evaluate` | The formation still references a destroyed leader. | No change. The reference is normally cleared when the leader is destroyed; why it stays is unknown. | |
| 10ac1, 10d61 (version 1.0) | `GoodInfoList::ReadGoodBlock` | A ship package's `hull` line names no good defined before it. | The package is skipped. | `<goods file>: [Good] <package> names hull <name>, which is no earlier good; the good is left out` |
| 5d9d4 | `CFuse::CFuse` copy | The same failed fuse lookup as 5da50; for a mission solar it is the `death_comm` fuse that no fuse file defines. | The callers test the lookup. | `Fuse(<id>) not found in FuseDB. Aborting.` |
| 1ace | `RoomData` copy (not in the decomp) | The instruction at the offset reads no game data and faults only with a damaged stack. No link to `.sur` data. | No change. No data error identified. | |
| b186 | map erase helper (not in the decomp) | The same as 1ace. | No change. No data error identified. | |
| 401af | `CEqObj::LoadArchGroups` | A save or the server names a collision group that the ship does not have. A character with 256 or more items also causes it: the character packet counts the items in one byte, so the client reads the rest of the packet wrongly. | The group is left out. The packet holds at most 255 items; the client gets the complete list in a second packet. | `Object <id>: archetype <ship> has no collision group <n>; the group is left out` |
| e3f04, e3f0c | `PhySys::BeamBodyToWorldPose` | Not reported. The same loop as f20e3. | Same check as f20e3. | |
| 10960c | `IVP_Ledge_Sweep_Evaluator::SearchContactTime` | The search for the time of a contact gets a time that is not a number and goes past its table of 21 entries. Where the time comes from is unknown; the damage of fc376 is a possible source. | The search ends at the last entry without a contact. | |
| ad21d | `FLIDMaker::CreateStaticID` | The pointer to the name is invalid. The caller is unknown. | No change. | |
| af6fc (version 1.0) | `INIReader::INIReader` | The constructor is called for an invalid address, as in af690. The caller is not in `common.dll`. | No change. | |
| ecaf6 | `IVP_OV_Element::~IVP_OV_Element` | An element of the collision detection outlives its physics object. The cause is unknown. | No change. | |
| f2597 | `IVP_VHash::FindElem` | The table of a hash in the physics library is freed or damaged. The cause is unknown. | No change. | |
| 13c288 | none | The offset lies in a table of function addresses, so a call through a damaged or freed object went there. | No change. The offset is unresolved. | |

## content.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 490a5 | `CGcsConversationManager::QueueConversation` | The fault follows a failed allocation of a conversation; the dying-ships case does not reach it. | No change. Memory is exhausted. | |
| c45a2 | `SetLeaderGuideTargets` | The instruction at the offset cannot fault; the offset belongs to another build, probably to the cause of c458f. | No change. The offset is unresolved. | |
| 47bc4 | `CGcsFidgetConversation::CGcsFidgetConversation` | A formation leader or a single ship without a guide starts a fidget conversation that reads the missing guide. | The conversation is dropped. Runtime state, no line. | |
| 5ccd4 | `Formation::IsPlayerSlot`, callers `PlaceFormationBlocks`, `FormFormation` | An encounter's `formation` or `formation_by_class`, a `faction_prop.ini` formation line or a random encounter names a formation that `formations.ini` does not define. | The formation is not spawned, the faction line is skipped. | `Encounter <id> names formation <id>, which does not exist; the encounter formation is not spawned` / `<faction_prop.ini>: [FactionProps] <aff> names formation <name>, which does not exist; the line is left out` / `Random encounter formation <id> does not exist; the formation is not spawned` |
| db0f1 | `PlaceCruising` | A `patrol_path` encounter in a zone without `path_label` is placed on the zone's missing path. | The formation is not placed on a path; the other placements are tried, else it is not spawned. | `System <system>: zone <id> has a patrol_path encounter but no path_label; its formations are not placed on a path` |
| 9100f | `CSystemInfo::RebuildTradeLanes` | A ring vector is copied from a lane record that is no longer valid; the ring-to-lane map kept pointers into the lane list of the previous load. | The map is emptied with the lanes. Whether this is the reported case is unknown. | |
| 9566d | `NpcArchFitsShipLine`, loader `CFactionProps::LoadFactionProps` | An `npc_ship` line of `faction_prop.ini` names no `[NPCShipArch]`, and its classes are read through it. Trade lanes are not involved. | The line is skipped at load. | `<faction_prop.ini>: [FactionProps] <aff> names npc_ship <name>, which does not exist; the line is left out` |
| c465f (version 1.0) | `SetLeaderGuideTargets` | The same as c458f. | Same check as c458f. | |
| 55727 | `EncounterParameters::Spawn`, loader `EncounterParameters::Load` | A `permutation` line names a formation index the file does not have. | The entry is left out of its permutation. | `<file>: [Creation] permutation line <n> names formation <i>, but the file has <n> [EncounterFormation] sections; the entry is left out` |
| e99458f | `SetLeaderGuideTargets` | The offset lies outside the module. The patrol leader may have no docking point because no base along the route lists its faction in `[BaseFaction]`. | The patrol skips docking if it has no destination. | |
| 12e10 | `SpawnBasePopCharacters`, check in `CContentBase::Load` | A `[BaseFaction]` `npc` line names an npc that has no `[GF_NPC]` in the base's `[MBase]` block, and the npc's rooms are read from the missing entry. Costumes are not involved. | The loader skips the NPC in this faction. | `mBases.ini: [mBase] <base>: [BaseFaction] <faction> names npc <id>, which has no [GF_NPC]; the npc is left out` |
| 956e4 | `NpcArchFitsShipLine` | The same missing `[NPCShipArch]` as 9566d. | Same check as 9566d. | as 9566d |
| 95598 | `GetShipLineFactions`, list built in `LoadFactionProps` | A reputation group of `initialworld.ini` without `[FactionProps]` is walked as an encounter faction. | The group is left out of the encounter factions. | `<faction_prop.ini>: reputation group <id> has no [FactionProps]; it is left out of the encounter factions` |
| 6c216 | `CPatrolRoute::Update`, check in `EncounterParameters::SpawnFormation` | A `patrol_path` leader placed at a dock (any arrival other than `cruise`) has no path. | Such a formation is not spawned. | `Encounter <id> has behavior patrol_path and an arrival other than cruise; a formation placed that way has no path and is not spawned` |
| 53b9f | `EncounterParameters::Load` | An encounter file without `[EncounterFormation]` reads the first formation of an empty list. A missing `[Creation]` does no harm. | The encounter spawns nothing. | `<file>: encounter <id> has no [EncounterFormation]; it spawns nothing` |
| d9151, d9021 (version 1.0) | `CSystemInfo::GetEncounterParameters`, check in `ZonePopulation::ParseValue` | A zone's `encounter` names no `[EncounterParameters]` of the system, or one whose file cannot be opened. | The zone leaves the encounter and its faction lines out. | `<system ini> line <n>: [Zone] <zone> names encounter <name>, which has no [EncounterParameters] in the system; the encounter is left out` / `<system ini>: [EncounterParameters] <name> names file <file>, which cannot be opened; the encounter is left out` |
| c491f | `PlaceCruising`, blocks from `EncounterParameters::BuildFormationBlocks` | The first ship line of a formation rolls 0 ships, so the spawn has no leader. | Such a spawn is dropped; the load reports a first ship line with a minimum below 1. | `<file>: the first ship line of [EncounterFormation] <i> has a minimum count of <n>; a spawn without a ship from it is dropped` |
| 63a98 | `LoadGenericScripts`, `LoadGcsExclusions` | A `GCSExcl.ini` script line before any `voice` line, or a `genericScripts.ini` script without a known `set_segment`, `set_gender` and `set_posture`, is stored outside the script table. Voice keys are not involved. | The line is skipped. | `<file> line <n>: [GCS_Exclusions] script <name> has no voice line before it; the line is left out` / `<file> line <n>: [GenericScripts] script <name> has no known set_segment, set_gender or set_posture before it; the script is left out` |
| 639c6 | as 63a98 | The same copy as 63a98. | Same checks as 63a98. | as 63a98 |
| c458f | `SetLeaderGuideTargets` | A cruising leader whose path has no usable dock object picks from an empty list. | The leader gets no dock point. | |
| bd173 | `CSpaceSupport::PrepareLoot` | A good without its own `[mLootProps]` uses `default_commodity` or `default_equipment`; when that default record is missing too, the loot settings are read through it. | Such an item drops nothing. | `lootprops.ini has no [mLootProps] default_equipment; loot without its own record is not dropped` |
| f7c2f | `BuildRmShipGroup` | `RMLootInfo.ini` has no `[RMBonusLoot]` with a weight for the enemy faction at the mission's difficulty. | The ships spawn without bonus loot. | `RMLootInfo.ini has no [RMBonusLoot] with a weight for faction <id> at difficulty <d>; its random mission ships drop no bonus loot` |
| 49c95 | `CGcsDockHailHandler::HandleMessage` | A second space-support object in one process adds the shared dock hail handler twice, so each hail timer arrives twice and the second removes from an empty list. | A handler is added once, and the timer removes only from a non-empty list. The data is valid. | |
| 1833f | `CMissionScript::ActivateTrigger` | A `[Trigger]` without a `Cnd_` line has no condition, and activating it calls the missing condition. | The trigger is skipped at load. | `<mission file>: [Trigger] <nickname> has no Cnd_ line; the trigger is left out` |
| 512ac | `CRandomMissionLoader::CollectZonesThroughJumps`, check in `PickObjectiveZone` | An offering faction without `[FactionProps]` is asked for its jump preference. | The faction's random missions are not offered. | `faction_prop.ini has no [FactionProps] for faction <id>; its random missions are not offered` |
| 1aa9f | `CMissionScript::OnPlayerMissionChanged` | When the player's mission is cleared, the first objective is resent from an empty objective list. Why the list is empty is not traced. | Nothing is resent. | `Mission controller <id>: player <n> has no objective when the player's mission ends; no objective is resent` (warning) |
| 89651 | `std::list::clear` in the shortest-path tables | A path table that is cleared or copied contains a corrupt list. Reputation code does not reach these tables. | No change. The cause is unknown; a review found no double free or buffer overrun. | |
| 2d541 | `CActPobjIdle::Execute` | `Act_PobjIdle` orders the player's ship, which does not exist while the player is docked or dead. The act concerns the player's ship only, no NPC. | The action has no effect. | `Act_PobjIdle: player <n> has no ship in space; the act does nothing` (warning) |
| 25cc9 | `CActLockDock::CActLockDock` | The offset lies inside an instruction; the act uses no base pointer. | No change. The offset is unresolved. | |
| 2fe8f | `std::list::erase` (68 callers, among them `CContentShipBase::CancelDirectives`) | The iterator refers to a deleted entry or a destroyed list. | No change. The crash report does not identify the list. The directive lists of NPC ships keep their iterators valid. | |
| 55796 | `EncounterParameters::Spawn` | The offset lies inside an instruction. A damaged return address or another build can explain it. | No change. The offset is unresolved. | |
| 55540 | `EncounterParameters::Spawn`, pick in `Refresh` | Permutation weights that add up to 0 or less give no pick, and the spawn reads the entries past the last permutation. | The encounter spawns nothing. | `<file>: the [Creation] permutation weights add up to <sum>; the encounter spawns nothing` |
| f7bf2 | `BuildRmShipGroup` | `VignetteCriticalLoot.ini` has no `[critical_loot]` for the group's faction with the needed type. | The offer is not made. | `VignetteCriticalLoot.ini has no [critical_loot] for faction <id> with type <type>; random missions that need it are not offered` |
| c71ae | `ResetFormationState` in `CSpaceSupport::HandleMessage` | A ship that no longer exists leaves its formation. | The message has no effect. | |
| c71a0 | `ResetFormationState`, `pub::StateGraph::GetStateGraph` | The state graph of a ship that no longer exists has the number -1, which is used as an index. The fault can also be at 5e6c of `dacom.dll`. | A number outside the table gives no state graph. | |
| d8e14 | `CSystemInfo::RemoveTradeLaneShip` | A ship leaves a ring that belongs to no trade lane. | The message has no effect. | |
| 5ed9a | `CGameSupport::HandleMessage` | A ship enters a trade lane that has no record. A system has records only for the lanes of its first 128 rings. | The limit is 1024 rings. For a lane without a record the message has no effect. | |
| 6c033 | `CPatrolRoute::Update` | An NPC that takes over the patrol of its destroyed leader has not had an order yet. | It flies to the next point of the patrol. | |
| 93b01 | `CContentNpcShip::CContentNpcShip` | The faction of an NPC has no `[FactionProps]` section, or the server had no free reputation ID. | The NPC looks for no cargo. | |
| ab23d | `CRandomMissionObject::CRandomMissionObject` | A group accepts a random mission while a member is at the character selection. | The member is skipped and joins the mission on entering space. | |
| eb4b5 | `CRmRuntimeMachine::UpdatePlayerObjectives` | A member of a random mission goes to the character selection and is in no system. | The member is skipped. | |
| 150ce | `CBaseSupport::OnMissionResponse` | A player answers a mission offer after leaving the base. | The answer has no effect. | |
| c608d | `PlaceCruising` in `PlaceSpawnFormation` | FLHook catches a fault in this call. The original does not test the zone, its patrol path or the guide of the leader. | A patrol without a zone or a usable path is not placed. | |
| 16bb3 | `CContentPlayerStateBase::GetAffiliation` | The object is missing or freed. The caller is unknown. | No change. | |
| 13bb3 | none | The offset lies inside an instruction in both versions. | No change. The offset is unresolved. | |

## server.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 3954990 | `Server_GetLaunchPosition` | The offset lies outside the module. The report suggests that a base with `universe.ini` and `mbases.ini` entries but no object in its system has no launch point (the fault of 14990). | The ship launches at the system's origin. | `Base <base> has no object in its system to launch from; the ship launches at the system's origin` |
| 78d3 | `pub::SpaceObj::Dock` | A dock request at an object that is no ship or solar (loot, a munition, an asteroid; a client can send any id) dequeues through the missing dock host. | The request is refused. | `Ship <id> asks to dock with object <id>, which is not a ship or solar; the request is refused` |
| 14990 | `Server_GetLaunchPosition` | A base with no object in its system gives no base position, and the launch point is computed from it. | The ship launches at the system's origin. | as 3954990 |
| 2c267 | `CStarSystem::ProcessDockQueue` | A ship deleted after it was queued to dock is still in the dock queue. | The server cancels the docking request. | `A ship queued to dock at base <id> no longer exists; its dock is dropped` |
| 2c290 | `CStarSystem::ProcessDockQueue` | The same as 2c267, with no player in the system. | Same check as 2c267. | as 2c267 |
| 76fdf | `PlayerData::LoadSaveRecord` | The save record's memory is damaged before it is freed. A character file can do that in two ways: a log value marked as nav marker is taken as a pointer, and a ninth or tenth accessory line writes past the costume. | The marker is left empty, accessories past eight are skipped, a log count past the line's values ends the entry. Whether one of them caused the reported crash is unknown. | `<file>: a log line holds a nav marker for text <id>, which a character file cannot restore; the marker is left empty` / `<file>: [Player] has more than 8 accessory lines in one costume; accessory <name> is left out` / `<file>: a log line counts <n> values for text <id> but holds only <m>; the rest is left out` |
| 17f38 | `pub::SpaceObj::Create` | The ship refers to an unknown loadout ID. | The ship is created without the loadout. | `Loadout <id> of a ship of archetype <id> does not exist; the ship is created without it` |
| ab670 | `Server_GetLaunchPosition` | The offset lies in the module's data. The report describes the cause of 14990. | Same check as 14990. | as 3954990 |
| 2247f | `CSrvShip::ToggleCruise` | A ship without an engine enters cruise. | The request is refused. | |
| 22567 | `CSrvShip::ToggleThrusters` | A ship without an engine switches its thrusters. | The request is refused. | |
| f988 | `IServerImpl::SystemSwitchOutComplete` | A gate's `goto` names an arrival object that the destination system does not hold. | The ship arrives at the system's origin. | `Gate <id> names arrival object <id> in system <id>, which does not exist; the ship arrives at the system's origin` |
| 1b221 | `pub::System::EnumerateConnections` | A system with more than 10 jump gates and holes writes past the connection list. The list is built for the shortest-path tables and for random missions. | The connections past the tenth are skipped. | `System <nickname> has more than 10 jump gates and jump holes; the ones past the 10th are left out of its connection list` |
| 2874c | `CStarSystem::RemovePlayer`, caller `PlayerDB_LeaveSystem` | Not reported. A player whose system id names no system of `universe.ini` (a base whose `system` key names a system the universe does not list) leaves the system at logout or cleanup, and the player is removed through the missing system. | The steps that need the system are skipped; the system exit is still reported. | `Player <n> leaves system <id>, which does not exist; check the base's system key in universe.ini` |
| 6d276 (version 1.0), 6d968 | `PlayerData::WriteSaveShip` | The equipment list of a player is not readable when the character is saved. The cause is unknown. | No change. | |

## freelancer.exe

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 6100 | `PartCacheEntry::BuildFromWire` | A `VMeshWire` uses a vertex past its mesh's vertices, or more vertices than it declares. | The part is left out of the wireframe. | `VMeshWire of VMeshData <crc> uses vertex <n> of a mesh with <n> vertices or more than its <n> remapped vertices; the part is left out of the wireframe` |
| 114764 | `TradeLaneRingRuntime::PlayTravelEffect` | A `next_ring` names a solar that is no lane ring. | The lane ends there. | |
| 58000 | `EquipVisualSet::Attach` | An item on a ship has an equipment id the client does not have. | The item is not shown. | `Equipment <id> on hardpoint <hp> of a ship is not an equipment archetype; it is not shown` |
| 54f08 | `GFScriptSequence::AddScript` | A `.thn` script that cannot be opened. | Every caller tests the script. | `Cannot load script file <path>` |
| 3bb07 | `ApplyLocationAudio` | A location id that is no room of any base: a base's `start_room`, a saved location, a server start location or a room change. | Carries on and logs for a room change, a saved location and a server start location: the change is refused or the start room is used. Stops with a message when a base's own `start_room` is no room. | `Room change to location <id>, which is no room of any base, is refused` / `Location <id> of the player is no room of any base; the start room of base <id> is used` / `Start location <id> of base <id> is no room of any base; the base's start room is used` / message: `Base <id> has start room <id>, which is no room of the base in its base ini file; the game cannot go on` |
| 46909 | `CObjectProp::AttachEquipment`, check in `CObjectProp::LoadLoadout` | A loadout item of a room prop names equipment that no equipment file has. | The item is skipped. | `Loadout <name> names equipment <id>, which is not an equipment archetype; the item is left out` |
| e53ed | `CHUDTarget::DrawScanSweep` | The number of stored positions of the scan sweep is never set at the start. The game crashes when the target view is first drawn while a scan is running and the value is negative by chance. | The number starts at 0. | |
| 8381a | `CNNDealer::GetMaxBuyCount` | A division by a price of 0. | A price of 0 sets no credit limit. | |
| 1531ef | `PreloadObjectArchetype` | An `[Object]` archetype that no solar file defines. | The object is skipped, and the log names the system file. | `<system file>: [Object] archetype = <name> names no solar archetype; it is not preloaded` |
| 25640 | `TextureRef::GetGPUHandle`, caller `CNebulaEffect::DrawExteriorBits` | The nebula's exterior shape is missing: the nebula file does not exist, has no `[Exterior]` shape, or names a shape in none of its texture panels. | The nebula has no exterior bits (check of 108853). | as 108853 |
| 1efa9 | `MouseDispatchEvents` | DirectInput 8 or its system mouse device cannot be created. | Stops with a message. | `DirectInput 8 cannot be created (error <hr>); the game cannot go on without the mouse` / `DirectInput 8 has no system mouse device (error <hr>); the game cannot go on without the mouse` |
| d1744 | `CHUD_ContactList::AddSolarContacts` | A system with no solar has no spatial index, and the contact list queries it. A missing system file is reported by the system loader. | The system adds no solar contacts. An empty system is no data error, so nothing is logged. | |
| 80a9b | `CNNDealer::Update` | The ship dealer's price and problem texts exist only when the player owns a ship. | Both lines are skipped without a ship. | |
| 108853 | `CNebulaEffect::DrawExteriorBits`, bits built by `CNebulaEffect::Rebuild` | With no nebula file or no usable exterior shape the exterior bits are drawn with shapes that were never set. | The nebula has no exterior bits; a weight pick past the last weight takes the last shape. | `unable to open nebula file <path>` / `<nebula file>: [Exterior] shape <name> is in none of the nebula's texture panels; the nebula has no exterior bits` |
| ed422 | `CHUDTargetableObjects::RebuildContacts` | The player's ship has no scanner, and the scan list is read through the missing scanner. | A ship without scanner has an empty scan list. | |
| 1b26b7 | `ClientWndProc` | Deactivating the window in full screen releases render resources before the render pipeline exists or after it is gone. | The pipeline is tested. | |
| 13f4d7 | `CClientBeamGameobj::ActivateEffects` | A munition's `const_effect` is in no effects file. | The client skips the visual effect. | `Munition <id> names const_effect <id>, which is in no effects file; its shots have no effect` |
| 14661b | `CClientShipGameobj::Find` | The server destroys a ship before the client handles its creation, and the client connects to the missing object. | The creation is dropped with the existing warning. | `ShipCreate - CObject <id> not found.` |
| 13b395 | `MultiplayerCreateShip` | The server creates a ship with a ship archetype the client does not have. | The ship is skipped. | `The server creates ship <id> with ship archetype <id>, which this client does not have; the ship is left out` |
| 12d1e4 | `CCliLauncherFX::PlayMuzzleFX` | A gun model without `HpFire01` has no barrel, and the muzzle flash reads the missing barrel. | The flash is skipped; the existing line reports the model. | `<model> has no HpFire01 hardpoint.` |
| 13d55a | `IClientImpl::SendServerSystemSwitchOut` | The server switches the player's ship out through a gate or hole the client's system file does not have. | Stops with a message for the player's own ship; for other ships the existing line is logged. | `The server switches the player's ship out of the system through solar <id>, which this client's system files do not have; the game cannot go on` |
| 1469f6 | `CClientEquippedObj::InvokeServerSetTarget` | A target change is sent after the connection to the server was shut down. A system switch does not shut it down. | The change is not sent. Which path changes the target then is unknown. | |
| 1aad50 | `CLoginMgr::FindCharacterByName` | A character name not in the list. | The search ends at the list's end and the caller returns to character select. | |
| 7e244 | `CNNInventory::SelectRow` | The offset lies inside an instruction, so it belongs to another build. content.dll reads the `[NPCShips]` of missions, not this module. | No change. The offset is unresolved. | |
| b3ae1 | `CNNRepair::AddCollisionGroupItems` | The repair dealer meets a collision group that the ship does not have (see 401af of `common.dll`). | The group is left out. | |
| 13d13a | `IClientImpl::SendServerCreateGuided` | The server fires a missile that the client's data does not have. | The missile is not created. | |
| 149e35 | `CloseRearAndTurretViews` | The server launches the ship before the client has loaded the space display. | The view is unchanged. | |
| 1545f7 | `CSpaceApp::Init` | The player launches into a system that the client's data does not have. | Single player ends. In multiplayer the client disconnects. | `launch into system <id>, which this client does not have; leaving space` |
| 1b061 | `Archetype::ReleaseMaterialEntrySlot` | The entry of a material is freed or damaged. The cause is unknown. | No change. | |

## alchemy.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 77cb | `CNestedSingleRamp::Eval` | The same as 701b, for another kind of ramp. | Same check as 701b. | as 701b |
| 701b | `CNestedSingleRamp::Eval` | An outer time or key time that is not a number matches no key segment, and the blend reads past the last key. | Carries on and logs once per process: the last key's value is used. Where the bad time comes from is unknown. | `An Alchemy nested ramp is evaluated at outer time <t>, which lies in none of its key segments because it or a key time is not a number; the last key's value is used` |
| 1f3a6 | `CFXEffectObject::BindRec8Associates` | An effect refers to a nonexistent node ID. | The pair is skipped. | `Effect <name> pairs node <a> with node <b>, but the effect has no node with the first id; the pair is left out` |
| 187bc | `ApplyFieldsToPool`, fed by `BindRec8Associates` | Two nodes of one name share an id, so an appearance-to-field pair finds a node that is no field. | The pair is refused. | `Effect <name> pairs node <a> with node <b>, but the second node is no field; two nodes may share one name; the pair is left out` |

## dalib.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 4353 | `CDPMsgList::Add` | A 12-byte allocation fails. | No change. Memory is exhausted. | |
| 0 (called from 213e) | `CDPClient::CDPClient` | The DirectPlay client cannot be created. The constructor of the client's global login manager then calls the warning function, which is still null. | The game starts without a DirectPlay client. `ConnectToServer` and the host enumerations fail. | |

## rendcomp.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 11163 | `CFVMeshPart::ChannelPresent` | A mesh part names mesh data that is not loaded, and its face groups are read through the missing data. | Carries on and logs once per id: the part has no geometry. | `A VMesh part names mesh data <crc>, which is not loaded; the part has no geometry` |

## engbase.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 124bd | `CEngineObject::GetInstanceParent`, called by `GetRoot` | A server crash. Equipment whose hardpoint is not in the ID list of the ship's `.sur` has a body of its own. When a shot or bump destroys it, the next collision of the same step still names the deleted object. In the stock game only some turrets of capital ships and of the long train are not in the list. Mods can add the hardpoints to the `.sur`. | A deleted object is taken out of the list of collisions. | |
| 11731 | `CEngineObject::DestroyInstance` | The same instance is destroyed twice. | A second destroy is ignored until the memory of the instance is reused. Which caller destroys twice is unknown. | `Engine: destroy_instance: instance <ptr> is already destroyed; the call is ignored` |
| 29f3 | `AnimPlayback::StoredDuration` | An animation binds none of its channels to the object it plays on. | Carries on and logs once per animation: the animation has no time. | `<animation> binds none of its channels to the object it plays on; the animation has no time` |
| b8ae | `CScalarTypedChannel::InterpolatePose` | An animation is read at a time for which it has no frame, for example one with a single frame that plays back and forth. Whether this is the reported case is unknown. | The part keeps its position. | |
| 11a6d | `CEngineObject::GetInstanceUserData` | The number of an instance that no longer exists. The caller is unknown. | No change. | |
| eab5 | `ArchetypeHandle::AddRef` | The number of an archetype that no longer exists. The caller is unknown. | No change. | |

## dacom.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 5e69 | `DacomStricmp` in the scripts of base scenes | Not reported. A sound entity of a `.thn` scene has neither `template_name` nor `audioprops.archetype`. | The sound stays silent. | `THORN: sound entity <name> has neither template_name nor audioprops.archetype; it stays silent` |
| 5e6c | `DacomStricmp` | A comparison with a missing name. One case is c71a0 of `content.dll`; others are unknown. | See c71a0. | |

## x86math.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 189f | `TransformPoint` | The point is missing or invalid. The caller is unknown. | No change. | |

## flmaterials.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 5b33 | `CEnvMapMaterial::Bind` | A model names more groups of faces than its mesh data has. The original reads the material past the end of the list. | The part has no geometry. | `A VMeshRef does not fit the mesh data '<name>'; the part has no geometry.` |

## thorn.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 5dd2 | `ParseMotionEvent` in `ForeachEvent` | A motion event of a Thorn scene names a primary entity the scene does not have. | The event is skipped. | `THORN: Event of type <n>(<name>) names primary entity "<name>", which the scene does not have; the event is left out.` |
| 2c9ae | `luaD_gcIM` | Lua removes an object whose type is damaged. The cause is unknown. | No change. | |

## shading.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| f658 | `DecodeTGATexture` via `CTextureLibrary::LoadTGATexture` | A TGA mip holds fewer bytes than its header describes (a run-length TGA or a cut-off file). The particle limits in `freelancer.ini` are not involved. | The mip is skipped. | `load_tga_mips: <tex>: mip <n> holds <size> bytes, fewer than its header describes (run-length TGA files are not supported); the mip is left out` |
| 12f1e | `CTextureLibrary::GetTextureFrame` | A `[Clouds]` section without `puff_shape` leaves the texture of the clouds at a random value. | No clouds are drawn. | `<nebula file>: [Clouds] has no puff_shape; its clouds are not drawn` |
| 1014a | `CTextureLibrary::LoadDDSTexture` | The width of a compressed texture that is higher than wide reaches 0 before its last mip level, or the file has the width 0. The size is then divided by 0. | The width of a level is at least 1. A texture without width or height is not loaded. | `load_dds_mips: <name>: the texture has no width or no height!` |

## rp8.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 33b2f | D3DX 8 block copy (not in the decomp) | D3DX8 copies compressed blocks from a texture whose dimensions are not powers of two. | The decomp uses its own loader, which copies whole blocks. | |

## flserver.exe

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| db53 | `CFLServerDoc::SetLoad` | The window of the server is closed a second time during the shutdown. The server thread can then use deleted data, or the shutdown takes 30 s longer. Whether this is the reported case is unknown. | The second close has no effect. | |
| 15f16 | `CShutdownDlg::OnInitDialog` | The same as db53: the shutdown message opens when the main window is gone. | Same as db53. | |

## remoteclient.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 9692 (version 1.0) | `CClientImpl::PushToClient` | The server asks to disconnect a client with an empty packet. Version 1.1 tests for it. | The client is disconnected. A client whose connection has already ended is left alone. | |

## remoteserver.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 12460 | `CRemoteServerImpl::DecodeReceivedPackets` | A packet arrives when the table of packet types is missing. Why is unknown. | The packet is skipped. | |

## ntdll.dll

| Offset | Function in the decomp | Cause | Decomp response | Log or message |
|---|---|---|---|---|
| 3ff05 | none | An incompatible `d3d8.dll` wrapper damages the heap. | No change. The wrapper is external to the game. | |
| 11689 | `CEqObj::AllocEquip`, loader `LoadEquipKey` | An `equip` or `cargo` line of a save whose archetype cannot be equipped is left out with the existing warning; no heap damage follows on the paths checked. | No change. The heap damage is not found. | `alloc_equip: Object(<owner>) cannot equip archetype <item>` |
| 101b3 | voice and comm code | Heap damage tied to NPC chatter; the chatter paths checked write within their buffers. | No change. The heap damage is not found. | |
| 109d8 | `CCliObjArchetype::AssignRootMembers` | `inherit` on equipment copies the donor's LOD list pointer, so heir and donor free the same list at shutdown. Shield generators carry LOD ranges in the shipped data. | The derived archetype receives a separate copy of the list. The data is valid, so nothing is logged. | |
| 118ca | none | Heap damage with no cause stated. | No change. No tie to the game's code or data is found. | |
| 109fb | none | Heap damage with no cause stated; it lies in the free path where a double free such as 109d8 surfaces. | No change. No data error identified. | |
| 11669 | none | Heap damage with no cause stated. | No change. No tie to the game's code or data is found. | |
| 109f9 | none | As 109fb. | No change. No data error identified. | |
| 864ba | `ArchGroupManager::DestroyLowerGroups` | Destroying a collision group deletes a live lower group, and the walk then steps onto the erased entry. | Iteration resumes at a valid entry. | `DestroyLowerGroups(<group>): Deleting UnDead lower group[<group>].` |
| 4591f | none | An access violation described as NPC related. | No change. The offset is unresolved. | |
